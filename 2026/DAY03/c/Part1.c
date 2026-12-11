/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 3 Part 1
 * axis-aligned squares with trees at all four corners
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
 *   141 x 141 grid (19,881 cells, 20,021 B, final LF absent, stride S = 142 B)
 *   M = 1,186 trees ('#'), density p = 0.0597; row weight 0..25 (mean 8.41)
 *   main-diagonal weight 0..15 (mean 4.22)
 *   Entire file + tables (~25 KiB) stay in L1
 *
 *  1.	Diagonal-row bitboard wavefront:O(M * ceil(W/64) + p^3 N^3) instead of O(N^3 / w).
 *		Opposite corners (r1, c1) and (r2, c2) of a rectilinear square of side d >= 1
 *		lie on the same main diagonal: r2 - c2 = r1 - c1 <=> c2 - c1 = r2 - r1 = d > 0.
 *		Sweep rows bottom-up (r = H - 1 down to 0), while maintaining per-diagonal column
 *		bitboards D[base + c] with base = (H - 1) - r. Because no two cells in the same row
 *		share a diagonal, every bit c2 already present in D[base + c1] was inserted at some
 *		r2 > r, so c2 > c1 holds automatically with no mask and no bounds checks (even on
 *		rectangular H != W grids). Intersecting D[base + c1] & R[r] tests all c2 > c1 in
 *		1..3 bitwise ANDs, collapsing 4079 in-bounds top-edge pairs to 487 3-corner right
 *		triangles (~1/3 p^3 N^3 random + 270 planted squares) before touching a 4th corner,
 *
 *  2.	Single-pass SIMD-to-scalar overlap & branch-free ASCII bit-0 probe
 *		Each row's 141-bit mask (w0, w1, w2) is extracted in place (5x vpcmpeqb + vpmovmskb
 *		on AVX2, 3x vpcmpb -> k-mask on AVX-512) and kept in GPRs, so the vector loads/compares
 *		of row r overlap in the ROB with the blsr/tzcnt wavefront of row r + 1. On input.txt,
 *		w2 (cols 128..140) is zero on ~60% of rows, skipping strip-2 loads outright.
 *		Inside the grid every byte is '#' (0x23, bit 0 = 1) or '.' (0x2E, bit 0 = 0), so
 *		each surviving 4th corner (r + c2 - c1, c1) is resolved directly from the raw buffer
 *		via buf[...] & 1. Front-padding the static buffer lets q = p + c1 * (1 - S) absorb
 *		the diagonal offset once per hit word, leaving q[tzcnt(x) * S] & 1 (8 instructions,
 *		no sign-extension, no bounds branch) in the inner hit loop
 *
 *  3.	Dense regime & measured-and-rejected variants.
 *		An O(1) two-row density gate (p > 0.25, empirical crossover ~0.20) routes dense
 *		inputs (such as all-'#' grids where 3-corner triangles grow as C(N, 3)) to a
 *		branch-free 4-rows-per-ymm bitboard kernel backed by a 4-bit Harley-Seal carry-save
 *		adder (pshufb + vpsadbw once per 16 vectors), holding 100%-dense 141 x 141 (924,490
 *		squares) at ~14.7 us,
 *		Measured and rejected: padded column bitboards C[c] + 128-bit shrd + popcnt (+148%),
 *		simdjson 4-slot unconditional bit flattening + deferred hit queues (+168%, memory
 *		round-trips outweigh Poisson loop-exit mispredicts), strip-decoupled 3-pass (+15%,
 *		loses ROB overlap between AVX2 scan and scalar wavefront), u16 strip-2 + cold
 *		__builtin_expect outlining (+12% on GCC from 6-byte near jumps)
 *
 *  4.	Process floor: static aligned .bss storage (first call skips D zeroing; dirty high-water
 *		marks keep solve() re-entrant for BENCH), single short-terminated read(), write() out
 *
 * Measured on Xeon E5-26xx v3 @ 2.30 GHz, Haswell, steady state, i/o excluded:
 *   bare AVX2 byte-scan floor :   844 tsc  ;; 0.37 us
 *   solve(input.txt), Clang 18: 7,117 tsc  ;; 3.30 us, ~0.355 cycles/byte
 *   solve(input.txt), GCC 13  : 7,482 tsc  ;; 3.42 us, ~0.374 cycles/byte
 *
 * NOTE: fast paths cover W <= 192, H <= 512; generic bitboard fallback covers up to 2048 x 2048
 *       within a 1 MiB input buffer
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

#define PAD_FRONT 131072
#define BUFFER_SIZE (1 << 20)
#define MAX_FAST_H 512
#define DIAG_CAP 1280
#define GEN_MAX_DIM 2048
#define GEN_WORDS (GEN_MAX_DIM >> 6)

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

/* Untouched front-pad pages stay unmapped in physical RAM; g_buf = g_storage +
 * PAD_FRONT */
static char g_storage[PAD_FRONT + BUFFER_SIZE + 256]
__attribute__((aligned(64)));
#define g_buf (g_storage + PAD_FRONT)

static u64 D0[DIAG_CAP] __attribute__((aligned(64)));
static u64 D1[DIAG_CAP] __attribute__((aligned(64)));
static u64 D2[DIAG_CAP] __attribute__((aligned(64)));

#if defined(__AVX2__)
static u64 RW0[MAX_FAST_H * 2] __attribute__((aligned(64)));
static u64 RW1[MAX_FAST_H * 2] __attribute__((aligned(64)));
static u64 RW2[MAX_FAST_H * 2] __attribute__((aligned(64)));
#endif

