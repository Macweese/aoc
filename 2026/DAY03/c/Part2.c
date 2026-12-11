/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 3 Part 2
 * squares of any orientation (axis-aligned and tilted) with trees at all four corners
 *
 * Build:	gcc -O3 -march=native -fno-plt -o part1 Part1.c
 *				AVX-512 / AVX2+BMI1 / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part1 path		argument that opens as a file is a PATH
 *			./part1 "<raw>"		any other argument is DATA
 *			./part1				input.txt, ../input.txt, ../../input.txt, 2026/DAY03/input.txt
 *
 * Intuition
 *
 * Input structure (specific to my input)
 *   141 x 141 grid (19,881 cells, 20,021 B, final LF absent, stride S = 142 B).
 *   M = 1186 trees ('#'), density p = 0.0597; 32,936,190 geometric squares in bounds
 *   (924,490 axis-aligned + 32,011,700 tilted), yielding 821 tree squares (270 + 551)
 *
 *  1.	Canonical edge parameterization & sheared-diagonal shift cancellation:
 *		Every square in Z^2 has a unique top-left-most edge from A = (r1, c1) to
 *		B = (r1 + dy, c1 + dx) with dx = k + 1 >= 1 (k >= 0) and dy >= 0, fixing the
 *		remaining two corners at C = (r1 + 1 + k, c1 - dy) and D = (r1 + dy + 1 + k,
 *		c1 - dy + 1 + k), in bounds iff dy <= min(c1, H - 2 - r1).
 *		Enumerating tree pairs (A, B) is Omega(M^2) (~702,705 pairs, ~117,210 in-bounds
 *		canonical edges on input.txt, >2,000 us in scalar C). Instead, fix one tree A
 *		and dy, and test 56 consecutive dx = k + 1 offsets simultaneously at bit k:
 *		  - B(k) = (r1 + dy, c1 + 1 + k)  lies in row (r1 + dy) at bit (c1 + 1) + k.
 *		  - C(k) = (r1 + 1 + k, c1 - dy)  lies in reversed col (W - 1 - c1 + dy) at (r1 + 1) + k.
 *		  - D(k) lies on main diagonal K = (r1 - c1 + W - 1) + 2*dy = k0 + 2*dy.
 *		    Splitting diagonals by parity p = k0 & 1 into half-index h = (k0 >> 1) + dy
 *		    and shearing stored bit positions to pos = c + h cancels -dy against +dy:
 *		      c_D + h = (c1 - dy + 1 + k) + ((k0 >> 1) + dy) = (c1 + 1 + (k0 >> 1)) + k.
 *		All three bitboards (ROW, CREV, DSHEAR) become contiguous along dy amd share
 *		dy-invariant shifts, so one 256-bit vector tests 4 consecutive dy lanes x 56 dx
 *		offsets = 224 candidate squares in parallel (~57,869 (tree, dy) pairs -> 14,978
 *		4-lane steps on input.txt, 0.056 cycles per A-rooted candidate square).
 *
 *  2.	56-bit byte-grained bitboards (halving Haswell Port-0 shift pressure)
 *
 *		On Haswell, 256-bit bit shifts (vpsrlq / vpsllq) issue exclusively on Port 0
 *		(1/cycle). Standard 64-bit unaligned bitboard windows require 2 loads + 2 shifts
 *		+ 1 OR per array (4 Port-0 shifts + 5 loads per strip-vector). Decomposing each
 *		uniform shift sh = 8*B + b (b in 0..7) into a compact byte-offset table (built
 *		once in ~3500 cycles via 8-bit shifts) leaves 64 - 7 = 57 >= 56 valid bits from
 *		a SINGLE load and a SINGLE vpsrlq (b in 0..7), with zero hi-word load, zero
 *		vpsllq, and zero vpor. Because 56 = 7 * 8, multi-strip offsets (q = 0, 1, 2)
 *		simply advance B by +7*q while reusing the identical residual shift b. Keeping
 *		bits 56..63 zero in the incrementally shifted ROW[q] masks C and D for free, and
 *		a coprime 23-cache-line row stride (184 u64s, gcd(23, 64) = 1) eliminates 8-way
 *		L1d set-conflict aliasing across byte-phase slots (~23 KiB active per column).
 *
 *  3.	Overflow-free 5-plane CSA, zero-padded tail & phase-split register allocation":
 *		Zero-padding ROW past H, CREV past W, and DSHEAR to grid cells r_D < H makes
 *		h(dy) == 0 identically for all dy > max_dy, allowing a 2x-unrolled dy += 8 loop
 *		with zero tail branches (eliminating ~593 50/50 loop-tail mispredictions).
 *		A 5-plane Harley-Seal carry-save adder (b0..b4, capacity 31 vectors; b4 |= c4)
 *		accumulates up to 16 vectors with pure boolean logic and zero inner-loop vptest
 *		or popcnt, keeping lut/low_mask/total out of the inner loop. Splitting setup
 *		(prep_byte56_*) from the noinline counting kernel gives the compiler a clean
 *		16-GPR / 16-YMM register file with zero inner-loop stack spills.
 *		Measured and rejected: tree-pair + grid probe (+3700%), un-sheared per-lane
 *		diagonal shifts (+105%), full 1-bit pre-shifted CREV_SH/RSH tables in L2/L3
 *		(+60%..+150% from cache traffic), 60-bit nibble (+10%) and 48-bit word16 (+9%).
 *
 * Measured on Xeon E5-26xx v3 @ 2.30 GHz, Haswell, steady state, i/o excluded:
 *   solve(input.txt), Clang 18 (AVX2+BMI1): 113,440 tsc	53.60 us, 821 squares
 *   solve(input.txt), GCC 13   (AVX2+BMI1): 122,495 tsc	58.56 us, 821 squares
 *   solve(input.txt), GCC 13   (scalar)   : ~766,400 tsc	333.2 us, -mno-avx2 -mno-bmi
 *
 * NOTE: AVX2 byte-56 fast paths cover up to 224 x 224 (specialized for <= 56, <= 168, <= 224);
 *       scalar byte-56 and generic bitboard fallbacks cover up to 2048 x 2048 in a 1 MiB buffer
 */
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#ifdef BENCH
#include <alloca.h>
#include <stdio.h>
#include <time.h>
#endif
#if defined(__AVX512BW__) || defined(__AVX2__) || defined(__BMI__)
#include <immintrin.h>
#include <x86intrin.h>
#endif

#ifndef O_BINARY
#define O_BINARY 0
#endif

#define BUFFER_SIZE (1 << 20)
#define STRIDE_184  184 /* 23 cache lines: gcd(23, 64) == 1, covers <= 168 + 16 pad */
#define STRIDE_248  248 /* 31 cache lines: gcd(31, 64) == 1, covers <= 224 + 24 pad */
#define GEN_MAX_DIM 2048
#define GEN_WORDS   (GEN_MAX_DIM >> 6)
#define MASK56      0x00FFFFFFFFFFFFFFULL

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

static char g_buf[BUFFER_SIZE + 256] __attribute__((aligned(64)));

/* Working bitboards for fast byte-56 paths (<= 224 x 224; first call relies on zeroed .bss) */
static u64 g_crev_orig[4][256] __attribute__((aligned(64)));
static u64 g_dshear_orig[2][8][256] __attribute__((aligned(64)));
static size_t g_dirty_w;
static size_t g_dirty_d;

#if defined(__AVX2__)
static u64 S_ROW168[3][192] __attribute__((aligned(64)));
static u64 S_CREV_B168[24][STRIDE_184] __attribute__((aligned(64)));
static u64 S_DSHEAR_B168[2][34][STRIDE_184] __attribute__((aligned(64)));

static u64 S_ROW224[4][256] __attribute__((aligned(64)));
static u64 S_CREV_B224[32][STRIDE_248] __attribute__((aligned(64)));
static u64 S_DSHEAR_B224[2][48][STRIDE_248] __attribute__((aligned(64)));
#else
static u64 S_ROW_SCALAR[4][256] __attribute__((aligned(64)));
static u64 S_CREV_BSC[32][STRIDE_248] __attribute__((aligned(64)));
static u64 S_DSHEAR_BSC[2][48][STRIDE_248] __attribute__((aligned(64)));
#endif

#if defined(__BMI__)
#define TZ64(x)   ((u64) _tzcnt_u64(x))
#define BLSR64(x) _blsr_u64(x)
#define TZ32(x)   ((u32) _tzcnt_u32(x))
#else
#define TZ64(x)   ((u64) __builtin_ctzll(x))
#define BLSR64(x) ((x) & ((x) - 1ULL))
#define TZ32(x)   ((u32) __builtin_ctz(x))
#endif

static inline void zero_u64_aligned(u64 *p, const size_t n_u64)
{
#if defined(__AVX2__)
	const __m256i z = _mm256_setzero_si256();
	const size_t end = (n_u64 + 15u) & ~15u;
	for (size_t i = 0; i < end; i += 16)
	{
		_mm256_store_si256((__m256i *) (p + i + 0), z);
		_mm256_store_si256((__m256i *) (p + i + 4), z);
		_mm256_store_si256((__m256i *) (p + i + 8), z);
		_mm256_store_si256((__m256i *) (p + i + 12), z);
	}
#else
	memset(p, 0, n_u64 * sizeof(u64));
#endif
}

