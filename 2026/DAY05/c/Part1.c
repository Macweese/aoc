/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 5 Part 1
 * sum of every value reachable with at most three button presses
 *
 * Build:	gcc -O3 -march=native -fno-plt -o part1 Part1.c
 *				AVX2+BMI2 / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part1 path		argument that opens as a file is a PATH
 *			./part1 "<raw>"		any other argument is DATA
 *			./part1				input.txt, ../input.txt, ../../input.txt, 2026/DAY05/input.txt
 *
 * Intuition
 * Three presses of one digit buttons never leave 0..999. The set of values is a bitmap and
 * a press of every button is a fixed handful of bit moves on the whole set: three rounds,
 * no value is ever taken out of a list and pressed.
 *
 * Input structure (specific to my input)
 *   9 buttons, 49 B: [bksp] [9] [oct] [*6] [8] [/2] [*7] [1->9] [0->5]
 *   every operand is one digit, so a press adds one digit at most: 9, 99, 999
 *   4 values after one press (0 5 8 9), 20 after two, 96 after three; a worklist is 180 presses
 *
 *  1.	Decimal lanes: bit d of lane j <=> the value 10 j + d is in the set. One press lives in
 *		lane 0 (a scalar), two presses in the lanes 0..9 (one ymm), three in the lanes 0..99
 *		(seven ymm, never in memory). A round reads the set of the round before and writes a
 *		new one, so "at most three presses" is exact.
 *
 *  2.	The button list is never built. One 64 B scan gives the '[' mask and the digit mask;
 *		two digits side by side are an operand for the worklist. The two bytes after '[' are
 *		the kind: perfect hash (k * 0x36740D11) >> 26 of the 42 pairs into a 64 B table, the
 *		entry is a bit number in one word (ten bits each for [A] [*A] [/A], one for [bksp],
 *		one for [oct]). [A->B] is a vector: lane A holds one bit per B. A button that is
 *		there twice changes nothing, and no branch depends on the kind.
 *
 *  3.	[A]: lane v gets the mask of the append digits when the value v is in the set (vpshufb,
 *		vpand, vpcmpeqw: 80 values per source copy).
 *		[*A], A = 5..9: target lane A j + c takes one digit or two neighbours of lane j:
 *		vpshufb, vpmullw (the pair goes up to the bits 14 15), vpmulhuw (down to its places).
 *		The table of A says where the lanes come from: three copies of the set (lanes 0..7,
 *		4..11, 8..15) and six target vectors for every A, so there is no branch on A.
 *		[/2]: the value pairs of a lane are five flags, two lanes fold into one.
 *		[oct]: 100 plain bits (three pext), the bytes are the lanes 0..7 and 10..14.
 *		[bksp]: one flag per lane that is not empty.
 *		[A->B]: ones = bit A of every lane to bit B, tens = lane A to lane B.
 *
 *  4.	Sum without a list of values: 10 j popcnt(lane j) + the digits of lane j, nibble
 *		tables (vpshufb), vpmaddubsw / vpmaddwd.
 *
 *  5.	Measured and rejected:
 *		the source lanes of [*A] read back from memory (one 32 B store, 16 B loads at any
 *		offset: every load waits for the store): 444 -> 362 tsc
 *		a switch on A with one kernel per A (4..6 vectors instead of 6): the two indirect
 *		jumps are not predicted, 78 against 35 tsc for the two multipliers
 *		the [A->B] masks made in memory and loaded as one vector: +14 tsc
 *		a compare tree per button in place of the hash: the same 100 tsc in steady state,
 *		but 40 branches for the predictor to learn
 *		worklist with a hash set: 688 ns, 10x
 *
 *  6.	Process floor: static aligned .bss storage, single short-terminated read(), write() out
 *
 * Measured on i7-7700K @ 4.20 GHz, Kaby Lake, GCC 16, steady state, i/o excluded:
 *   scan + kinds               : 113 tsc  (stages are lfence fenced, they overlap otherwise)
 *   press 1 and 2              :  63 tsc
 *   press 3                    : 133 tsc
 *   sum                        :  63 tsc
 *   solve(input.txt)           : 335 tsc  ;; 66 ns
 *
 * NOTE: an operand of more than one digit restarts in a worklist (64 buttons, values below
 *       2^64). [*2] [*3] [*4] and [/A] with A >= 3 take a slower path of the lanes
 */
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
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

#define BUFFER_SIZE (1 << 16)
#define MAX_BUTTONS 64
#define MAX_DIGITS 8
#define PRESSES 3
/* 1 + 64 + 64^2 + 64^3 values at most, the table stays half empty */
#define MAX_VALUES 266305
#define TABLE_BITS 20

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