static size_t g_dirty0;
static size_t g_dirty1;
static size_t g_dirty2;

#if defined(__BMI__)
#define TZ64(x) ((u64)_tzcnt_u64(x))
#define BLSR64(x) _blsr_u64(x)
#define BLSI64(x) _blsi_u64(x)
#define TZ32(x) ((u32)_tzcnt_u32(x))
#define BLSR32(x) _blsr_u32(x)
#define BLSI32(x) _blsi_u32(x)
#else
#define TZ64(x) ((u64)__builtin_ctzll(x))
#define BLSR64(x) ((x) & ((x) - 1ULL))
#define BLSI64(x) ((x) & -(x))
#define TZ32(x) ((u32)__builtin_ctz(x))
#define BLSR32(x) ((x) & ((x) - 1u))
#define BLSI32(x) ((x) & -(x))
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

static inline void clear_diags_if_dirty(void)
{
	if (g_dirty0)
	{
		zero_u64_aligned(D0, g_dirty0);
	}
	if (g_dirty1)
	{
		zero_u64_aligned(D1 + 64, g_dirty1);
	}
	if (g_dirty2)
	{
		zero_u64_aligned(D2 + 128, g_dirty2);
	}
}

static inline int parse_dims(const char **inout_buf, size_t len, int *out_w,
							int *out_h, int *out_stride)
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
		const u32 m = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(
			_mm256_loadu_si256((const __m256i *) (buf + off)), vnl));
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

/* row bitmask extractors ; AVX-512 / AVX2 / scalar */

static inline u64 row_mask_64(const char *p, const int w, const u64 tail_mask)
{
#if defined(__AVX512BW__) && defined(__AVX512F__)
	const __mmask64 k = (w == 64) ? ~0ULL : ((1ULL << w) - 1ULL);
	(void) tail_mask;
	return (u64) _mm512_mask_cmpeq_epi8_mask(k, _mm512_maskz_loadu_epi8(k, p),
											_mm512_set1_epi8('#'));
#elif defined(__AVX2__)
	const __m256i vhash = _mm256_set1_epi8('#');
	if (w <= 32)
	{
		const u32 m0 = (u32) _mm256_movemask_epi8(
			_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) p), vhash));
		return (u64) m0 & tail_mask;
	}
	const u32 m0 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 0)), vhash));
	const u32 m1 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 32)), vhash));
	return ((u64) m0 | ((u64) m1 << 32)) & tail_mask;
#else
	u64 m = 0;
	for (int c = 0; c < w; c++)
	{
		m |= (u64) (p[c] == '#') << c;
	}
	(void) tail_mask;
	return m;
#endif
}

static inline void row_mask_128(const char *p, const int w, const u64 tail_mask,
								u64 *w0, u64 *w1)
{
#if defined(__AVX512BW__) && defined(__AVX512F__)
	const __m512i vhash = _mm512_set1_epi8('#');
	*w0 = (u64) _mm512_cmpeq_epi8_mask(_mm512_loadu_si512((const void *) (p + 0)),
										vhash);
	const __mmask64 k1 = (w == 128) ? ~0ULL : ((1ULL << (w - 64)) - 1ULL);
	*w1 = (u64) _mm512_mask_cmpeq_epi8_mask(
		k1, _mm512_maskz_loadu_epi8(k1, p + 64), vhash);
	(void) tail_mask;
#elif defined(__AVX2__)
	const __m256i vhash = _mm256_set1_epi8('#');
	const u32 m0 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 0)), vhash));
	const u32 m1 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 32)), vhash));
	*w0 = (u64) m0 | ((u64) m1 << 32);
	if (w <= 96)
	{
		const u32 m2 = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(
			_mm256_loadu_si256((const __m256i *) (p + 64)), vhash));
		*w1 = (u64) m2 & tail_mask;
	}
	else
	{
		const u32 m2 = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(
			_mm256_loadu_si256((const __m256i *) (p + 64)), vhash));
		const u32 m3 = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(
			_mm256_loadu_si256((const __m256i *) (p + 96)), vhash));
		*w1 = ((u64) m2 | ((u64) m3 << 32)) & tail_mask;
	}
#else
	u64 a = 0, b = 0;
	for (int c = 0; c < 64; c++)
	{
		a |= (u64) (p[c] == '#') << c;
	}
	for (int c = 64; c < w; c++)
	{
		b |= (u64) (p[c] == '#') << (c - 64);
	}
	(void) tail_mask;
	*w0 = a;
	*w1 = b;
#endif
}

/* Branch-free 5-vector extractor for 129 <= W <= 160 (covers 141 x 141 input
 * with zero inner branches) */
static inline void row_mask_160(const char *p, const int w, const u32 tail_mask,
								u64 *w0, u64 *w1, u32 *m4_out)
{
#if defined(__AVX512BW__) && defined(__AVX512F__)
	const __m512i vhash = _mm512_set1_epi8('#');
	*w0 = (u64) _mm512_cmpeq_epi8_mask(_mm512_loadu_si512((const void *) (p + 0)),
										vhash);
	*w1 = (u64) _mm512_cmpeq_epi8_mask(_mm512_loadu_si512((const void *) (p + 64)),
										vhash);
	const __mmask64 k2 = (1ULL << (w - 128)) - 1ULL;
	*m4_out = (u32) _mm512_mask_cmpeq_epi8_mask(
		k2, _mm512_maskz_loadu_epi8(k2, p + 128), vhash);
	(void) tail_mask;
#elif defined(__AVX2__)
	const __m256i vhash = _mm256_set1_epi8('#');
	const u32 m0 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 0)), vhash));
	const u32 m1 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 32)), vhash));
	const u32 m2 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 64)), vhash));
	const u32 m3 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 96)), vhash));
	const u32 m4 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 128)), vhash));
	*w0 = (u64) m0 | ((u64) m1 << 32);
	*w1 = (u64) m2 | ((u64) m3 << 32);
	*m4_out = m4 & tail_mask;
	(void) w;
