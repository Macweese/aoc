/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 6 Part 1
 * id of the light in the middle of a tangled square grid
 *
 * Build:	gcc -O3 -march=native -fno-plt -o part1 Part1.c
 *				AVX2+BMI2 / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part1 path		argument that opens as a file is a PATH
 *			./part1 "<raw>"		any other argument is DATA
 *			./part1				input.txt, ../input.txt, ../../input.txt, 2026/DAY06/input.txt
 *
 * Intuition
 * The text gives every wire of a square grid of n * n lights one time, in the line of one of
 * its two lights. A light in a corner has two wires. From a corner the diagonal reaches the
 * middle in (n - 1) / 2 steps: the two lights behind a light of the diagonal have one more
 * light in common, the next light of the diagonal. No distance to any other light is needed,
 * only the wires of three lights per step. The work is one pass that puts the wires of every
 * light in a table.
 *
 * Input structure (specific to my input)
 *   21,019 B, 1,555 lines, 4,835 numbers, 3,280 wires: n = 41, 1,681 lights
 *   ids 1..2026: four digits at most, a line has 1..4 wires behind the '-' (433 618 405 99)
 *   my checkout has the text with CR LF (22,573 B): both forms take the fast path
 *
 *  1.	Keys in place: 32 B per step, two[i] = 10 digit[i - 1] + digit[i] for every byte (vpshufb
 *		is the table of tens). At the last digit of a number this is id % 100, and the same
 *		sum three bytes in front of the delimiter is id / 100 when the two bytes behind it are
 *		digits. The byte of the last digit gets 2 (id % 100), the byte of the delimiter gets
 *		0x80 | id / 100: one 16 bit load in front of any delimiter is the key of the number.
 *		No digit loop, no multiply, and the length of a number is never known.
 *
 *  2.	The wires of a light are four keys in one 64 bit word at byte 4 key, the newest in the
 *		low bits: a new wire is a shift by 16 and an add, there is no count and no list. The
 *		low byte is 2 (id % 100) for this address: one high byte is 1024 B, 800 B in use.
 *
 *  3.	Three masks, one bit per byte: link (a number ends here and it is not the first of its
 *		line), dash, and for CR LF gap (a byte below '0'). The gates are shifts of the masks:
 *		no number of five digits, no number of no digit, no LF alone. They run two times, the
 *		second time half a word further, so a word edge hides nothing.
 *
 *  4.	One step of the wire loop takes the next 5 links from a 64 bit window (pdep finds the
 *		fifth one, tzcnt and blsr give the others): the count never depends on the text. The
 *		first light of the line of a link is at the highest '-' below it: bzhi and bsr on the
 *		dash window. When that '-' is below the window, its key lies in the two bytes of the
 *		last link of the step before, and bit 0 of the dash window is set. Two loads, two
 *		shifts, two adds, two stores for one wire: 14 instructions and no jump.
 *		A step with less than 5 links (more than 11 B from link to link) is seen in the or of
 *		all step widths and restarts in the generic path.
 *
 *  5.	n comes from the number of wires, 2 n (n - 1), so the walk stops in the middle and never
 *		looks for the other corner. A corner is a word with two keys (vpcmpeqw, vpmovmskb).
 *		One step is 16 compares of the keys of two lights (vpshufb, vpcmpeqw) and one pext.
 *
 *  6.	The wire loop has no vector instruction for 18,000 cycles, and the first vector code
 *		behind it (the square root for n) is then slow: 180 tsc more in the mean, not in
 *		every run. One vpor on a ymm register that is not in use in every step of the loop
 *		keeps this away: 441 -> 258 tsc for the stage behind the loop, the loop is not
 *		slower. A 128 bit vpor or a vpxor of the register with itself does the same; a nop
 *		of the same length, or one vpor behind the loop, does not. The cause is not known:
 *		the processor seems to take vector hardware out of use after a short time with no
 *		vector instruction.
 *
 *  7.	Measured and rejected:
 *		one loop turn per number with the first light of the line in a register (btr, three
 *		cmov): 22,506 tsc for the wire loop. As a jump: 20,062 tsc, and the jump is only
 *		that good because 2,000 runs of one text teach it to the predictor
 *		two cursors, one from the start and one from the middle of the text: 17,851 against
 *		18,489 tsc at that time, the loop is not bound by the chain from step to step
 *		btr in place of blsr: 19,378 against 18,489 tsc
 *		id % 100 in the low byte and wires at byte 8 key: one high byte is 2048 B, all of
 *		them fall in the same 26 sets of the first level cache, 11 lines for 8 ways.
 *		18,540 against 18,003 tsc
 *
 *  8.	Process floor: static aligned .bss storage, single short-terminated read(), write() out.
 *		First call skips zeroing; the high bytes in use keep solve() re-entrant for BENCH
 *
 * Measured on i7-7700K @ 4.20 GHz, Kaby Lake, GCC 16, steady state, i/o excluded:
 *   keys and masks             :  5,780 tsc  (stages are lfence fenced, they overlap otherwise)
 *   gates                      :    800 tsc
 *   clear of the last run      :    820 tsc
 *   wires                      : 17,890 tsc
 *   side and corner            :    260 tsc
 *   walk to the middle         :    840 tsc
 *   solve(input.txt)           : 25,790 tsc  ;; 6.20 us  (CR LF: 27,340 tsc ;; 6.55 us)
 *   generic path               :             ;; 612 us, 99x
 *
 * NOTE: an id of more than four digits, an empty line or a byte that is no digit, ',', '-', CR,
 *       LF restarts in the generic path (sort of the ids, breadth first search from two
 *       corners). A text that is no square grid has no answer: the fast path does not look at
 *       the lights away from the diagonal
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
#if defined(__AVX2__) || defined(__BMI__)
#include <immintrin.h>
#include <x86intrin.h>
#endif

