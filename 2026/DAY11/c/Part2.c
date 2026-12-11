/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 11 Part 2
 * number of location IDs for which the logistics software gives item 2026
 *
 * Build:	gcc -O3 -march=native -fno-plt -o part2 Part2.c
 *				AVX2+BMI2 / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part2 path		argument that opens as a file is a PATH
 *			./part2 "<raw>"		any other argument is DATA
 *			./part2				input.txt, ../input.txt, ../../input.txt, 2026/DAY11/input.txt
 *
 * Intuition
 * An instruction cuts the line of the integers at its condition and moves one side: a shift
 * (acc + X) or a turn (X - acc). Forward, the count of the integers at every value is a step
 * function, and an instruction with a condition adds two steps. Back from the item, the
 * values that end at 2026 are one range for a long time: one side gives its part below the
 * cut, the other its part from the cut up, and for the last 110 instructions of my input
 * these two touch, or one of them is empty. So the program is done from both ends: back from
 * the item with two numbers, forward through the first 61 instructions with the steps. The
 * answer is the sum of the counts over the range at the place where the two meet.
 *
 * Input structure (specific to my input)
 *   5,144 B, 171 lines, no line end at the end: 103 "acc = acc + X" and 68 "acc = X - acc"
 *   45 lines with " if acc < Y", 45 with " if acc > Y", 81 with no condition
 *   261 numbers, 134 of them below 0. X is 1 to 15 bytes with its sign, Y 3 to 15: 14 digits
 *   at most. A line is 14 to 52 bytes
 *   the last 110 instructions keep one range on the way back: -2,208,874,119 .. 56,524,721
 *   is left for the first 61. 41 of those have a condition: 82 steps, 8 of them with no
 *   change. The largest change of a step is 52,968
 *   my checkout has the text with CR LF (5,314 B): both forms take the fast path
 *
 *  1.	Bits. 64 bytes per step give three masks: the line feeds, the '<' and '>' (a byte with
 *		bit 1 set is compared with '>') and the '-'. They go to three bit arrays. A line needs
 *		no search: an unaligned load of 64 bits at the byte of its start and one shift give a
 *		window of each array, and tzcnt gives the length of the line and the place of its
 *		condition. A window has 57 bits or more: a line of 13 to 56 bytes with its line end
 *		is in it, and any other line leaves the loop. From one line to the next it is shift,
 *		load, shift, tzcnt, add: no byte of the text is on that path.
 *
 *  2.	Form. The byte at 6 is 'a' in "acc = acc + X" and a digit or a '-' in "acc = X - acc":
 *		X starts 6 bytes earlier there, and " - acc" is behind it. A '<' or '>' in front of the
 *		line feed is a condition. Both are masks from cmp and sbb. X, and the " - acc" behind
 *		it, end 8 bytes in front of the '<' or '>', or at the end of the line.
 *
 *  3.	Signs. The bit of the '-' array at the start of X is its sign, the bit two places behind
 *		the '<' or '>' is the sign of Y (bt, sbb). So the count of the digits of both numbers
 *		comes from the bit arrays, and the loads of the numbers do not wait for a byte of the
 *		line.
 *
 *  4.	Numbers. A number is the 16 bytes that end at its last digit. One row of a table keeps
 *		the last n bytes. vpmaddubsw and vpmaddwd make four groups of four digits, vpackusdw
 *		puts the groups of both numbers in one register, vpmaddwd, vpmuludq and one add make
 *		{X, Y}. The sign is (v ^ m) - m. A line with no condition has -10 or -11 digits of Y:
 *		that row keeps no byte, and Y is 0.
 *
 *  5.	Gate. The 16 bytes at the start are compared with "acc = acc + ", the 16 bytes that end
 *		in front of Y with " - acc if acc < ": a row of a table by form and condition says
 *		which of them count. The number bytes less '0' go through vpmaxub: every one must be 9
 *		or less. The count of the digits picks a row of a table that is 0 for a count that is
 *		possible (1 to 16) and all ones around it. All of that is or-ed in vector registers
 *		and tested behind the last line. A text that fails starts again in the generic path.
 *
 *  6.	Kind. A line leaves X, its cut and its kind in three arrays. The cut is the least
 *		value that is not below the condition: Y for '<', Y + 1 for '>', and the largest
 *		integer for a line with no condition, so that all values are below it.
 *
 *  7.	Way back. The values that an instruction moves into [low, high] are [low - X, high - X]
 *		or [X - high, X - low]. Below the cut they count for '<' and the range itself counts
 *		from the cut up, and for '>' it is the other way around. Two cmov pick the form,
 *		four pick the sides, and four compares with a cmov each cut the two parts and join
 *		them: about 6 cycles from range to range. The loop ends when the two parts have values and
 *		do not touch, and the answer is 0 when no part has a value.
 *
 *  8.	Steps. The count at a value is the count far below plus the changes of all steps at or
 *		below it. The steps are two arrays (place and change) in no order: no sort and no
 *		merge, a new step goes to the end.
 *
 *  9.	Moves that cost nothing. All steps have a turn and a shift in common: a step that is
 *		kept as (p, d) is at (p ^ flip) - flip + lag with the change (d ^ flip) - flip. An
 *		instruction with no condition moves all values: five scalar instructions, and no step
 *		is written. An instruction with a condition moves one side. If that is the side from
 *		the cut up, all values move and the steps below the cut move back: only the steps
 *		below the cut are written.
 *
 * 10.	Sweep. Four steps per register: vpcmpgtq with the cut, then a shift (and, add) or a
 *		turn (the centre less the place with vpblendvb, and the change with its sign turned).
 *		The same mask adds the changes below the cut: the count just below the cut. The cut
 *		ends the side below it and starts the side above it, so the two new steps have that
 *		count as their change: it goes from the vector register to the list with no way
 *		through a general register.
 *
 * 11.	Lengths. Instruction n with a condition has 2 n steps in front of it: the sweep is 16
 *		steps per turn, then one test for 8 and one for 4, then the last four. An empty list
 *		gets four steps with no change at the start, so the last four are there for every
 *		length. They are loaded as two halves: two of them can be new, and a load of 32 bytes
 *		does not get the bytes of two stores of 16 before they are in the cache.
 *
 * 12.	Sum. The count far below times the width of the range, and for every step its change
 *		times the count of the values of the range at or above it.
 *
 * 13.	CR LF. The fast path is compiled two times, with the count of CR per line as a
 *		constant: the byte in front of the first line feed picks one. With CR, the byte in
 *		front of every line feed picks a row of one more table, which is 0 for a CR only.
 *
 * 14.	Measured and rejected:
 *		the forward part in two loops, one for the turn, the shift and the far counts and one
 *		for the steps: 2,348 ns against 2,120
 *		the way back with no jump that depends on a value (the four compares also give the
 *		end of the loop, setcc and six byte instructions): 2,153 ns against 2,113. The jump
 *		is taken 48 times in 111 lines, and the processor knows them after a few runs
 *		the two ends of the way back as tests of their own with setcc on every line: 2,263 ns
 *		against 2,170
 *		for the lines, see Part 1
 *
 * 15.	The other forms of the text go to a function of their own that reads more or less
 *		spaces, numbers of 17 or 18 digits and long lines, and leaves out a line of another
 *		form. It uses the same way back and the same steps.
 *
 * 16.	Process floor: static aligned .bss storage, single short-terminated read(), write() out
 *
 * Measured on i7-7700K @ 4.20 GHz, Kaby Lake, GCC 16, steady state, i/o excluded:
 *   lines                      :  5,435 tsc
 *   + way back                 :  6,800 tsc
 *   + steps                    :  8,700 tsc
 *   solve(input.txt)           :  8,860 tsc  ;; 2.11 us  (CR LF: 9,155 tsc ;; 2.15 us)
 *   after 2 ms of other work   : 10,160 tsc
 *   generic path               : 24,650 tsc  ;; 5.97 us, 2.8x
 *
 * NOTE: the fast path takes lines of 13 to 56 bytes (with the line end), one space between
 *       the words and numbers of 16 digits or less, with LF or CR LF, with or without a line
 *       end at the end. Any other text goes to the generic path. All sums are modulo 2^64.
 *       The selects are a few x86-64 instructions in asm statements, with plain C for other
 *       processors
 */
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef BENCH
#if defined(_WIN32)
#include <malloc.h>
#else
#include <alloca.h>
#endif
#include <stdio.h>
#include <time.h>
#endif
#if defined(__AVX2__)
#include <immintrin.h>
#include <x86intrin.h>
#endif