static inline void clear_orig_if_dirty(const int rq_cap, const int dq_cap)
{
	if (g_dirty_w)
	{
		for (int q = 0; q < rq_cap; q++)
		{
			zero_u64_aligned(g_crev_orig[q], g_dirty_w);
		}
	}
	if (g_dirty_d)
	{
		for (int q = 0; q < dq_cap; q++)
		{
			zero_u64_aligned(g_dshear_orig[0][q], g_dirty_d);
			zero_u64_aligned(g_dshear_orig[1][q], g_dirty_d);
		}
	}
}

static inline int parse_dims(const char **inout_buf, size_t len, int *out_w, int *out_h, int *out_stride)
{
	const char *buf = *inout_buf;
	while (len > 0 && (u8) *buf <= ' ')
	{
		buf++;
		len--;
	}
	while (len > 0 && (u8) buf[len - 1] <= ' ')
	{
		len--;
	}
	if (len == 0)
	{
		return 0;
	}
	*inout_buf = buf;

	int pos = -1;
	size_t off = 0;
#if defined(__AVX2__)
	const __m256i vnl = _mm256_set1_epi8('\n');
	for (; off + 32 <= len; off += 32)
	{
		const u32 m = (u32) _mm256_movemask_epi8(
			_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (buf + off)), vnl));
		if (m)
		{
			pos = (int) off + (int) TZ32(m);
			break;
		}
	}
#endif
	if (pos < 0)
	{
		for (; off < len; off++)
		{
			if (buf[off] == '\n')
			{
				pos = (int) off;
				break;
			}
		}
	}
	if (pos <= 0)
	{
		return 0;
	}

	const int stride = pos + 1;
	const int w = pos - (buf[pos - 1] == '\r');
	const size_t prod = (size_t) w * (size_t) stride;
	const int h = (len + (size_t) (stride - w) == prod || len == prod)
					? w
					: (int) (((u32) len + (u32) (stride - w)) / (u32) stride);
	*out_w = w;
	*out_h = h;
	*out_stride = stride;
	return (w >= 2 && h >= 2);
}

/* row bitmask extractors AVX-512 / AVX2 / scalar */

static inline void decode_row_160(const char *p, const int w, const u32 tm160, u64 *w0, u64 *w1, u64 *w2)
{
#if defined(__AVX512BW__) && defined(__AVX512F__)
	const __m512i vhash = _mm512_set1_epi8('#');
	*w0 = (u64) _mm512_cmpeq_epi8_mask(_mm512_loadu_si512((const void *) (p + 0)), vhash);
	*w1 = (u64) _mm512_cmpeq_epi8_mask(_mm512_loadu_si512((const void *) (p + 64)), vhash);
	const __mmask64 k2 = (w == 160) ? 0xFFFFFFFFULL : ((1ULL << (w - 128)) - 1ULL);
	*w2 = (u64) _mm512_mask_cmpeq_epi8_mask(k2, _mm512_maskz_loadu_epi8(k2, p + 128), vhash);
	(void) tm160;
#elif defined(__AVX2__)
	const __m256i vhash = _mm256_set1_epi8('#');
	const u32 m0 = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 0)), vhash));
	const u32 m1 = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 32)), vhash));
	const u32 m2 = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 64)), vhash));
	const u32 m3 = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 96)), vhash));
	const u32 m4 = (u32)
			_mm256_movemask_epi8(_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 128)), vhash));
	*w0 = (u64) m0 | ((u64) m1 << 32);
	*w1 = (u64) m2 | ((u64) m3 << 32);
	*w2 = (u64) (m4 & tm160);
	(void) w;
#else
	u64 a = 0, b = 0, c2 = 0;
	for (int c = 0; c < 64; c++)
	{
		a |= (u64) (p[c] == '#') << c;
	}
	for (int c = 64; c < 128; c++)
	{
		b |= (u64) (p[c] == '#') << (c - 64);
	}
	for (int c = 128; c < w; c++)
	{
		c2 |= (u64) (p[c] == '#') << (c - 128);
	}
	(void) tm160;
	*w0 = a;
	*w1 = b;
	*w2 = c2;
#endif
}

static inline void decode_row_224(const char *p, const int w, u64 *w0, u64 *w1, u64 *w2, u64 *w3)
{
#if defined(__AVX2__)
	const __m256i vhash = _mm256_set1_epi8('#');
	const u64 tm0 = (w >= 64) ? ~0ULL : ((1ULL << w) - 1ULL);
	const u32 m0 = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 0)), vhash));
	const u32 m1 = (w > 32)
						? (u32) _mm256_movemask_epi8(
							_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 32)), vhash))
						: 0u;
	*w0 = ((u64) m0 | ((u64) m1 << 32)) & tm0;
	*w1 = 0;
	*w2 = 0;
	*w3 = 0;
	if (w > 64)
	{
		const u64 tm1 = (w >= 128) ? ~0ULL : ((1ULL << (w - 64)) - 1ULL);
		const u32 m2 = (u32) _mm256_movemask_epi8(
			_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 64)), vhash));
		const u32 m3 = (w > 96)
							? (u32) _mm256_movemask_epi8(
								_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 96)), vhash))
							: 0u;
		*w1 = ((u64) m2 | ((u64) m3 << 32)) & tm1;
	}
	if (w > 128)
	{
		const u64 tm2 = (w >= 192) ? ~0ULL : ((1ULL << (w - 128)) - 1ULL);
		const u32 m4 = (u32) _mm256_movemask_epi8(
			_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 128)), vhash));
		const u32 m5 = (w > 160)
							? (u32) _mm256_movemask_epi8(
								_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 160)), vhash))
							: 0u;
		*w2 = ((u64) m4 | ((u64) m5 << 32)) & tm2;
	}
	if (w > 192)
	{
		const u64 tm3 = (1ULL << (w - 192)) - 1ULL;
		const u32 m6 = (u32) _mm256_movemask_epi8(
			_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 192)), vhash));
		*w3 = (u64) m6 & tm3;
	}
#else
	u64 a = 0, b = 0, c2 = 0, d3 = 0;
	const int e0 = w < 64 ? w : 64;
	const int e1 = w < 128 ? w : 128;
	const int e2 = w < 192 ? w : 192;
	for (int c = 0; c < e0; c++)
	{
		a |= (u64) (p[c] == '#') << c;
	}
	for (int c = 64; c < e1; c++)
	{
		b |= (u64) (p[c] == '#') << (c - 64);
	}
	for (int c = 128; c < e2; c++)
	{
		c2 |= (u64) (p[c] == '#') << (c - 128);
	}
	for (int c = 192; c < w; c++)
	{
		d3 |= (u64) (p[c] == '#') << (c - 192);
	}
	*w0 = a;
	*w1 = b;
	*w2 = c2;
	*w3 = d3;
#endif
}

/* AVX2 byte-56 sheared-diagonal bitboard + 5-plane Harley-Seal CSA */

#if defined(__AVX2__)
static inline __m256i popcnt256(const __m256i v, const __m256i lut, const __m256i low_mask)
{
	const __m256i lo = _mm256_and_si256(v, low_mask);
	const __m256i hi = _mm256_and_si256(_mm256_srli_epi16(v, 4), low_mask);
	const __m256i cnt = _mm256_add_epi8(_mm256_shuffle_epi8(lut, lo), _mm256_shuffle_epi8(lut, hi));
	return _mm256_sad_epu8(cnt, _mm256_setzero_si256());
}

static inline __m256i load_ushift(const u64 *lo_arr, const u64 *hi_arr, const ptrdiff_t idx,
								const __m128i vs, const __m128i vt)
{
	const __m256i a = _mm256_loadu_si256((const __m256i *) (lo_arr + idx));
	const __m256i b = _mm256_loadu_si256((const __m256i *) (hi_arr + idx));
	return _mm256_or_si256(_mm256_srl_epi64(a, vs), _mm256_sll_epi64(b, vt));
}

#define CSA256(h, l, a, b, c)                                                         \
	do                                                                                \
	{                                                                                 \
		const __m256i u_ = _mm256_xor_si256((a), (b));                                \
		(h) = _mm256_or_si256(_mm256_and_si256((a), (b)), _mm256_and_si256(u_, (c))); \
		(l) = _mm256_xor_si256(u_, (c));                                              \
	} while (0)

#define ADD1_FAST(vec)                                   \
	do                                                   \
	{                                                    \
		const __m256i v_ = (vec);                        \
		const __m256i c1_ = _mm256_and_si256(b0, v_);    \
		b0 = _mm256_xor_si256(b0, v_);                   \
		const __m256i c2_ = _mm256_and_si256(b1, c1_);   \
		b1 = _mm256_xor_si256(b1, c1_);                  \
		const __m256i c3_ = _mm256_and_si256(b2, c2_);   \
		b2 = _mm256_xor_si256(b2, c2_);                  \
		const __m256i c4_ = _mm256_and_si256(b3, c3_);   \
		b3 = _mm256_xor_si256(b3, c3_);                  \
		b4 = _mm256_or_si256(b4, c4_);                   \
	} while (0)