enum
{
	APPEND, MUL, DIV, REPLACE, OCT, BKSP
};

struct button
{
	u32 kind;
	u64 a;					/* operand ([A], [*A], [/A]) */
	u64 scale;				/* [A]: 10^digits */
	u8 from[MAX_DIGITS];	/* [A->B]: digits, most significant first */
	u8 to[MAX_DIGITS];
	u8 from_len;
	u8 to_len;
};

static char g_storage[BUFFER_SIZE + 64] __attribute__((aligned(64)));
#define g_buf g_storage

static struct button g_button[MAX_BUTTONS];
static u64 g_value[MAX_VALUES + 1];
static u32 g_slot[MAX_VALUES + 1];
static u64 g_table[1 << TABLE_BITS];

/* one press, no limit on the number of digits */
static inline u64 press(const struct button *const k, const u64 v)
{
	u64 r = 0;
	switch (k->kind)
	{
		case APPEND:
			return v * k->scale + k->a;
		case MUL:
			return v * k->a;
		case DIV:
			return v / k->a;
		case BKSP:
			return v / 10;
		case OCT:
			for (u64 x = v, unit = 1; x; x >>= 3, unit *= 10)
			{
				r += (x & 7) * unit;
			}
			return r;
		default:
		{
			u8 digit[24];
			int n = 0;
			u64 x = v;
			do
			{
				digit[n++] = (u8) (x % 10);
				x /= 10;
			} while (x);
			/* every instance of from becomes to, left to right */
			for (int i = n - 1; i >= 0;)
			{
				int hit = i + 1 >= k->from_len;
				for (int j = 0; hit && j < k->from_len; j++)
				{
					hit = digit[i - j] == k->from[j];
				}
				if (hit)
				{
					for (int j = 0; j < k->to_len; j++)
					{
						r = r * 10 + k->to[j];
					}
					i -= k->from_len;
				}
				else
				{
					r = r * 10 + digit[i--];
				}
			}
			return r;
		}
	}
}

/* one button, p is the byte after '['; 0 when it is not a button */
static inline size_t button_at(const char *p, struct button *const k)
{
	if (*p == 'b')
	{
		k->kind = BKSP;
		return 1;
	}
	if (*p == 'o')
	{
		k->kind = OCT;
		return 1;
	}
	const char sign = *p;
	p += sign == '*' || sign == '/';
	u64 value = 0, scale = 1;
	u8 digits = 0;
	for (; (u8) (*p - '0') < 10 && digits < MAX_DIGITS; p++)
	{
		k->from[digits++] = (u8) (*p - '0');
		value = value * 10 + (u64) (*p - '0');
		scale *= 10;
	}
	if (digits == 0)
	{
		return 0;
	}
	k->a = value;
	k->scale = scale;
	k->from_len = digits;
	if (sign == '*')
	{
		k->kind = MUL;
	}
	else if (sign == '/')
	{
		if (value == 0)
		{
			return 0;
		}
		k->kind = DIV;
	}
	else if (p[0] == '-' && p[1] == '>')
	{
		u8 m = 0;
		for (p += 2; (u8) (*p - '0') < 10 && m < MAX_DIGITS; p++)
		{
			k->to[m++] = (u8) (*p - '0');
		}
		if (m == 0 || (m == digits && memcmp(k->from, k->to, m) == 0))
		{
			return 0;
		}
		k->to_len = m;
		k->kind = REPLACE;
	}
	else
	{
		k->kind = APPEND;
	}
	return 1;
}

/* any operands: three rounds of a worklist, the values of the last round are the new ones */
static u64 solve_any(const char *const buf, const size_t len)
{
	size_t buttons = 0;
	for (size_t i = 0; i < len && buttons < MAX_BUTTONS; i++)
	{
		if (buf[i] == '[')
		{
			buttons += button_at(buf + i + 1, &g_button[buttons]);
		}
	}
	u64 sum = 0;
	size_t count = 1, first = 0;
	g_value[0] = 0;
	for (int round = 0; round < PRESSES; round++)
	{
		const size_t last = count;
		for (size_t i = first; i < last; i++)
		{
			for (size_t k = 0; k < buttons; k++)
			{
				const u64 v = press(&g_button[k], g_value[i]);
				if (v == 0)
				{
					continue;
				}
				/* open addressing, 0 is the empty slot */
				size_t at = (size_t) ((v * 0x9E3779B97F4A7C15ULL) >> (64 - TABLE_BITS));
				while (g_table[at] && g_table[at] != v)
				{
					at = (at + 1) & ((1u << TABLE_BITS) - 1);
				}
				if (g_table[at] == 0)
				{
					g_table[at] = v;
					g_slot[count] = (u32) at;
					g_value[count++] = v;
					sum += v;
				}
			}
		}
		first = last;
	}
	for (size_t i = 1; i < count; i++)
	{
		g_table[g_slot[i]] = 0;
	}
	return sum;
}