#ifndef O_BINARY
#define O_BINARY 0
#endif

#define BUFFER_SIZE (1 << 16)
/* bytes in front of the text: the 16 bytes that end at a number of the first line start there */
#define FRONT 64
#define ITEM 2026
/* bytes of a line with its line end: "acc = 1 - acc" is the least, two numbers of 15 digits with their
 * signs are the most */
#define LINE_LEAST 13
#define LINE_MOST 56
#define LINES_MAX (BUFFER_SIZE / LINE_LEAST + 8)
/* kind of an instruction: acc = X - acc, the condition is '>', it has a condition */
#define SUB 1
#define MORE 2
#define HAS 4

#ifdef BENCH
#define KEEP __attribute__((noinline))
#else
#define KEEP
#endif

typedef uint8_t u8;
typedef uint32_t u32;
typedef int64_t i64;
typedef uint64_t u64;

static char g_buf[FRONT + BUFFER_SIZE + 128] __attribute__((aligned(64)));
#define g_text (g_buf + FRONT)
/* by instruction: X, the least value that is not below its condition (the cut), the kind */
static i64 g_x[LINES_MAX], g_cut[LINES_MAX];
static u8 g_kind[LINES_MAX];
/* the steps of the count: where, and how much the count changes there */
static i64 g_at[2 * LINES_MAX + 16] __attribute__((aligned(64)));
static i64 g_step[2 * LINES_MAX + 16] __attribute__((aligned(64)));