#define ADD2_FAST(va, vb)                                \
	do                                                   \
	{                                                    \
		__m256i c1_;                                     \
		CSA256(c1_, b0, b0, (va), (vb));                 \
		const __m256i c2_ = _mm256_and_si256(b1, c1_);   \
		b1 = _mm256_xor_si256(b1, c1_);                  \
		const __m256i c3_ = _mm256_and_si256(b2, c2_);   \
		b2 = _mm256_xor_si256(b2, c2_);                  \
		const __m256i c4_ = _mm256_and_si256(b3, c3_);   \
		b3 = _mm256_xor_si256(b3, c3_);                  \
		b4 = _mm256_or_si256(b4, c4_);                   \
	} while (0)

#define FLUSH_B4()                                                                                \
	do                                                                                            \
	{                                                                                             \
		if (!_mm256_testz_si256(b4, b4))                                                          \
		{                                                                                         \
			const __m256i lut_ = _mm256_setr_epi8(                                                \
				0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4,                                   \
				0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4);                                  \
			const __m256i lm_ = _mm256_set1_epi8(0x0F);                                           \
			total = _mm256_add_epi64(total, _mm256_slli_epi64(popcnt256(b4, lut_, lm_), 4));      \
			b4 = _mm256_setzero_si256();                                                          \
		}                                                                                         \
		vec_cnt = 0;                                                                              \
	} while (0)

#define REDUCE_CSA5(total, b0, b1, b2, b3, b4)                                            \
	do                                                                                    \
	{                                                                                     \
		const __m256i lut_ = _mm256_setr_epi8(                                            \
			0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4,                               \
			0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4);                              \
		const __m256i lm_ = _mm256_set1_epi8(0x0F);                                       \
		(total) = _mm256_add_epi64((total), popcnt256((b0), lut_, lm_));                  \
		(total) = _mm256_add_epi64((total), _mm256_slli_epi64(popcnt256((b1), lut_, lm_), 1)); \
		(total) = _mm256_add_epi64((total), _mm256_slli_epi64(popcnt256((b2), lut_, lm_), 2)); \
		(total) = _mm256_add_epi64((total), _mm256_slli_epi64(popcnt256((b3), lut_, lm_), 3)); \
		(total) = _mm256_add_epi64((total), _mm256_slli_epi64(popcnt256((b4), lut_, lm_), 4)); \
	} while (0)

__attribute__((noinline)) static void prep_byte56_168(const char *buf, const int W, const int H, const int stride)
{
	clear_orig_if_dirty(3, 5);
	g_dirty_w = (size_t) (W + 16);
	g_dirty_d = (size_t) (((H + W) >> 1) + 16);

	{
		const __m256i z = _mm256_setzero_si256();
		for (int q = 0; q < 3; q++)
		{
			_mm256_storeu_si256((__m256i *) &S_ROW168[q][H], z);
			_mm256_storeu_si256((__m256i *) &S_ROW168[q][H + 4], z);
			_mm256_storeu_si256((__m256i *) &S_ROW168[q][H + 8], z);
		}
	}

	const size_t st = (size_t) stride;
	if (W > 128 && W <= 160)
	{
		const u32 tm160 = (W == 160) ? ~0u : ((1u << (W - 128)) - 1u);
		for (int r = 0; r < H; r++)
		{
			u64 w0, w1, w2;
			decode_row_160(buf + (size_t) r * st, W, tm160, &w0, &w1, &w2);
			S_ROW168[0][r] = w0 & MASK56;
			S_ROW168[1][r] = ((w0 >> 56) | (w1 << 8)) & MASK56;
			S_ROW168[2][r] = ((w1 >> 48) | (w2 << 16)) & MASK56;

			const int rq = r >> 6;
			const u64 rbit = 1ULL << (r & 63);
			const int rw_base = r + (W - 1);
			u64 *__restrict crev_rq = g_crev_orig[rq];
			for (u64 b = w0; b; b = BLSR64(b))
			{
				const int c = (int) TZ64(b);
				crev_rq[W - 1 - c] |= rbit;
				const int K = rw_base - c;
				const int h = K >> 1;
				const int bit = (rw_base + c) >> 1;
				g_dshear_orig[K & 1][bit >> 6][h] |= 1ULL << (bit & 63);
			}
			for (u64 b = w1; b; b = BLSR64(b))
			{
				const int c = 64 + (int) TZ64(b);
				crev_rq[W - 1 - c] |= rbit;
				const int K = rw_base - c;
				const int h = K >> 1;
				const int bit = (rw_base + c) >> 1;
				g_dshear_orig[K & 1][bit >> 6][h] |= 1ULL << (bit & 63);
			}
			for (u64 b = w2; b; b = BLSR64(b))
			{
				const int c = 128 + (int) TZ64(b);
				crev_rq[W - 1 - c] |= rbit;
				const int K = rw_base - c;
				const int h = K >> 1;
				const int bit = (rw_base + c) >> 1;
				g_dshear_orig[K & 1][bit >> 6][h] |= 1ULL << (bit & 63);
			}
		}
	}
	else
	{
		for (int r = 0; r < H; r++)
		{
			u64 w0, w1, w2, w3;
			decode_row_224(buf + (size_t) r * st, W, &w0, &w1, &w2, &w3);
			(void) w3;
			S_ROW168[0][r] = w0 & MASK56;
			S_ROW168[1][r] = ((w0 >> 56) | (w1 << 8)) & MASK56;
			S_ROW168[2][r] = ((w1 >> 48) | (w2 << 16)) & MASK56;

			const int rq = r >> 6;
			const u64 rbit = 1ULL << (r & 63);
			const int rw_base = r + (W - 1);
			u64 *__restrict crev_rq = g_crev_orig[rq];
			for (u64 b = w0; b; b = BLSR64(b))
			{
				const int c = (int) TZ64(b);
				crev_rq[W - 1 - c] |= rbit;
				const int K = rw_base - c;
				const int h = K >> 1;
				const int bit = (rw_base + c) >> 1;
				g_dshear_orig[K & 1][bit >> 6][h] |= 1ULL << (bit & 63);
			}
			for (u64 b = w1; b; b = BLSR64(b))
			{
				const int c = 64 + (int) TZ64(b);
				crev_rq[W - 1 - c] |= rbit;
				const int K = rw_base - c;
				const int h = K >> 1;
				const int bit = (rw_base + c) >> 1;
				g_dshear_orig[K & 1][bit >> 6][h] |= 1ULL << (bit & 63);
			}
			for (u64 b = w2; b; b = BLSR64(b))
			{
				const int c = 128 + (int) TZ64(b);
				crev_rq[W - 1 - c] |= rbit;
				const int K = rw_base - c;
				const int h = K >> 1;
				const int bit = (rw_base + c) >> 1;
				g_dshear_orig[K & 1][bit >> 6][h] |= 1ULL << (bit & 63);
			}
		}
	}

	/* Build byte-shifted reversed-column table S_CREV_B168[0..max_Br], then clear row H-1 in g_crev_orig */
	const int w_vecs = (W + 11) & ~3;
	const int max_Br = (H - 1) >> 3;
	for (int i = 0; i < w_vecs; i += 4)
	{
		__m256i a0 = _mm256_load_si256((const __m256i *) &g_crev_orig[0][i]);
		__m256i a1 = _mm256_load_si256((const __m256i *) &g_crev_orig[1][i]);
		__m256i a2 = _mm256_load_si256((const __m256i *) &g_crev_orig[2][i]);
		_mm256_store_si256((__m256i *) &S_CREV_B168[0][i], a0);
		const int lim8 = max_Br < 8 ? max_Br : 8;
		for (int B = 1; B <= lim8; B++)
		{
			a0 = _mm256_or_si256(_mm256_srli_epi64(a0, 8), _mm256_slli_epi64(a1, 56));
			a1 = _mm256_or_si256(_mm256_srli_epi64(a1, 8), _mm256_slli_epi64(a2, 56));
			a2 = _mm256_srli_epi64(a2, 8);
			_mm256_store_si256((__m256i *) &S_CREV_B168[B][i], a0);
		}
		const int lim16 = max_Br < 16 ? max_Br : 16;
		for (int B = 9; B <= lim16; B++)
		{
			a0 = _mm256_or_si256(_mm256_srli_epi64(a0, 8), _mm256_slli_epi64(a1, 56));
			a1 = _mm256_srli_epi64(a1, 8);
			_mm256_store_si256((__m256i *) &S_CREV_B168[B][i], a0);
		}
		for (int B = 17; B <= max_Br; B++)
		{
			a0 = _mm256_srli_epi64(a0, 8);
			_mm256_store_si256((__m256i *) &S_CREV_B168[B][i], a0);
		}
	}

	{
		const int last_rq = (H - 1) >> 6;
		const __m256i vmask_last = _mm256_set1_epi64x((long long) ~(1ULL << ((H - 1) & 63)));
		for (int i = 0; i < w_vecs; i += 4)
		{
			const __m256i v = _mm256_load_si256((const __m256i *) &g_crev_orig[last_rq][i]);
			_mm256_store_si256((__m256i *) &g_crev_orig[last_rq][i], _mm256_and_si256(v, vmask_last));
		}
	}

	/* Build byte-shifted sheared-diagonal table S_DSHEAR_B168[p][min_Bd..max_Bd] */
	const int d_vecs = (((H + W) >> 1) + 11) & ~3;
	const int min_Bd = ((W + 1) >> 1) >> 3;
	const int max_Bd = ((H + 2 * W - 2) >> 1) >> 3;
	const int qd0 = min_Bd >> 3;
	const int sd0 = (min_Bd & 7) << 3;
	for (int p = 0; p < 2; p++)
	{
		for (int i = 0; i < d_vecs; i += 4)
		{
			__m256i a0, a1, a2;
			if (sd0 == 0)
			{
				a0 = _mm256_load_si256((const __m256i *) &g_dshear_orig[p][qd0 + 0][i]);
				a1 = _mm256_load_si256((const __m256i *) &g_dshear_orig[p][qd0 + 1][i]);
				a2 = _mm256_load_si256((const __m256i *) &g_dshear_orig[p][qd0 + 2][i]);
			}
			else
			{
				const __m128i vs = _mm_cvtsi32_si128(sd0);
				const __m128i vt = _mm_cvtsi32_si128(64 - sd0);
				a0 = load_ushift(g_dshear_orig[p][qd0 + 0], g_dshear_orig[p][qd0 + 1], i, vs, vt);
				a1 = load_ushift(g_dshear_orig[p][qd0 + 1], g_dshear_orig[p][qd0 + 2], i, vs, vt);
				a2 = load_ushift(g_dshear_orig[p][qd0 + 2], g_dshear_orig[p][qd0 + 3], i, vs, vt);
			}
			_mm256_store_si256((__m256i *) &S_DSHEAR_B168[p][min_Bd][i], a0);
			const int mid_Bd = (min_Bd + 8 < max_Bd) ? (min_Bd + 8) : max_Bd;
			for (int B = min_Bd + 1; B <= mid_Bd; B++)
			{
				a0 = _mm256_or_si256(_mm256_srli_epi64(a0, 8), _mm256_slli_epi64(a1, 56));
				a1 = _mm256_or_si256(_mm256_srli_epi64(a1, 8), _mm256_slli_epi64(a2, 56));
				a2 = _mm256_srli_epi64(a2, 8);
				_mm256_store_si256((__m256i *) &S_DSHEAR_B168[p][B][i], a0);
			}
			for (int B = mid_Bd + 1; B <= max_Bd; B++)
			{
				a0 = _mm256_or_si256(_mm256_srli_epi64(a0, 8), _mm256_slli_epi64(a1, 56));
				a1 = _mm256_srli_epi64(a1, 8);
				_mm256_store_si256((__m256i *) &S_DSHEAR_B168[p][B][i], a0);
			}
		}
	}
}

