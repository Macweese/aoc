/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 5 Part 2
 * sum of every value reachable with any number of presses, four digits at most
 *
 * Build:	gcc -O3 -march=native -fno-plt -o part2 Part2.c
 *				AVX2+BMI2 / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part2 path		argument that opens as a file is a PATH
 *			./part2 "<raw>"		any other argument is DATA
 *			./part2				input.txt, ../input.txt, ../../input.txt, 2026/DAY05/input.txt
 *
 * Intuition
 * A button maps one value to one value, so it maps a set of values to a set of values. The
 * answer is the closure of {0}: the buttons work on the whole set at once, as bit moves on a
 * bitmap of the 10,000 values, until nothing new shows up. No value is ever taken out of a
 * queue and pressed.
 *
 * Input structure (specific to my input)
 *   9 buttons, 49 B: [bksp] [9] [oct] [*6] [8] [/2] [*7] [1->9] [0->5]
 *   every operand is one digit
 *   8,966 of the 10,000 values are reachable (2,840 is the first one that is not), breadth
 *   first depth 12; a worklist is 80,694 presses
 *   three sweeps over the nine buttons leave 20 values, the fourth sweep finds them and they
 *   lead to nothing new
 *
 *  1.	Decimal lanes: 1,000 lanes of 16 bits, bit d of lane j <=> the value 10 j + d is in the
 *		set, 63 ymm for all of it (2,016 B). The last digit is the bit number, the other digits
 *		are the lane number: every button is a fixed move of bits, no carry between lanes.
 *
 *  2.	[A]: lane q spreads over the lanes 10 q .. 10 q + 9, one flag per lane, times the mask
 *		of the append digits (all [A] buttons in one pass). Eight source lanes are 80 flags are
 *		five target vectors: vpshufb brings the source lane, vpand + vpcmpeqw pick the bit.
 *
 *  3.	[*A], A = 5..9: target lane A j + c takes the digits d of lane j with A d = 10 c + b,
 *		one digit or two neighbours. Per target vector: vpshufb (source lanes), vpmullw (the
 *		pair goes up to the bits 14 15), vpmulhuw (down to b and b + A), vpand. The pattern of
 *		16 lanes is back after A / gcd(A, 16) vectors and the source is then a whole number
 *		of lanes further: rounds of one period, every constant and offset is fixed.
 *		A = 2..4 (up to five digits per target): four lanes as 40 plain bits, one pext, A pdep.
 *
 *  4.	[/2]: the value pairs (0 1) (2 3) .. of a lane are five flags, the lanes 2 k and 2 k + 1
 *		give lane k. Shift + or, one vpshufb as a 16 entry table, vpmaddubsw, vpmaddwd,
 *		vpackusdw: two source vectors make one target vector. Top down, so a lane is final
 *		before it is read. The first 32 lanes are sources and targets: eight words of 40 plain
 *		bits, and the first word takes its halves, quarters, .. all at once (five pext of the
 *		smeared word). Any other divisor goes bit by bit (not in my input).
 *
 *  5.	[bksp]: lane c gets one flag per lane 10 c .. 10 c + 9 that is not empty. Five vectors
 *		are 80 flags (vpcmpeqw, vpmovmskb, pext), two pdep put them into eight lanes. Top down.
 *
 *  6.	[oct]: only 0..4,095 have an image. 32 lanes are 320 plain bits are five groups of 64
 *		values (eight pext); byte d1 of a group is the lane 100 d3 + 10 d2 + d1 with bit d0:
 *		vpmovzxbw and one 16 B or. A block is read whole before its first write.
 *
 *  7.	[A->B]: the image is made in a copy, one digit position at a time: ones = one bit of
 *		every lane, hundreds and thousands = moves of 10 and 100 lanes, tens + the join with
 *		the set in one pass (the lane mask has a period of five vectors, the source is the copy
 *		B - A lanes lower). A half replaced value never shows up in the set.
 *
 *  8.	Gauss-Seidel sweeps: every kernel works in place and sees what the kernels before it
 *		have added. [A] and [*A] keep a copy of their source lanes and skip what has not
 *		changed (42 tsc for a multiplier with nothing new). No order of the eight kernels
 *		saves a sweep: all 40,320 orders need three and leave 5..13 values (study with every
 *		kernel run to its own fixed point).
 *
 *  9.	The end. Sweep 3 is copied, sweep 4 is compared with it: two vectors per vpacksswb +
 *		vpmovmskb, one flag per lane, 18 lanes / 20 values are new. These meet all buttons
 *		eight at a time: [A] [*A] [/A] [bksp] are one line (v m + c, limit, multiply + shift),
 *		[oct] and [A->B] work on the digits, and a vpgatherdd of the lanes says if a result
 *		is missing in the set. None is: no fifth sweep. If one is (never on my input), a
 *		plain worklist on the lanes finishes the job.
 *
 * 10.	Sum without a list of values: 10 j popcnt(lane j) + the digits of lane j, nibble
 *		tables (vpshufb), vpmaddubsw / vpmaddwd.
 *
 * 11.	Measured and rejected (one call on the full set, tsc):
 *		[*6]   three pdep per source lane 849, four lanes per word (pext + six pdep) 701,
 *		       vector with the phase in a counter and a division for the source 444 -> 271
 *		[A]    pdep + multiply per source lane 606 -> 243
 *		[oct]  one group at a time in place 573 (the next load waits for the store, 12
 *		       cycles), a run of groups read and then written 520 -> 357
 *		[bksp] one target lane at a time 338, flags bottom up 265 -> 228
 *		[/2]   pext per lane 621, vector fold with a scalar loop for 32 lanes 456 -> 369
 *		[1->9] lane masks made per vector 541 -> 319
 *		the 20 late values as a scalar worklist 1,719 (15 values), one loop per kind of
 *		button 1,456 (15 values) -> 546
 *		a count of the gain after sweep 3 as well: +130
 *		gain with a popcnt per vector and a second array for the new bits 375 -> 144
 *		the copy at a whole number of pages from the set: +5% (4K aliasing in [A->B])
 *		worklist with one press at a time: 387 us, 158x
 *
 * 12.	Process floor: static aligned .bss storage, sets padded on both sides (no kernel has a
 *		remainder loop), single short-terminated read(), write() out
 *
 * Measured on i7-7700K @ 4.20 GHz, Kaby Lake, GCC 16, steady state, i/o excluded:
 *   parse + clear              :    476 tsc  (stages are lfence fenced, they overlap otherwise)
 *   [9] [8]        4 calls     :    602 tsc
 *   [/2]           4 calls     :  1,417 tsc
 *   [*6] [*7]      4 calls     :  1,597 tsc
 *   [bksp]         4 calls     :    787 tsc
 *   [oct]          4 calls     :  1,409 tsc
 *   [1->9] [0->5]  4 calls     :  2,477 tsc
 *   copy + compare + 20 values :  1,078 tsc
 *   sum                        :    403 tsc
 *   solve(input.txt)           : 10,273 tsc  ;; 2.44 us, 1.15 tsc per reachable value
 *
 * NOTE: up to 64 buttons. An operand of more than one digit in [A] or [A->B] restarts in the
 *       plain worklist on the lanes, [*A] with A >= 10 and [/A] with A != 2 go bit by bit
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
#define LIMIT 10000
#define MAX_BUTTONS 64
#define MAX_DIGITS 8
/* 1,000 lanes of ten values, 16 lanes per ymm */
#define VECTORS 63
#define LANE_PAD 48
#define TAIL_LANES 40
/* the first sweep that counts its gain */
#ifndef FIRST_COUNT
#define FIRST_COUNT 4
#endif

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
	u32 a;					/* operand ([A], [*A], [/A]) */
	u32 scale;				/* [A]: 10^digits */
	u8 from[MAX_DIGITS];	/* [A->B]: digits, most significant first */
	u8 to[MAX_DIGITS];
	u8 from_len;
	u8 to_len;
};