#else
	u64 a = 0, b = 0;
	u32 c2 = 0;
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
		c2 |= (u32) (p[c] == '#') << (c - 128);
	}
	(void) tail_mask;
	*w0 = a;
	*w1 = b;
	*m4_out = c2;
#endif
}

static inline void row_mask_192(const char *p, const int w, const u64 tail_mask,
								u64 *w0, u64 *w1, u64 *w2)
{
#if defined(__AVX512BW__) && defined(__AVX512F__)
	const __m512i vhash = _mm512_set1_epi8('#');
	*w0 = (u64) _mm512_cmpeq_epi8_mask(_mm512_loadu_si512((const void *) (p + 0)),
										vhash);
	*w1 = (u64) _mm512_cmpeq_epi8_mask(_mm512_loadu_si512((const void *) (p + 64)),
										vhash);
	const __mmask64 k2 = (w == 192) ? ~0ULL : ((1ULL << (w - 128)) - 1ULL);
	*w2 = (u64) _mm512_mask_cmpeq_epi8_mask(
		k2, _mm512_maskz_loadu_epi8(k2, p + 128), vhash);
	(void) tail_mask;
#elif defined(__AVX2__)
	const __m256i vhash = _mm256_set1_epi8('#');
	const u32 m0 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 0)), vhash));
	const u32 m1 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 32)), vhash));
	const u32 m2 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 64)), vhash));
	const u32 m3 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 96)), vhash));
	const u32 m4 = (u32) _mm256_movemask_epi8(
		_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (p + 128)), vhash));
	const u32 m5 =
			(w > 160)
				? (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(
					_mm256_loadu_si256((const __m256i *) (p + 160)), vhash))
				: 0u;
	*w0 = (u64) m0 | ((u64) m1 << 32);
	*w1 = (u64) m2 | ((u64) m3 << 32);
	*w2 = ((u64) m4 | ((u64) m5 << 32)) & tail_mask;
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
	(void) tail_mask;
	*w0 = a;
	*w1 = b;
	*w2 = c2;
#endif
}

/* dense regime (p > 0.25): 4-rows-per-ymm bitboard + 4-bit Harley-Seal CSA */

#if defined(__AVX2__)
static inline __m256i popcnt256(const __m256i v, const __m256i lut,
								const __m256i low_mask)
{
	const __m256i lo = _mm256_and_si256(v, low_mask);
	const __m256i hi = _mm256_and_si256(_mm256_srli_epi16(v, 4), low_mask);
	const __m256i cnt = _mm256_add_epi8(_mm256_shuffle_epi8(lut, lo),
										_mm256_shuffle_epi8(lut, hi));
	return _mm256_sad_epu8(cnt, _mm256_setzero_si256());
}

#define CSA256(h, l, a, b, c)                                                  \
  do {                                                                         \
    const __m256i u_ = _mm256_xor_si256((a), (b));                             \
    (h) = _mm256_or_si256(_mm256_and_si256((a), (b)),                          \
                          _mm256_and_si256(u_, (c)));                          \
    (l) = _mm256_xor_si256(u_, (c));                                           \
  } while (0)

#define ACCUM1(vec)                                                            \
  do {                                                                         \
    const __m256i v_ = (vec);                                                  \
    const __m256i c2_ = _mm256_and_si256(ones, v_);                            \
    ones = _mm256_xor_si256(ones, v_);                                         \
    const __m256i c4_ = _mm256_and_si256(twos, c2_);                           \
    twos = _mm256_xor_si256(twos, c2_);                                        \
    const __m256i c8_ = _mm256_and_si256(fours, c4_);                          \
    fours = _mm256_xor_si256(fours, c4_);                                      \
    const __m256i c16_ = _mm256_and_si256(eights, c8_);                        \
    eights = _mm256_xor_si256(eights, c8_);                                    \
    if (!_mm256_testz_si256(c16_, c16_)) {                                     \
      total = _mm256_add_epi64(                                                \
          total, _mm256_slli_epi64(popcnt256(c16_, lut, low_mask), 4));        \
    }                                                                          \
  } while (0)

#define ACCUM2(va, vb)                                                         \
  do {                                                                         \
    __m256i c2_;                                                               \
    CSA256(c2_, ones, ones, (va), (vb));                                       \
    const __m256i c4_ = _mm256_and_si256(twos, c2_);                           \
    twos = _mm256_xor_si256(twos, c2_);                                        \
    const __m256i c8_ = _mm256_and_si256(fours, c4_);                          \
    fours = _mm256_xor_si256(fours, c4_);                                      \
    const __m256i c16_ = _mm256_and_si256(eights, c8_);                        \
    eights = _mm256_xor_si256(eights, c8_);                                    \
    if (!_mm256_testz_si256(c16_, c16_)) {                                     \
      total = _mm256_add_epi64(                                                \
          total, _mm256_slli_epi64(popcnt256(c16_, lut, low_mask), 4));        \
    }                                                                          \
  } while (0)