__attribute__((noinline)) static u64 count_byte56_56(const int W, const int H)
{
	__m256i total = _mm256_setzero_si256();
	__m256i b0 = _mm256_setzero_si256();
	__m256i b1 = _mm256_setzero_si256();
	__m256i b2 = _mm256_setzero_si256();
	__m256i b3 = _mm256_setzero_si256();
	__m256i b4 = _mm256_setzero_si256();
	int vec_cnt = 0;

	const int h_vecs = (H + 3) & ~3;
	for (int c1 = 0; c1 < W - 1; c1++)
	{
		for (int r = 0; r < h_vecs; r += 4)
		{
			const __m256i a0 = _mm256_load_si256((const __m256i *) &S_ROW168[0][r]);
			_mm256_store_si256((__m256i *) &S_ROW168[0][r], _mm256_srli_epi64(a0, 1));
		}

		const int rem_w = W - 1 - c1;
		for (u64 cb = g_crev_orig[0][rem_w]; cb; cb = BLSR64(cb))
		{
			const int r1 = (int) TZ64(cb);
			const ptrdiff_t max_dy = (ptrdiff_t) (c1 < (H - 2 - r1) ? c1 : (H - 2 - r1));
			const int r1p1 = r1 + 1;
			const __m128i vs_r = _mm_cvtsi32_si128(r1p1 & 7);

			const int k0 = r1 + rem_w;
			const int d_base = k0 >> 1;
			const int sh_d = c1 + 1 + d_base;
			const __m128i vs_d = _mm_cvtsi32_si128(sh_d & 7);

			const u64 *r_p0 = &S_ROW168[0][r1];
			const u64 *c_p0 = &S_CREV_B168[r1p1 >> 3][rem_w];
			const u64 *d_p0 = &S_DSHEAR_B168[k0 & 1][sh_d >> 3][d_base];

			const int n1 = (int) ((max_dy >> 3) + 1) * 2;
			if (vec_cnt + n1 > 16)
			{
				FLUSH_B4();
			}
			for (ptrdiff_t dy = 0; dy <= max_dy; dy += 8)
			{
				const __m256i h0 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p0 + dy)),
													_mm256_and_si256(
														_mm256_srl_epi64(
															_mm256_loadu_si256((const __m256i *) (c_p0 + dy)), vs_r),
														_mm256_srl_epi64(
															_mm256_loadu_si256((const __m256i *) (d_p0 + dy)), vs_d)));
				const __m256i h1 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p0 + dy + 4)),
													_mm256_and_si256(
														_mm256_srl_epi64(
															_mm256_loadu_si256((const __m256i *) (c_p0 + dy + 4)),
															vs_r),
														_mm256_srl_epi64(
															_mm256_loadu_si256((const __m256i *) (d_p0 + dy + 4)),
															vs_d)));
				ADD2_FAST(h0, h1);
			}
			vec_cnt += n1;
		}
	}

	REDUCE_CSA5(total, b0, b1, b2, b3, b4);
	u64 lanes[4];
	_mm256_storeu_si256((__m256i *) lanes, total);
	return lanes[0] + lanes[1] + lanes[2] + lanes[3];
}