#ifndef O_BINARY
#define O_BINARY 0
#endif

#define BUFFER_SIZE (1 << 18)
#define FRONT 64
#define TAIL 1024
#define MAX_NUMBERS (BUFFER_SIZE / 2 + 8)

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

static char g_storage[FRONT + BUFFER_SIZE + TAIL] __attribute__((aligned(64)));
#define g_buf (g_storage + FRONT)

/* generic path: ids of any length below 2^32, LF or CR LF. Sort the ids, then a breadth first
 * search from two corners of one side: the distances are x + y and (n - 1 - x) + y */
static u32 g_number[MAX_NUMBERS];
static u8 g_first[MAX_NUMBERS];
static u32 g_id[MAX_NUMBERS];
static u32 g_near[MAX_NUMBERS][4];
static u8 g_wires[MAX_NUMBERS];
static u32 g_queue[MAX_NUMBERS];
static u32 g_from_a[MAX_NUMBERS], g_from_b[MAX_NUMBERS];

static int by_id(const void *const a, const void *const b)
{
	const u32 x = *(const u32 *) a, y = *(const u32 *) b;
	return (x > y) - (x < y);
}

static u32 light_of(const u32 id, const u32 lights)
{
	u32 lo = 0, hi = lights;
	while (lo + 1 < hi)
	{
		const u32 mid = (lo + hi) / 2;
		if (g_id[mid] <= id)
		{
			lo = mid;
		}
		else
		{
			hi = mid;
		}
	}
	return lo;
}

static void search(const u32 start, u32 *const from, const u32 lights)
{
	memset(from, 0xFF, sizeof(u32) * lights);
	u32 head = 0, tail = 0;
	from[start] = 0;
	g_queue[tail++] = start;
	while (head < tail)
	{
		const u32 u = g_queue[head++];
		for (u32 k = 0; k < g_wires[u]; k++)
		{
			const u32 v = g_near[u][k];
			if (from[v] == ~0u)
			{
				from[v] = from[u] + 1;
				g_queue[tail++] = v;
			}
		}
	}
}