/* one line of the program */
typedef struct
{
	i64 x, y;
	/* sub: acc = X - acc. test: '<', '>' or 0 for no condition. good: the line is an instruction */
	u8 sub, test, good;
} Line;

static size_t number(const char *const text, const size_t len, size_t i, i64 *const value, u8 *const good)
{
	while (i < len && text[i] == ' ')
	{
		i++;
	}
	const int minus = i < len && text[i] == '-';
	i += (size_t) minus;
	const size_t first = i;
	u64 digits = 0;
	while (i < len && (u8) (text[i] - '0') <= 9)
	{
		digits = digits * 10 + (u64) (text[i] - '0');
		i++;
	}
	*good &= (u8) (i > first);
	*value = (i64) (minus ? 0 - digits : digits);
	return i;
}

/* reads the line at i and gives the start of the next one. Spaces can be more or less than in my
 * input, a number can have 18 digits */
static size_t line(const char *const text, const size_t len, size_t i, Line *const one)
{
	one->good = 1;
	one->test = 0;
	one->y = 0;
	while (i < len && text[i] != '=' && text[i] != '\n')
	{
		i++;
	}
	one->good &= (u8) (i < len && text[i] == '=');
	i += one->good;
	while (i < len && text[i] == ' ')
	{
		i++;
	}
	one->sub = !(i < len && text[i] == 'a');
	if (!one->sub)
	{
		while (i < len && text[i] != '+' && text[i] != '\n')
		{
			i++;
		}
		one->good &= (u8) (i < len && text[i] == '+');
		i += one->good;
	}
	i = number(text, len, i, &one->x, &one->good);
	while (i < len && text[i] != '<' && text[i] != '>' && text[i] != '\n')
	{
		i++;
	}
	if (i < len && text[i] != '\n')
	{
		one->test = (u8) text[i];
		i = number(text, len, i + 1, &one->y, &one->good);
	}
	while (i < len && text[i] != '\n')
	{
		i++;
	}
	return i + (i < len);
}

/* a if the test is not 0, else b. In C the compiler makes a jump of it, and the tests here do not
 * follow a pattern */
static inline __attribute__((always_inline)) i64 choose(const i64 test, const i64 a, i64 b)
{
#if defined(__x86_64__)
	__asm__("testq %[test], %[test]\n\tcmovne %[a], %[b]" : [b] "+r" (b) : [test] "r" (test), [a] "r" (a) : "cc");
	return b;
#else
	return test ? a : b;
#endif
}

/* the value is in a register and the compiler knows nothing more about it */
#if defined(__x86_64__)
#define HIDE_INT(value) __asm__("" : "+r" (value))
#else
#define HIDE_INT(value)
#endif

/* a if v is less than bound, else b: one compare and one move with a condition */
static inline __attribute__((always_inline)) i64 choose_less(const i64 v, const i64 bound, const i64 a, i64 b)
{
#if defined(__x86_64__)
	__asm__("cmpq %[bound], %[v]\n\tcmovl %[a], %[b]"
			: [b] "+r" (b) : [v] "r" (v), [bound] "r" (bound), [a] "r" (a) : "cc");
	return b;
#else
	return v < bound ? a : b;
#endif
}

#if defined(__AVX2__)
#define LOAD4(p) _mm256_load_si256((const __m256i *) (p))
#define STORE4(p, v) _mm256_store_si256((__m256i *) (p), v)
/* the last four steps: two of them can be new, and a load of four does not get the bytes of two
 * stores before they are in the cache */
#define LOAD_LAST(p) _mm256_inserti128_si256(_mm256_castsi128_si256(_mm_load_si128((const __m128i *) (p))), \
											  _mm_load_si128((const __m128i *) ((p) + 2)), 1)
/* four steps: the ones below the cut move by the shift */
#define SHIFT4(e, load) \
	{ \
		const __m256i at = load(g_at + (e)); \
		const __m256i below = _mm256_cmpgt_epi64(cuts, at); \
		STORE4(g_at + (e), _mm256_add_epi64(at, _mm256_and_si256(moves, below))); \
		sums = _mm256_add_epi64(sums, _mm256_and_si256(below, load(g_step + (e)))); \
	}
/* four steps: the ones below the cut go to the centre less their place, and their change turns */
#define MIRROR4(e, load) \
	{ \
		const __m256i at = load(g_at + (e)), step = load(g_step + (e)); \
		const __m256i below = _mm256_cmpgt_epi64(cuts, at); \
		STORE4(g_at + (e), _mm256_blendv_epi8(at, _mm256_sub_epi64(moves, at), below)); \
		STORE4(g_step + (e), _mm256_sub_epi64(_mm256_xor_si256(step, below), below)); \
		sums = _mm256_add_epi64(sums, _mm256_and_si256(below, step)); \
	}
/* all steps through one instruction. The count of the fours is known from the number of the
 * instruction: its bits are tested one by one, and each bit follows a short pattern */