static u64 solve_dense_192(const char *buf, const int W, const int H,
							const int stride)
{
	const size_t st = (size_t) stride;
	const int max_d = (H < W ? H : W) - 1;

	memset(RW0 + H, 0, (size_t) (max_d + 8) * sizeof(u64));
	if (W > 64)
	{
		memset(RW1 + H, 0, (size_t) (max_d + 8) * sizeof(u64));
	}
	if (W > 128)
	{
		memset(RW2 + H, 0, (size_t) (max_d + 8) * sizeof(u64));
	}

	if (W <= 64)
	{
		const u64 tm = (W == 64) ? ~0ULL : ((1ULL << W) - 1ULL);
		for (int r = 0; r < H; r++)
		{
			RW0[r] = row_mask_64(buf + (size_t) r * st, W, tm);
		}
	}
	else if (W <= 128)
	{
		const u64 tm = (W == 128) ? ~0ULL : ((1ULL << (W - 64)) - 1ULL);
		for (int r = 0; r < H; r++)
		{
			row_mask_128(buf + (size_t) r * st, W, tm, &RW0[r], &RW1[r]);
		}
	}
	else
	{
		const u64 tm = (W == 192) ? ~0ULL : ((1ULL << (W - 128)) - 1ULL);
		for (int r = 0; r < H; r++)
		{
			row_mask_192(buf + (size_t) r * st, W, tm, &RW0[r], &RW1[r], &RW2[r]);
		}
	}

	const __m256i lut =
			_mm256_setr_epi8(0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4, 0, 1, 1,
							2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4);
	const __m256i low_mask = _mm256_set1_epi8(0x0F);

	__m256i total = _mm256_setzero_si256();
	__m256i ones = _mm256_setzero_si256();
	__m256i twos = _mm256_setzero_si256();
	__m256i fours = _mm256_setzero_si256();
	__m256i eights = _mm256_setzero_si256();

	const int end1 = max_d < 63 ? max_d : 63;
	for (int d = 1; d <= end1; d++)
	{
		const int rows = H - d;
		const __m128i vs = _mm_cvtsi32_si128(d);
		const __m128i vt = _mm_cvtsi32_si128(64 - d);
		if (W <= 64)
		{
			for (int r = 0; r < rows; r += 4)
			{
				const __m256i i0 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW0[r]),
										_mm256_loadu_si256((const __m256i *) &RW0[r + d]));
				ACCUM1(_mm256_and_si256(i0, _mm256_srl_epi64(i0, vs)));
			}
		}
		else if (W <= 128)
		{
			for (int r = 0; r < rows; r += 4)
			{
				const __m256i i0 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW0[r]),
										_mm256_loadu_si256((const __m256i *) &RW0[r + d]));
				const __m256i i1 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW1[r]),
										_mm256_loadu_si256((const __m256i *) &RW1[r + d]));
				const __m256i a =
						_mm256_and_si256(i0, _mm256_or_si256(_mm256_srl_epi64(i0, vs),
															_mm256_sll_epi64(i1, vt)));
				const __m256i b = _mm256_and_si256(i1, _mm256_srl_epi64(i1, vs));
				ACCUM2(a, b);
			}
		}
		else if (128 + d < W)
		{
			for (int r = 0; r < rows; r += 4)
			{
				const __m256i i0 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW0[r]),
										_mm256_loadu_si256((const __m256i *) &RW0[r + d]));
				const __m256i i1 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW1[r]),
										_mm256_loadu_si256((const __m256i *) &RW1[r + d]));
				const __m256i i2 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW2[r]),
										_mm256_loadu_si256((const __m256i *) &RW2[r + d]));
				const __m256i a =
						_mm256_and_si256(i0, _mm256_or_si256(_mm256_srl_epi64(i0, vs),
															_mm256_sll_epi64(i1, vt)));
				const __m256i b =
						_mm256_and_si256(i1, _mm256_or_si256(_mm256_srl_epi64(i1, vs),
															_mm256_sll_epi64(i2, vt)));
				const __m256i c = _mm256_and_si256(i2, _mm256_srl_epi64(i2, vs));
				ACCUM2(a, b);
				ACCUM1(c);
			}
		}
		else
		{
			for (int r = 0; r < rows; r += 4)
			{
				const __m256i i0 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW0[r]),
										_mm256_loadu_si256((const __m256i *) &RW0[r + d]));
				const __m256i i1 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW1[r]),
										_mm256_loadu_si256((const __m256i *) &RW1[r + d]));
				const __m256i i2 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW2[r]),
										_mm256_loadu_si256((const __m256i *) &RW2[r + d]));
				const __m256i a =
						_mm256_and_si256(i0, _mm256_or_si256(_mm256_srl_epi64(i0, vs),
															_mm256_sll_epi64(i1, vt)));
				const __m256i b =
						_mm256_and_si256(i1, _mm256_or_si256(_mm256_srl_epi64(i1, vs),
															_mm256_sll_epi64(i2, vt)));
				ACCUM2(a, b);
			}
		}
	}

	const int end2 = max_d < 127 ? max_d : 127;
	for (int d = 64; d <= end2; d++)
	{
		const int rows = H - d;
		const int s = d - 64;
		if (s == 0)
		{
			for (int r = 0; r < rows; r += 4)
			{
				const __m256i i0 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW0[r]),
										_mm256_loadu_si256((const __m256i *) &RW0[r + d]));
				const __m256i i1 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW1[r]),
										_mm256_loadu_si256((const __m256i *) &RW1[r + d]));
				if (W <= 128)
				{
					ACCUM1(_mm256_and_si256(i0, i1));
				}
				else
				{
					const __m256i i2 = _mm256_and_si256(
						_mm256_load_si256((const __m256i *) &RW2[r]),
						_mm256_loadu_si256((const __m256i *) &RW2[r + d]));
					ACCUM2(_mm256_and_si256(i0, i1), _mm256_and_si256(i1, i2));
				}
			}
		}
		else if (W <= 128)
		{
			const __m128i vs = _mm_cvtsi32_si128(s);
			for (int r = 0; r < rows; r += 4)
			{
				const __m256i i0 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW0[r]),
										_mm256_loadu_si256((const __m256i *) &RW0[r + d]));
				const __m256i i1 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW1[r]),
										_mm256_loadu_si256((const __m256i *) &RW1[r + d]));
				ACCUM1(_mm256_and_si256(i0, _mm256_srl_epi64(i1, vs)));
			}
		}
		else if (64 + d < W)
		{
			const __m128i vs = _mm_cvtsi32_si128(s);
			const __m128i vt = _mm_cvtsi32_si128(64 - s);
			for (int r = 0; r < rows; r += 4)
			{
				const __m256i i0 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW0[r]),
										_mm256_loadu_si256((const __m256i *) &RW0[r + d]));
				const __m256i i1 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW1[r]),
										_mm256_loadu_si256((const __m256i *) &RW1[r + d]));
				const __m256i i2 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW2[r]),
										_mm256_loadu_si256((const __m256i *) &RW2[r + d]));
				const __m256i a =
						_mm256_and_si256(i0, _mm256_or_si256(_mm256_srl_epi64(i1, vs),
															_mm256_sll_epi64(i2, vt)));
				const __m256i b = _mm256_and_si256(i1, _mm256_srl_epi64(i2, vs));
				ACCUM2(a, b);
			}
		}
		else
		{
			const __m128i vs = _mm_cvtsi32_si128(s);
			const __m128i vt = _mm_cvtsi32_si128(64 - s);
			for (int r = 0; r < rows; r += 4)
			{
				const __m256i i0 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW0[r]),
										_mm256_loadu_si256((const __m256i *) &RW0[r + d]));
				const __m256i i1 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW1[r]),
										_mm256_loadu_si256((const __m256i *) &RW1[r + d]));
				const __m256i i2 =
						_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW2[r]),
										_mm256_loadu_si256((const __m256i *) &RW2[r + d]));
				ACCUM1(_mm256_and_si256(i0, _mm256_or_si256(_mm256_srl_epi64(i1, vs),
															_mm256_sll_epi64(i2, vt))));
			}
		}
	}

	for (int d = 128; d <= max_d; d++)
	{
		const int rows = H - d;
		const int s = d - 128;
		const __m128i vs = _mm_cvtsi32_si128(s);
		for (int r = 0; r < rows; r += 4)
		{
			const __m256i i0 =
					_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW0[r]),
									_mm256_loadu_si256((const __m256i *) &RW0[r + d]));
			const __m256i i2 =
					_mm256_and_si256(_mm256_load_si256((const __m256i *) &RW2[r]),
									_mm256_loadu_si256((const __m256i *) &RW2[r + d]));
			ACCUM1(_mm256_and_si256(i0, s == 0 ? i2 : _mm256_srl_epi64(i2, vs)));
		}
	}

	total = _mm256_add_epi64(total, popcnt256(ones, lut, low_mask));
	total = _mm256_add_epi64(
		total, _mm256_slli_epi64(popcnt256(twos, lut, low_mask), 1));
	total = _mm256_add_epi64(
		total, _mm256_slli_epi64(popcnt256(fours, lut, low_mask), 2));
	total = _mm256_add_epi64(
		total, _mm256_slli_epi64(popcnt256(eights, lut, low_mask), 3));

	u64 lanes[4];
	_mm256_storeu_si256((__m256i *) lanes, total);
	return lanes[0] + lanes[1] + lanes[2] + lanes[3];
}
#undef ACCUM2
#undef ACCUM1
#undef CSA256
#endif