#if defined(__AVX2__) && defined(__BMI2__)
#define LANE_TEN 0x03FF03FF03FF03FFULL
/* three presses of one digit buttons stay below 1,000: 100 lanes of ten values, seven ymm */
#define VECTORS 7

/* the buttons by kind, one digit operands: one bit per operand is all there is to know
 * (a button that is there twice changes nothing) */
struct plan
{
	u32 digits;		/* [A] */
	u32 mul;		/* [*A], A >= 2 */
	u32 div;		/* [/A], A >= 2 */
	u32 oct, bksp;
	__m256i to;		/* [A->B]: lane A has one bit per B */
};

/* the two bytes after '[' are the kind: perfect hash (k * 0x36740D11) >> 26 of the 42 pairs
 * "0]" .. "9]", "*0" .. "*9", "/0" .. "/9", "0-" .. "9-", "bk", "oc". The entry is a bit number:
 * 0 + A for [A], 16 + A for [*A], 32 + A for [/A], 48 [bksp], 49 [oct], 63 for [A->B] */
#define KIND_HASH 0x36740D11u
#define KIND_REPLACE 63
static const u8 g_kind[64] __attribute__((aligned(64))) = {
			3, 37, 63, 19, 8, 63, 63, 35, 63, 17, 63, 63, 63, 33, 4, 63,
			63, 63, 9, 63, 24, 63, 48, 0, 40, 63, 22, 5, 63, 63, 38, 49,
			20, 63, 63, 63, 36, 1, 18, 63, 63, 6, 34, 63, 16, 63, 63, 63,
			32, 25, 2, 63, 63, 41, 7, 23, 63, 63, 63, 39, 63, 21, 63, 63
		};

/* [9] [*9] [/2] [1->9] [oct] [bksp]; 0 when an operand has more than one digit */
static inline int plan_buttons(const char *const buf, const size_t len, struct plan *const p)
{
	const __m256i bracket = _mm256_set1_epi8('[');
	const __m256i below = _mm256_set1_epi8('0' - 1);
	const __m256i above = _mm256_set1_epi8('9' + 1);
	const __m256i lane = _mm256_setr_epi16(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
	__m256i to = _mm256_setzero_si256();
	u64 state = 0, carry = 0;
	for (size_t base = 0; base < len; base += 64)
	{
		const __m256i t0 = _mm256_loadu_si256((const __m256i *) (buf + base));
		const __m256i t1 = _mm256_loadu_si256((const __m256i *) (buf + base + 32));
		const __m256i d0 = _mm256_and_si256(_mm256_cmpgt_epi8(t0, below), _mm256_cmpgt_epi8(above, t0));
		const __m256i d1 = _mm256_and_si256(_mm256_cmpgt_epi8(t1, below), _mm256_cmpgt_epi8(above, t1));
		u64 open = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(t0, bracket))
				   | ((u64) (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(t1, bracket)) << 32);
		u64 digit = (u32) _mm256_movemask_epi8(d0) | ((u64) (u32) _mm256_movemask_epi8(d1) << 32);
		if (len - base < 64)
		{
			open = _bzhi_u64(open, (u32) (len - base));
			digit = _bzhi_u64(digit, (u32) (len - base));
		}
		/* two digits side by side: an operand for the worklist */
		if (digit & ((digit << 1) | carry))
		{
			return 0;
		}
		carry = digit >> 63;
		u64 replace = 0;
		for (; open; open &= open - 1)
		{
			u16 key;
			memcpy(&key, buf + base + (size_t) __builtin_ctzll(open) + 1, 2);
			const u32 bit = g_kind[(key * KIND_HASH) >> 26];
			state |= 1ULL << bit;
			replace |= bit == KIND_REPLACE ? open & (0 - open) : 0;
		}
		for (; replace; replace &= replace - 1)
		{
			const char *const q = buf + base + (size_t) __builtin_ctzll(replace) + 1;
			const __m256i from = _mm256_cmpeq_epi16(lane, _mm256_set1_epi16((short) (q[0] - '0')));
			to = _mm256_or_si256(to, _mm256_and_si256(from, _mm256_set1_epi16((short) (1 << ((q[3] - '0') & 15)))));
		}
	}
	p->to = to;
	p->digits = (u32) state & 0x3FF;
	p->mul = (u32) (state >> 16) & 0x3FC;
	p->div = (u32) (state >> 32) & 0x3FC;
	p->bksp = (u32) (state >> 48) & 1;
	p->oct = (u32) (state >> 49) & 1;
	return 1;
}