#define SWEEP(FOUR) \
	{ \
		ptrdiff_t e = 0; \
		for (; e + 16 <= last; e += 16) \
		{ \
			FOUR(e, LOAD4) \
			FOUR(e + 4, LOAD4) \
			FOUR(e + 8, LOAD4) \
			FOUR(e + 12, LOAD4) \
		} \
		if (last & 8) \
		{ \
			FOUR(e, LOAD4) \
			FOUR(e + 4, LOAD4) \
			e += 8; \
		} \
		if (last & 4) \
		{ \
			FOUR(e, LOAD4) \
		} \
		FOUR(last, LOAD_LAST) \
	}
#endif

/* how many integers the first lines instructions bring to the item */
static u64 count(const size_t lines)
{
	/* back from the item: the values in front of an instruction that end at the item. They stay one
	 * range for the last part of the program */
	i64 low = ITEM, high = ITEM;
	size_t rest = lines;
	while (rest > 0)
	{
		const i64 x = g_x[rest - 1], cut = g_cut[rest - 1], under = cut - 1;
		const unsigned kind = g_kind[rest - 1];
		/* the values that the instruction moves into the range, if their condition holds: for v + x,
		 * and x - v if the instruction is of the second form */
		i64 moved_low = low - x, moved_high = high - x;
		const i64 turned_low = x - high, turned_high = x - low;
		/* one of the two ranges gives its part below the cut, the other its part from the cut up: the
		 * values that move are below the cut for '<' and for no condition */
		i64 below_low, below_high, above_low = low, above_high = high;
#if defined(__x86_64__)
		__asm__("testb $1, %b[kind]\n\tcmovne %[turned_low], %[moved_low]\n\t"
				"cmovne %[turned_high], %[moved_high]\n\t"
				"movq %[moved_low], %[below_low]\n\tmovq %[moved_high], %[below_high]\n\t"
				"testb $2, %b[kind]\n\tcmovne %[low], %[below_low]\n\tcmovne %[moved_low], %[above_low]\n\t"
				"cmovne %[high], %[below_high]\n\tcmovne %[moved_high], %[above_high]"
				: [moved_low] "+&r" (moved_low), [moved_high] "+&r" (moved_high), [below_low] "=&r" (below_low),
				  [below_high] "=&r" (below_high), [above_low] "+&r" (above_low), [above_high] "+&r" (above_high)
				: [kind] "r" (kind), [turned_low] "r" (turned_low), [turned_high] "r" (turned_high), [low] "r" (low),
				  [high] "r" (high)
				: "cc");
#else
		if (kind & SUB)
		{
			moved_low = turned_low;
			moved_high = turned_high;
		}
		below_low = kind & MORE ? low : moved_low;
		below_high = kind & MORE ? high : moved_high;
		above_low = kind & MORE ? moved_low : low;
		above_high = kind & MORE ? moved_high : high;
#endif
		/* some values below the cut and some from the cut up, or none at all: that is not common,
		 * and the processor knows the result of the test for the other lines */
		int same = (below_low < cut) == (above_high >= cut);
		HIDE_INT(same);
		if (__builtin_expect(same, 0))
		{
			if (below_low >= cut)
			{
				/* no value ends at the item */
				return 0;
			}
			if ((below_high < under) | (above_low > cut))
			{
				/* two ranges that do not touch */
				break;
			}
		}
		low = choose_less(below_low, cut, below_low, choose_less(above_low, cut, cut, above_low));
		high = choose_less(above_high, cut, choose_less(below_high, under, below_high, under), above_high);
		rest--;
	}
	/* forward through the rest: the count of the integers at every value. The count at a value is the
	 * count far below plus the changes of all steps at or below it. The steps are in no order. A move
	 * of all values costs nothing: it goes into a turn and a shift that all steps have in common. A
	 * step that is kept as (p, d) is at (p ^ flip) - flip + lag with the change (d ^ flip) - flip, and
	 * the two far ends are kept as the steps see them: a turn of all values does not touch them */
	i64 far_below = 1, far_above = 1, flip = 0, lag = 0;
	size_t steps = 0;
#if defined(__AVX2__)
	/* an empty list is four steps with no change: the last four are there for every length */
	STORE4(g_step, _mm256_setzero_si256());
#endif
	for (size_t i = 0; i < rest; i++)
	{
		const i64 x = g_x[i], cut = g_cut[i];
		const unsigned kind = g_kind[i];
		const i64 sub = 0 - (i64) (kind & SUB), more = 0 - (i64) (kind >> 1 & 1);
		if (!(kind & HAS))
		{
			/* all values move: v + x, or x - v, which turns the line */
			lag = ((lag ^ sub) - sub) + x - sub;
			flip ^= sub;
			continue;
		}
		/* the cut as the kept places see it, and the side that moves: all ones if it is the side from
		 * the cut up. Then all places move, which costs nothing, and the places below the cut move back */
		const i64 here = cut - lag;
		const i64 kept_cut = ((here ^ flip) - flip) - flip;
		const i64 side = flip ^ more;
#if defined(__AVX2__)
		const __m256i cuts = _mm256_set1_epi64x(kept_cut);
		/* the place of the last four: 0 for an empty list too */
		const ptrdiff_t last = (ptrdiff_t) ((steps - (steps != 0)) & ~(size_t) 3);
		/* the count far below the cut, plus the changes of the steps below it */
		__m256i sums = _mm256_zextsi128_si256(_mm_cvtsi64_si128(far_below));
		if (sub)
		{
			/* a value v of the side goes to x - v: a step at p goes to x + 1 - p */
			const i64 centre = x + 1 - 2 * lag;
			const __m256i moves = _mm256_set1_epi64x((centre ^ flip) - flip);
			SWEEP(MIRROR4)
			lag += centre & side;
			flip ^= side;
			/* the far end below the cut goes to the far end above */
			far_above += far_below;
			far_below = 0;
		}
		else
		{
			const i64 shift = (x ^ flip) - flip;
			const __m256i moves = _mm256_set1_epi64x((shift ^ side) - side);
			SWEEP(SHIFT4)
			lag += x & side;
		}
		/* the count just below the cut, in the two halves: the changes of the new steps come from it
		 * with no way through the other registers. The cut ends the side below it and starts the
		 * side above it, and one of the two steps moves with its side */
		const __m128i half = _mm_add_epi64(_mm256_castsi256_si128(sums), _mm256_extracti128_si256(sums, 1));
		const __m128i under = _mm_add_epi64(half, _mm_shuffle_epi32(half, 0x4E));
		const i64 lands = ((cut ^ sub) - sub) + x - sub, sign_stay = more ^ flip;
		const __m128i sign = _mm_set_epi64x(sign_stay ^ ~sub, sign_stay);
		_mm_store_si128((__m128i *) (g_step + steps), _mm_sub_epi64(_mm_xor_si128(under, sign), sign));
		const i64 at_stay = ((cut - lag) ^ flip) - flip, at_gone = ((lands - lag) ^ flip) - flip;
		_mm_store_si128((__m128i *) (g_at + steps), _mm_set_epi64x(at_gone, at_stay));
		/* the two places behind the steps have no change: they are in the last four or behind them */
		_mm_store_si128((__m128i *) (g_step + steps + 2), _mm_setzero_si128());
#else
		const i64 centre = x + 1 - 2 * lag, shift = (x ^ flip) - flip;
		const i64 move = sub ? (centre ^ flip) - flip : (shift ^ side) - side;
		i64 under = far_below;
		for (size_t e = 0; e < steps; e++)
		{
			const i64 below = 0 - (i64) (g_at[e] < kept_cut);
			under += g_step[e] & below;
			if (sub)
			{
				g_at[e] = below ? move - g_at[e] : g_at[e];
				g_step[e] = (g_step[e] ^ below) - below;
			}
			else
			{
				g_at[e] += move & below;
			}
		}
		lag += (sub ? centre : x) & side;
		flip ^= sub & side;
		far_above += far_below & sub;
		far_below &= ~sub;
		const i64 lands = ((cut ^ sub) - sub) + x - sub, sign_stay = more ^ flip, sign_gone = sign_stay ^ ~sub;
		g_step[steps] = (under ^ sign_stay) - sign_stay;
		g_step[steps + 1] = (under ^ sign_gone) - sign_gone;
		g_at[steps] = ((cut - lag) ^ flip) - flip;
		g_at[steps + 1] = ((lands - lag) ^ flip) - flip;
#endif
		steps += 2;
	}
	const i64 base = flip ? far_above : far_below;
	/* the integers at the values of the range */
	const i64 width = high - low + 1;
	if (width <= 0)
	{
		return 0;
	}
	u64 total = (u64) base * (u64) width;
	const i64 end = high + 1 - lag;
	for (size_t e = 0; e < steps; e++)
	{
		const i64 part = end - ((g_at[e] ^ flip) - flip);
		total += (u64) ((g_step[e] ^ flip) - flip) * (u64) (part < 0 ? 0 : part > width ? width : part);
	}
	return total;
}