static char g_storage[BUFFER_SIZE + 64] __attribute__((aligned(64)));
#define g_buf g_storage

static struct button g_button[MAX_BUTTONS];
/* eight zero entries below the stack: the tail loads eight values at a time */
static u16 g_stack_storage[8 + LIMIT + 16];
#define g_stack (g_stack_storage + 8)

/* one press, a result with more than four digits leaves the value alone */
static inline u32 press(const struct button *const k, const u32 v)
{
	u64 r = 0;
	switch (k->kind)
	{
		case APPEND:
			r = (u64) v * k->scale + k->a;
			break;
		case MUL:
			r = (u64) v * k->a;
			break;
		case DIV:
			r = v / k->a;
			break;
		case BKSP:
			r = v / 10;
			break;
		case OCT:
			for (u32 x = v, unit = 1; x; x >>= 3, unit *= 10)
			{
				r += (x & 7) * unit;
			}
			break;
		default:
		{
			u8 digit[MAX_DIGITS];
			int n = 0;
			u32 x = v;
			do
			{
				digit[n++] = (u8) (x % 10);
				x /= 10;
			} while (x);
			/* every instance of from becomes to, left to right */
			for (int i = n - 1; i >= 0 && r < LIMIT;)
			{
				int hit = i + 1 >= k->from_len;
				for (int j = 0; hit && j < k->from_len; j++)
				{
					hit = digit[i - j] == k->from[j];
				}
				if (hit)
				{
					for (int j = 0; j < k->to_len && r < LIMIT; j++)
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
			break;
		}
	}
	return r < LIMIT ? (u32) r : v;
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
	u32 value = 0, scale = 1;
	u8 digits = 0;
	for (; (u8) (*p - '0') < 10 && digits < MAX_DIGITS; p++)
	{
		k->from[digits++] = (u8) (*p - '0');
		value = value * 10 + (u32) (*p - '0');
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

/* [9] [*9] [/2] [1->9] [oct] [bksp] */
static size_t parse(const char *const buf, const size_t len, struct button *const out)
{
	size_t n = 0;
#if defined(__AVX2__)
	const __m256i bracket = _mm256_set1_epi8('[');
	for (size_t base = 0; base < len; base += 32)
	{
		const __m256i text = _mm256_loadu_si256((const __m256i *) (buf + base));
		u32 open = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(text, bracket));
		if (len - base < 32)
		{
			open &= (1u << (len - base)) - 1;
		}
		for (; open && n < MAX_BUTTONS; open &= open - 1)
		{
			n += button_at(buf + base + (size_t) __builtin_ctz(open) + 1, &out[n]);
		}
	}
#else
	for (size_t i = 0; i < len && n < MAX_BUTTONS; i++)
	{
		if (buf[i] == '[')
		{
			n += button_at(buf + i + 1, &out[n]);
		}
	}
#endif
	return n;
}

#if defined(__AVX2__) && defined(__BMI2__)
/* the set: bit d of lane j <=> value 10 j + d is reachable (bits 10..15 stay clear) */
/* one block, 3,072 B from set to set: a store to one of them never has the page offset of a
 * load from another that comes soon after it */
#define LANE_STEP 1536
static u16 g_lane_storage[2 * LANE_STEP + LANE_PAD + 16 * VECTORS + LANE_PAD] __attribute__((aligned(64)));
#define g_set (g_lane_storage + LANE_PAD)
#define g_old (g_lane_storage + LANE_PAD + LANE_STEP)
#define g_tmp (g_lane_storage + LANE_PAD + 2 * LANE_STEP)
/* per button copy of the lanes it has already spread: [A] 100 lanes, [*A] 500 lanes */
static u16 g_done[MAX_BUTTONS + 1][512] __attribute__((aligned(64)));

#define LANE_LSB 0x0001000100010001ULL
#define LANE_TEN 0x03FF03FF03FF03FFULL

static inline u64 rd64(const void *const p)
{
	u64 x;
	memcpy(&x, p, 8);
	return x;
}

static inline void or64(void *const p, const u64 x)
{
	u64 y;
	memcpy(&y, p, 8);
	y |= x;
	memcpy(p, &y, 8);
}

static inline void or32(void *const p, const u32 x)
{
	u32 y;
	memcpy(&y, p, 4);
	y |= x;
	memcpy(p, &y, 4);
}

static inline void or16(void *const p, const u16 x)
{
	u16 y;
	memcpy(&y, p, 2);
	y |= x;
	memcpy(p, &y, 2);
}

static inline void or128(void *const p, const __m128i x)
{
	_mm_storeu_si128((__m128i *) p, _mm_or_si128(_mm_loadu_si128((const __m128i *) p), x));
}

/* [A] for every digit in the mask: lane q (ten values 10 q + d) spreads over the lanes
 * 10 q .. 10 q + 9, one flag per lane, times the digit mask */
static inline void append_lane(u16 *const r, const size_t q, const u64 digits)
{
	const u64 x = r[q];
	or64(r + 10 * q, _pdep_u64(x, LANE_LSB) * digits);
	or64(r + 10 * q + 4, _pdep_u64(x >> 4, LANE_LSB) * digits);
	or32(r + 10 * q + 8, (u32) (_pdep_u64(x >> 8, 0x00010001ULL) * digits));
}

/* the lanes of r[0 .. 15] that differ from the copy (two bits per lane); the copy follows */
static inline u32 fresh(const u16 *const r, u16 *const done)
{
	const __m256i v = _mm256_loadu_si256((const __m256i *) r);
	const __m256i d = _mm256_loadu_si256((const __m256i *) done);
	_mm256_storeu_si256((__m256i *) done, v);
	return ~(u32) _mm256_movemask_epi8(_mm256_cmpeq_epi16(v, d)) & 0x55555555u;
}

/* eight source lanes are 80 values are five vectors of target lanes: target lane l of vector k
 * belongs to value v = 16 k + l, that is source lane v / 10 (two bytes), bit v % 10 */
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
#define SPREAD(k) \
	do \
	{ \
		const __m256i pick = SPREAD_PICK(k); \
		const __m256i lane = _mm256_shuffle_epi8(source, SPREAD_ROW(k)); \
		const __m256i on = _mm256_cmpeq_epi16(_mm256_and_si256(lane, pick), pick); \
		__m256i *const to = (__m256i *) (at + 16 * (k)); \
		_mm256_storeu_si256(to, _mm256_or_si256(_mm256_loadu_si256(to), _mm256_and_si256(on, digits))); \
	} while (0)

static inline void append_group(u16 *const at, const __m128i lanes, const __m256i digits)
{
	const __m256i source = _mm256_broadcastsi128_si256(lanes);
	SPREAD(0);
	SPREAD(1);
	SPREAD(2);
	SPREAD(3);
	SPREAD(4);
}

/* a lane with no new value since the last call has nothing to add */
static void set_append(u16 *const r, u16 *const done, const u64 digits)
{
	/* lane 0 feeds itself (0 -> d), the second round sees the new digits */
	if (r[0] != done[0])
	{
		append_lane(r, 0, digits);
		append_lane(r, 0, digits);
		done[0] = r[0];
	}
	/* the lanes 1 .. 7 feed the lanes 10 .. 79 */
	for (size_t q = 1; q < 8; q++)
	{
		if (r[q] != done[q])
		{
			done[q] = r[q];
			append_lane(r, q, digits);
		}
	}
	/* the lanes 8 .. 99 feed the lanes 80 .. 999 and no source: sixteen lanes per test */
	const __m256i mask = _mm256_set1_epi16((short) digits);
	for (size_t q = 8; q < 104; q += 16)
	{
		const u32 hot = fresh(r + q, done + q);
		u32 high = hot >> 16;
		__m128i second = _mm_loadu_si128((const __m128i *) (r + q + 8));
		if (q + 16 > 100)
		{
			/* the lanes 100 .. 103 hold four digits already */
			second = _mm_and_si128(second, _mm_setr_epi16(-1, -1, -1, -1, 0, 0, 0, 0));
			high &= 0xFF;
		}
		if (hot & 0xFFFF)
		{
			append_group(r + 10 * q, _mm_loadu_si128((const __m128i *) (r + q)), mask);
		}
		if (high)
		{
			append_group(r + 10 * q + 80, second, mask);
		}
	}
}

/* one flag per non-empty lane of a vector */
static inline u64 full16(const u16 *const r)
{
	const __m256i v = _mm256_load_si256((const __m256i *) r);
	const u32 empty = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi16(v, _mm256_setzero_si256()));
	return _pext_u32(~empty, 0x55555555u);
}

/* [bksp]: lane c gets one flag per non-empty lane 10 c .. 10 c + 9.
 * Five vectors are 80 lanes are 80 flags are 8 target lanes: two pdep.
 * Top down: the lanes 0 .. 99 are sources as well, a lane is final before it is read */
static void set_bksp(u16 *const r)
{
	or64(r + 96, _pdep_u64(full16(r + 960) | (full16(r + 976) << 16) | (full16(r + 992) << 32), LANE_TEN));
	for (size_t c = 96; c > 0;)
	{
		c -= 8;
		const u16 *const p = r + 10 * c;
		const u64 w = full16(p) | (full16(p + 16) << 16) | (full16(p + 32) << 32) | (full16(p + 48) << 48);
		or64(r + c, _pdep_u64(w, LANE_TEN));
		or64(r + c + 4, _pdep_u64((w >> 40) | (full16(p + 64) << 24), LANE_TEN));
	}
	/* lane 0 was read before the lanes 1 .. 7 got their flags */
	r[0] |= (u16) (full16(r) & 0x3FF);
}

/* 40 plain bits: flag i <=> value pair (2 i, 2 i + 1) */
#define HALF(x) _pext_u64((x) | ((x) >> 1), 0x5555555555ULL)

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

/* [/2]: lanes 2 k and 2 k + 1 fold into lane k (low and high five bits), two source
 * vectors give one whole target vector; top down, every result is below its source */
static void set_halve(u16 *const r)
{
	for (size_t u = 31; u >= 1; u--)
	{
		const __m256i a = fold(_mm256_load_si256((const __m256i *) (r + 32 * u)));
		const __m256i b = fold(_mm256_load_si256((const __m256i *) (r + 32 * u + 16)));
		const __m256i packed = _mm256_permute4x64_epi64(_mm256_packus_epi32(a, b), 0xD8);
		_mm256_store_si256((__m256i *) (r + 16 * u),
						   _mm256_or_si256(_mm256_load_si256((const __m256i *) (r + 16 * u)), packed));
	}
	/* the lanes 0 .. 31 are sources and targets: eight words of 40 plain bits, a word of the
	 * values 40 m .. 40 m + 39 gives 20 flags for 20 m .. 20 m + 19. Top down again */
	u64 p[8];
	for (size_t k = 0; k < 8; k++)
	{
		p[k] = _pext_u64(rd64(r + 4 * k), LANE_TEN);
	}
	p[3] |= HALF(p[6]) | (HALF(p[7]) << 20);
	p[2] |= HALF(p[4]) | (HALF(p[5]) << 20);
	p[1] |= HALF(p[2]) | (HALF(p[3]) << 20);
	/* the values 0 .. 39 reach all their halves, quarters, ..: every power of the step at once
	 * (the flag of the values i 2^k .. (i + 1) 2^k - 1 is one bit of the smeared word) */
	const u64 x = p[0] | (HALF(p[1]) << 20);
	const u64 y1 = x | (x >> 1);
	const u64 y2 = y1 | (y1 >> 2);
	const u64 y3 = y2 | (y2 >> 4);
	const u64 y4 = y3 | (y3 >> 8);
	const u64 y5 = y4 | (y4 >> 16);
	p[0] = x | _pext_u64(y1, 0x5555555555ULL) | _pext_u64(y2, 0x1111111111ULL) | _pext_u64(y3, 0x0101010101ULL)
		   | _pext_u64(y4, 0x0100010001ULL) | _pext_u64(y5, 0x0100000001ULL);
	for (size_t k = 0; k < 4; k++)
	{
		const u64 lanes = _pdep_u64(p[k], LANE_TEN);
		memcpy(r + 4 * k, &lanes, 8);
	}
}

/* [/A], any A: bit by bit from the top (every result is below its source) */
static void set_divide(u16 *const r, const u32 a)
{
	if (a < 2 || a >= LIMIT)
	{
		return;
	}
	const u64 inverse = (1ULL << 32) / a + 1;
	for (size_t j = 1000; j-- > 1;)
	{
		for (u32 x = r[j]; x; x &= x - 1)
		{
			const u32 u = (u32) (((10 * j + (u32) __builtin_ctz(x)) * inverse) >> 32);
			r[u / 10] |= (u16) (1u << (u % 10));
		}
	}
	for (u32 seen = 0; seen != r[0];)
	{
		seen = r[0];
		for (u32 x = seen; x; x &= x - 1)
		{
			r[0] |= (u16) (1u << ((u32) __builtin_ctz(x) / a));
		}
	}
}

/* [*A], 2 <= A <= 9: the ten values of lane j land in the lanes A j .. A j + A - 1,
 * value d at lane (A d) / 10, bit (A d) % 10: one fixed bit pattern, three pdep at most */
static inline __attribute__((always_inline)) void scale_lane(u16 *const at, const u64 x, const u32 a,
															 const u64 *const m, const u32 n0, const u32 n1)
{
	const u64 w0 = _pdep_u64(x, m[0]);
	const u64 w1 = _pdep_u64(x >> n0, m[1]);
	switch (a)
	{
		case 2:
			or32(at, (u32) w0);
			break;
		case 3:
			or32(at, (u32) w0);
			or16(at + 2, (u16) (w0 >> 32));
			break;
		case 4:
			or64(at, w0);
			break;
		case 5:
			or64(at, w0);
			or16(at + 4, (u16) w1);
			break;
		case 6:
			or64(at, w0);
			or32(at + 4, (u32) w1);
			break;
		case 7:
			or64(at, w0);
			or32(at + 4, (u32) w1);
			or16(at + 6, (u16) (w1 >> 32));
			break;
		case 8:
			or64(at, w0);
			or64(at + 4, w1);
			break;
		default:
			or64(at, w0);
			or64(at + 4, w1);
			or16(at + 8, (u16) _pdep_u64(x >> (n0 + n1), m[2]));
			break;
	}
}

/* the same four lanes at a time: the 40 values of the lanes 4 s .. 4 s + 3 as plain bits; value v
 * lands at value A v, in one of the A words of four lanes from lane 4 A s on. Word w takes the
 * values 40 w / A (rounded up) and up, every A-th bit of it: one shift, one pdep */
static inline __attribute__((always_inline)) void scale_word(u16 *const at, const u64 plain, const u32 a)
{
#pragma GCC unroll 9
	for (u32 w = 0; w < a; w++)
	{
		const u32 from = (40 * w + a - 1) / a;
		const u32 to = (40 * (w + 1) + a - 1) / a;
		u64 mask = 0;
#pragma GCC unroll 20
		for (u32 v = from; v < to; v++)
		{
			const u32 u = a * v - 40 * w;
			mask |= 1ULL << (16 * (u / 10) + u % 10);
		}
		or64(at + 4 * w, _pdep_u64(plain >> from, mask));
	}
}

static inline __attribute__((always_inline)) void set_scale_digit(u16 *const r, u16 *const done, const u32 a)
{
	u64 m[3] = {0, 0, 0};
	for (u32 d = 0; d < 10; d++)
	{
		const u32 at = 16 * (a * d / 10) + a * d % 10;
		m[at >> 6] |= 1ULL << (at & 63);
	}
	const u32 n0 = (u32) __builtin_popcountll(m[0]);
	const u32 n1 = (u32) __builtin_popcountll(m[1]);
	/* last value that still has four digits after the press, and its word of four lanes */
	const u32 top = (LIMIT - 1) / a;
	const size_t last = top / 40;
	/* the lanes 0 .. 3 feed themselves (1 -> A -> A A): lane by lane, lane 0 four times */
	if (r[0] != done[0])
	{
		for (int i = 0; i < 4; i++)
		{
			scale_lane(r, r[0], a, m, n0, n1);
		}
		done[0] = r[0];
	}
	for (size_t j = 1; j < 4; j++)
	{
		const u64 x = r[j];
		if (x != done[j])
		{
			done[j] = (u16) x;
			scale_lane(r + a * j, x, a, m, n0, n1);
		}
	}
	/* the rest of the first vector can feed a lane of that vector: word by word */
	for (size_t s = 1; s < 4; s++)
	{
		const u64 x = rd64(r + 4 * s);
		if (x != rd64(done + 4 * s))
		{
			memcpy(done + 4 * s, &x, 8);
			scale_word(r + 4 * a * s, _pext_u64(x, LANE_TEN), a);
		}
	}
	/* from lane 16 on every result is past the vector of its source: sixteen lanes per test */
	for (size_t j = 16; j < 4 * last; j += 16)
	{
		u32 hot = fresh(r + j, done + j);
		if (j + 16 > 4 * last)
		{
			hot &= (1u << (2 * (4 * last - j))) - 1;
		}
		while (hot)
		{
			const size_t word = (size_t) __builtin_ctz(hot) >> 3;
			hot &= ~(0xFFu << (8 * word));
			scale_word(r + a * (j + 4 * word), _pext_u64(rd64(r + j + 4 * word), LANE_TEN), a);
		}
	}
	/* the last word: a value above the top does not fit */
	scale_word(r + 4 * a * last, _pext_u64(rd64(r + 4 * last), LANE_TEN) & ((2ULL << (top - 40 * last)) - 1), a);
}

/* [*A], 5 <= A <= 9, a vector of target lanes at a time. Target lane t = A j + c takes the
 * digits d of source lane j with A d = 10 c + b, at bit b: one digit, or two neighbours.
 * The source lanes come by shuffle, a multiply lifts the digit pair to the bits 14 15, a high
 * multiply drops the two bits at their places (the two stray products are masked off).
 * The pattern of 16 target lanes repeats every A / gcd(A, 16) vectors: nine phases per A */
#define SCALE_C(a, k, l) ((16 * (k) + (l)) % (a))
#define SCALE_SRC(a, k, l) ((16 * (k) + (l)) / (a) - 16 * (k) / (a))
#define SCALE_D(a, k, l) ((10 * SCALE_C(a, k, l) + (a) - 1) / (a))
#define SCALE_TWO(a, k, l) ((10 * SCALE_C(a, k, l) + 9 + (a)) / (a) - SCALE_D(a, k, l) == 2)
#define SCALE_B(a, k, l) ((a) * SCALE_D(a, k, l) - 10 * SCALE_C(a, k, l))
#define SCALE_FROM(a, k, l) (u16) (0x0202 * SCALE_SRC(a, k, l) + 0x0100)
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
#define SCALE_TABLE(a) \
	{ SCALE_PHASE(a, 0), SCALE_PHASE(a, 1), SCALE_PHASE(a, 2), SCALE_PHASE(a, 3), SCALE_PHASE(a, 4), \
	  SCALE_PHASE(a, 5), SCALE_PHASE(a, 6), SCALE_PHASE(a, 7), SCALE_PHASE(a, 8) }
static const u16 g_scale[5][9][4][16] __attribute__((aligned(32))) = {
			SCALE_TABLE(5), SCALE_TABLE(6), SCALE_TABLE(7), SCALE_TABLE(8), SCALE_TABLE(9)
		};

static inline __attribute__((always_inline)) __m256i scale_vector(const u16 *const src, const u16 (*const row)[16])
{
	const __m256i source = _mm256_broadcastsi128_si256(_mm_loadu_si128((const __m128i *) src));
	const __m256i lanes = _mm256_shuffle_epi8(source, _mm256_load_si256((const __m256i *) row[0]));
	const __m256i pair = _mm256_and_si256(_mm256_mullo_epi16(lanes, _mm256_load_si256((const __m256i *) row[1])),
										  _mm256_set1_epi16((short) 0xC000));
	return _mm256_and_si256(_mm256_mulhi_epu16(pair, _mm256_load_si256((const __m256i *) row[2])),
							_mm256_load_si256((const __m256i *) row[3]));
}

static inline __attribute__((always_inline)) void set_scale_wide(u16 *const r, u16 *const done, const u32 a)
{
	/* no new value among the sources since the last call: nothing to add */
	const size_t span = LIMIT / 10 / a / 16 + 1;
	__m256i change = _mm256_setzero_si256();
	for (size_t i = 0; i < span; i++)
	{
		change = _mm256_or_si256(change, _mm256_xor_si256(_mm256_load_si256((const __m256i *) (r + 16 * i)),
														   _mm256_load_si256((const __m256i *) (done + 16 * i))));
	}
	if (_mm256_testz_si256(change, change))
	{
		return;
	}
	u64 m[3] = {0, 0, 0};
	for (u32 d = 0; d < 10; d++)
	{
		const u32 at = 16 * (a * d / 10) + a * d % 10;
		m[at >> 6] |= 1ULL << (at & 63);
	}
	const u32 n0 = (u32) __builtin_popcountll(m[0]);
	const u32 n1 = (u32) __builtin_popcountll(m[1]);
	/* the first vector is its own source (1 -> A -> A A): lane by lane, lane 0 four times */
	for (int i = 0; i < 4; i++)
	{
		scale_lane(r, r[0], a, m, n0, n1);
	}
	for (size_t j = 1; j < 4; j++)
	{
		scale_lane(r + a * j, r[j], a, m, n0, n1);
	}
	/* from the second vector on every source lies in an earlier vector. After a whole period
	 * the pattern is back and the source is a whole number of lanes further: rounds of one
	 * period, every table row and every offset is a constant */
	const u32 period = a / (a & (0u - a));
	const u16 (*const table)[4][16] = g_scale[a - 5];
	const u16 *src = r;
	u16 *dst = r + 16;
	size_t i = 1;
	for (; i + period <= VECTORS - 1; i += period)
	{
#pragma GCC unroll 9
		for (u32 k = 0; k < period; k++)
		{
			u16 *const at = dst + 16 * k;
			_mm256_store_si256((__m256i *) at,
							   _mm256_or_si256(_mm256_load_si256((const __m256i *) at),
											   scale_vector(src + 16 * (1 + k) / a, table[(1 + k) % period])));
		}
		src += 16 * period / a;
		dst += 16 * period;
	}
	/* the vectors that do not fill a round */
	for (; i < VECTORS - 1; i++)
	{
		u16 *const at = r + 16 * i;
		_mm256_store_si256((__m256i *) at, _mm256_or_si256(_mm256_load_si256((const __m256i *) at),
														 scale_vector(r + 16 * i / a, table[i % period])));
	}
	/* the lanes 1000 .. 1007 do not exist */
	u16 *const at = r + 16 * (VECTORS - 1);
	const __m256i real = _mm256_setr_epi16(-1, -1, -1, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0);
	_mm256_store_si256((__m256i *) at,
					   _mm256_or_si256(_mm256_load_si256((const __m256i *) at),
									   _mm256_and_si256(real, scale_vector(r + 16 * (VECTORS - 1) / a,
																		   table[(VECTORS - 1) % period]))));
	for (size_t v = 0; v < span; v++)
	{
		_mm256_store_si256((__m256i *) (done + 16 * v), _mm256_load_si256((const __m256i *) (r + 16 * v)));
	}
}

static void set_scale(u16 *const r, u16 *const done, const u32 a)
{
	switch (a)
	{
		case 0:
		case 1:
			break;
		case 2:
			set_scale_digit(r, done, 2);
			break;
		case 3:
			set_scale_digit(r, done, 3);
			break;
		case 4:
			set_scale_digit(r, done, 4);
			break;
		case 5:
			set_scale_wide(r, done, 5);
			break;
		case 6:
			set_scale_wide(r, done, 6);
			break;
		case 7:
			set_scale_wide(r, done, 7);
			break;
		case 8:
			set_scale_wide(r, done, 8);
			break;
		case 9:
			set_scale_wide(r, done, 9);
			break;
		default:
		{
			/* few sources: bit by bit from the bottom (every result is above its source) */
			const u32 top = (LIMIT - 1) / a;
			for (size_t j = 0; j <= top / 10; j++)
			{
				for (u32 x = r[j]; x; x &= x - 1)
				{
					const u32 v = 10 * (u32) j + (u32) __builtin_ctz(x);
					if (v <= top)
					{
						r[(v * a) / 10] |= (u16) (1u << ((v * a) % 10));
					}
				}
			}
			break;
		}
	}
}

/* [oct]: the 64 values 64 g .. 64 g + 63 are eight bytes of plain bits (octal digit d1 picks
 * the byte, d0 the bit); byte d1 becomes lane 100 d3 + 10 d2 + d1 */
static inline void oct_group(u16 *const r, const size_t g, const u64 plain)
{
	or128(r + 10 * g + 20 * (g >> 3), _mm_cvtepu8_epi16(_mm_cvtsi64_si128((long long) plain)));
}

static void set_oct(u16 *const r)
{
	/* 32 lanes are 320 plain bits are five groups: eight pext and fixed shifts. The five groups
	 * are read before the first of them is written: no load waits for a store of its own block */
	for (size_t g = 0; g < 64; g += 5)
	{
		const u16 *const p = r + 32 * (g / 5);
		const u64 w0 = _pext_u64(rd64(p), LANE_TEN), w1 = _pext_u64(rd64(p + 4), LANE_TEN);
		const u64 w2 = _pext_u64(rd64(p + 8), LANE_TEN), w3 = _pext_u64(rd64(p + 12), LANE_TEN);
		const u64 w4 = _pext_u64(rd64(p + 16), LANE_TEN), w5 = _pext_u64(rd64(p + 20), LANE_TEN);
		const u64 w6 = _pext_u64(rd64(p + 24), LANE_TEN), w7 = _pext_u64(rd64(p + 28), LANE_TEN);
		oct_group(r, g, w0 | (w1 << 40));
		oct_group(r, g + 1, (w1 >> 24) | (w2 << 16) | (w3 << 56));
		oct_group(r, g + 2, (w3 >> 8) | (w4 << 32));
		oct_group(r, g + 3, (w4 >> 32) | (w5 << 8) | (w6 << 48));
		if (g + 4 < 64)
		{
			oct_group(r, g + 4, (w6 >> 16) | (w7 << 24));
		}
	}
}

/* [A->B], one digit each: the image is built in a copy, digit position by digit position
 * (a half replaced value must not show up in the set), then joined.
 * Leading zeros are not digits: for A = 0 the first row / block of each level stays. */
static void set_replace(u16 *const r, u16 *const t, const u32 a, const u32 b)
{
	const __m256i bit_a = _mm256_set1_epi16((short) (1 << a));
	const __m256i bit_b = _mm256_set1_epi16((short) (1 << b));
	/* ones: inside the lane */
	for (size_t i = 0; i < VECTORS; i++)
	{
		const __m256i v = _mm256_load_si256((const __m256i *) (r + 16 * i));
		const __m256i hit = _mm256_cmpeq_epi16(_mm256_and_si256(v, bit_a), bit_a);
		_mm256_store_si256((__m256i *) (t + 16 * i),
						   _mm256_or_si256(_mm256_andnot_si256(bit_a, v), _mm256_and_si256(hit, bit_b)));
	}
	const size_t skip = a == 0;
	/* hundreds: ten lanes */
	const __m256i ten = _mm256_setr_epi16(-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0, 0);
	for (size_t q = skip; q < 10; q++)
	{
		u16 *const src = t + 100 * q + 10 * a;
		u16 *const dst = t + 100 * q + 10 * b;
		const __m256i v = _mm256_loadu_si256((const __m256i *) src);
		_mm256_storeu_si256((__m256i *) src, _mm256_andnot_si256(ten, v));
		_mm256_storeu_si256((__m256i *) dst, _mm256_or_si256(_mm256_loadu_si256((const __m256i *) dst),
															 _mm256_and_si256(ten, v)));
	}
	/* thousands: hundred lanes */
	if (a != 0)
	{
		u16 *const src = t + 100 * a;
		u16 *const dst = t + 100 * b;
		for (size_t i = 0; i < 96; i += 16)
		{
			const __m256i v = _mm256_loadu_si256((const __m256i *) (src + i));
			__m256i *const to = (__m256i *) (dst + i);
			_mm256_storeu_si256(to, _mm256_or_si256(_mm256_loadu_si256(to), v));
			_mm256_storeu_si256((__m256i *) (src + i), _mm256_setzero_si256());
		}
		or64(dst + 96, rd64(src + 96));
		memset(src + 96, 0, 8);
	}
	/* tens (lane A of every row of ten lanes goes to lane B) and the join in one pass;
	 * the row pattern repeats every 80 lanes, five vectors */
	__m256i lane_a[5], lane_b[5];
	__m256i residue = _mm256_setr_epi16(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0, 1, 2, 3, 4, 5);
	for (size_t k = 0; k < 5; k++)
	{
		lane_a[k] = _mm256_cmpeq_epi16(residue, _mm256_set1_epi16((short) a));
		lane_b[k] = _mm256_cmpeq_epi16(residue, _mm256_set1_epi16((short) b));
		residue = _mm256_add_epi16(residue, _mm256_set1_epi16(6));
		residue = _mm256_sub_epi16(residue, _mm256_and_si256(_mm256_cmpgt_epi16(residue, _mm256_set1_epi16(9)),
															  _mm256_set1_epi16(10)));
	}
	const u16 first = r[0], second = r[b];
	const u16 *const from = t - ((ptrdiff_t) b - (ptrdiff_t) a);
	/* 65 vectors, the last two are padding: five per round, the ten masks stay in registers */
	for (size_t i = 0; i < VECTORS + 2; i += 5)
	{
		for (size_t k = 0; k < 5; k++)
		{
			const size_t at = 16 * (i + k);
			const __m256i keep = _mm256_andnot_si256(lane_a[k], _mm256_load_si256((const __m256i *) (t + at)));
			const __m256i move = _mm256_and_si256(lane_b[k], _mm256_loadu_si256((const __m256i *) (from + at)));
			_mm256_store_si256((__m256i *) (r + at),
							   _mm256_or_si256(_mm256_load_si256((const __m256i *) (r + at)),
											   _mm256_or_si256(keep, move)));
		}
	}
	if (skip)
	{
		/* a value below 10 has no tens digit */
		r[0] = (u16) (first | t[0]);
		r[b] = (u16) (second | t[b]);
	}
}

/* one flag per lane that has a value the snapshot does not have, two vectors per word (the
 * pack puts the two low halves first); returns the number of these lanes */
static size_t set_gain(const u16 *const r, const u16 *const old, u32 *const hot)
{
	const __m256i zero = _mm256_setzero_si256();
	size_t same = 0;
	for (size_t i = 0; i < VECTORS + 1; i += 2)
	{
		const __m256i d0 = _mm256_xor_si256(_mm256_load_si256((const __m256i *) (r + 16 * i)),
											_mm256_load_si256((const __m256i *) (old + 16 * i)));
		const __m256i d1 = _mm256_xor_si256(_mm256_load_si256((const __m256i *) (r + 16 * i + 16)),
											_mm256_load_si256((const __m256i *) (old + 16 * i + 16)));
		const u32 m = (u32) _mm256_movemask_epi8(_mm256_packs_epi16(_mm256_cmpeq_epi16(d0, zero),
																	  _mm256_cmpeq_epi16(d1, zero)));
		hot[i >> 1] = ~m;
		same += (size_t) _mm_popcnt_u32(m);
	}
	return 16 * (VECTORS + 1) - same;
}

/* sum of the set: 10 j popcnt(lane j) + (sum of the set digits) */
static u64 set_sum(const u16 *const r)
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
		const __m256i v = _mm256_load_si256((const __m256i *) (r + 16 * i));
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

/* plain worklist on the lanes: every value on the stack meets every button */
static void drain(u16 *const r, const struct button *const button, const size_t buttons, size_t top)
{
	while (top)
	{
		const u32 v = g_stack[--top];
		for (size_t k = 0; k < buttons; k++)
		{
			const u32 next = press(&button[k], v);
			const u16 bit = (u16) (1u << (next % 10));
			if (!(r[next / 10] & bit))
			{
				r[next / 10] |= bit;
				g_stack[top++] = (u16) next;
			}
		}
	}
}

/* the buttons in the form of the tail, ready to broadcast: [A], [*A], [/A] and [bksp] are one
 * line, w = v m + c (the value itself when w has five digits), then (w inverse) >> shift */
struct tail
{
	u32 mul[MAX_BUTTONS];
	u32 add[MAX_BUTTONS];
	u32 inverse[MAX_BUTTONS];
	u32 shift[MAX_BUTTONS];
	u32 rep[MAX_BUTTONS];	/* A | B << 8 */
	size_t lines, reps;
	int oct;
};

/* one flag per value of w that is not in the set */
static inline __m256i absent(const u16 *const r, const __m256i w)
{
	const __m256i lane = _mm256_srli_epi32(_mm256_mullo_epi32(w, _mm256_set1_epi32(6554)), 16);
	const __m256i digit = _mm256_sub_epi32(w, _mm256_mullo_epi32(lane, _mm256_set1_epi32(10)));
	const __m256i word = _mm256_i32gather_epi32((const int *) r, lane, 2);
	const __m256i bit = _mm256_sllv_epi32(_mm256_set1_epi32(1), digit);
	return _mm256_cmpeq_epi32(_mm256_and_si256(word, bit), _mm256_setzero_si256());
}

/* eight values meet every button at once: 0 when every result is in the set already */
static int open_results(const u16 *const r, const struct tail *const t, const __m256i v)
{
	const __m256i limit = _mm256_set1_epi32(LIMIT);
	__m256i open = _mm256_setzero_si256();
	for (size_t k = 0; k < t->lines; k++)
	{
		const __m256i w = _mm256_add_epi32(_mm256_mullo_epi32(v, _mm256_set1_epi32((int) t->mul[k])),
										   _mm256_set1_epi32((int) t->add[k]));
		const __m256i fits = _mm256_blendv_epi8(v, w, _mm256_cmpgt_epi32(limit, w));
		const __m256i q = _mm256_srl_epi32(_mm256_mullo_epi32(fits, _mm256_set1_epi32((int) t->inverse[k])),
										   _mm_cvtsi32_si128((int) t->shift[k]));
		open = _mm256_or_si256(open, absent(r, q));
	}
	if (t->oct)
	{
		const __m256i seven = _mm256_set1_epi32(7);
		const __m256i d1 = _mm256_and_si256(_mm256_srli_epi32(v, 3), seven);
		const __m256i d2 = _mm256_and_si256(_mm256_srli_epi32(v, 6), seven);
		const __m256i d3 = _mm256_and_si256(_mm256_srli_epi32(v, 9), seven);
		const __m256i w = _mm256_add_epi32(
				_mm256_add_epi32(_mm256_and_si256(v, seven), _mm256_mullo_epi32(d1, _mm256_set1_epi32(10))),
				_mm256_add_epi32(_mm256_mullo_epi32(d2, _mm256_set1_epi32(100)),
								 _mm256_mullo_epi32(d3, _mm256_set1_epi32(1000))));
		const __m256i small = _mm256_cmpgt_epi32(_mm256_set1_epi32(4096), v);
		open = _mm256_or_si256(open, absent(r, _mm256_blendv_epi8(v, w, small)));
	}
	if (t->reps)
	{
		const __m256i tenth = _mm256_set1_epi32(6554);
		const __m256i ten = _mm256_set1_epi32(10);
		const __m256i q1 = _mm256_srli_epi32(_mm256_mullo_epi32(v, tenth), 16);
		const __m256i q2 = _mm256_srli_epi32(_mm256_mullo_epi32(q1, tenth), 16);
		const __m256i q3 = _mm256_srli_epi32(_mm256_mullo_epi32(q2, tenth), 16);
		const __m256i d0 = _mm256_sub_epi32(v, _mm256_mullo_epi32(q1, ten));
		const __m256i d1 = _mm256_sub_epi32(q1, _mm256_mullo_epi32(q2, ten));
		const __m256i d2 = _mm256_sub_epi32(q2, _mm256_mullo_epi32(q3, ten));
		/* the weight of a digit position; a leading zero is not a digit */
		const __m256i p0 = _mm256_set1_epi32(1);
		const __m256i p1 = _mm256_and_si256(_mm256_cmpgt_epi32(v, _mm256_set1_epi32(9)), ten);
		const __m256i p2 = _mm256_and_si256(_mm256_cmpgt_epi32(v, _mm256_set1_epi32(99)), _mm256_set1_epi32(100));
		const __m256i p3 = _mm256_and_si256(_mm256_cmpgt_epi32(v, _mm256_set1_epi32(999)), _mm256_set1_epi32(1000));
		for (size_t k = 0; k < t->reps; k++)
		{
			const __m256i a = _mm256_set1_epi32((int) (t->rep[k] & 0xFF));
			const __m256i step = _mm256_set1_epi32((int) (t->rep[k] >> 8) - (int) (t->rep[k] & 0xFF));
			const __m256i h0 = _mm256_and_si256(_mm256_cmpeq_epi32(d0, a), p0);
			const __m256i h1 = _mm256_and_si256(_mm256_cmpeq_epi32(d1, a), p1);
			const __m256i h2 = _mm256_and_si256(_mm256_cmpeq_epi32(d2, a), p2);
			const __m256i h3 = _mm256_and_si256(_mm256_cmpeq_epi32(q3, a), p3);
			const __m256i hits = _mm256_add_epi32(_mm256_add_epi32(h0, h1), _mm256_add_epi32(h2, h3));
			open = _mm256_or_si256(open, absent(r, _mm256_add_epi32(v, _mm256_mullo_epi32(hits, step))));
		}
	}
	return !_mm256_testz_si256(open, open);
}

/* the few late values, one digit operands. As a rule they add nothing: the set is closed
 * already, and one test per eight values says so. If not, the plain worklist takes over */
static void drain_wide(u16 *const r, const struct tail *const t, const struct button *const button,
					   const size_t buttons, size_t top)
{
	while (top)
	{
		/* below the stack there are zeros: 0 is in the set, and so is all that it leads to */
		const __m256i v = _mm256_cvtepu16_epi32(_mm_loadu_si128((const __m128i *) (g_stack + top) - 1));
		if (open_results(r, t, v))
		{
			drain(r, button, buttons, top);
			return;
		}
		top -= top < 8 ? top : 8;
	}
}

static u64 solve(const char *buf, const size_t len)
{
	const size_t buttons = parse(buf, len, g_button);
	u16 *const r = g_set;
	for (size_t i = 0; i < VECTORS; i++)
	{
		_mm256_store_si256((__m256i *) (r + 16 * i), _mm256_setzero_si256());
	}
	r[0] = 1;

	/* buttons by kind */
	u64 digits = 0;
	u32 mul[MAX_BUTTONS], div[MAX_BUTTONS];
	size_t muls = 0, divs = 0;
	int bksp = 0, plain = 1;
	struct tail tail;
	tail.lines = 0;
	tail.reps = 0;
	tail.oct = 0;
	for (size_t k = 0; k < buttons; k++)
	{
		const struct button *const b = &g_button[k];
		u32 line_mul = 1, line_add = 0, divisor = 1;
		switch (b->kind)
		{
			case APPEND:
				plain &= b->from_len == 1;
				digits |= 1ULL << (b->a & 15);
				line_mul = 10;
				line_add = b->a;
				break;
			case MUL:
				mul[muls++] = b->a;
				/* past the limit every multiplier is the same one */
				line_mul = b->a < LIMIT ? b->a : LIMIT;
				break;
			case DIV:
				div[divs++] = b->a;
				divisor = b->a;
				break;
			case REPLACE:
				plain &= b->from_len == 1 && b->to_len == 1;
				tail.rep[tail.reps++] = (u32) b->from[0] | ((u32) b->to[0] << 8);
				continue;
			case OCT:
				tail.oct = 1;
				continue;
			default:
				bksp = 1;
				divisor = 10;
				break;
		}
		/* v / A = (v inverse) >> shift for v < 10^4 when 2^shift >= 10^4 A; the product stays below 2^32 */
		u32 shift = 0, inverse = divisor < LIMIT;
		if (divisor > 1 && divisor < LIMIT)
		{
			shift = 32 - (u32) __builtin_clz(LIMIT * divisor - 1);
			inverse = ((1u << shift) + divisor - 1) / divisor;
		}
		tail.mul[tail.lines] = line_mul;
		tail.add[tail.lines] = line_add;
		tail.inverse[tail.lines] = inverse;
		tail.shift[tail.lines++] = shift;
	}
	if (!plain)
	{
		/* operands of more than one digit: no lane form */
		g_stack[0] = 0;
		drain(r, g_button, buttons, 1);
		return set_sum(r);
	}
	memset(g_done[0], 0, 2 * 112);
	for (size_t i = 0; i < muls; i++)
	{
		if (mul[i] >= 2 && mul[i] <= 9)
		{
			const size_t lanes = LIMIT / 10 / mul[i] + 32;
			memset(g_done[1 + i], 0, 2 * (lanes < 512 ? lanes : 512));
		}
	}

	for (size_t sweep = 1;; sweep++)
	{
		if (digits)
		{
			set_append(r, g_done[0], digits);
		}
		for (size_t i = 0; i < divs; i++)
		{
			if (div[i] == 2)
			{
				set_halve(r);
			}
			else
			{
				set_divide(r, div[i]);
			}
		}
		for (size_t i = 0; i < muls; i++)
		{
			set_scale(r, g_done[1 + i], mul[i]);
		}
		if (bksp)
		{
			set_bksp(r);
		}
		if (tail.oct)
		{
			set_oct(r);
		}
		for (size_t i = 0; i < tail.reps; i++)
		{
			set_replace(r, g_tmp, tail.rep[i] & 0xFF, tail.rep[i] >> 8);
		}
		if (sweep < FIRST_COUNT - 1)
		{
			continue;
		}
		if (sweep == FIRST_COUNT - 1)
		{
			/* the sweep before the first count: keep its result */
			for (size_t i = 0; i < VECTORS; i++)
			{
				_mm256_store_si256((__m256i *) (g_old + 16 * i), _mm256_load_si256((const __m256i *) (r + 16 * i)));
			}
			continue;
		}
		u32 hot[(VECTORS + 1) / 2];
		const size_t lanes = set_gain(r, g_old, hot);
		if (lanes == 0)
		{
			break;
		}
		if (lanes <= TAIL_LANES)
		{
			/* the few late values: every one of them meets every button once */
			size_t top = 0;
			for (size_t w = 0; w < (VECTORS + 1) / 2; w++)
			{
				for (u32 some = hot[w]; some; some &= some - 1)
				{
					/* the order of the pack: the bits 3 and 4 of the lane number change places */
					const u32 bit = (u32) __builtin_ctz(some);
					const size_t j = 32 * w + ((bit & 7) | ((bit & 8) << 1) | ((bit & 16) >> 1));
					u32 x = (u32) r[j] ^ g_old[j];
					do
					{
						g_stack[top++] = (u16) (10 * j + (size_t) __builtin_ctz(x));
						x &= x - 1;
					} while (x);
				}
			}
			drain_wide(r, &tail, g_button, buttons, top);
			break;
		}
		for (size_t i = 0; i < VECTORS; i++)
		{
			_mm256_store_si256((__m256i *) (g_old + 16 * i), _mm256_load_si256((const __m256i *) (r + 16 * i)));
		}
	}
	return set_sum(r);
}
#else
static char g_seen[LIMIT];

static u64 solve(const char *buf, const size_t len)
{
	const size_t buttons = parse(buf, len, g_button);
	memset(g_seen, 0, sizeof(g_seen));
	u64 sum = 0;
	size_t top = 0;
	g_seen[0] = 1;
	g_stack[top++] = 0;
	while (top)
	{
		const u32 v = g_stack[--top];
		sum += v;
		for (size_t k = 0; k < buttons; k++)
		{
			const u32 next = press(&g_button[k], v);
			if (!g_seen[next])
			{
				g_seen[next] = 1;
				g_stack[top++] = (u16) next;
			}
		}
	}
	return sum;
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
	memcpy(cursor, "Part 2: ", 8);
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