/* number of lights and the side of the square, 0 when the text is no square grid */
static u32 solve_grid(const char *const buf, const size_t len, u32 *const side)
{
	u32 count = 0;
	for (size_t i = 0; i < len && count < MAX_NUMBERS;)
	{
		if (buf[i] < '0' || buf[i] > '9')
		{
			i++;
			continue;
		}
		u64 v = 0;
		for (; i < len && buf[i] >= '0' && buf[i] <= '9'; i++)
		{
			v = v < (1ULL << 32) ? v * 10 + (u64) (buf[i] - '0') : v;
		}
		g_number[count] = (u32) v;
		g_first[count++] = i < len && buf[i] == '-';
	}
	if (!count)
	{
		return 0;
	}
	memcpy(g_id, g_number, sizeof(u32) * count);
	qsort(g_id, count, sizeof(u32), by_id);
	u32 lights = 1;
	for (u32 i = 1; i < count; i++)
	{
		if (g_id[i] != g_id[lights - 1])
		{
			g_id[lights++] = g_id[i];
		}
	}
	memset(g_wires, 0, lights);
	for (u32 i = 0, owner = ~0u; i < count; i++)
	{
		const u32 light = light_of(g_number[i], lights);
		if (g_first[i])
		{
			owner = light;
		}
		else if (owner != ~0u && g_wires[owner] < 4 && g_wires[light] < 4)
		{
			g_near[owner][g_wires[owner]++] = light;
			g_near[light][g_wires[light]++] = owner;
		}
	}

	u32 n = 1;
	while (n * n < lights)
	{
		n++;
	}
	u32 corner = ~0u;
	for (u32 i = 0; i < lights && corner == ~0u; i++)
	{
		corner = g_wires[i] == 2 ? i : corner;
	}
	if (n * n != lights || corner == ~0u)
	{
		return 0;
	}
	search(corner, g_from_a, lights);
	u32 second = ~0u;
	for (u32 i = 0; i < lights && second == ~0u; i++)
	{
		second = g_wires[i] == 2 && g_from_a[i] == n - 1 ? i : second;
	}
	if (second == ~0u)
	{
		return 0;
	}
	search(second, g_from_b, lights);
	*side = n;
	return lights;
}

static u64 solve_generic(const char *const buf, const size_t len)
{
	u32 side = 0;
	const u32 lights = solve_grid(buf, len, &side);
	for (u32 i = 0; i < lights; i++)
	{
		if (g_from_a[i] == side - 1 && g_from_b[i] == side - 1)
		{
			return g_id[i];
		}
	}
	return 0;
}

#if defined(__AVX2__) && defined(__BMI2__)
/* a light is a key: 2 * (id % 100) in the low byte, id / 100 in the high byte, bit 15 is always
 * set so that no key is 0. In the text the key of a number lies in the two bytes that end at its
 * delimiter. The wires of the key are at byte 4 * key: the keys of one high byte are 1024 bytes
 * from the next, and 800 of them are in use. With 2048 bytes all high bytes fall in the same
 * 26 sets of the first level cache, 11 lines for 8 ways */
#define KEY_BASE 0x8000
#define KEY(id) (KEY_BASE + ((id) / 100 << 8) + 2 * ((id) % 100))
#define KEY_ID(key) ((((key) >> 8) & 127) * 100 + (((key) & 255) >> 1))
#define NO_OWNER 2
#define NO_LIGHT 4
#define MASK_WORDS ((BUFFER_SIZE + TAIL) / 32 + 64)

static u8 g_slot_storage[FRONT + BUFFER_SIZE + TAIL] __attribute__((aligned(64)));
#define g_slot (g_slot_storage + FRONT)
/* one bit per byte of the text. link: a number ends in front of this byte and it is not the
 * first number of its line. dash: a '-'. gap (CR LF only): a byte below '0' */
static u32 g_link_storage[MASK_WORDS] __attribute__((aligned(64)));
static u32 g_dash_storage[MASK_WORDS] __attribute__((aligned(64)));
static u32 g_gap_storage[MASK_WORDS] __attribute__((aligned(64)));
#define g_link (g_link_storage + 8)
#define g_dash (g_dash_storage + 8)
#define g_gap (g_gap_storage + 8)
/* the lights at the other end of the wires of a light: four keys, the newest in the low bits */
static u64 g_wire[(1 << 15) + 8] __attribute__((aligned(64)));
#define WIRES(key) (*(u64 *) ((u8 *) g_wire + 4 * (size_t) (key)))
/* high bytes of the keys in use after the last run */
static size_t g_dirty;

static inline u64 rd64(const void *const p)
{
	u64 v;
	memcpy(&v, p, 8);
	return v;
}