/* any text of lines "acc = acc + X" and "acc = X - acc", with a condition or with none. A line of
 * another form is left out */
static __attribute__((noinline, cold)) u64 solve_generic(const char *const text, const size_t len)
{
	size_t lines = 0, i = 0;
	while (i < len && lines < LINES_MAX)
	{
		Line one;
		i = line(text, len, i, &one);
		if (!one.good)
		{
			continue;
		}
		g_x[lines] = one.x;
		g_cut[lines] = one.test == 0 ? INT64_MAX : one.y + (one.test == '>');
		g_kind[lines] = (u8) (one.sub | (one.test == '>') << 1 | (one.test != 0) << 2);
		lines++;
	}
	return count(lines);
}

#if defined(__AVX2__)
/* one bit for every byte of the text: the line feeds, the '<' and '>', the '-' */
static u64 g_bits[3][BUFFER_SIZE / 64 + 4];
/* the forms of a line. All in one block: one register holds the address of all of them */
typedef struct
{
	/* 16 bytes from 96 + n: zero, and all ones in the last n bytes. No number of digits that a line
	 * can give goes over the end of a cache line */
	u8 keep[192];
	/* the bytes that count of the text in front of X. From 6 on for the second form: its X starts 6
	 * bytes earlier */
	u8 head_mask[32];
	/* the bytes that count of " - acc if acc < ", by 6 for the second form less 2 for a condition:
	 * a condition only, none, not in use, both, the second form only. The '<' or '>' is known from its bit */
	u8 middle_mask[5][16];
	/* 16 bytes from 24 + n: zero if X can have n digits, 1 to 16 */
	u8 xcount[88];
	/* 8 bytes from 16 + n: zero if Y can have n digits. A line with no condition gives -10 or -11
	 * there, and a line with one gives -3 or more */
	u8 ycount[80];
	/* 8 bytes from the byte in front of the line feed: zero for a carriage return */
	u8 cr[264];
} Forms;
static const Forms g_form __attribute__((aligned(64))) = {
			.keep = {[112 ... 191] = 255},
			.head_mask = {[0 ... 11] = 255},
			.middle_mask = {{[6 ... 13] = 255, [15] = 255}, {0}, {0}, {[0 ... 13] = 255, [15] = 255},
							{[0 ... 5] = 255}},
			.xcount = {[0 ... 24] = 255, [56 ... 87] = 255},
			.ycount = {[0 ... 4] = 255, [14 ... 16] = 255, [40 ... 79] = 255},
			.cr = {[0 ... 12] = 255, [21 ... 263] = 255}
		};