__attribute__((noinline)) static u64 count_byte56_168(const int W, const int H)
{
	__m256i total = _mm256_setzero_si256();
	__m256i b0 = _mm256_setzero_si256();
	__m256i b1 = _mm256_setzero_si256();
	__m256i b2 = _mm256_setzero_si256();
	__m256i b3 = _mm256_setzero_si256();
	__m256i b4 = _mm256_setzero_si256();
	int vec_cnt = 0;

	const int h_vecs = (H + 3) & ~3;
	const __m256i vmask56 = _mm256_set1_epi64x((long long) MASK56);

	for (int c1 = 0; c1 < W - 1; c1++)
	{
		const int rem_w = W - 1 - c1;
		if (rem_w >= 112)
		{
			for (int r = 0; r < h_vecs; r += 4)
			{
				const __m256i a0 = _mm256_load_si256((const __m256i *) &S_ROW168[0][r]);
				const __m256i a1 = _mm256_load_si256((const __m256i *) &S_ROW168[1][r]);
				const __m256i a2 = _mm256_load_si256((const __m256i *) &S_ROW168[2][r]);
				_mm256_store_si256((__m256i *) &S_ROW168[0][r],
									_mm256_and_si256(
										_mm256_or_si256(_mm256_srli_epi64(a0, 1), _mm256_slli_epi64(a1, 55)), vmask56));
				_mm256_store_si256((__m256i *) &S_ROW168[1][r],
									_mm256_and_si256(
										_mm256_or_si256(_mm256_srli_epi64(a1, 1), _mm256_slli_epi64(a2, 55)), vmask56));
				_mm256_store_si256((__m256i *) &S_ROW168[2][r], _mm256_srli_epi64(a2, 1));
			}
		}
		else if (rem_w >= 56)
		{
			for (int r = 0; r < h_vecs; r += 4)
			{
				const __m256i a0 = _mm256_load_si256((const __m256i *) &S_ROW168[0][r]);
				const __m256i a1 = _mm256_load_si256((const __m256i *) &S_ROW168[1][r]);
				_mm256_store_si256((__m256i *) &S_ROW168[0][r],
									_mm256_and_si256(
										_mm256_or_si256(_mm256_srli_epi64(a0, 1), _mm256_slli_epi64(a1, 55)), vmask56));
				_mm256_store_si256((__m256i *) &S_ROW168[1][r], _mm256_srli_epi64(a1, 1));
			}
		}
		else
		{
			for (int r = 0; r < h_vecs; r += 4)
			{
				const __m256i a0 = _mm256_load_si256((const __m256i *) &S_ROW168[0][r]);
				_mm256_store_si256((__m256i *) &S_ROW168[0][r], _mm256_srli_epi64(a0, 1));
			}
		}

		for (int rq_blk = 0; rq_blk < 3; rq_blk++)
		{
			const int r_off = rq_blk << 6;
			for (u64 cb = g_crev_orig[rq_blk][rem_w]; cb; cb = BLSR64(cb))
			{
				const int r1 = r_off + (int) TZ64(cb);
				const ptrdiff_t max_dy = (ptrdiff_t) (c1 < (H - 2 - r1) ? c1 : (H - 2 - r1));

				const int r1p1 = r1 + 1;
				const int Br0 = r1p1 >> 3;
				const __m128i vs_r = _mm_cvtsi32_si128(r1p1 & 7);

				const int k0 = r1 + rem_w;
				const int d_base = k0 >> 1;
				const int sh_d = c1 + 1 + d_base;
				const int Bd0 = sh_d >> 3;
				const __m128i vs_d = _mm_cvtsi32_si128(sh_d & 7);

				u64 (*const dtab)[STRIDE_184] = S_DSHEAR_B168[k0 & 1];
				const u64 *r_p0 = &S_ROW168[0][r1];
				const u64 *c_p0 = &S_CREV_B168[Br0][rem_w];
				const u64 *d_p0 = &dtab[Bd0][d_base];

				ptrdiff_t dy = 0;

				if (rem_w > 112)
				{
					const ptrdiff_t lim3 = (ptrdiff_t) ((H - 114 - r1) < (int) max_dy ? (H - 114 - r1) : (int) max_dy);
					if (dy <= lim3)
					{
						FLUSH_B4();
						const u64 *r_p1 = &S_ROW168[1][r1], *r_p2 = &S_ROW168[2][r1];
						const u64 *c_p1 = &S_CREV_B168[Br0 + 7][rem_w], *c_p2 = &S_CREV_B168[Br0 + 14][rem_w];
						const u64 *d_p1 = &dtab[Bd0 + 7][d_base], *d_p2 = &dtab[Bd0 + 14][d_base];
						for (; dy <= lim3; dy += 4)
						{
							const __m256i h0 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p0 + dy)),
																_mm256_and_si256(
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (c_p0 + dy)), vs_r),
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (d_p0 + dy)), vs_d)));
							const __m256i h1 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p1 + dy)),
																_mm256_and_si256(
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (c_p1 + dy)), vs_r),
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (d_p1 + dy)), vs_d)));
							const __m256i h2 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p2 + dy)),
																_mm256_and_si256(
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (c_p2 + dy)), vs_r),
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (d_p2 + dy)), vs_d)));
							ADD2_FAST(h0, h1);
							ADD1_FAST(h2);
							vec_cnt += 3;
							if (vec_cnt >= 14)
							{
								FLUSH_B4();
							}
						}
					}
				}

				if (rem_w > 56)
				{
					const ptrdiff_t lim2 = (ptrdiff_t) ((H - 58 - r1) < (int) max_dy ? (H - 58 - r1) : (int) max_dy);
					if (dy <= lim2)
					{
						const int n2 = (int) (((lim2 - dy) >> 2) + 1) * 2;
						if (vec_cnt + n2 > 16)
						{
							FLUSH_B4();
						}
						const u64 *r_p1 = &S_ROW168[1][r1];
						const u64 *c_p1 = &S_CREV_B168[Br0 + 7][rem_w];
						const u64 *d_p1 = &dtab[Bd0 + 7][d_base];
						while (dy <= lim2)
						{
							const ptrdiff_t sub_end = (dy + 28 < lim2) ? (dy + 28) : lim2;
							for (; dy <= sub_end; dy += 4)
							{
								const __m256i h0 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p0 + dy)),
																	_mm256_and_si256(
																		_mm256_srl_epi64(
																			_mm256_loadu_si256(
																				(const __m256i *) (c_p0 + dy)), vs_r),
																		_mm256_srl_epi64(
																			_mm256_loadu_si256(
																				(const __m256i *) (d_p0 + dy)), vs_d)));
								const __m256i h1 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p1 + dy)),
																	_mm256_and_si256(
																		_mm256_srl_epi64(
																			_mm256_loadu_si256(
																				(const __m256i *) (c_p1 + dy)), vs_r),
																		_mm256_srl_epi64(
																			_mm256_loadu_si256(
																				(const __m256i *) (d_p1 + dy)), vs_d)));
								ADD2_FAST(h0, h1);
							}
							vec_cnt += 16;
							FLUSH_B4();
						}
					}
				}

				if (dy <= max_dy)
				{
					const int n1 = (int) (((max_dy - dy) >> 3) + 1) * 2;
					if (vec_cnt + n1 <= 16)
					{
						for (; dy <= max_dy; dy += 8)
						{
							const __m256i h0 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p0 + dy)),
																_mm256_and_si256(
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (c_p0 + dy)), vs_r),
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (d_p0 + dy)), vs_d)));
							const __m256i h1 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p0 + dy + 4)),
																_mm256_and_si256(
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (c_p0 + dy + 4)), vs_r),
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (d_p0 + dy + 4)), vs_d)));
							ADD2_FAST(h0, h1);
						}
						vec_cnt += n1;
					}
					else
					{
						FLUSH_B4();
						while (dy <= max_dy)
						{
							const ptrdiff_t sub_end = (dy + 56 < max_dy) ? (dy + 56) : max_dy;
							for (; dy <= sub_end; dy += 8)
							{
								const __m256i h0 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p0 + dy)),
																	_mm256_and_si256(
																		_mm256_srl_epi64(
																			_mm256_loadu_si256(
																				(const __m256i *) (c_p0 + dy)), vs_r),
																		_mm256_srl_epi64(
																			_mm256_loadu_si256(
																				(const __m256i *) (d_p0 + dy)), vs_d)));
								const __m256i h1 = _mm256_and_si256(
									_mm256_loadu_si256((const __m256i *) (r_p0 + dy + 4)),
									_mm256_and_si256(
										_mm256_srl_epi64(_mm256_loadu_si256((const __m256i *) (c_p0 + dy + 4)), vs_r),
										_mm256_srl_epi64(_mm256_loadu_si256((const __m256i *) (d_p0 + dy + 4)), vs_d)));
								ADD2_FAST(h0, h1);
							}
							FLUSH_B4();
						}
					}
				}
			}
		}
	}

	REDUCE_CSA5(total, b0, b1, b2, b3, b4);
	u64 lanes[4];
	_mm256_storeu_si256((__m256i *) lanes, total);
	return lanes[0] + lanes[1] + lanes[2] + lanes[3];
}

__attribute__((noinline)) static void prep_byte56_224(const char *buf, const int W, const int H, const int stride)
{
	clear_orig_if_dirty(4, 6);
	g_dirty_w = (size_t) (W + 16);
	g_dirty_d = (size_t) (((H + W) >> 1) + 16);

	{
		const __m256i z = _mm256_setzero_si256();
		for (int q = 0; q < 4; q++)
		{
			_mm256_storeu_si256((__m256i *) &S_ROW224[q][H], z);
			_mm256_storeu_si256((__m256i *) &S_ROW224[q][H + 4], z);
			_mm256_storeu_si256((__m256i *) &S_ROW224[q][H + 8], z);
		}
	}

	const size_t st = (size_t) stride;
	for (int r = 0; r < H; r++)
	{
		u64 w[4];
		decode_row_224(buf + (size_t) r * st, W, &w[0], &w[1], &w[2], &w[3]);
		S_ROW224[0][r] = w[0] & MASK56;
		S_ROW224[1][r] = ((w[0] >> 56) | (w[1] << 8)) & MASK56;
		S_ROW224[2][r] = ((w[1] >> 48) | (w[2] << 16)) & MASK56;
		S_ROW224[3][r] = ((w[2] >> 40) | (w[3] << 24)) & MASK56;

		const int rq = r >> 6;
		const u64 rbit = 1ULL << (r & 63);
		const int rw_base = r + (W - 1);
		u64 *__restrict crev_rq = g_crev_orig[rq];
		for (int q = 0; q < 4; q++)
		{
			const int c_off = q << 6;
			for (u64 b = w[q]; b; b = BLSR64(b))
			{
				const int c = c_off + (int) TZ64(b);
				crev_rq[W - 1 - c] |= rbit;
				const int K = rw_base - c;
				const int h = K >> 1;
				const int bit = (rw_base + c) >> 1;
				g_dshear_orig[K & 1][bit >> 6][h] |= 1ULL << (bit & 63);
			}
		}
	}

	const int w_vecs = (W + 11) & ~3;
	const int max_Br = (H - 1) >> 3;
	for (int i = 0; i < w_vecs; i += 4)
	{
		__m256i a0 = _mm256_load_si256((const __m256i *) &g_crev_orig[0][i]);
		__m256i a1 = _mm256_load_si256((const __m256i *) &g_crev_orig[1][i]);
		__m256i a2 = _mm256_load_si256((const __m256i *) &g_crev_orig[2][i]);
		__m256i a3 = _mm256_load_si256((const __m256i *) &g_crev_orig[3][i]);
		_mm256_store_si256((__m256i *) &S_CREV_B224[0][i], a0);
		for (int B = 1; B <= max_Br; B++)
		{
			a0 = _mm256_or_si256(_mm256_srli_epi64(a0, 8), _mm256_slli_epi64(a1, 56));
			a1 = _mm256_or_si256(_mm256_srli_epi64(a1, 8), _mm256_slli_epi64(a2, 56));
			a2 = _mm256_or_si256(_mm256_srli_epi64(a2, 8), _mm256_slli_epi64(a3, 56));
			a3 = _mm256_srli_epi64(a3, 8);
			_mm256_store_si256((__m256i *) &S_CREV_B224[B][i], a0);
		}
	}

	{
		const int last_rq = (H - 1) >> 6;
		const __m256i vmask_last = _mm256_set1_epi64x((long long) ~(1ULL << ((H - 1) & 63)));
		for (int i = 0; i < w_vecs; i += 4)
		{
			const __m256i v = _mm256_load_si256((const __m256i *) &g_crev_orig[last_rq][i]);
			_mm256_store_si256((__m256i *) &g_crev_orig[last_rq][i], _mm256_and_si256(v, vmask_last));
		}
	}

	const int d_vecs = (((H + W) >> 1) + 11) & ~3;
	const int min_Bd = ((W + 1) >> 1) >> 3;
	const int max_Bd = ((H + 2 * W - 2) >> 1) >> 3;
	const int qd0 = min_Bd >> 3;
	const int sd0 = (min_Bd & 7) << 3;
	for (int p = 0; p < 2; p++)
	{
		for (int i = 0; i < d_vecs; i += 4)
		{
			__m256i a0, a1, a2, a3;
			if (sd0 == 0)
			{
				a0 = _mm256_load_si256((const __m256i *) &g_dshear_orig[p][qd0 + 0][i]);
				a1 = _mm256_load_si256((const __m256i *) &g_dshear_orig[p][qd0 + 1][i]);
				a2 = _mm256_load_si256((const __m256i *) &g_dshear_orig[p][qd0 + 2][i]);
				a3 = _mm256_load_si256((const __m256i *) &g_dshear_orig[p][qd0 + 3][i]);
			}
			else
			{
				const __m128i vs = _mm_cvtsi32_si128(sd0);
				const __m128i vt = _mm_cvtsi32_si128(64 - sd0);
				a0 = load_ushift(g_dshear_orig[p][qd0 + 0], g_dshear_orig[p][qd0 + 1], i, vs, vt);
				a1 = load_ushift(g_dshear_orig[p][qd0 + 1], g_dshear_orig[p][qd0 + 2], i, vs, vt);
				a2 = load_ushift(g_dshear_orig[p][qd0 + 2], g_dshear_orig[p][qd0 + 3], i, vs, vt);
				a3 = load_ushift(g_dshear_orig[p][qd0 + 3], g_dshear_orig[p][qd0 + 4], i, vs, vt);
			}
			_mm256_store_si256((__m256i *) &S_DSHEAR_B224[p][min_Bd][i], a0);
			for (int B = min_Bd + 1; B <= max_Bd; B++)
			{
				a0 = _mm256_or_si256(_mm256_srli_epi64(a0, 8), _mm256_slli_epi64(a1, 56));
				a1 = _mm256_or_si256(_mm256_srli_epi64(a1, 8), _mm256_slli_epi64(a2, 56));
				a2 = _mm256_or_si256(_mm256_srli_epi64(a2, 8), _mm256_slli_epi64(a3, 56));
				a3 = _mm256_srli_epi64(a3, 8);
				_mm256_store_si256((__m256i *) &S_DSHEAR_B224[p][B][i], a0);
			}
		}
	}
}

