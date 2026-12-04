/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 4 Part 2
 * the whole file is one barcode, shortest instruction length
 *
 * Build:	gcc -O3 -march=native -fno-plt -o part2 Part2.c
 *				AVX2+BMI2 / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part2 path		argument that opens as a file is a PATH
 *			./part2 "<raw>"		any other argument is DATA
 *			./part2				input.txt, ../input.txt, ../../input.txt, 2026/DAY04/input.txt
 *
 * Intuition
 * A wrong length p has two known symbols s[i] and s[i + p] that are different, and most
 * have such a pair in the first symbols. So the scan is turned around: one known symbol
 * s[i] tests 224 lengths with one read, because its partners s[i + p] are 224 symbols in a
 * row. The few lengths that are left get the exact test of the classes.
 *
 * Input structure (specific to my input)
 *   3,983 lines of 2..8 symbols, 23,982 B, n = 20,000 symbols after the line feeds are removed
 *   '?' is 66.8% of the symbols; answer 1,989, the pattern repeats 10.06 times
 *   a wrong length p clashes fast: first clash between s[i] and s[i + p] at i <= 77 (mean 9.4)
 *   1,959 of the 1,989 pattern positions are pinned by at least one known symbol
 *   Entire file + planes (~35 KiB) stay in L1/L2
 *
 *  1.	Three bit planes from the ASCII code (bits 4,3,2 are a perfect hash):
 *			b 000   g 001   LF 010   o 011   r 100   v 101   y 110   ? 111
 *		Bits 4 and 3 come from vpsllw. The third bit comes from vpshufb with 16 rows for the
 *		low nibble: it is bit 2 for these eight bytes and 0 for a CR, which has the code of
 *		LF this way and leaves the barcode with it. Planes and squeeze are one pass, 56 B per
 *		step: 6x vpmovmskb give 56 bits of A, B, C, one pext per plane drops the line ends
 *		(keep = ~(B & ~A & ~C)). The new bits (<= 56) plus the pending bits of the open
 *		output byte (< 8) always fit one unaligned 8 B store, so the append is shlx, or,
 *		store, shrx: no branch, nothing is read back from memory. The barcode is 3 x 2,500 B
 *		from here on, '?' = all three set.
 *
 *  2.	Transposed scan, 224 candidate lengths per iteration.
 *		A probe is a known symbol s[i] of colour k. Length p is dead when s[i + p] is known
 *		and is not k, so the verdict of one probe on the lengths p0..p0 + 223 is 224
 *		consecutive bits of the mismatch plane
 *			M_k = known & (A ^ kA | B ^ kB | C ^ kC)
 *		read at bit i + p0: two 16 B loads, vpshufb, vpsrlq, vpandn. The probes are the
 *		first 24 known symbols (all inside s[1..77]); a wrong length stays alive with
 *		probability (1 - 0.332 * 5/6)^24 = 4e-4, so the loop is one never-taken branch per 224
 *		candidates (0 false survivors below 1,989 on my input; 16 probes leave 8).
 *		The six mismatch planes are built 256 symbols at a time, only as far as the scan
 *		has reached: it stops at p = 1,989, 11% of the barcode.
 *
 *  3.	Survivors: three 57-symbol windows (scalar), then the exact test.
 *		"no clash at distance p" is only necessary: r?b has no clash at distance 1.
 *		Exact test = one colour per class i mod p. Fold the barcode into rows of p bits,
 *		accumulate per plane OR(X & known) and AND(X | unknown) over the rows; a class holds
 *		two colours <=> OR & ~AND != 0 in some plane. Rows are read as four 56-bit chunks per
 *		ymm at any bit offset, ~n/224 steps for the one candidate that gets here.
 *
 *  4.	Measured and rejected: eight lengths per iteration against the fixed window s[0..56]
 *		(vpbroadcastq + 2x vpsrlvq per plane: the scan took twice the time of the transposed
 *		form), plane pass and word squeeze as two loops with a branch on the word flush (same
 *		time, more code), the same with a branch-free flush (+14%), 8 / 12 / 16 probes
 *		(+5% / +1% / +0%: the false survivors cost one mispredict each), bit 2 by a third
 *		vpsllw (+3%, and a CR LF text then needs the scalar path: 188 us), bit 3 of byte + 10
 *		for the third plane (vpaddb + vpsllw, +3%)
 *
 *  5.	Process floor: static aligned .bss storage, '?' padding after the last symbol (reads
 *		past the end never clash), single short-terminated read(), write() out
 *
 * Measured on i7-7700K @ 4.20 GHz, Kaby Lake, GCC 16, steady state, i/o excluded:
 *   planes + squeeze           :  7,270 tsc  (stages are lfence fenced, they overlap otherwise)
 *   scan (9 iterations)        :  1,320 tsc
 *   exact test of p = 1,989    :  1,210 tsc
 *   solve(input.txt)           :  9,420 tsc  ;; 2.25 us, ~0.393 cycles/byte
 *   the same with CR LF        : 10,600 tsc  ;; 2.54 us
 *
 * NOTE: any line length, LF or CR LF, up to a 1 MiB input buffer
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