static inline void wr16(void *const p, const u32 value)
{
	const u16 v = (u16) value;
	memcpy(p, &v, 2);
}

static inline u32 top_byte(const __m256i v)
{
	__m128i m = _mm_max_epu8(_mm256_castsi256_si128(v), _mm256_extracti128_si256(v, 1));
	m = _mm_max_epu8(m, _mm_srli_si128(m, 8));
	m = _mm_max_epu8(m, _mm_srli_si128(m, 4));
	m = _mm_max_epu8(m, _mm_srli_si128(m, 2));
	m = _mm_max_epu8(m, _mm_srli_si128(m, 1));
	return (u32) _mm_cvtsi128_si32(m) & 0xFF;
}

/* text to wires. The number of wires, 0 when the text is not what the fast path reads: the
 * caller restarts */
static inline __attribute__((always_inline)) size_t wire_up(char *const buf, const size_t len, const int crlf)
{
	/* the last line gets its end, then comes a line with no end: "0-0,0,0,0,". No byte of the
	 * text is written: the next call reads the same text */
	size_t end = len;
	if (buf[len - 1] != '\n')
	{
		if (crlf && buf[len - 1] != '\r')
		{
			buf[end++] = '\r';
		}
		buf[end++] = '\n';
	}
	const size_t total = (end + 64 + 31) & ~(size_t) 31;
	buf[-1] = '\n';
	buf[end] = '0';
	buf[end + 1] = '-';
	for (size_t i = end + 2; i < total + 64; i += 2)
	{
		buf[i] = '0';
		buf[i + 1] = ',';
	}

	const __m256i zero_char = _mm256_set1_epi8('0');
	const __m256i line_feed = _mm256_set1_epi8('\n');
	const __m256i dash_char = _mm256_set1_epi8('-');
	const __m256i tens = _mm256_broadcastsi128_si256(_mm_setr_epi8(0, 10, 20, 30, 40, 50, 60, 70, 80, 90,
																   0, 0, 0, 0, 0, 0));
	const __m256i bit_7 = _mm256_set1_epi8((char) 0x80);
	__m256i before = _mm256_setzero_si256();
	__m256i top = _mm256_setzero_si256();
	__m256i wide = _mm256_setzero_si256();
	for (size_t i = 0; i < total; i += 32)
	{
		/* two[i] = 10 * digit[i - 1] + digit[i], a delimiter counts as 0 */
		const __m256i c = _mm256_load_si256((const __m256i *) (buf + i));
		const __m256i left = _mm256_loadu_si256((const __m256i *) (buf + i - 1));
		const __m256i digit = _mm256_subs_epu8(c, zero_char);
		const __m256i two = _mm256_add_epi8(digit, _mm256_shuffle_epi8(tens, _mm256_subs_epu8(left, zero_char)));
		const __m256i stop = _mm256_cmpgt_epi8(zero_char, c);
		const __m256i right = _mm256_loadu_si256((const __m256i *) (buf + i + 1));
		const __m256i stop_right = _mm256_cmpgt_epi8(zero_char, right);
		/* a pair of digits with a digit behind it is the hundreds of the number that ends two
		 * bytes later: three bytes later is its delimiter */
		const __m256i pair = _mm256_andnot_si256(_mm256_or_si256(stop, stop_right), two);
		const __m256i hundreds = _mm256_alignr_epi8(pair, _mm256_permute2x128_si256(before, pair, 0x21), 13);
		before = pair;

		/* key: the low byte at the last digit, the high byte at the delimiter */
		const __m256i low = _mm256_add_epi8(two, two);
		const __m256i slot = _mm256_blendv_epi8(low, _mm256_or_si256(hundreds, bit_7), stop);
		_mm256_store_si256((__m256i *) (g_slot + i), slot);

		/* CR LF: the number ends at CR, and LF is a 0 in front of the next number */
		const __m256i ends = crlf ? _mm256_and_si256(stop, _mm256_cmpgt_epi8(c, line_feed)) : stop;
		const u32 dash = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(c, dash_char));
		g_link[i / 32] = (u32) _mm256_movemask_epi8(ends) & ~dash;
		g_dash[i / 32] = dash;
		if (crlf)
		{
			g_gap[i / 32] = (u32) _mm256_movemask_epi8(stop);
		}
		top = _mm256_max_epu8(top, _mm256_and_si256(slot, ends));
		wide = _mm256_max_epu8(wide, c);
	}

	/* the line with no end: its numbers are keys that are no light */
	{
		const __m256i nothing = _mm256_set1_epi16(NO_LIGHT);
		const __m256i odd = _mm256_set1_epi8(end & 1 ? 0x55 : (char) 0xAA);
		const __m256i none = _mm256_setzero_si256();
		const size_t from = total / 32;
		wr16(g_slot + end, NO_OWNER);
		for (size_t i = end + 2; i < total + 64; i += 32)
		{
			_mm256_storeu_si256((__m256i *) (g_slot + i), nothing);
		}
		_mm256_storeu_si256((__m256i *) (g_link + from), odd);
		_mm256_storeu_si256((__m256i *) (g_link + from + 8), odd);
		_mm256_storeu_si256((__m256i *) (g_dash + from), none);
		_mm256_storeu_si256((__m256i *) (g_dash + from + 8), none);
		_mm256_storeu_si256((__m256i *) (g_gap + from), odd);
		_mm256_storeu_si256((__m256i *) (g_gap + from + 8), odd);
	}

	/* gates: no byte above '9', no number of more than four digits, no number of no digit, and
	 * with CR LF no LF alone. Twice, the second time half a word further: what crosses the edge
	 * of a word the first time lies in the middle of a word the second time */
	{
		const __m256i top_4 = _mm256_set1_epi64x((long long) 0xF000000000000000ULL);
		const __m256i bit_0 = _mm256_set1_epi64x(1);
		__m256i bad = _mm256_setzero_si256();
		__m256i good = _mm256_set1_epi8((char) 0xFF);
		const size_t bytes = total / 8 + 4;
		for (size_t i = 0; i < bytes; i += 32)
		{
			for (size_t shift = 0; shift <= 4; shift += 4)
			{
				const __m256i l = _mm256_loadu_si256((const __m256i *) ((const u8 *) g_link + i + shift));
				const __m256i d = _mm256_loadu_si256((const __m256i *) ((const u8 *) g_dash + i + shift));
				const __m256i m = _mm256_or_si256(l, d);
				const __m256i g = crlf ? _mm256_loadu_si256((const __m256i *) ((const u8 *) g_gap + i + shift)) : m;
				bad = _mm256_or_si256(bad, _mm256_and_si256(m, _mm256_slli_epi64(g, 1)));
				const __m256i t2 = _mm256_or_si256(g, _mm256_srli_epi64(g, 1));
				const __m256i t4 = _mm256_or_si256(t2, _mm256_srli_epi64(t2, 2));
				const __m256i t5 = _mm256_or_si256(t4, _mm256_srli_epi64(g, 4));
				good = _mm256_and_si256(good, _mm256_or_si256(t5, top_4));
				if (crlf)
				{
					const __m256i behind = _mm256_or_si256(_mm256_slli_epi64(m, 1), bit_0);
					bad = _mm256_or_si256(bad, _mm256_andnot_si256(behind, _mm256_andnot_si256(m, g)));
				}
			}
		}
		const __m256i ones = _mm256_set1_epi8((char) 0xFF);
		/* the first number of the text has a digit and is the first of its line */
		const int owned = (g_dash[0] & 1) < (_tzcnt_u32(g_dash[0]) < _tzcnt_u32(g_link[0]));
		if (!_mm256_testz_si256(bad, bad) || !_mm256_testc_si256(good, ones) || top_byte(wide) > '9' || !owned)
		{
			return 0;
		}
	}

	/* only the keys of the last run are not 0 */
	{
		const __m256i zero = _mm256_setzero_si256();
		for (size_t high = 0; high < g_dirty; high++)
		{
			__m256i *const keys = (__m256i *) &WIRES(KEY_BASE + (high << 8));
#pragma GCC unroll 25
			for (size_t i = 0; i < 25; i++)
			{
				_mm256_store_si256(keys + i, zero);
			}
		}
		g_dirty = (top_byte(top) & 127) + 1;
	}

	/* "5-7,6,2": 5 gets 7 6 2, and 7 6 2 get 5. One step is 5 numbers that are not the first of
	 * their line: with 11 bytes or less from one to the next they are in the 56 bits behind the
	 * last one. The first number of the line of a number is at the highest '-' below it; when
	 * that '-' is below the window its key is put in the place of the last number of the step
	 * before, and bit 0 of the window is a '-' */
	const u8 *const links = (const u8 *) g_link;
	const u8 *const dashes = (const u8 *) g_dash;
	const u8 *const wire = (const u8 *) g_wire;
	const ptrdiff_t last = (ptrdiff_t) end - 1 - crlf;
	ptrdiff_t at = -1;
	size_t wires = 0;
	u64 lost = 0;
	u64 own = NO_OWNER;
	do
	{
		const ptrdiff_t byte = at >> 3;
		const u32 bit = (u32) at & 7;
		u64 w = (rd64(links + byte) >> bit) & ~1ULL;
		const u64 d = (rd64(dashes + byte) >> bit) | 1;
		u8 *const base = g_slot + at - 1;
		wr16(base, (u32) own);
		const u64 step = _tzcnt_u64(_pdep_u64(1ULL << 4, w));
		/* the first vector code after a long loop with no vector instruction is slow: one in
		 * each turn, on a register that is not in use, keeps it fast */
		__asm__ volatile("vpor %%ymm5, %%ymm5, %%ymm5" : : : "xmm5");
		lost |= step;
		at += (ptrdiff_t) step;
		wires += 5;
		for (int k = 0; k < 5; k++)
		{
			u64 key, a, t;
			__asm__ volatile("tzcnt %[w], %[t]\n\t"
							 "movzwl (%[base],%[t]), %k[key]\n\t"
							 "bzhi %[t], %[d], %[t]\n\t"
							 "bsr %[t], %[t]\n\t"
							 "blsr %[w], %[w]\n\t"
							 "movzwl (%[base],%[t]), %k[own]\n\t"
							 "mov (%[wire],%[key],4), %[a]\n\t"
							 "mov (%[wire],%[own],4), %[t]\n\t"
							 "shl $16, %[a]\n\t"
							 "shl $16, %[t]\n\t"
							 "add %[own], %[a]\n\t"
							 "add %[key], %[t]\n\t"
							 "mov %[a], (%[wire],%[key],4)\n\t"
							 "mov %[t], (%[wire],%[own],4)"
							 : [w] "+r"(w), [own] "+r"(own), [key] "=&r"(key), [a] "=&r"(a), [t] "=&r"(t)
							 : [base] "r"(base), [wire] "r"(wire), [d] "r"(d)
							 : "cc", "memory");
		}
	} while (at < last);
	g_wire[0] = 0;
	if (lost & 64)
	{
		/* a step with less than 5 numbers took keys from any place */
		memset(g_wire, 0, sizeof(g_wire));
		g_dirty = 0;
		return 0;
	}
	/* the numbers of the line with no end are 2 bytes apart, the first one ends at end + 3 */
	return wires - (at > last ? (size_t) (at - (ptrdiff_t) end - 1) / 2 : 0);
}