__attribute__((noinline)) static u64 count_byte56_224(const int W, const int H)
{
	__m256i total = _mm256_setzero_si256();
	__m256i b0 = _mm256_setzero_si256();
	__m256i b1 = _mm256_setzero_si256();
	__m256i b2 = _mm256_setzero_si256();
	__m256i b3 = _mm256_setzero_si256();
	__m256i b4 = _mm256_setzero_si256();
	int vec_cnt = 0;

	const int h_vecs = (H + 3) & ~3;
	const __m256i vmask56 = _mm256_set1_epi64x((long long) MASK56);

	for (int c1 = 0; c1 < W - 1; c1++)
	{
		const int rem_w = W - 1 - c1;
		if (rem_w >= 168)
		{
			for (int r = 0; r < h_vecs; r += 4)
			{
				const __m256i a0 = _mm256_load_si256((const __m256i *) &S_ROW224[0][r]);
				const __m256i a1 = _mm256_load_si256((const __m256i *) &S_ROW224[1][r]);
				const __m256i a2 = _mm256_load_si256((const __m256i *) &S_ROW224[2][r]);
				const __m256i a3 = _mm256_load_si256((const __m256i *) &S_ROW224[3][r]);
				_mm256_store_si256((__m256i *) &S_ROW224[0][r],
									_mm256_and_si256(
										_mm256_or_si256(_mm256_srli_epi64(a0, 1), _mm256_slli_epi64(a1, 55)), vmask56));
				_mm256_store_si256((__m256i *) &S_ROW224[1][r],
									_mm256_and_si256(
										_mm256_or_si256(_mm256_srli_epi64(a1, 1), _mm256_slli_epi64(a2, 55)), vmask56));
				_mm256_store_si256((__m256i *) &S_ROW224[2][r],
									_mm256_and_si256(
										_mm256_or_si256(_mm256_srli_epi64(a2, 1), _mm256_slli_epi64(a3, 55)), vmask56));
				_mm256_store_si256((__m256i *) &S_ROW224[3][r], _mm256_srli_epi64(a3, 1));
			}
		}
		else if (rem_w >= 112)
		{
			for (int r = 0; r < h_vecs; r += 4)
			{
				const __m256i a0 = _mm256_load_si256((const __m256i *) &S_ROW224[0][r]);
				const __m256i a1 = _mm256_load_si256((const __m256i *) &S_ROW224[1][r]);
				const __m256i a2 = _mm256_load_si256((const __m256i *) &S_ROW224[2][r]);
				_mm256_store_si256((__m256i *) &S_ROW224[0][r],
									_mm256_and_si256(
										_mm256_or_si256(_mm256_srli_epi64(a0, 1), _mm256_slli_epi64(a1, 55)), vmask56));
				_mm256_store_si256((__m256i *) &S_ROW224[1][r],
									_mm256_and_si256(
										_mm256_or_si256(_mm256_srli_epi64(a1, 1), _mm256_slli_epi64(a2, 55)), vmask56));
				_mm256_store_si256((__m256i *) &S_ROW224[2][r], _mm256_srli_epi64(a2, 1));
			}
		}
		else if (rem_w >= 56)
		{
			for (int r = 0; r < h_vecs; r += 4)
			{
				const __m256i a0 = _mm256_load_si256((const __m256i *) &S_ROW224[0][r]);
				const __m256i a1 = _mm256_load_si256((const __m256i *) &S_ROW224[1][r]);
				_mm256_store_si256((__m256i *) &S_ROW224[0][r],
									_mm256_and_si256(
										_mm256_or_si256(_mm256_srli_epi64(a0, 1), _mm256_slli_epi64(a1, 55)), vmask56));
				_mm256_store_si256((__m256i *) &S_ROW224[1][r], _mm256_srli_epi64(a1, 1));
			}
		}
		else
		{
			for (int r = 0; r < h_vecs; r += 4)
			{
				const __m256i a0 = _mm256_load_si256((const __m256i *) &S_ROW224[0][r]);
				_mm256_store_si256((__m256i *) &S_ROW224[0][r], _mm256_srli_epi64(a0, 1));
			}
		}

		for (int rq_blk = 0; rq_blk < 4; rq_blk++)
		{
			const int r_off = rq_blk << 6;
			for (u64 cb = g_crev_orig[rq_blk][rem_w]; cb; cb = BLSR64(cb))
			{
				const int r1 = r_off + (int) TZ64(cb);
				const ptrdiff_t max_dy = (ptrdiff_t) (c1 < (H - 2 - r1) ? c1 : (H - 2 - r1));

				const int r1p1 = r1 + 1;
				const int Br0 = r1p1 >> 3;
				const __m128i vs_r = _mm_cvtsi32_si128(r1p1 & 7);

				const int k0 = r1 + rem_w;
				const int d_base = k0 >> 1;
				const int sh_d = c1 + 1 + d_base;
				const int Bd0 = sh_d >> 3;
				const __m128i vs_d = _mm_cvtsi32_si128(sh_d & 7);

				u64 (*const dtab)[STRIDE_248] = S_DSHEAR_B224[k0 & 1];
				const u64 *r_p0 = &S_ROW224[0][r1];
				const u64 *c_p0 = &S_CREV_B224[Br0][rem_w];
				const u64 *d_p0 = &dtab[Bd0][d_base];

				ptrdiff_t dy = 0;

				if (rem_w > 168)
				{
					const ptrdiff_t lim4 = (ptrdiff_t) ((H - 170 - r1) < (int) max_dy ? (H - 170 - r1) : (int) max_dy);
					for (; dy <= lim4; dy += 4)
					{
						FLUSH_B4();
						const __m256i h0 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p0 + dy)),
															_mm256_and_si256(
																_mm256_srl_epi64(
																	_mm256_loadu_si256((const __m256i *) (c_p0 + dy)),
																	vs_r),
																_mm256_srl_epi64(
																	_mm256_loadu_si256((const __m256i *) (d_p0 + dy)),
																	vs_d)));
						const __m256i h1 = _mm256_and_si256(
							_mm256_loadu_si256((const __m256i *) (&S_ROW224[1][r1] + dy)),
							_mm256_and_si256(
								_mm256_srl_epi64(
									_mm256_loadu_si256((const __m256i *) (&S_CREV_B224[Br0 + 7][rem_w] + dy)), vs_r),
								_mm256_srl_epi64(_mm256_loadu_si256((const __m256i *) (&dtab[Bd0 + 7][d_base] + dy)),
												vs_d)));
						const __m256i h2 = _mm256_and_si256(
							_mm256_loadu_si256((const __m256i *) (&S_ROW224[2][r1] + dy)),
							_mm256_and_si256(
								_mm256_srl_epi64(
									_mm256_loadu_si256((const __m256i *) (&S_CREV_B224[Br0 + 14][rem_w] + dy)), vs_r),
								_mm256_srl_epi64(_mm256_loadu_si256((const __m256i *) (&dtab[Bd0 + 14][d_base] + dy)),
												vs_d)));
						const __m256i h3 = _mm256_and_si256(
							_mm256_loadu_si256((const __m256i *) (&S_ROW224[3][r1] + dy)),
							_mm256_and_si256(
								_mm256_srl_epi64(
									_mm256_loadu_si256((const __m256i *) (&S_CREV_B224[Br0 + 21][rem_w] + dy)), vs_r),
								_mm256_srl_epi64(_mm256_loadu_si256((const __m256i *) (&dtab[Bd0 + 21][d_base] + dy)),
												vs_d)));
						ADD2_FAST(h0, h1);
						ADD2_FAST(h2, h3);
						vec_cnt += 4;
					}
				}

				if (rem_w > 112)
				{
					const ptrdiff_t lim3 = (ptrdiff_t) ((H - 114 - r1) < (int) max_dy ? (H - 114 - r1) : (int) max_dy);
					if (dy <= lim3)
					{
						FLUSH_B4();
						const u64 *r_p1 = &S_ROW224[1][r1], *r_p2 = &S_ROW224[2][r1];
						const u64 *c_p1 = &S_CREV_B224[Br0 + 7][rem_w], *c_p2 = &S_CREV_B224[Br0 + 14][rem_w];
						const u64 *d_p1 = &dtab[Bd0 + 7][d_base], *d_p2 = &dtab[Bd0 + 14][d_base];
						for (; dy <= lim3; dy += 4)
						{
							const __m256i h0 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p0 + dy)),
																_mm256_and_si256(
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (c_p0 + dy)), vs_r),
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (d_p0 + dy)), vs_d)));
							const __m256i h1 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p1 + dy)),
																_mm256_and_si256(
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (c_p1 + dy)), vs_r),
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (d_p1 + dy)), vs_d)));
							const __m256i h2 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p2 + dy)),
																_mm256_and_si256(
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (c_p2 + dy)), vs_r),
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (d_p2 + dy)), vs_d)));
							ADD2_FAST(h0, h1);
							ADD1_FAST(h2);
							vec_cnt += 3;
							if (vec_cnt >= 14)
							{
								FLUSH_B4();
							}
						}
					}
				}

				if (rem_w > 56)
				{
					const ptrdiff_t lim2 = (ptrdiff_t) ((H - 58 - r1) < (int) max_dy ? (H - 58 - r1) : (int) max_dy);
					if (dy <= lim2)
					{
						FLUSH_B4();
						const u64 *r_p1 = &S_ROW224[1][r1];
						const u64 *c_p1 = &S_CREV_B224[Br0 + 7][rem_w];
						const u64 *d_p1 = &dtab[Bd0 + 7][d_base];
						while (dy <= lim2)
						{
							const ptrdiff_t sub_end = (dy + 28 < lim2) ? (dy + 28) : lim2;
							for (; dy <= sub_end; dy += 4)
							{
								const __m256i h0 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p0 + dy)),
																	_mm256_and_si256(
																		_mm256_srl_epi64(
																			_mm256_loadu_si256(
																				(const __m256i *) (c_p0 + dy)), vs_r),
																		_mm256_srl_epi64(
																			_mm256_loadu_si256(
																				(const __m256i *) (d_p0 + dy)), vs_d)));
								const __m256i h1 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p1 + dy)),
																	_mm256_and_si256(
																		_mm256_srl_epi64(
																			_mm256_loadu_si256(
																				(const __m256i *) (c_p1 + dy)), vs_r),
																		_mm256_srl_epi64(
																			_mm256_loadu_si256(
																				(const __m256i *) (d_p1 + dy)), vs_d)));
								ADD2_FAST(h0, h1);
							}
							FLUSH_B4();
						}
					}
				}

				if (dy <= max_dy)
				{
					const int n1 = (int) (((max_dy - dy) >> 3) + 1) * 2;
					if (vec_cnt + n1 <= 16)
					{
						for (; dy <= max_dy; dy += 8)
						{
							const __m256i h0 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p0 + dy)),
																_mm256_and_si256(
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (c_p0 + dy)), vs_r),
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (d_p0 + dy)), vs_d)));
							const __m256i h1 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p0 + dy + 4)),
																_mm256_and_si256(
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (c_p0 + dy + 4)), vs_r),
																	_mm256_srl_epi64(
																		_mm256_loadu_si256(
																			(const __m256i *) (d_p0 + dy + 4)), vs_d)));
							ADD2_FAST(h0, h1);
						}
						vec_cnt += n1;
					}
					else
					{
						FLUSH_B4();
						while (dy <= max_dy)
						{
							const ptrdiff_t sub_end = (dy + 56 < max_dy) ? (dy + 56) : max_dy;
							for (; dy <= sub_end; dy += 8)
							{
								const __m256i h0 = _mm256_and_si256(_mm256_loadu_si256((const __m256i *) (r_p0 + dy)),
																	_mm256_and_si256(
																		_mm256_srl_epi64(
																			_mm256_loadu_si256(
																				(const __m256i *) (c_p0 + dy)), vs_r),
																		_mm256_srl_epi64(
																			_mm256_loadu_si256(
																				(const __m256i *) (d_p0 + dy)), vs_d)));
								const __m256i h1 = _mm256_and_si256(
									_mm256_loadu_si256((const __m256i *) (r_p0 + dy + 4)),
									_mm256_and_si256(
										_mm256_srl_epi64(_mm256_loadu_si256((const __m256i *) (c_p0 + dy + 4)), vs_r),
										_mm256_srl_epi64(_mm256_loadu_si256((const __m256i *) (d_p0 + dy + 4)), vs_d)));
								ADD2_FAST(h0, h1);
							}
							FLUSH_B4();
						}
					}
				}
			}
		}
	}

	REDUCE_CSA5(total, b0, b1, b2, b3, b4);
	u64 lanes[4];
	_mm256_storeu_si256((__m256i *) lanes, total);
	return lanes[0] + lanes[1] + lanes[2] + lanes[3];
}