#define PAD_FRONT 64
#define PAD_BACK 512
#define BUFFER_SIZE (1 << 20)
#define PLANE_BYTES ((BUFFER_SIZE + PAD_BACK) >> 3)
#define PROBES 24

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

static char g_storage[PAD_FRONT + BUFFER_SIZE + PAD_BACK] __attribute__((aligned(64)));
#define g_buf (g_storage + PAD_FRONT)

#if defined(__AVX2__) && defined(__BMI2__)
/* bit planes of the barcode (line ends squeezed out), bit i <=> symbol i */
static u64 g_sym_a[(PLANE_BYTES >> 3) + 64] __attribute__((aligned(64)));
static u64 g_sym_b[(PLANE_BYTES >> 3) + 64] __attribute__((aligned(64)));
static u64 g_sym_c[(PLANE_BYTES >> 3) + 64] __attribute__((aligned(64)));
/* mismatch planes: bit i of plane k <=> symbol i is known and not colour k (k = bits 4,3,2) */
static u64 g_miss[8][(PLANE_BYTES >> 3) + 64] __attribute__((aligned(64)));

/* 57 symbols starting at bit pos of a squeezed plane */
static inline u64 bits57(const u64 *const plane, const size_t pos)
{
	u64 x;
	memcpy(&x, (const u8 *) plane + (pos >> 3), 8);
	return x >> (pos & 7);
}

/* 1 when the 57 symbols at pos clash with the 57 symbols at pos + p */
static inline int clash57(const size_t pos, const size_t p)
{
	const u64 a0 = bits57(g_sym_a, pos), a1 = bits57(g_sym_a, pos + p);
	const u64 b0 = bits57(g_sym_b, pos), b1 = bits57(g_sym_b, pos + p);
	const u64 c0 = bits57(g_sym_c, pos), c1 = bits57(g_sym_c, pos + p);
	const u64 unknown = (a0 & b0 & c0) | (a1 & b1 & c1);
	return ((((a0 ^ a1) | (b0 ^ b1) | (c0 ^ c1)) & ~unknown) & 0x01FFFFFFFFFFFFFFULL) != 0;
}

/* four 56-bit chunks of one plane starting at bit pos (bits 57..63 of a lane are junk) */
static inline __m256i chunk4(const u64 *const plane, const size_t pos, const __m256i idx,
							 const __m128i sh)
{
	const u8 *const at = (const u8 *) plane + (pos >> 3);
	const __m128i lo = _mm_loadu_si128((const __m128i *) at);
	const __m128i hi = _mm_loadu_si128((const __m128i *) (at + 14));
	const __m256i both = _mm256_inserti128_si256(_mm256_castsi128_si256(lo), hi, 1);
	return _mm256_srl_epi64(_mm256_shuffle_epi8(both, idx), sh);
}

/* exact test: every class i mod p holds at most one known colour.
 * 224 classes at a time; rows of p symbols are OR-ed / AND-ed on top of each other */