static inline u64 rd64(const void *const p)
{
	u64 x;
	memcpy(&x, p, 8);
	return x;
}

static inline u32 rd32(const void *const p)
{
	u32 x;
	memcpy(&x, p, 4);
	return x;
}

static inline void or64(void *const p, const u64 x)
{
	u64 y;
	memcpy(&y, p, 8);
	y |= x;
	memcpy(p, &y, 8);
}

/* [A]: lane q spreads over the lanes 10 q .. 10 q + 9, one flag per lane, times the mask of the
 * digits. Eight source lanes are 80 values are five vectors of target lanes: target lane l of
 * vector k belongs to value v = 16 k + l, that is source lane v / 10 (two bytes), bit v % 10 */
#define SPREAD_SRC(v) (char) (2 * ((v) / 10)), (char) (2 * ((v) / 10) + 1)
#define SPREAD_BIT(v) (short) (1 << ((v) % 10))
#define SPREAD_ROW(k) _mm256_setr_epi8( \
		SPREAD_SRC(16 * (k)), SPREAD_SRC(16 * (k) + 1), SPREAD_SRC(16 * (k) + 2), SPREAD_SRC(16 * (k) + 3), \
		SPREAD_SRC(16 * (k) + 4), SPREAD_SRC(16 * (k) + 5), SPREAD_SRC(16 * (k) + 6), SPREAD_SRC(16 * (k) + 7), \
		SPREAD_SRC(16 * (k) + 8), SPREAD_SRC(16 * (k) + 9), SPREAD_SRC(16 * (k) + 10), SPREAD_SRC(16 * (k) + 11), \
		SPREAD_SRC(16 * (k) + 12), SPREAD_SRC(16 * (k) + 13), SPREAD_SRC(16 * (k) + 14), SPREAD_SRC(16 * (k) + 15))
#define SPREAD_PICK(k) _mm256_setr_epi16( \
		SPREAD_BIT(16 * (k)), SPREAD_BIT(16 * (k) + 1), SPREAD_BIT(16 * (k) + 2), SPREAD_BIT(16 * (k) + 3), \
		SPREAD_BIT(16 * (k) + 4), SPREAD_BIT(16 * (k) + 5), SPREAD_BIT(16 * (k) + 6), SPREAD_BIT(16 * (k) + 7), \
		SPREAD_BIT(16 * (k) + 8), SPREAD_BIT(16 * (k) + 9), SPREAD_BIT(16 * (k) + 10), SPREAD_BIT(16 * (k) + 11), \
		SPREAD_BIT(16 * (k) + 12), SPREAD_BIT(16 * (k) + 13), SPREAD_BIT(16 * (k) + 14), SPREAD_BIT(16 * (k) + 15))
static inline __attribute__((always_inline)) __m256i spread(const __m256i source, const __m256i row,
															   const __m256i pick, const __m256i digits)
{
	const __m256i on = _mm256_cmpeq_epi16(_mm256_and_si256(_mm256_shuffle_epi8(source, row), pick), pick);
	return _mm256_and_si256(on, digits);
}

/* [*A], 5 <= A <= 9, a vector of target lanes at a time. Target lane t = A j + c takes the
 * digits d of source lane j with A d = 10 c + b, at bit b: one digit, or two neighbours.
 * The source lanes come by shuffle, a multiply lifts the digit pair to the bits 14 15, a high
 * multiply drops the two bits at their places (the two stray products are masked off) */
#define SCALE_C(a, k, l) ((16 * (k) + (l)) % (a))
#define SCALE_SRC(a, k, l) ((16 * (k) + (l)) / (a) - 16 * (k) / (a))
#define SCALE_D(a, k, l) ((10 * SCALE_C(a, k, l) + (a) - 1) / (a))
#define SCALE_TWO(a, k, l) ((10 * SCALE_C(a, k, l) + 9 + (a)) / (a) - SCALE_D(a, k, l) == 2)
#define SCALE_B(a, k, l) ((a) * SCALE_D(a, k, l) - 10 * SCALE_C(a, k, l))
/* the source lanes of a vector lie in one of three copies of the set after two presses:
 * 0 = lanes 0 .. 7, 1 = lanes 4 .. 11, 2 = lanes 8 .. 15. A lane past 9 is empty: no source */
#define SCALE_BASE(a, k) (16 * (k) / (a))
#define SCALE_COPY(a, k) (SCALE_BASE(a, k) <= 4 ? 0 : SCALE_BASE(a, k) <= 7 ? 1 : 2)
#define SCALE_LANE(a, k, l) ((16 * (k) + (l)) / (a))
#define SCALE_FROM(a, k, l) \
	(u16) (SCALE_LANE(a, k, l) > 9 ? 0x8080 : 0x0202 * (SCALE_LANE(a, k, l) - 4 * SCALE_COPY(a, k)) + 0x0100)