#undef REDUCE_CSA5
#undef FLUSH_B4
#undef ADD2_FAST
#undef ADD1_FAST
#undef CSA256
#endif /* __AVX2__ */

/* ---- portable scalar byte-56 sheared-diagonal bitboard (when compiled without AVX2) ---- */

#if !defined(__AVX2__)
__attribute__((noinline)) static u64 solve_scalar_224(const char *buf, const int W, const int H, const int stride)
{
	clear_orig_if_dirty(4, 6);
	g_dirty_w = (size_t) (W + 16);
	g_dirty_d = (size_t) (((H + W) >> 1) + 16);

	for (int q = 0; q < 4; q++)
	{
		memset(&S_ROW_SCALAR[q][H], 0, 12 * sizeof(u64));
	}

	const size_t st = (size_t) stride;
	for (int r = 0; r < H; r++)
	{
		u64 w[4];
		decode_row_224(buf + (size_t) r * st, W, &w[0], &w[1], &w[2], &w[3]);
		S_ROW_SCALAR[0][r] = w[0] & MASK56;
		S_ROW_SCALAR[1][r] = ((w[0] >> 56) | (w[1] << 8)) & MASK56;
		S_ROW_SCALAR[2][r] = ((w[1] >> 48) | (w[2] << 16)) & MASK56;
		S_ROW_SCALAR[3][r] = ((w[2] >> 40) | (w[3] << 24)) & MASK56;

		const int rq = r >> 6;
		const u64 rbit = 1ULL << (r & 63);
		const int rw_base = r + (W - 1);
		u64 *__restrict crev_rq = g_crev_orig[rq];
		for (int q = 0; q < 4; q++)
		{
			const int c_off = q << 6;
			for (u64 b = w[q]; b; b = BLSR64(b))
			{
				const int c = c_off + (int) TZ64(b);
				crev_rq[W - 1 - c] |= rbit;
				const int K = rw_base - c;
				const int h = K >> 1;
				const int bit = (rw_base + c) >> 1;
				g_dshear_orig[K & 1][bit >> 6][h] |= 1ULL << (bit & 63);
			}
		}
	}

	const int max_Br = (H - 1) >> 3;
	for (int i = 0; i < W + 8; i++)
	{
		u64 a0 = g_crev_orig[0][i], a1 = g_crev_orig[1][i], a2 = g_crev_orig[2][i], a3 = g_crev_orig[3][i];
		S_CREV_BSC[0][i] = a0;
		for (int B = 1; B <= max_Br; B++)
		{
			a0 = (a0 >> 8) | (a1 << 56);
			a1 = (a1 >> 8) | (a2 << 56);
			a2 = (a2 >> 8) | (a3 << 56);
			a3 >>= 8;
			S_CREV_BSC[B][i] = a0;
		}
	}

	const int d_len = ((H + W) >> 1) + 8;
	const int min_Bd = ((W + 1) >> 1) >> 3;
	const int max_Bd = ((H + 2 * W - 2) >> 1) >> 3;
	const int qd0 = min_Bd >> 3;
	const int sd0 = (min_Bd & 7) << 3;
	for (int p = 0; p < 2; p++)
	{
		for (int i = 0; i < d_len; i++)
		{
			u64 a0, a1, a2, a3;
			if (sd0 == 0)
			{
				a0 = g_dshear_orig[p][qd0 + 0][i];
				a1 = g_dshear_orig[p][qd0 + 1][i];
				a2 = g_dshear_orig[p][qd0 + 2][i];
				a3 = g_dshear_orig[p][qd0 + 3][i];
			}
			else
			{
				a0 = (g_dshear_orig[p][qd0 + 0][i] >> sd0) | (g_dshear_orig[p][qd0 + 1][i] << (64 - sd0));
				a1 = (g_dshear_orig[p][qd0 + 1][i] >> sd0) | (g_dshear_orig[p][qd0 + 2][i] << (64 - sd0));
				a2 = (g_dshear_orig[p][qd0 + 2][i] >> sd0) | (g_dshear_orig[p][qd0 + 3][i] << (64 - sd0));
				a3 = (g_dshear_orig[p][qd0 + 3][i] >> sd0) | (g_dshear_orig[p][qd0 + 4][i] << (64 - sd0));
			}
			S_DSHEAR_BSC[p][min_Bd][i] = a0;
			for (int B = min_Bd + 1; B <= max_Bd; B++)
			{
				a0 = (a0 >> 8) | (a1 << 56);
				a1 = (a1 >> 8) | (a2 << 56);
				a2 = (a2 >> 8) | (a3 << 56);
				a3 >>= 8;
				S_DSHEAR_BSC[p][B][i] = a0;
			}
		}
	}

	u64 ans = 0;
	const int rq_blocks = (H + 63) >> 6;
	for (int c1 = 0; c1 < W - 1; c1++)
	{
		const int rem_w = W - 1 - c1;
		for (int r = 0; r < H; r++)
		{
			S_ROW_SCALAR[0][r] = ((S_ROW_SCALAR[0][r] >> 1) | (S_ROW_SCALAR[1][r] << 55)) & MASK56;
			if (rem_w >= 56)
			{
				S_ROW_SCALAR[1][r] = ((S_ROW_SCALAR[1][r] >> 1) | (S_ROW_SCALAR[2][r] << 55)) & MASK56;
			}
			if (rem_w >= 112)
			{
				S_ROW_SCALAR[2][r] = ((S_ROW_SCALAR[2][r] >> 1) | (S_ROW_SCALAR[3][r] << 55)) & MASK56;
			}
			if (rem_w >= 168)
			{
				S_ROW_SCALAR[3][r] >>= 1;
			}
		}

		for (int rq_blk = 0; rq_blk < rq_blocks; rq_blk++)
		{
			const int r_off = rq_blk << 6;
			for (u64 cb = g_crev_orig[rq_blk][rem_w]; cb; cb = BLSR64(cb))
			{
				const int r1 = r_off + (int) TZ64(cb);
				if (r1 >= H - 1)
				{
					break;
				}
				const int max_dy = c1 < (H - 2 - r1) ? c1 : (H - 2 - r1);
				const int r1p1 = r1 + 1;
				const int Br0 = r1p1 >> 3;
				const int sr = r1p1 & 7;
				const int k0 = r1 + rem_w;
				const int d_base = k0 >> 1;
				const int sh_d = c1 + 1 + d_base;
				const int Bd0 = sh_d >> 3;
				const int sd = sh_d & 7;
				u64 (*const dtab)[STRIDE_248] = S_DSHEAR_BSC[k0 & 1];

				for (int q = 0; q < 4; q++)
				{
					const int bit_off = q * 56;
					if (rem_w <= bit_off)
					{
						break;
					}
					const int lim = (H - 2 - bit_off - r1) < max_dy ? (H - 2 - bit_off - r1) : max_dy;
					const u64 *r_p = &S_ROW_SCALAR[q][r1];
					const u64 *c_p = &S_CREV_BSC[Br0 + 7 * q][rem_w];
					const u64 *d_p = &dtab[Bd0 + 7 * q][d_base];
					for (int dy = 0; dy <= lim; dy++)
					{
						const u64 m = r_p[dy] & (c_p[dy] >> sr) & (d_p[dy] >> sd);
						ans += (u64) __builtin_popcountll(m);
					}
				}
			}
		}
	}
	return ans;
}
#endif /* !__AVX2__ */