__attribute__((noinline)) static int fits(const size_t n, const size_t p)
{
	const __m256i idx = _mm256_setr_epi8(0, 1, 2, 3, 4, 5, 6, 7, 7, 8, 9, 10, 11, 12, 13, 14,
										 0, 1, 2, 3, 4, 5, 6, 7, 7, 8, 9, 10, 11, 12, 13, 14);
	const __m256i ones = _mm256_set1_epi64x(-1);
	__m256i bad = _mm256_setzero_si256();
	for (size_t first = 0; first < p; first += 224)
	{
		__m256i oa = _mm256_setzero_si256(), ob = oa, oc = oa;
		__m256i aa = ones, ab = ones, ac = ones;
		for (size_t pos = first; pos < n; pos += p)
		{
			const __m128i sh = _mm_cvtsi64_si128((long long) (pos & 7));
			const __m256i a = chunk4(g_sym_a, pos, idx, sh);
			const __m256i b = chunk4(g_sym_b, pos, idx, sh);
			const __m256i c = chunk4(g_sym_c, pos, idx, sh);
			const __m256i q = _mm256_and_si256(_mm256_and_si256(a, b), c);
			oa = _mm256_or_si256(oa, _mm256_andnot_si256(q, a));
			ob = _mm256_or_si256(ob, _mm256_andnot_si256(q, b));
			oc = _mm256_or_si256(oc, _mm256_andnot_si256(q, c));
			aa = _mm256_and_si256(aa, _mm256_or_si256(q, a));
			ab = _mm256_and_si256(ab, _mm256_or_si256(q, b));
			ac = _mm256_and_si256(ac, _mm256_or_si256(q, c));
		}
		/* lane j holds the classes first + 56j .. first + 56j + 55, only classes below p count */
		u64 mask[4] __attribute__((aligned(32)));
		for (size_t j = 0; j < 4; j++)
		{
			const size_t base = first + 56 * j;
			mask[j] = base >= p ? 0 : (p - base >= 56 ? 0x00FFFFFFFFFFFFFFULL : (1ULL << (p - base)) - 1);
		}
		const __m256i two = _mm256_or_si256(_mm256_andnot_si256(ac, oc),
			_mm256_or_si256(_mm256_andnot_si256(aa, oa), _mm256_andnot_si256(ab, ob)));
		bad = _mm256_or_si256(bad, _mm256_and_si256(two, _mm256_load_si256((const __m256i *) mask)));
	}
	return _mm256_testz_si256(bad, bad);
}

/* mismatch planes of 256 symbols: bit i of plane k <=> symbol i is known and is not colour k */
static inline void mismatch256(const size_t v)
{
	const __m256i ones = _mm256_set1_epi64x(-1);
	const __m256i a = _mm256_load_si256((const __m256i *) (g_sym_a + 4 * v));
	const __m256i b = _mm256_load_si256((const __m256i *) (g_sym_b + 4 * v));
	const __m256i c = _mm256_load_si256((const __m256i *) (g_sym_c + 4 * v));
	const __m256i q = _mm256_and_si256(_mm256_and_si256(a, b), c);
	const __m256i na = _mm256_xor_si256(a, ones);
	const __m256i nb = _mm256_xor_si256(b, ones);
	const __m256i nc = _mm256_xor_si256(c, ones);
	const __m256i ab = _mm256_or_si256(a, b);
	const __m256i xb = _mm256_or_si256(na, b);
	_mm256_store_si256((__m256i *) (g_miss[0] + 4 * v), _mm256_andnot_si256(q, _mm256_or_si256(ab, c)));
	_mm256_store_si256((__m256i *) (g_miss[1] + 4 * v), _mm256_andnot_si256(q, _mm256_or_si256(ab, nc)));
	_mm256_store_si256((__m256i *) (g_miss[3] + 4 * v),
		_mm256_andnot_si256(q, _mm256_or_si256(_mm256_or_si256(a, nb), nc)));
	_mm256_store_si256((__m256i *) (g_miss[4] + 4 * v), _mm256_andnot_si256(q, _mm256_or_si256(xb, c)));
	_mm256_store_si256((__m256i *) (g_miss[5] + 4 * v), _mm256_andnot_si256(q, _mm256_or_si256(xb, nc)));
	_mm256_store_si256((__m256i *) (g_miss[6] + 4 * v),
		_mm256_andnot_si256(q, _mm256_or_si256(_mm256_or_si256(na, nb), c)));
}