#define SCALE_UP(a, k, l) (u16) (1u << (14 - SCALE_D(a, k, l)))
#define SCALE_DOWN(a, k, l) \
	(u16) ((1u << (SCALE_B(a, k, l) + 2)) | (SCALE_TWO(a, k, l) ? 1u << (SCALE_B(a, k, l) + (a) + 1) : 0u))
#define SCALE_KEEP(a, k, l) \
	(u16) ((1u << SCALE_B(a, k, l)) | (SCALE_TWO(a, k, l) ? 1u << (SCALE_B(a, k, l) + (a)) : 0u))
#define SCALE_ROW(F, a, k) \
	{ F(a, k, 0), F(a, k, 1), F(a, k, 2), F(a, k, 3), F(a, k, 4), F(a, k, 5), F(a, k, 6), F(a, k, 7), \
	  F(a, k, 8), F(a, k, 9), F(a, k, 10), F(a, k, 11), F(a, k, 12), F(a, k, 13), F(a, k, 14), F(a, k, 15) }
#define SCALE_PHASE(a, k) \
	{ SCALE_ROW(SCALE_FROM, a, k), SCALE_ROW(SCALE_UP, a, k), \
	  SCALE_ROW(SCALE_DOWN, a, k), SCALE_ROW(SCALE_KEEP, a, k) }
/* 99 * 9 = 891: the first six vectors take all the products */
#define SCALE_VECTORS 6
#define SCALE_TABLE(a) \
	{ SCALE_PHASE(a, 0), SCALE_PHASE(a, 1), SCALE_PHASE(a, 2), SCALE_PHASE(a, 3), SCALE_PHASE(a, 4), \
	  SCALE_PHASE(a, 5) }
#define SCALE_COPIES(a) \
	{ SCALE_COPY(a, 0), SCALE_COPY(a, 1), SCALE_COPY(a, 2), SCALE_COPY(a, 3), SCALE_COPY(a, 4), SCALE_COPY(a, 5) }
static const u16 g_scale[5][SCALE_VECTORS][4][16] __attribute__((aligned(32))) = {
			SCALE_TABLE(5), SCALE_TABLE(6), SCALE_TABLE(7), SCALE_TABLE(8), SCALE_TABLE(9)
		};
static const u8 g_copy[5][8] = {
			SCALE_COPIES(5), SCALE_COPIES(6), SCALE_COPIES(7), SCALE_COPIES(8), SCALE_COPIES(9)
		};

static inline __attribute__((always_inline)) __m256i scale_vector(const __m256i lanes, const u16 (*const row)[16])
{
	const __m256i source = _mm256_shuffle_epi8(lanes, _mm256_load_si256((const __m256i *) row[0]));
	const __m256i pair = _mm256_and_si256(_mm256_mullo_epi16(source, _mm256_load_si256((const __m256i *) row[1])),
										  _mm256_set1_epi16((short) 0xC000));
	return _mm256_and_si256(_mm256_mulhi_epu16(pair, _mm256_load_si256((const __m256i *) row[2])),
							_mm256_load_si256((const __m256i *) row[3]));
}

/* six vectors for every A, the table says where the lanes come from: no branch on A */
static inline void scale_two(__m256i *const acc, const __m256i *const copy, const u32 a)
{
	const u16 (*const table)[4][16] = g_scale[a - 5];
	const u8 *const which = g_copy[a - 5];
	for (size_t k = 0; k < SCALE_VECTORS; k++)
	{
		acc[k] = _mm256_or_si256(acc[k], scale_vector(copy[which[k]], table[k]));
	}
}

/* [*A], 2 <= A <= 4: value d of a lane lands at lane (A d) / 10, bit (A d) % 10, all inside
 * four lanes: one pdep */
static inline u64 scale_mask(const u32 a)
{
	u64 m = 0;
	for (u32 d = 0; d < 10; d++)
	{
		m |= 1ULL << (16 * (a * d / 10) + a * d % 10);
	}
	return m;
}