/* sparse hot paths single-pass bottom-up diagonal-row wavefront */

static u64 solve_sparse_64(const char *buf, const int W, const int H,
							const int stride)
{
	clear_diags_if_dirty();
	g_dirty0 = (size_t) (H + 63);
	g_dirty1 = 0;
	g_dirty2 = 0;

	const u64 tail_mask = (W == 64) ? ~0ULL : ((1ULL << W) - 1ULL);
	const size_t st = (size_t) stride;
	const ptrdiff_t step_diag = 1 - (ptrdiff_t) st;
	const char *p = buf + (size_t) (H - 1) * st;

	for (u64 b = row_mask_64(p, W, tail_mask); b; b = BLSR64(b))
	{
		D0[TZ64(b)] = BLSI64(b);
	}
	p -= st;

	u64 ans = 0;
	for (int r = H - 2; r >= 0; r--, p -= st)
	{
		const u64 w0 = row_mask_64(p, W, tail_mask);
		u64 *__restrict d0 = D0 + (H - 1 - r);
		for (u64 b = w0; b; b = BLSR64(b))
		{
			const u64 c1 = TZ64(b);
			const u64 dk0 = d0[c1];
			u64 x0 = dk0 & w0;
			d0[c1] = dk0 | BLSI64(b);
			if (x0)
			{
				const char *q = p + (ptrdiff_t) c1 * step_diag;
				do
				{
					ans += (u8) q[TZ64(x0) * st] & 1u;
					x0 = BLSR64(x0);
				} while (x0);
			}
		}
	}
	return ans;
}