static u64 solve(char *buf, const size_t len)
{
	if (len == 0)
	{
		return 0;
	}
	memset(buf + len, '\n', 128);

	/* the third plane, by the low nibble: bit 2 of the eight bytes, and 0 for a CR */
	const __m256i third = _mm256_setr_epi8(0, 0, 0, 0, 0, 0, -1, -1, 0, 0, 0, 0, 0, 0, 0, -1,
										   0, 0, 0, 0, 0, 0, -1, -1, 0, 0, 0, 0, 0, 0, 0, -1);
	/* planes and squeeze in one pass, 56 B per step: three vpmovmskb pairs give 56 bits of
	 * A, B, C, one pext per plane drops the line ends, and at most 56 new bits plus the
	 * (< 8) pending bits of the open output byte always fit one unaligned 8 B store */
	u8 *const oa = (u8 *) g_sym_a;
	u8 *const ob = (u8 *) g_sym_b;
	u8 *const oc = (u8 *) g_sym_c;
	u64 ca = 0, cb = 0, cc = 0;
	size_t at = 0;
	u64 sh = 0;
	for (size_t i = 0; i < len; i += 56)
	{
		const __m256i v0 = _mm256_loadu_si256((const __m256i *) (buf + i));
		const __m256i v1 = _mm256_loadu_si256((const __m256i *) (buf + i + 32));
		const u64 a = (u64) (u32) _mm256_movemask_epi8(_mm256_slli_epi16(v0, 3))
					| ((u64) (u32) _mm256_movemask_epi8(_mm256_slli_epi16(v1, 3)) << 32);
		const u64 b = (u64) (u32) _mm256_movemask_epi8(_mm256_slli_epi16(v0, 4))
					| ((u64) (u32) _mm256_movemask_epi8(_mm256_slli_epi16(v1, 4)) << 32);
		const u64 c = (u64) (u32) _mm256_movemask_epi8(_mm256_shuffle_epi8(third, v0))
					| ((u64) (u32) _mm256_movemask_epi8(_mm256_shuffle_epi8(third, v1)) << 32);
		const u64 keep = ~(b & ~a & ~c) & 0x00FFFFFFFFFFFFFFULL;
		const u64 va = ca | (_pext_u64(a, keep) << sh);
		const u64 vb = cb | (_pext_u64(b, keep) << sh);
		const u64 vc = cc | (_pext_u64(c, keep) << sh);
		memcpy(oa + at, &va, 8);
		memcpy(ob + at, &vb, 8);
		memcpy(oc + at, &vc, 8);
		const u64 total = sh + (u64) _mm_popcnt_u64(keep);
		const u64 adv = total >> 3;
		ca = va >> (8 * adv);
		cb = vb >> (8 * adv);
		cc = vc >> (8 * adv);
		at += adv;
		sh = total & 7;
	}
	const size_t n = 8 * at + sh;
	if (n == 0)
	{
		return 0;
	}
	/* everything after the last symbol reads as '?' */
	oa[at] = (u8) (ca | (0xFFu << sh));
	ob[at] = (u8) (cb | (0xFFu << sh));
	oc[at] = (u8) (cc | (0xFFu << sh));
	memset(oa + at + 1, 0xFF, 200);
	memset(ob + at + 1, 0xFF, 200);
	memset(oc + at + 1, 0xFF, 200);
	const size_t out = n >> 6;

	/* the first known symbols are the probes: (position, mismatch plane, bit phase) */
	const u64 *probe_plane[PROBES];
	size_t probe_byte[PROBES];
	__m128i probe_shift[PROBES];
	size_t probes = 0;
	for (size_t w = 0; w <= out && probes < PROBES; w++)
	{
		u64 known = ~(g_sym_a[w] & g_sym_b[w] & g_sym_c[w]);
		for (; known && probes < PROBES; known &= known - 1)
		{
			const u32 bit = (u32) __builtin_ctzll(known);
			const size_t colour = ((g_sym_a[w] >> bit) & 1) * 4 + ((g_sym_b[w] >> bit) & 1) * 2
								+ ((g_sym_c[w] >> bit) & 1);
			const size_t where = 64 * w + bit;
			probe_plane[probes] = g_miss[colour];
			probe_byte[probes] = where >> 3;
			probe_shift[probes] = _mm_cvtsi64_si128((long long) (where & 7));
			probes++;
		}
	}
	const size_t reach = probes ? 8 * probe_byte[probes - 1] + 8 : 0;

	const __m256i idx = _mm256_setr_epi8(0, 1, 2, 3, 4, 5, 6, 7, 7, 8, 9, 10, 11, 12, 13, 14,
										 0, 1, 2, 3, 4, 5, 6, 7, 7, 8, 9, 10, 11, 12, 13, 14);
	const __m256i low56 = _mm256_set1_epi64x(0x00FFFFFFFFFFFFFFLL);
	const size_t vectors = (64 * out + 64 * 17) >> 8;
	size_t ready = 0;

	/* 224 candidate lengths per iteration: bit i of lane j <=> p = p0 + 56j + i still alive */
	for (size_t p0 = 0; p0 < n; p0 += 224)
	{
		size_t need = (p0 + reach + 224 + 64 + 255) >> 8;
		if (need > vectors)
		{
			need = vectors;
		}
		for (; ready < need; ready++)
		{
			mismatch256(ready);
		}
		__m256i alive = low56;
		const size_t byte0 = p0 >> 3;
		for (size_t k = 0; k < probes; k++)
		{
			const size_t from = byte0 + probe_byte[k];
			/* past the end everything is '?': nothing to kill */
			if (__builtin_expect(from >= 32 * vectors - 32, 0))
			{
				continue;
			}
			const __m128i lo = _mm_loadu_si128((const __m128i *) ((const u8 *) probe_plane[k] + from));
			const __m128i hi = _mm_loadu_si128((const __m128i *) ((const u8 *) probe_plane[k] + from + 14));
			const __m256i miss = _mm256_srl_epi64(_mm256_shuffle_epi8(
				_mm256_inserti128_si256(_mm256_castsi128_si256(lo), hi, 1), idx), probe_shift[k]);
			alive = _mm256_andnot_si256(miss, alive);
		}
		if (__builtin_expect(_mm256_testz_si256(alive, alive), 1))
		{
			continue;
		}
		u64 lane[4] __attribute__((aligned(32)));
		_mm256_store_si256((__m256i *) lane, alive);
		if (p0 == 0)
		{
			lane[0] &= ~1ULL;
		}
		for (size_t j = 0; j < 4; j++)
		{
			for (u64 m = lane[j]; m; m &= m - 1)
			{
				const size_t p = p0 + 56 * j + (size_t) __builtin_ctzll(m);
				if (p >= n)
				{
					return n;
				}
				if (clash57(0, p) || clash57(57, p) || clash57(114, p))
				{
					continue;
				}
				if (fits(n, p))
				{
					return p;
				}
			}
		}
	}
	return n;
}
#else
/* scalar path: any byte layout, O(n) per surviving candidate */
static char g_sym[BUFFER_SIZE];
static char g_seen[BUFFER_SIZE];