#define KEEP_AT (offsetof(Forms, keep) + 96)
#define HEAD_AT offsetof(Forms, head_mask)
#define MIDDLE_AT (offsetof(Forms, middle_mask) + 16)
#define XCOUNT_AT (offsetof(Forms, xcount) + 24)
#define YCOUNT_AT (offsetof(Forms, ycount) + 16)
#define CR_AT offsetof(Forms, cr)

/* the value is in a register and the compiler knows nothing more about it: it does not make it
 * again from its parts at every use */
#define HIDE(value) __asm__("" : "+r" (value))
/* mask: all ones if the bit of the word is 1 */
#define BIT_MASK(mask, word, bit) \
	__asm__("xorl %k[m], %k[m]\n\tbtq %[b], %[w]\n\tsbbq %[m], %[m]" \
			: [m] "=&r" (mask) : [w] "r" (word), [b] "i" (bit) : "cc")

/* 0 if the text is not a program in the form of my input */
static inline __attribute__((always_inline)) int solve_fast(char *const text, const size_t len, const size_t cr,
															 size_t *const result)
{
	/* the line end of the last line */
	text[len] = cr ? '\r' : '\n';
	text[len + cr] = '\n';
	const __m256i feed = _mm256_set1_epi8('\n'), two = _mm256_set1_epi8(2), more = _mm256_set1_epi8('>');
	const __m256i dash = _mm256_set1_epi8('-');
	for (size_t i = 0; i < len + 65; i += 64)
	{
		const __m256i low = _mm256_loadu_si256((const __m256i *) (text + i));
		const __m256i high = _mm256_loadu_si256((const __m256i *) (text + i + 32));
		const u64 feed_low = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(low, feed));
		const u64 feed_high = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(high, feed));
		const u64 mark_low = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(_mm256_or_si256(low, two), more));
		const u64 mark_high = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(_mm256_or_si256(high, two), more));
		const u64 dash_low = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(low, dash));
		const u64 dash_high = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(high, dash));
		g_bits[0][i >> 6] = feed_low | feed_high << 32;
		g_bits[1][i >> 6] = mark_low | mark_high << 32;
		g_bits[2][i >> 6] = dash_low | dash_high << 32;
	}
	const __m128i zero_char = _mm_set1_epi8(-'0'), tens = _mm_set1_epi16(0x010A);
	const __m128i hundreds = _mm_set1_epi32(0x00010064), myriads = _mm_set1_epi32(0x00012710);
	const __m128i hundred_million = _mm_set1_epi64x(100000000);
	const __m128i head_text = _mm_setr_epi8('a', 'c', 'c', ' ', '=', ' ', 'a', 'c', 'c', ' ', '+', ' ', 0, 0, 0, 0);
	const __m128i middle_text = _mm_setr_epi8(' ', '-', ' ', 'a', 'c', 'c', ' ', 'i', 'f', ' ', 'a', 'c', 'c', ' ',
											  '<', ' ');
	const char *bits = (const char *) g_bits, *form = (const char *) &g_form;
	HIDE(bits);
	HIDE(form);
	/* the largest digit, the bytes that differ from the form, the lengths that are not possible */
	__m128i most = _mm_setzero_si128(), differ = _mm_setzero_si128(), lengths = _mm_setzero_si128();
	size_t lines = 0;
	size_t from = 0;
	while (from < len)
	{
		u64 feeds, marks, dashes;
		memcpy(&feeds, bits + (from >> 3), 8);
		memcpy(&marks, bits + sizeof(g_bits[0]) + (from >> 3), 8);
		memcpy(&dashes, bits + 2 * sizeof(g_bits[0]) + (from >> 3), 8);
		/* bytes to the line feed, and to the '<' or '>' if the line has one */
		const size_t size = _tzcnt_u64(feeds >> (from & 7)), at = _tzcnt_u64(marks >> (from & 7));
		dashes >>= from & 7;
		if (__builtin_expect(size - LINE_LEAST > LINE_MOST - LINE_LEAST, 0))
		{
			return 0;
		}
		const char *const line = text + from;
		const size_t end = size - cr, reach = at - 8;
		/* has: all ones if the line has a condition. part: where X and what is behind it in the second
		 * form end. That is in front of " if", and with no condition at the end of the line */
		i64 has;
		size_t part = end;
		__asm__("xorl %k[has], %k[has]\n\tcmpq %[size], %[at]\n\tsbbq %[has], %[has]\n\tcmovbq %[reach], %[part]"
				: [has] "=&r" (has), [part] "+r" (part)
				: [at] "r" (at), [size] "r" (size), [reach] "r" (reach)
				: "cc");
		/* all ones in the second form: X is where "acc" is in the first form, and " - acc" is behind it */
		i64 sub = 0 - (i64) ((u8) line[6] < 'a');
		HIDE(sub);
		const size_t six = (size_t) sub & 6;
		const char *const base = line - six;
		/* the signs come from the bits: the lengths of the numbers do not wait for bytes of the line.
		 * X starts at 12 or at 6, Y two bytes behind the '<' or '>' */
		const u64 xdash = dashes << six, ydash = dashes >> (at & 63);
		i64 xminus, yminus;
		BIT_MASK(xminus, xdash, 12);
		BIT_MASK(yminus, ydash, 2);
		/* with no condition Y has less than no digits: its value is 0 and no byte of it is looked at */
		const ptrdiff_t xdigits = (ptrdiff_t) part - 12 + xminus, ydigits = (ptrdiff_t) (end - part) - 10 + yminus;
		lengths = _mm_or_si128(lengths, _mm_loadu_si128((const __m128i *) (form + XCOUNT_AT + xdigits)));
		lengths = _mm_or_si128(lengths, _mm_loadl_epi64((const __m128i *) (form + YCOUNT_AT + ydigits)));
		if (cr)
		{
			lengths = _mm_or_si128(lengths, _mm_loadl_epi64((const __m128i *) (form + CR_AT + (u8) line[end])));
		}
		/* the 16 bytes that end at a number, with nothing but its digits */
		const __m128i xraw = _mm_add_epi8(_mm_loadu_si128((const __m128i *) (base + part - 16)), zero_char);
		const __m128i yraw = _mm_add_epi8(_mm_loadu_si128((const __m128i *) (line + end - 16)), zero_char);
		const __m128i xval = _mm_and_si128(xraw, _mm_loadu_si128((const __m128i *) (form + KEEP_AT + xdigits)));
		const __m128i yval = _mm_and_si128(yraw, _mm_loadu_si128((const __m128i *) (form + KEEP_AT + ydigits)));
		most = _mm_max_epu8(most, _mm_max_epu8(xval, yval));
		/* pairs of digits, groups of four: then the two numbers go on in one register */
		const __m128i xfours = _mm_madd_epi16(_mm_maddubs_epi16(xval, tens), hundreds);
		const __m128i yfours = _mm_madd_epi16(_mm_maddubs_epi16(yval, tens), hundreds);
		const __m128i eights = _mm_madd_epi16(_mm_packus_epi32(xfours, yfours), myriads);
		const __m128i both = _mm_add_epi64(_mm_mul_epu32(eights, hundred_million), _mm_srli_epi64(eights, 32));
		const i64 x = ((i64) _mm_cvtsi128_si64(both) ^ xminus) - xminus;
		const i64 y = ((i64) _mm_extract_epi64(both, 1) ^ yminus) - yminus;
		/* every byte that is not of a number is as the form has it: "acc = " or "acc = acc + " at the
		 * start, and " - acc" and " if acc < " in the 16 bytes in front of Y */
		const __m128i head = _mm_xor_si128(_mm_loadu_si128((const __m128i *) line), head_text);
		const __m128i middle = _mm_xor_si128(_mm_loadu_si128((const __m128i *) (line + part - 6)), middle_text);
		const __m128i head_mask = _mm_loadu_si128((const __m128i *) (form + HEAD_AT + six));
		const ptrdiff_t row = 8 * ((ptrdiff_t) six + 2 * has);
		const __m128i middle_mask = _mm_load_si128((const __m128i *) (form + MIDDLE_AT + row));
		differ = _mm_or_si128(differ, _mm_and_si128(head, head_mask));
		differ = _mm_or_si128(differ, _mm_and_si128(middle, middle_mask));
		/* all ones for '<': the cut is Y, and Y + 1 for '>' */
		i64 less = 0 - (i64) ((u8) line[part + 8] < '=');
		HIDE(less);
		g_x[lines] = x;
		g_cut[lines] = choose(has, y + 1 + less, INT64_MAX);
		g_kind[lines] = (u8) (0 - (sub + 2 * (has & ~less) + 4 * has));
		lines++;
		from += size + 1;
	}
	const __m128i nine = _mm_set1_epi8(9);
	differ = _mm_or_si128(differ, lengths);
	const int digits = _mm_movemask_epi8(_mm_cmpeq_epi8(_mm_max_epu8(most, nine), nine)) == 0xFFFF;
	if (!digits || !_mm_testz_si128(differ, differ))
	{
		return 0;
	}
	*result = lines;
	return 1;
}
#endif