static u64 solve_sparse_128(const char *buf, const int W, const int H,
							const int stride)
{
	clear_diags_if_dirty();
	g_dirty0 = (size_t) (H + 63);
	g_dirty1 = (size_t) (H + 63);
	g_dirty2 = 0;

	const u64 tail_mask = (W == 128) ? ~0ULL : ((1ULL << (W - 64)) - 1ULL);
	const size_t st = (size_t) stride;
	const ptrdiff_t step_diag = 1 - (ptrdiff_t) st;
	const ptrdiff_t st64 = (ptrdiff_t) (64 * st);
	const char *p = buf + (size_t) (H - 1) * st;

	{
		u64 w0, w1;
		row_mask_128(p, W, tail_mask, &w0, &w1);
		u64 *d1_64 = D1 + 64;
		for (u64 b = w0; b; b = BLSR64(b))
		{
			D0[TZ64(b)] = BLSI64(b);
		}
		for (u64 b = w1; b; b = BLSR64(b))
		{
			d1_64[TZ64(b)] = BLSI64(b);
		}
		p -= st;
	}

	u64 ans = 0;
	for (int r = H - 2; r >= 0; r--, p -= st)
	{
		u64 w0, w1;
		row_mask_128(p, W, tail_mask, &w0, &w1);
		const int base = (H - 1) - r;
		u64 *__restrict d0 = D0 + base;
		u64 *__restrict d1 = D1 + base;

		for (u64 b = w0; b; b = BLSR64(b))
		{
			const u64 c1 = TZ64(b);
			const u64 dk0 = d0[c1];
			u64 x0 = dk0 & w0;
			u64 x1 = d1[c1] & w1;
			d0[c1] = dk0 | BLSI64(b);
			if (x0)
			{
				const char *q = p + (ptrdiff_t) c1 * step_diag;
				do
				{
					ans += (u8) q[TZ64(x0) * st] & 1u;
					x0 = BLSR64(x0);
				} while (x0);
			}
			if (x1)
			{
				const char *q = p + (ptrdiff_t) c1 * step_diag + st64;
				do
				{
					ans += (u8) q[TZ64(x1) * st] & 1u;
					x1 = BLSR64(x1);
				} while (x1);
			}
		}

		u64 *__restrict d1_64 = d1 + 64;
		const char *p64 = p + 64;
		for (u64 b = w1; b; b = BLSR64(b))
		{
			const u64 s = TZ64(b);
			const u64 dk1 = d1_64[s];
			u64 x1 = dk1 & w1;
			d1_64[s] = dk1 | BLSI64(b);
			if (x1)
			{
				const char *q = p64 + (ptrdiff_t) s * step_diag;
				do
				{
					ans += (u8) q[TZ64(x1) * st] & 1u;
					x1 = BLSR64(x1);
				} while (x1);
			}
		}
	}
	return ans;
}

__attribute__((noinline)) static u64 solve_sparse_160(const char *buf, const int W, const int H, const int stride)
{
	clear_diags_if_dirty();
	g_dirty0 = (size_t) (H + 63);
	g_dirty1 = (size_t) (H + 63);
	g_dirty2 = (size_t) (H + W - 129);

	const u32 tail_mask = (W == 160) ? ~0u : ((1u << (W - 128)) - 1u);
	const size_t st = (size_t) stride;
	const ptrdiff_t step_diag = 1 - (ptrdiff_t) st;
	const ptrdiff_t st64 = (ptrdiff_t) (64 * st);
	const ptrdiff_t st128 = (ptrdiff_t) (128 * st);
	const char *p = buf + (size_t) (H - 1) * st;

	{
		u64 w0, w1;
		u32 m4;
		row_mask_160(p, W, tail_mask, &w0, &w1, &m4);
		u64 *d1_64 = D1 + 64;
		u64 *d2_128 = D2 + 128;
		for (u64 b = w0; b; b = BLSR64(b))
		{
			D0[TZ64(b)] = BLSI64(b);
		}
		for (u64 b = w1; b; b = BLSR64(b))
		{
			d1_64[TZ64(b)] = BLSI64(b);
		}
		for (u32 b = m4; b; b = BLSR32(b))
		{
			d2_128[TZ32(b)] = (u64) BLSI32(b);
		}
		p -= st;
	}

	u64 ans = 0;
	for (int r = H - 2; r >= 0; r--, p -= st)
	{
		u64 w0, w1;
		u32 m4;
		row_mask_160(p, W, tail_mask, &w0, &w1, &m4);
		const u64 w2 = (u64) m4;

		const int base = (H - 1) - r;
		u64 *__restrict d0 = D0 + base;
		u64 *__restrict d1 = D1 + base;

		if (w2 == 0)
		{
			for (u64 b = w0; b; b = BLSR64(b))
			{
				const u64 c1 = TZ64(b);
				const u64 dk0 = d0[c1];
				u64 x0 = dk0 & w0;
				u64 x1 = d1[c1] & w1;
				d0[c1] = dk0 | BLSI64(b);
				if (x0)
				{
					const char *q = p + (ptrdiff_t) c1 * step_diag;
					do
					{
						ans += (u8) q[TZ64(x0) * st] & 1u;
						x0 = BLSR64(x0);
					} while (x0);
				}
				if (x1)
				{
					const char *q = p + (ptrdiff_t) c1 * step_diag + st64;
					do
					{
						ans += (u8) q[TZ64(x1) * st] & 1u;
						x1 = BLSR64(x1);
					} while (x1);
				}
			}

			u64 *__restrict d1_64 = d1 + 64;
			const char *p64 = p + 64;
			for (u64 b = w1; b; b = BLSR64(b))
			{
				const u64 s = TZ64(b);
				const u64 dk1 = d1_64[s];
				u64 x1 = dk1 & w1;
				d1_64[s] = dk1 | BLSI64(b);
				if (x1)
				{
					const char *q = p64 + (ptrdiff_t) s * step_diag;
					do
					{
						ans += (u8) q[TZ64(x1) * st] & 1u;
						x1 = BLSR64(x1);
					} while (x1);
				}
			}
		}
		else
		{
			u64 *__restrict d2 = D2 + base;
			for (u64 b = w0; b; b = BLSR64(b))
			{
				const u64 c1 = TZ64(b);
				const u64 dk0 = d0[c1];
				u64 x0 = dk0 & w0;
				u64 x1 = d1[c1] & w1;
				u64 x2 = d2[c1] & w2;
				d0[c1] = dk0 | BLSI64(b);
				if (x0)
				{
					const char *q = p + (ptrdiff_t) c1 * step_diag;
					do
					{
						ans += (u8) q[TZ64(x0) * st] & 1u;
						x0 = BLSR64(x0);
					} while (x0);
				}
				if (x1)
				{
					const char *q = p + (ptrdiff_t) c1 * step_diag + st64;
					do
					{
						ans += (u8) q[TZ64(x1) * st] & 1u;
						x1 = BLSR64(x1);
					} while (x1);
				}
				if (x2)
				{
					const char *q = p + (ptrdiff_t) c1 * step_diag + st128;
					do
					{
						ans += (u8) q[TZ64(x2) * st] & 1u;
						x2 = BLSR64(x2);
					} while (x2);
				}
			}

			u64 *__restrict d1_64 = d1 + 64;
			u64 *__restrict d2_64 = d2 + 64;
			const char *p64 = p + 64;
			for (u64 b = w1; b; b = BLSR64(b))
			{
				const u64 s = TZ64(b);
				const u64 dk1 = d1_64[s];
				u64 x1 = dk1 & w1;
				u64 x2 = d2_64[s] & w2;
				d1_64[s] = dk1 | BLSI64(b);
				if (x1)
				{
					const char *q = p64 + (ptrdiff_t) s * step_diag;
					do
					{
						ans += (u8) q[TZ64(x1) * st] & 1u;
						x1 = BLSR64(x1);
					} while (x1);
				}
				if (x2)
				{
					const char *q = p64 + (ptrdiff_t) s * step_diag + st64;
					do
					{
						ans += (u8) q[TZ64(x2) * st] & 1u;
						x2 = BLSR64(x2);
					} while (x2);
				}
			}

			u64 *__restrict d2_128 = d2 + 128;
			const char *p128 = p + 128;
			for (u32 b = m4; b; b = BLSR32(b))
			{
				const u32 s = TZ32(b);
				const u64 dk2 = d2_128[s];
				u64 x2 = dk2 & w2;
				d2_128[s] = dk2 | (u64) BLSI32(b);
				if (x2)
				{
					const char *q = p128 + (ptrdiff_t) s * step_diag;
					do
					{
						ans += (u8) q[TZ64(x2) * st] & 1u;
						x2 = BLSR64(x2);
					} while (x2);
				}
			}
		}
	}
	return ans;
}