__attribute__((noinline)) static u64 solve_generic(const char *buf, const size_t len)
{
	size_t n = 0;
	for (size_t i = 0; i < len; i++)
	{
		if (buf[i] != '\n' && buf[i] != '\r')
		{
			g_sym[n++] = buf[i];
		}
	}
	for (size_t p = 1; p < n; p++)
	{
		int ok = 1;
		for (size_t i = 0; i + p < n; i++)
		{
			if (g_sym[i] != '?' && g_sym[i + p] != '?' && g_sym[i] != g_sym[i + p])
			{
				ok = 0;
				break;
			}
		}
		if (!ok)
		{
			continue;
		}
		memset(g_seen, '?', p);
		for (size_t i = 0, r = 0; i < n; i++)
		{
			if (g_sym[i] != '?')
			{
				if (g_seen[r] != '?' && g_seen[r] != g_sym[i])
				{
					ok = 0;
					break;
				}
				g_seen[r] = g_sym[i];
			}
			if (++r == p)
			{
				r = 0;
			}
		}
		if (ok)
		{
			return p;
		}
	}
	return n;
}

static u64 solve(char *buf, const size_t len)
{
	return solve_generic(buf, len);
}
#endif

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
				"input.txt", "../input.txt", "../../input.txt", "2026/DAY04/input.txt"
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