/* the key that is in both, not cur: 0 when there is none */
static inline u32 common(const u64 a, const u64 b, const u32 cur)
{
	const __m256i each = _mm256_setr_epi8(0, 1, 0, 1, 0, 1, 0, 1, 2, 3, 2, 3, 2, 3, 2, 3,
										  4, 5, 4, 5, 4, 5, 4, 5, 6, 7, 6, 7, 6, 7, 6, 7);
	const __m256i x = _mm256_set1_epi64x((long long) a);
	const __m256i y = _mm256_shuffle_epi8(_mm256_set1_epi64x((long long) b), each);
	const __m256i other = _mm256_andnot_si256(_mm256_cmpeq_epi16(y, _mm256_set1_epi16((short) cur)), y);
	const __m256i hit = _mm256_and_si256(_mm256_cmpeq_epi16(x, y), other);
	__m128i h = _mm_or_si128(_mm256_castsi256_si128(hit), _mm256_extracti128_si256(hit, 1));
	h = _mm_or_si128(h, _mm_srli_si128(h, 8));
	h = _mm_or_si128(h, _mm_srli_si128(h, 4));
	h = _mm_or_si128(h, _mm_srli_si128(h, 2));
	return (u32) _mm_cvtsi128_si32(h) & 0xFFFF;
}