static KEEP u64 solve(char *const text, size_t len)
{
	/* one line end behind the text is no part of it */
	len -= (size_t) (len > 0 && text[len - 1] == '\n');
	len -= (size_t) (len > 0 && text[len - 1] == '\r');
#if defined(__AVX2__)
	/* CR LF: a CR is in front of the first line feed */
	const __m256i feed = _mm256_set1_epi8('\n');
	const __m256i first_half = _mm256_loadu_si256((const __m256i *) text);
	const __m256i second_half = _mm256_loadu_si256((const __m256i *) (text + 32));
	const u64 left = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(first_half, feed));
	const u64 right = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(second_half, feed));
	const size_t first = _tzcnt_u64(left | right << 32);
	size_t value;
	if (first < len && first > 0 && text[first - 1] == '\r')
	{
		if (solve_fast(text, len, 1, &value))
		{
			return count(value);
		}
	}
	else if (solve_fast(text, len, 0, &value))
	{
		return count(value);
	}
#endif
	return solve_generic(text, len);
}

static long read_file(const char *path)
{
	const int fd = open(path, O_RDONLY | O_BINARY);
	if (fd < 0)
	{
		return -1;
	}
	long got = 0;
	for (;;)
	{
		const ssize_t n = read(fd, g_text + got, (size_t) (BUFFER_SIZE - got));
		if (n <= 0)
		{
			break;
		}
		got += (long) n;
		if (got >= BUFFER_SIZE)
		{
			break;
		}
	}
	close(fd);
	return got;
}

