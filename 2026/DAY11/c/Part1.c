/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 11 Part 1
 * location that the logistics software gives for item 2026
 *
 * Build:	gcc -O3 -march=native -fno-plt -o part1 Part1.c
 *				AVX2+BMI2 / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part1 path		argument that opens as a file is a PATH
 *			./part1 "<raw>"		any other argument is DATA
 *			./part1				input.txt, ../input.txt, ../../input.txt, 2026/DAY11/input.txt
 *
 * Intuition
 * The program has no jump: a line changes the accumulator if its condition holds, and that is
 * one compare and two moves with a condition. The work is the text: 171 lines with 261
 * numbers, and no field of a line is at a fixed place. So the text is read with no jump that
 * depends on a byte of it. The places come from three bit arrays, every yes or no of a line
 * is a mask, the two numbers of a line go through one register, and all checks of the form
 * are or-ed and tested one time behind the last line.
 *
 * Input structure (specific to my input)
 *   5,144 B, 171 lines, no line end at the end: 103 "acc = acc + X" and 68 "acc = X - acc"
 *   45 lines with " if acc < Y", 45 with " if acc > Y", 81 with no condition
 *   261 numbers, 134 of them below 0. X is 1 to 15 bytes with its sign, Y 3 to 15: 14 digits
 *   at most. A line is 14 to 52 bytes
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
 *  6.	Run. less is all ones for '<': acc ^ less above Y ^ less is acc > Y, or acc < Y with
 *		both sides turned. cmp and cmovle keep the old value, test and cmove take the new
 *		value for a line with no condition. The accumulator goes through a line in 5 cycles.
 *
 *  7.	What the loop waits for. A line is 97 micro-operations: 24 cycles at 4 per cycle, and
 *		27 are measured. The walk alone is 13.6 cycles per line, so it is not the limit. The
 *		loop was 36 cycles per line at first: 12 micro-operations less gave 466 tsc, and 6
 *		cycles less on the path through one line with the same count gave 616. GCC makes a
 *		mask again from its compare at every use and turns a select into a jump: the masks
 *		are hidden behind an empty asm statement, and the selects are cmov by hand.
 *
 *  8.	CR LF. The fast path is compiled two times, with the count of CR per line as a
 *		constant: the byte in front of the first line feed picks one. With CR, the byte in
 *		front of every line feed picks a row of one more table, which is 0 for a CR only.
 *
 *  9.	Measured and rejected:
 *		one register for the address of the text and of the bit arrays (the arrays at a fixed
 *		distance from the text): 1,458 ns against 1,352
 *		the walk over the lines in a loop of its own and the lines in a second loop: 8,903
 *		tsc against 6,467
 *		the counts of the digits tested in a general register that is kept on the stack: the
 *		same back to back, but a single run is 7,632 to 8,001 tsc against 5,470
 *		the assembler option that keeps jumps away from the 32 byte boundaries: no change
 *
 * 10.	The other forms of the text go to a function of their own: more or less spaces, a
 *		number of 17 or 18 digits, a long line. A line of another form is left out there.
 *
 * 11.	Process floor: static aligned .bss storage, single short-terminated read(), write() out
 *
 * Measured on i7-7700K @ 4.20 GHz, Kaby Lake, GCC 16, steady state, i/o excluded:
 *   the three bit arrays       :    650 tsc
 *   + the walk over the lines  :  2,975 tsc
 *   solve(input.txt)           :  5,340 tsc  ;; 1.27 us  (CR LF: 5,480 tsc ;; 1.31 us)
 *   after 2 ms of other work   :  6,070 tsc
 *   generic path               : 19,760 tsc  ;; 4.83 us, 3.8x
 *
 * NOTE: the fast path takes lines of 13 to 56 bytes (with the line end), one space between
 *       the words and numbers of 16 digits or less, with LF or CR LF, with or without a line
 *       end at the end. Any other text goes to the generic path. The selects of the fast
 *       path are a few x86-64 instructions in asm statements: it is in the AVX2 build only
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

/* any text of lines "acc = acc + X" and "acc = X - acc", with a condition or with none. A line of
 * another form is left out */
static __attribute__((noinline, cold)) u64 solve_generic(const char *const text, const size_t len)
{
	i64 acc = ITEM;
	size_t i = 0;
	while (i < len)
	{
		Line one;
		i = line(text, len, i, &one);
		if (one.good && (one.test == 0 || (one.test == '<' ? acc < one.y : acc > one.y)))
		{
			acc = one.sub ? one.x - acc : acc + one.x;
		}
	}
	return (u64) acc;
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
															 i64 *const result)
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
	i64 acc = ITEM;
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
		/* all ones for '<'. v < y is the same as ~v > ~y */
		i64 less = 0 - (i64) ((u8) line[part + 8] < '=');
		HIDE(less);
		const i64 moved = ((acc ^ sub) - sub) + x, value = acc ^ less, bound = y ^ less;
		/* the instruction runs if the condition holds, or if it has none */
		i64 next = moved;
		__asm__("cmpq %[bound], %[value]\n\tcmovleq %[acc], %[next]\n\t"
				"testq %[has], %[has]\n\tcmoveq %[moved], %[next]"
				: [next] "+&r" (next)
				: [value] "r" (value), [bound] "r" (bound), [acc] "r" (acc), [moved] "r" (moved), [has] "r" (has)
				: "cc");
		acc = next;
		from += size + 1;
	}
	const __m128i nine = _mm_set1_epi8(9);
	differ = _mm_or_si128(differ, lengths);
	const int digits = _mm_movemask_epi8(_mm_cmpeq_epi8(_mm_max_epu8(most, nine), nine)) == 0xFFFF;
	if (!digits || !_mm_testz_si128(differ, differ))
	{
		return 0;
	}
	*result = acc;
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
	i64 value;
	if (first < len && first > 0 && text[first - 1] == '\r')
	{
		if (solve_fast(text, len, 1, &value))
		{
			return (u64) value;
		}
	}
	else if (solve_fast(text, len, 0, &value))
	{
		return (u64) value;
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
	char out[32] = "Part 1: ";
	char digit[24];
	const int minus = (i64) value < 0;
	u64 rest = minus ? 0 - value : value;
	size_t count = 0, size = 8;
	do
	{
		digit[count++] = (char) ('0' + rest % 10);
		rest /= 10;
	}
	while (rest);
	out[size] = '-';
	size += (size_t) minus;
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