/* the keys of w that are not p and not q, in the low bits */
static inline u64 without(const u64 w, const u32 p, const u32 q)
{
	const __m128i x = _mm_cvtsi64_si128((long long) w);
	const __m128i out = _mm_or_si128(_mm_cmpeq_epi16(x, _mm_set1_epi16((short) p)),
									 _mm_cmpeq_epi16(x, _mm_set1_epi16((short) q)));
	const __m128i keep = _mm_andnot_si128(out, x);
	const u64 none = (u64) _mm_cvtsi128_si64(_mm_cmpeq_epi16(keep, _mm_setzero_si128()));
	return _pext_u64((u64) _mm_cvtsi128_si64(keep), ~none);
}

static inline __attribute__((always_inline)) u64 middle(char *const buf, const size_t len, const int crlf)
{
	/* n * n lights have 2 * n * (n - 1) wires */
	const size_t wires = wire_up(buf, len, crlf);
	const __m128d square = _mm_set_sd((double) (2 * wires + 1));
	const size_t root = (size_t) _mm_cvtsd_si64(_mm_sqrt_sd(square, square));
	const size_t side = (root + 1) / 2;
	if (!wires || 2 * side * (side - 1) != wires || !(side & 1))
	{
		return solve_generic(buf, len);
	}

	/* a corner: two wires. The keys of a light are packed from the low end: the second one is
	 * there and the third one is not */
	u32 corner = 0;
	{
		const __m256i zero = _mm256_setzero_si256();
		for (size_t high = 0; high < g_dirty && !corner; high++)
		{
			for (size_t i = 0; i < 200 && !corner; i += 8)
			{
				const size_t key = KEY_BASE + (high << 8) + i;
				const __m256i w = _mm256_load_si256((const __m256i *) &WIRES(key));
				const u32 none = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi16(w, zero));
				const u32 hit = (~none >> 2) & (none >> 4) & 0x01010101;
				corner = hit ? (u32) key + ((u32) __builtin_ctz(hit) >> 2) : 0;
			}
		}
	}

	/* from the corner along the diagonal to the middle: two wires go on, and the lights at
	 * their ends have one more light in common */
	u32 cur = corner;
	u64 on = WIRES(corner);
	u64 bad = !corner;
	for (size_t step = 0; step < side / 2; step++)
	{
		const u32 f1 = (u32) on & 0xFFFF, f2 = (u32) (on >> 16) & 0xFFFF;
		const u32 next = common(WIRES(f1), WIRES(f2), cur);
		bad |= (on >> 32) | !f2 | !next;
		on = without(WIRES(next), f1, f2);
		cur = next;
	}
	return bad ? solve_generic(buf, len) : KEY_ID(cur);
}