static long get_input(const int argc, char **argv)
{
	if (argc > 1)
	{
		const long length = read_file(argv[1]);
		if (length >= 0)
		{
			return length;
		}
		size_t raw_length = strlen(argv[1]);
		if (raw_length > BUFFER_SIZE)
		{
			raw_length = BUFFER_SIZE;
		}
		memcpy(g_text, argv[1], raw_length);
		return (long) raw_length;
	}
	static const char *const fallback[4] = {
				"input.txt", "../input.txt", "../../input.txt", "2026/DAY11/input.txt"
			};
	for (int i = 0; i < 4; i++)
	{
		const long length = read_file(fallback[i]);
		if (length >= 0)
		{
			return length;
		}
	}
	return -1;
}

static void print(const u64 value)
{
	char out[32] = "Part 2: ";
	char digit[24];
	u64 rest = value;
	size_t count = 0, size = 8;
	do
	{
		digit[count++] = (char) ('0' + rest % 10);
		rest /= 10;
	}
	while (rest);
	while (count)
	{
		out[size++] = digit[--count];
	}
	out[size++] = '\n';
	const ssize_t written = write(1, out, size);
	(void) written;
}

#ifdef BENCH
__attribute__((noinline)) static double bench_batch(const size_t len, const int reps, u64 *checksum)
{
	struct timespec t0, t1;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	u64 s = 0;
	for (int r = 0; r < reps; r++)
	{
		s += solve(g_text, len);
	}
	clock_gettime(CLOCK_MONOTONIC, &t1);
	*checksum += s;
	return ((t1.tv_sec - t0.tv_sec) * 1e9 + (t1.tv_nsec - t0.tv_nsec)) / reps;
}
#endif

int main(const int argc, char **argv)
{
	const long length = get_input(argc, argv);
	if (length < 0)
	{
		const ssize_t written = write(2, "no input\n", 9);
		(void) written;
		return 1;
	}
	g_text[length] = 0;
#ifdef BENCH
	{
		u64 checksum = 0;
		double best_ns = 1e30;
		for (int off = 0; off < 4096; off += 256)
		{
			volatile char *pad = (volatile char *) alloca((size_t) off + 16);
			pad[0] = 0;
			for (int round = 0; round < 4; round++)
			{
				const double ns = bench_batch((size_t) length, 2000, &checksum);
				if (ns < best_ns)
				{
					best_ns = ns;
				}
			}
		}
#if defined(__AVX2__)
	u64 best_tsc = ~0ULL;
	for (int i = 0; i < 4000; i++)
	{
		_mm_lfence();
		const u64 c0 = __rdtsc();
		_mm_lfence();
		checksum += solve(g_text, (size_t) length);
		_mm_lfence();
		const u64 c1 = __rdtsc();
		_mm_lfence();
		if (c1 - c0 < best_tsc)
		{
			best_tsc = c1 - c0;
		}
	}
	fprintf(stderr, "%.1f ns/solve  best %llu tsc  (chk %llu)\n",
			best_ns, (unsigned long long) best_tsc,
			(unsigned long long) checksum);
#else
	fprintf(stderr, "%.1f ns/solve (%llu)\n", best_ns,
			(unsigned long long) checksum);
#endif
  }
#endif
	print(solve(g_text, (size_t) length));
	return 0;
}