/* five flags per lane (bit i <=> value pair 2 i, 2 i + 1), then lanes 2 k and 2 k + 1 join */
static inline __m256i fold(const __m256i v)
{
	/* the pair flags sit at the bits 0 2 4 6 8 */
	const __m256i pair = _mm256_and_si256(_mm256_or_si256(v, _mm256_srli_epi16(v, 1)), _mm256_set1_epi16(0x0155));
	/* 4 and 6 come down by three: one nibble holds the flags 0 2 1 3, bit 8 is flag 4 */
	const __m256i near = _mm256_and_si256(_mm256_or_si256(pair, _mm256_srli_epi16(pair, 3)),
										  _mm256_set1_epi16(0x010F));
	const __m256i order = _mm256_setr_epi8(0, 1, 4, 5, 2, 3, 6, 7, 8, 9, 12, 13, 10, 11, 14, 15,
										   0, 1, 4, 5, 2, 3, 6, 7, 8, 9, 12, 13, 10, 11, 14, 15);
	const __m256i five = _mm256_maddubs_epi16(_mm256_shuffle_epi8(order, near), _mm256_set1_epi16(0x1001));
	return _mm256_madd_epi16(five, _mm256_set1_epi32(0x00200001));
}

/* sum of the set: 10 j popcnt(lane j) + (sum of the set digits) */
static inline u64 set_sum(const __m256i *const acc)
{
	const __m256i nib = _mm256_set1_epi8(0x0F);
	const __m256i count = _mm256_setr_epi8(0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4,
										   0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4);
	/* digit sum of a nibble at bit 0, and the same nibble at bit 4 (+ 4 per set bit) */
	const __m256i w_lo = _mm256_setr_epi8(0, 0, 1, 1, 2, 2, 3, 3, 3, 3, 4, 4, 5, 5, 6, 6,
										  0, 0, 1, 1, 2, 2, 3, 3, 3, 3, 4, 4, 5, 5, 6, 6);
	const __m256i w_hi = _mm256_setr_epi8(0, 4, 5, 9, 6, 10, 11, 15, 7, 11, 12, 16, 13, 17, 18, 22,
										  0, 4, 5, 9, 6, 10, 11, 15, 7, 11, 12, 16, 13, 17, 18, 22);
	const __m256i ones = _mm256_set1_epi8(1);
	/* the high byte holds the digits 8 and 9: its low nibble weighs 8 more per bit */
	const __m256i eight = _mm256_set1_epi16(0x0800);
	__m256i base = _mm256_setr_epi16(0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 110, 120, 130, 140, 150);
	const __m256i step = _mm256_set1_epi16(160);
	__m256i big = _mm256_setzero_si256();
	__m256i small = _mm256_setzero_si256();
	for (size_t i = 0; i < VECTORS; i++)
	{
		const __m256i v = acc[i];
		const __m256i lo = _mm256_and_si256(v, nib);
		const __m256i hi = _mm256_and_si256(_mm256_srli_epi16(v, 4), nib);
		const __m256i c = _mm256_add_epi8(_mm256_shuffle_epi8(count, lo), _mm256_shuffle_epi8(count, hi));
		const __m256i w = _mm256_add_epi8(_mm256_shuffle_epi8(w_lo, lo), _mm256_shuffle_epi8(w_hi, hi));
		const __m256i lane_count = _mm256_maddubs_epi16(c, ones);
		const __m256i lane_digit = _mm256_add_epi16(_mm256_maddubs_epi16(w, ones), _mm256_maddubs_epi16(c, eight));
		big = _mm256_add_epi32(big, _mm256_madd_epi16(lane_count, base));
		small = _mm256_add_epi16(small, lane_digit);
		base = _mm256_add_epi16(base, step);
	}
	big = _mm256_add_epi32(big, _mm256_madd_epi16(small, _mm256_set1_epi16(1)));
	const __m128i s = _mm_add_epi32(_mm256_castsi256_si128(big), _mm256_extracti128_si256(big, 1));
	const __m128i s2 = _mm_add_epi32(s, _mm_shuffle_epi32(s, 0x4E));
	return (u64) (u32) (_mm_cvtsi128_si32(s2) + _mm_extract_epi32(s2, 1));
}

static inline __m256i lane0(const u32 x)
{
	return _mm256_zextsi128_si256(_mm_cvtsi32_si128((int) x));
}

/* the set after two presses and the [A->B] masks, for the scalar reads */
static u16 g_low[16] __attribute__((aligned(64)));
static u16 g_to[16] __attribute__((aligned(64)));
/* the rare kernels write here: [*2] [*3] [*4], [/A] with A >= 3 */
static u16 g_rare[16 * VECTORS + 16] __attribute__((aligned(64)));