/* cold fallback: arbitrary dimensions up to 2048 x 2048  */

static u64 g_gen_grid[GEN_MAX_DIM][GEN_WORDS + 1];

__attribute__((noinline)) static u64 solve_generic(const char *buf, const int W, const int H, const int stride)
{
	if (W > GEN_MAX_DIM || H > GEN_MAX_DIM)
	{
		return 0;
	}
	const int words = (W + 63) >> 6;
	const size_t st = (size_t) stride;
	for (int r = 0; r < H; r++)
	{
		memset(g_gen_grid[r], 0, (size_t) (words + 1) * sizeof(u64));
		const char *row = buf + (size_t) r * st;
		for (int c = 0; c < W; c++)
		{
			g_gen_grid[r][c >> 6] |= (u64) (row[c] == '#') << (c & 63);
		}
	}

	u64 ans = 0;
	for (int r1 = 0; r1 < H - 1; r1++)
	{
		for (int w1 = 0; w1 < words; w1++)
		{
			for (u64 b1 = g_gen_grid[r1][w1]; b1; b1 = BLSR64(b1))
			{
				const int c1 = (w1 << 6) + (int) TZ64(b1);
				if (c1 >= W - 1)
				{
					break;
				}
				const int r2_max = (r1 + c1) < (H - 2) ? (r1 + c1) : (H - 2);
				for (int r2 = r1; r2 <= r2_max; r2++)
				{
					const int dy = r2 - r1;
					const int c3 = c1 - dy;
					const int c2_max = (c1 + (H - 1 - r2)) < (W - 1) ? (c1 + (H - 1 - r2)) : (W - 1);
					int w2 = (c1 + 1) >> 6;
					const int w2_max = c2_max >> 6;
					if (w2 > w2_max)
					{
						continue;
					}
					u64 mask = g_gen_grid[r2][w2] & (~0ULL << ((c1 + 1) & 63));
					for (;;)
					{
						if (w2 == w2_max && (c2_max & 63) != 63)
						{
							mask &= (1ULL << ((c2_max & 63) + 1)) - 1ULL;
						}
						for (; mask; mask = BLSR64(mask))
						{
							const int c2 = (w2 << 6) + (int) TZ64(mask);
							const int dx = c2 - c1;
							const int r3 = r1 + dx;
							if ((g_gen_grid[r3][c3 >> 6] >> (c3 & 63)) & 1ULL)
							{
								const int r4 = r2 + dx;
								const int c4 = c2 - dy;
								ans += (g_gen_grid[r4][c4 >> 6] >> (c4 & 63)) & 1ULL;
							}
						}
						if (w2 == w2_max)
						{
							break;
						}
						w2++;
						mask = g_gen_grid[r2][w2];
					}
				}
			}
		}
	}
	return ans;
}

static u64 solve(const char *buf, const size_t len)
{
	int W, H, stride;
	if (!parse_dims(&buf, len, &W, &H, &stride))
	{
		return 0;
	}
	if (W > 224 || H > 224)
	{
		return solve_generic(buf, W, H, stride);
	}
#if defined(__AVX2__)
	if (W <= 56 && H <= 56)
	{
		prep_byte56_168(buf, W, H, stride);
		return count_byte56_56(W, H);
	}
	if (W <= 168 && H <= 168)
	{
		prep_byte56_168(buf, W, H, stride);
		return count_byte56_168(W, H);
	}
	prep_byte56_224(buf, W, H, stride);
	return count_byte56_224(W, H);
#else
	return solve_scalar_224(buf, W, H, stride);
#endif
}

/* io stuff / file /  raw input & write(2) output */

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
		const ssize_t chunk = read(fd, g_buf + got, (size_t) (BUFFER_SIZE - got));
		if (chunk <= 0)
		{
			break;
		}
		got += (long) chunk;
		if (chunk < 65536 || got == BUFFER_SIZE)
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
				"input.txt", "../input.txt", "../../input.txt", "2026/DAY03/input.txt"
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
	const ssize_t written = write(1, cursor, (size_t) (out + sizeof(out) - cursor));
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
				const double ns = bench_batch((size_t) length, 500, &checksum);
				if (ns < best_ns)
				{
					best_ns = ns;
				}
			}
		}
#if defined(__AVX2__)
	u64 best_tsc = ~0ULL;
	for (int i = 0; i < 2000; i++)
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
	fprintf(stderr, "%.1f ns/solve (%llu)\n", best_ns, (unsigned long long) checksum);
#endif
	}
#endif
	print(solve(g_buf, (size_t) length));
	return 0;
}