__attribute__((noinline)) static u64 solve_sparse_192(const char *buf, const int W, const int H, const int stride)
{
	clear_diags_if_dirty();
	g_dirty0 = (size_t) (H + 63);
	g_dirty1 = (size_t) (H + 63);
	g_dirty2 = (size_t) (H + W - 129);

	const u64 tail_mask = (W == 192) ? ~0ULL : ((1ULL << (W - 128)) - 1ULL);
	const size_t st = (size_t) stride;
	const ptrdiff_t step_diag = 1 - (ptrdiff_t) st;
	const ptrdiff_t st64 = (ptrdiff_t) (64 * st);
	const ptrdiff_t st128 = (ptrdiff_t) (128 * st);
	const char *p = buf + (size_t) (H - 1) * st;

	{
		u64 w0, w1, w2;
		row_mask_192(p, W, tail_mask, &w0, &w1, &w2);
		u64 *d1_64 = D1 + 64;
		u64 *d2_128 = D2 + 128;
		for (u64 b = w0; b; b = BLSR64(b))
		{
			D0[TZ64(b)] = BLSI64(b);
		}
		for (u64 b = w1; b; b = BLSR64(b))
		{
			d1_64[TZ64(b)] = BLSI64(b);
		}
		for (u64 b = w2; b; b = BLSR64(b))
		{
			d2_128[TZ64(b)] = BLSI64(b);
		}
		p -= st;
	}

	u64 ans = 0;
	for (int r = H - 2; r >= 0; r--, p -= st)
	{
		u64 w0, w1, w2;
		row_mask_192(p, W, tail_mask, &w0, &w1, &w2);

		const int base = (H - 1) - r;
		u64 *__restrict d0 = D0 + base;
		u64 *__restrict d1 = D1 + base;

		if (w2 == 0)
		{
			for (u64 b = w0; b; b = BLSR64(b))
			{
				const u64 c1 = TZ64(b);
				const u64 dk0 = d0[c1];
				u64 x0 = dk0 & w0;
				u64 x1 = d1[c1] & w1;
				d0[c1] = dk0 | BLSI64(b);
				if (x0)
				{
					const char *q = p + (ptrdiff_t) c1 * step_diag;
					do
					{
						ans += (u8) q[TZ64(x0) * st] & 1u;
						x0 = BLSR64(x0);
					} while (x0);
				}
				if (x1)
				{
					const char *q = p + (ptrdiff_t) c1 * step_diag + st64;
					do
					{
						ans += (u8) q[TZ64(x1) * st] & 1u;
						x1 = BLSR64(x1);
					} while (x1);
				}
			}

			u64 *__restrict d1_64 = d1 + 64;
			const char *p64 = p + 64;
			for (u64 b = w1; b; b = BLSR64(b))
			{
				const u64 s = TZ64(b);
				const u64 dk1 = d1_64[s];
				u64 x1 = dk1 & w1;
				d1_64[s] = dk1 | BLSI64(b);
				if (x1)
				{
					const char *q = p64 + (ptrdiff_t) s * step_diag;
					do
					{
						ans += (u8) q[TZ64(x1) * st] & 1u;
						x1 = BLSR64(x1);
					} while (x1);
				}
			}
		}
		else
		{
			u64 *__restrict d2 = D2 + base;
			for (u64 b = w0; b; b = BLSR64(b))
			{
				const u64 c1 = TZ64(b);
				const u64 dk0 = d0[c1];
				u64 x0 = dk0 & w0;
				u64 x1 = d1[c1] & w1;
				u64 x2 = d2[c1] & w2;
				d0[c1] = dk0 | BLSI64(b);
				if (x0)
				{
					const char *q = p + (ptrdiff_t) c1 * step_diag;
					do
					{
						ans += (u8) q[TZ64(x0) * st] & 1u;
						x0 = BLSR64(x0);
					} while (x0);
				}
				if (x1)
				{
					const char *q = p + (ptrdiff_t) c1 * step_diag + st64;
					do
					{
						ans += (u8) q[TZ64(x1) * st] & 1u;
						x1 = BLSR64(x1);
					} while (x1);
				}
				if (x2)
				{
					const char *q = p + (ptrdiff_t) c1 * step_diag + st128;
					do
					{
						ans += (u8) q[TZ64(x2) * st] & 1u;
						x2 = BLSR64(x2);
					} while (x2);
				}
			}

			u64 *__restrict d1_64 = d1 + 64;
			u64 *__restrict d2_64 = d2 + 64;
			const char *p64 = p + 64;
			for (u64 b = w1; b; b = BLSR64(b))
			{
				const u64 s = TZ64(b);
				const u64 dk1 = d1_64[s];
				u64 x1 = dk1 & w1;
				u64 x2 = d2_64[s] & w2;
				d1_64[s] = dk1 | BLSI64(b);
				if (x1)
				{
					const char *q = p64 + (ptrdiff_t) s * step_diag;
					do
					{
						ans += (u8) q[TZ64(x1) * st] & 1u;
						x1 = BLSR64(x1);
					} while (x1);
				}
				if (x2)
				{
					const char *q = p64 + (ptrdiff_t) s * step_diag + st64;
					do
					{
						ans += (u8) q[TZ64(x2) * st] & 1u;
						x2 = BLSR64(x2);
					} while (x2);
				}
			}

			u64 *__restrict d2_128 = d2 + 128;
			const char *p128 = p + 128;
			for (u64 b = w2; b; b = BLSR64(b))
			{
				const u64 s = TZ64(b);
				const u64 dk2 = d2_128[s];
				u64 x2 = dk2 & w2;
				d2_128[s] = dk2 | BLSI64(b);
				if (x2)
				{
					const char *q = p128 + (ptrdiff_t) s * step_diag;
					do
					{
						ans += (u8) q[TZ64(x2) * st] & 1u;
						x2 = BLSR64(x2);
					} while (x2);
				}
			}
		}
	}
	return ans;
}