static u64 solve(const char *const buf, const size_t len)
{
	struct plan p;
	if (!plan_buttons(buf, len, &p))
	{
		return solve_any(buf, len);
	}

	/* [A->A] is no button; lane A of to is the mask of every B */
	const __m256i lane = _mm256_setr_epi16(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
	const __m256i pick0 = SPREAD_PICK(0);
	const __m256i to = _mm256_and_si256(_mm256_andnot_si256(pick0, p.to), _mm256_set1_epi16(0x3FF));
	_mm256_store_si256((__m256i *) g_to, to);

	/* press 1: only [A] and [0->B] move the 0 */
	const u32 one = 1 | p.digits | ((u32) _mm_cvtsi128_si32(_mm256_castsi256_si128(to)) & 0x3FE);

	/* press 2: the values 0 .. 9 are the ten bits of lane 0, the results stay below 100.
	 * here: lane v is all ones when the value v is in the set */
	const __m256i digits = _mm256_set1_epi16((short) p.digits);
	const __m256i start = _mm256_broadcastsi128_si256(_mm_cvtsi32_si128((int) one));
	const __m256i zero_to_nine = _mm256_shuffle_epi8(start, SPREAD_ROW(0));
	const __m256i here = _mm256_cmpeq_epi16(_mm256_and_si256(zero_to_nine, pick0), pick0);
	u32 first = one;
	__m256i two = _mm256_and_si256(here, digits);
	for (u32 m = p.mul; m; m &= m - 1)
	{
		const u32 a = (u32) __builtin_ctz(m);
		if (a >= 5)
		{
			two = _mm256_or_si256(two, scale_vector(start, g_scale[a - 5][0]));
		}
		else
		{
			const u64 four = _pdep_u64(one, scale_mask(a));
			two = _mm256_or_si256(two, _mm256_zextsi128_si256(_mm_cvtsi64_si128((long long) four)));
		}
	}
	for (u32 m = p.div; m; m &= m - 1)
	{
		const u32 a = (u32) __builtin_ctz(m);
		if (a == 2)
		{
			first |= _pext_u32(one | (one >> 1), 0x155);
		}
		else
		{
			for (u32 x = one; x; x &= x - 1)
			{
				first |= 1u << ((u32) __builtin_ctz(x) / a);
			}
		}
	}
	{
		/* [A->B] for every A in the set at once: the masks of the lanes that are here, or-ed */
		const __m256i all = _mm256_and_si256(here, to);
		const __m128i half = _mm_or_si128(_mm256_castsi256_si128(all), _mm256_extracti128_si256(all, 1));
		const u64 word = (u64) _mm_cvtsi128_si64(_mm_or_si128(half, _mm_unpackhi_epi64(half, half)));
		const u32 both = (u32) (word | (word >> 32));
		first |= (both | (both >> 16)) & 0x3FF;
	}
	if (p.oct)
	{
		/* 8 is 10 and 9 is 11: the second byte is lane 1 */
		two = _mm256_or_si256(two, _mm256_zextsi128_si256(_mm_cvtepu8_epi16(_mm_cvtsi32_si128((int) one))));
	}
	two = _mm256_or_si256(two, lane0(first));

	/* press 3: the values 0 .. 99 are the lanes 0 .. 9, the results stay below 1,000 */
	_mm256_store_si256((__m256i *) g_low, two);
	const __m256i front = _mm256_permute4x64_epi64(two, 0x44);
	const __m256i back = _mm256_permute4x64_epi64(two, 0xEE);
	const __m256i copy[3] = {front, _mm256_permute4x64_epi64(two, 0x99), back};
	__m256i acc[VECTORS];
	{
		acc[0] = _mm256_or_si256(two, spread(front, SPREAD_ROW(0), pick0, digits));
		acc[1] = spread(front, SPREAD_ROW(1), SPREAD_PICK(1), digits);
		acc[2] = spread(front, SPREAD_ROW(2), SPREAD_PICK(2), digits);
		acc[3] = spread(front, SPREAD_ROW(3), SPREAD_PICK(3), digits);
		acc[4] = spread(front, SPREAD_ROW(4), SPREAD_PICK(4), digits);
		/* the lanes 8 and 9 give the lanes 80 .. 99 */
		acc[5] = spread(back, SPREAD_ROW(0), pick0, digits);
		acc[6] = spread(back, SPREAD_ROW(1), SPREAD_PICK(1), digits);
	}
	for (u32 m = p.mul & 0x3E0; m; m &= m - 1)
	{
		scale_two(acc, copy, (u32) __builtin_ctz(m));
	}
	u32 zero_lane = 0;
	if (p.div & 4)
	{
		/* two lanes fold into one: the lanes 0 .. 9 give the lanes 0 .. 4 */
		const __m256i half = _mm256_packus_epi32(fold(two), _mm256_setzero_si256());
		acc[0] = _mm256_or_si256(acc[0], _mm256_permute4x64_epi64(half, 0xD8));
	}
	if (p.bksp)
	{
		/* one flag per lane that is not empty */
		const u32 empty = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi16(two, _mm256_setzero_si256()));
		zero_lane = _pext_u32(~empty, 0x55555555u) & 0x3FF;
	}
	acc[0] = _mm256_or_si256(acc[0], lane0(zero_lane));
	if (p.oct)
	{
		/* 100 plain bits: the values 0 .. 63 are the bytes of the lanes 0 .. 7 (octal digit d1
		 * picks the byte, d0 the bit), the values 64 .. 99 are the bytes of the lanes 10 .. 14 */
		const u64 w0 = _pext_u64(rd64(g_low), LANE_TEN);
		const u64 w1 = _pext_u64(rd64(g_low + 4), LANE_TEN);
		const u64 w2 = _pext_u32(rd32(g_low + 8), 0x03FF03FFu);
		const __m128i near = _mm_cvtepu8_epi16(_mm_cvtsi64_si128((long long) (w0 | (w1 << 40))));
		const __m128i far = _mm_cvtepu8_epi16(_mm_cvtsi64_si128((long long) ((w1 >> 24) | (w2 << 16))));
		const __m256i image = _mm256_inserti128_si256(_mm256_zextsi128_si256(near), _mm_slli_si128(far, 4), 1);
		acc[0] = _mm256_or_si256(acc[0], image);
	}
	{
		/* the lanes of to that are not empty are the A; the bits of such a lane are the B */
		const u32 none = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi16(to, _mm256_setzero_si256()));
		for (u32 from = _pext_u32(~none, 0x55555555u); from; from &= from - 1)
		{
			/* ones: bit A of every lane goes to bit B. Tens: lane A goes to lane B, and a value
			 * below 10 has no tens digit. A value with an A left over is not a result */
			const u32 a = (u32) __builtin_ctz(from);
			const u32 moved = g_low[a];
			const __m256i bit_a = _mm256_set1_epi16((short) (1u << a));
			const __m256i lane_a = _mm256_cmpeq_epi16(lane, _mm256_set1_epi16((short) (a ? a : 99)));
			const __m256i hit = _mm256_andnot_si256(lane_a, _mm256_cmpeq_epi16(_mm256_and_si256(two, bit_a), bit_a));
			for (u32 all = g_to[a]; all; all &= all - 1)
			{
				const u32 b = (u32) __builtin_ctz(all);
				const u32 image = (moved & ~(1u << a)) | (((moved >> a) & 1) << b);
				const __m256i lane_b = _mm256_cmpeq_epi16(lane, _mm256_set1_epi16((short) (a ? b : 99)));
				const __m256i stay = _mm256_and_si256(hit, _mm256_set1_epi16((short) (1u << b)));
				const __m256i come = _mm256_and_si256(lane_b, _mm256_set1_epi16((short) image));
				acc[0] = _mm256_or_si256(acc[0], _mm256_or_si256(stay, come));
			}
		}
	}
	const u32 rare = (p.mul & 0x1C) | (p.div & 0x3F8);
	if (rare)
	{
		for (size_t i = 0; i < VECTORS + 1; i++)
		{
			_mm256_store_si256((__m256i *) (g_rare + 16 * i), _mm256_setzero_si256());
		}
		for (u32 m = p.mul & 0x1C; m; m &= m - 1)
		{
			const u32 a = (u32) __builtin_ctz(m);
			const u64 mask = scale_mask(a);
			for (size_t j = 0; j < 10; j++)
			{
				or64(g_rare + a * j, _pdep_u64(g_low[j], mask));
			}
		}
		for (u32 m = p.div & 0x3F8; m; m &= m - 1)
		{
			const u32 a = (u32) __builtin_ctz(m);
			for (u32 j = 0; j < 10; j++)
			{
				for (u32 x = g_low[j]; x; x &= x - 1)
				{
					const u32 u = (10 * j + (u32) __builtin_ctz(x)) / a;
					g_rare[u / 10] |= (u16) (1u << (u % 10));
				}
			}
		}
		for (size_t i = 0; i < VECTORS; i++)
		{
			acc[i] = _mm256_or_si256(acc[i], _mm256_load_si256((const __m256i *) (g_rare + 16 * i)));
		}
	}
	return set_sum(acc);
}
#else
static u64 solve(const char *const buf, const size_t len)
{
	return solve_any(buf, len);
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
				"input.txt", "../input.txt", "../../input.txt", "2026/DAY05/input.txt"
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
				const double ns = bench_batch((size_t) length, 10000, &checksum);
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
	_mm_lfence();
	const u64 z0 = __rdtsc();
	_mm_lfence();
	_mm_lfence();
	const u64 z1 = __rdtsc();
	_mm_lfence();
	fprintf(stderr, "%.1f ns/solve  best %llu tsc (net %llu tsc)  (chk %llu)\n",
			best_ns, (unsigned long long) best_tsc,
			(unsigned long long) (best_tsc - (z1 - z0)),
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