static u64 solve(char *const buf, const size_t len)
{
	if (!len)
	{
		return 0;
	}
	return memchr(buf, '\r', len < 64 ? len : 64) ? middle(buf, len, 1) : middle(buf, len, 0);
}
#else
static u64 solve(char *const buf, const size_t len)
{
	return solve_generic(buf, len);
}
#endif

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
		const ssize_t n = read(fd, g_buf + got, (size_t) (BUFFER_SIZE - got));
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
		memcpy(g_buf, argv[1], raw_length);
		return (long) raw_length;
	}
	static const char *const fallback[4] = {
				"input.txt", "../input.txt", "../../input.txt", "2026/DAY06/input.txt"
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

static void print(u64 value)
{
	char out[48];
	char *cursor = out + sizeof(out);
	*--cursor = '\n';
	do
	{
		*--cursor = (char) ('0' + value % 10);
		value /= 10;
	} while (value);
	cursor -= 8;
	memcpy(cursor, "Part 1: ", 8);
	const ssize_t written =
			write(1, cursor, (size_t) (out + sizeof(out) - cursor));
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
		s += solve(g_buf, len);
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
	g_buf[length] = 0;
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
		checksum += solve(g_buf, (size_t) length);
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
	print(solve(g_buf, (size_t) length));
	return 0;
}