/* cold fallback: arbitrary dimensions up to 2048 x 2048 */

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
	const int max_d = (H < W ? H : W) - 1;
	for (int r = 0; r < H - 1; r++)
	{
		const int lim = (H - 1 - r) < max_d ? (H - 1 - r) : max_d;
		for (int d = 1; d <= lim; d++)
		{
			const int q = d >> 6;
			const int s = d & 63;
			const int active = ((W - d) + 63) >> 6;
			for (int k = 0; k < active; k++)
			{
				const u64 lo = g_gen_grid[r][k] & g_gen_grid[r + d][k];
				const u64 a = g_gen_grid[r][k + q] & g_gen_grid[r + d][k + q];
				u64 sh;
				if (s == 0)
				{
					sh = a;
				}
				else
				{
					const u64 b =
							(k + q + 1 < words)
								? (g_gen_grid[r][k + q + 1] & g_gen_grid[r + d][k + q + 1])
								: 0ULL;
					sh = (a >> s) | (b << (64 - s));
				}
				ans += (u64) __builtin_popcountll(lo & sh);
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
	if (W > 192 || H > MAX_FAST_H)
	{
		return solve_generic(buf, W, H, stride);
	}

#if defined(__AVX2__)
	/* O(1) 64-byte density gate: switch to dense CSA bitboard above ~30% '#' */
	if (W > 32 && H >= 8)
	{
		const __m256i vhash = _mm256_set1_epi8('#');
		const u32 s0 = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(
			_mm256_loadu_si256((const __m256i *) (buf + 0)), vhash));
		const u32 s1 = (u32) _mm256_movemask_epi8(_mm256_cmpeq_epi8(
			_mm256_loadu_si256((const __m256i *) (buf + 32)), vhash));
		if (__builtin_popcount(s0) + __builtin_popcount(s1) > 20)
		{
			return solve_dense_192(buf, W, H, stride);
		}
	}
#endif

	if (W <= 64)
	{
		return solve_sparse_64(buf, W, H, stride);
	}
	if (W <= 128)
	{
		return solve_sparse_128(buf, W, H, stride);
	}
	if (W <= 160)
	{
		return solve_sparse_160(buf, W, H, stride);
	}
	return solve_sparse_192(buf, W, H, stride);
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
