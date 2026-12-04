/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 4 Part 1
 * shortest instruction length per barcode, summed
 *
 * Build:	gcc -O3 -march=native -fno-plt -o part1 Part1.c
 *				AVX2+BMI / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part1 path		argument that opens as a file is a PATH
 *			./part1 "<raw>"		any other argument is DATA
 *			./part1				input.txt, ../input.txt, ../../input.txt, 2026/DAY04/input.txt
 *
 * Intuition
 * A length p prints a line when no two known colours at a distance p, 2p, 3p, ... are
 * different. So the classes are not needed, only the distances 1..7, and a distance is a
 * shift of a bit plane: one bit per symbol, all lines of the file are tested at the same
 * time and no line is taken out of the text.
 *
 * Input structure (specific to my input)
 *   3,983 lines, length 2..8 (mean 5.02), 20,000 symbols + 3,982 LF = 23,982 B, final LF absent
 *   '?' is 66.8% of the symbols; a line holds 1.67 known colours on average
 *   shortest length histogram 1..8: 2217 634 566 274 181 61 41 9
 *   Entire file + bit planes (~33 KiB) stay in L1
 *
 *  1.	Period test without the classes: O(1) conflict bits per distance.
 *		Length p fits a line <=> every class i mod p holds at most one known colour
 *		<=> no two known symbols at distance p, 2p, 3p, ... differ. The '?' between two
 *		colours does not hide a clash this way, so the test is exact, not only necessary.
 *		With F[d] = "two different known colours sit d apart inside the line" (d = 1..7)
 *			fail[1] = F1|F2|..|F7   fail[2] = F2|F4|F6   fail[3] = F3|F6   fail[p >= 4] = F[p]
 *		and the answer of a line is 1 + (number of leading failing lengths), 8 if all fail.
 *
 *  2.	The ASCII code is the perfect hash, and a CR is a line feed.
 *		Bits 4,3,2 of the eight possible bytes are all different:
 *			b 000   g 001   LF 010   o 011   r 100   v 101   y 110   ? 111
 *		Bits 4 and 3 come from vpsllw. The third bit comes from vpshufb with 16 rows for the
 *		low nibble: it is bit 2 for these eight bytes and 0 for a CR, which has the code of
 *		LF this way (bit 2 gives it the code of o). A CR LF pair is then a line end and an
 *		empty line, and one path takes both kinds of line ends. Three vpmovmskb per 32 B
 *		give three bit planes A, B, C of the whole file and everything else is derived:
 *		'?' = A & B & C, LF = B & ~A & ~C, two symbols differ <=> (A ^ A>>d) | (B ^ B>>d) |
 *		(C ^ C>>d). One bit per symbol from here on, the lines are never visited one by one
 *		and the kernel has no data dependent branch at all.
 *
 *  3.	Line-oblivious kernel, 224 symbols per iteration.
 *		Each 64-bit lane holds the bits [L - 8, L + 56) of a plane (4 lanes per ymm, stride
 *		56 bits = 7 B, built with 2 loads + vpshufb). A line belongs to the lane that owns
 *		its LF in [L, L + 56): lines are at most 8 long, so the whole line is in the lane.
 *		Conflict bits of distance d (bit i <=> clash between symbol i and i + d):
 *			C[d] = diff[d] & ~('?' | '?'>>d | LF | LF>>1 | .. | LF>>d)
 *		The running LF smear keeps both symbols inside one line, 14 uops per distance.
 *
 *  4.	Segmented OR by carry propagation.
 *		fail[p] needs the OR of the conflict bits of each line, at a known place. Adding the
 *		union E[p] to ~LF does it in one vpaddq: inside a line ~LF is a run of ones, the
 *		lowest conflict bit starts a carry which stops in the 0 at the LF of the same line:
 *			line fails p <=> bit LF of (E[p] + ~LF)
 *		no carry leaves a line, no carry enters it. G[0] = owned LF after a symbol (skips empty
 *		lines, the LF of a CR LF pair and the '\n' padding after the end), G[p] = G[p-1] &
 *		fail[p].
 *
 *  5.	Unary merge: the eight nested masks collapse into one popcount.
 *		G[0..7] are a unary count per line, all at the LF bit. A line of n symbols owns n + 1
 *		bit positions and its count is at most n, so M = G[0] | G[1]>>1 | .. | G[7]>>7 never
 *		collides with the next line and popcnt(M) is the sum of the answers: one pshufb
 *		nibble popcount + vpsadbw per 224 symbols, the result never leaves the vector unit.
 *
 *  6.	Gate and fallback. The LF smear extended to 9 positions detects any line longer
 *		than 8 inside the same pass (README example 1 has a 10 symbol line); those inputs
 *		restart in a plain per-line class check. Front and back '\n' padding remove every
 *		boundary case (first line, missing final LF, short last block).
 *
 *  7.	Measured and rejected: scalar popcnt of the eight masks after a store (+21%) or after
 *		vpextrq (+20%), binary planes b0..b3 by 4 xor chains + weighted nibble LUT (+8%),
 *		unary merge + scalar popcnt (+3%), vpaddb chain in place of the three vpsllw (+4%,
 *		latency), 64-bit plane words stored once per 64 B (plane pass -5%, total +2%: the
 *		kernel loads straddle the wider stores), bit 2 by a third vpsllw (+1.5%, and a CR LF
 *		text then needs the per-line path: 164 us), bit 3 of byte + 10 for the third plane
 *		(vpaddb + vpsllw, +3%), plane B from the table as well (same time)
 *
 * Measured on i7-7700K @ 4.20 GHz, Kaby Lake, GCC 16, steady state, i/o excluded:
 *   plane pass alone           :  2,910 tsc
 *   solve(input.txt)           :  8,650 tsc  ;; 2.07 us, ~0.361 cycles/byte, 2.2 cycles/line
 *   the same with CR LF        : 10,280 tsc  ;; 2.47 us
 *
 * NOTE: fast path covers lines of length <= 8, LF or CR LF, any line count up to a
 *       1 MiB input buffer; every other shape goes to the generic per-line path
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

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

static char g_storage[PAD_FRONT + BUFFER_SIZE + PAD_BACK] __attribute__((aligned(64)));
#define g_buf (g_storage + PAD_FRONT)

#if defined(__AVX2__)
/* bit planes of the input, bit i <=> byte i; byte -1 is the front pad (reads as LF).
 * A CR has the code of LF, so the line feed of a CR LF pair is an empty line */
static u8 g_plane_a[64 + PLANE_BYTES + 64] __attribute__((aligned(64)));
static u8 g_plane_b[64 + PLANE_BYTES + 64] __attribute__((aligned(64)));
static u8 g_plane_c[64 + PLANE_BYTES + 64] __attribute__((aligned(64)));
#endif

/* generic path: one colour per class i mod p, any line length, LF or CR LF */
__attribute__((noinline)) static u64 solve_generic(const char *buf, const size_t len)
{
	u64 sum = 0;
	size_t i = 0;
	while (i < len)
	{
		const char *const s = buf + i;
		size_t n = 0;
		while (i + n < len && s[n] != '\n' && s[n] != '\r')
		{
			n++;
		}
		i += n + 1;
		if (n == 0)
		{
			continue;
		}
		size_t p = 1;
		for (; p < n; p++)
		{
			int ok = 1;
			for (size_t r = 0; r < p && ok; r++)
			{
				char seen = '?';
				for (size_t k = r; k < n; k += p)
				{
					if (s[k] == '?')
					{
						continue;
					}
					if (seen != '?' && seen != s[k])
					{
						ok = 0;
						break;
					}
					seen = s[k];
				}
			}
			if (ok)
			{
				break;
			}
		}
		sum += p;
	}
	return sum;
}

#if defined(__AVX2__)
/* four overlapping 64-bit windows of one plane: bits [224k + 56j - 8, +64), j = 0..3 */
static inline __m256i window4(const u8 *const plane, const __m256i idx)
{
	const __m128i lo = _mm_loadu_si128((const __m128i *) (plane - 1));
	const __m128i hi = _mm_loadu_si128((const __m128i *) (plane + 13));
	return _mm256_shuffle_epi8(_mm256_inserti128_si256(_mm256_castsi128_si256(lo), hi, 1), idx);
}

#define CONFLICT(d) \
	({ \
		const __m256i ad = _mm256_srli_epi64(A, d); \
		const __m256i bd = _mm256_srli_epi64(B, d); \
		const __m256i cd = _mm256_srli_epi64(C, d); \
		const __m256i qd = _mm256_srli_epi64(Q, d); \
		smear = _mm256_or_si256(smear, _mm256_srli_epi64(NL, d)); \
		const __m256i diff = _mm256_or_si256(_mm256_or_si256(_mm256_xor_si256(A, ad), \
			_mm256_xor_si256(B, bd)), _mm256_xor_si256(C, cd)); \
		_mm256_andnot_si256(_mm256_or_si256(_mm256_or_si256(Q, qd), smear), diff); \
	})

static u64 solve(char *buf, const size_t len)
{
	if (len == 0)
	{
		return 0;
	}
	memset(buf + len, '\n', 320);

	u8 *const pa = g_plane_a + 64;
	u8 *const pb = g_plane_b + 64;
	u8 *const pc = g_plane_c + 64;
	pa[-1] = 0x00;
	pb[-1] = 0xFF;
	pc[-1] = 0x00;

	/* the third plane, by the low nibble: bit 2 of the eight bytes, and 0 for a CR */
	const __m256i third = _mm256_setr_epi8(0, 0, 0, 0, 0, 0, -1, -1, 0, 0, 0, 0, 0, 0, 0, -1,
										   0, 0, 0, 0, 0, 0, -1, -1, 0, 0, 0, 0, 0, 0, 0, -1);
	const size_t iters = len / 224 + 1;
	const size_t blocks = (iters * 224 + 16 + 31) >> 5;
	for (size_t i = 0; i < blocks; i++)
	{
		const __m256i v = _mm256_loadu_si256((const __m256i *) (buf + 32 * i));
		const u32 a = (u32) _mm256_movemask_epi8(_mm256_slli_epi16(v, 3));
		const u32 b = (u32) _mm256_movemask_epi8(_mm256_slli_epi16(v, 4));
		const u32 c = (u32) _mm256_movemask_epi8(_mm256_shuffle_epi8(third, v));
		memcpy(pa + 4 * i, &a, 4);
		memcpy(pb + 4 * i, &b, 4);
		memcpy(pc + 4 * i, &c, 4);
	}

	const __m256i idx = _mm256_setr_epi8(0, 1, 2, 3, 4, 5, 6, 7, 7, 8, 9, 10, 11, 12, 13, 14,
										 0, 1, 2, 3, 4, 5, 6, 7, 7, 8, 9, 10, 11, 12, 13, 14);
	const __m256i ones = _mm256_set1_epi64x(-1);
	const __m256i own = _mm256_set1_epi64x((long long) 0xFFFFFFFFFFFFFF00ULL);
	const __m256i low56 = _mm256_set1_epi64x(0x00FFFFFFFFFFFFFFLL);
	const __m256i nib = _mm256_set1_epi8(0x0F);
	const __m256i lut = _mm256_setr_epi8(0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4,
										 0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4);
	__m256i bad = _mm256_setzero_si256();
	__m256i sum = _mm256_setzero_si256();

	for (size_t k = 0; k < iters; k++)
	{
		const __m256i A = window4(pa + 28 * k, idx);
		const __m256i B = window4(pb + 28 * k, idx);
		const __m256i C = window4(pc + 28 * k, idx);
		const __m256i Q = _mm256_and_si256(_mm256_and_si256(A, B), C);
		const __m256i NL = _mm256_andnot_si256(C, _mm256_andnot_si256(A, B));
		const __m256i NN = _mm256_xor_si256(NL, ones);
		__m256i smear = NL;

		const __m256i c1 = CONFLICT(1);
		const __m256i c2 = CONFLICT(2);
		const __m256i c3 = CONFLICT(3);
		const __m256i c4 = CONFLICT(4);
		const __m256i c5 = CONFLICT(5);
		const __m256i c6 = CONFLICT(6);
		const __m256i c7 = CONFLICT(7);
		/* a window of 9 symbols without LF below bit 56 is a line longer than 8 */
		smear = _mm256_or_si256(smear, _mm256_srli_epi64(NL, 8));
		bad = _mm256_or_si256(bad, _mm256_andnot_si256(smear, low56));

		const __m256i e3 = _mm256_or_si256(c3, c6);
		const __m256i e2 = _mm256_or_si256(_mm256_or_si256(c2, c4), c6);
		const __m256i e1 = _mm256_or_si256(_mm256_or_si256(_mm256_or_si256(c1, c5), c7),
										   _mm256_or_si256(e2, c3));

		const __m256i g0 = _mm256_and_si256(_mm256_and_si256(NL, _mm256_slli_epi64(NN, 1)), own);
		const __m256i g1 = _mm256_and_si256(g0, _mm256_add_epi64(e1, NN));
		const __m256i g2 = _mm256_and_si256(g1, _mm256_add_epi64(e2, NN));
		const __m256i g3 = _mm256_and_si256(g2, _mm256_add_epi64(e3, NN));
		const __m256i g4 = _mm256_and_si256(g3, _mm256_add_epi64(c4, NN));
		const __m256i g5 = _mm256_and_si256(g4, _mm256_add_epi64(c5, NN));
		const __m256i g6 = _mm256_and_si256(g5, _mm256_add_epi64(c6, NN));
		const __m256i g7 = _mm256_and_si256(g6, _mm256_add_epi64(c7, NN));

		/* a line of length n has an answer <= n and owns n + 1 bit positions: slide g[p] down
		 * by p inside its own line, the eight nested masks never overlap and one popcount of
		 * the union is the sum of the answers of the lane */
		const __m256i m01 = _mm256_or_si256(g0, _mm256_srli_epi64(g1, 1));
		const __m256i m23 = _mm256_or_si256(_mm256_srli_epi64(g2, 2), _mm256_srli_epi64(g3, 3));
		const __m256i m45 = _mm256_or_si256(_mm256_srli_epi64(g4, 4), _mm256_srli_epi64(g5, 5));
		const __m256i m67 = _mm256_or_si256(_mm256_srli_epi64(g6, 6), _mm256_srli_epi64(g7, 7));
		const __m256i m = _mm256_or_si256(_mm256_or_si256(m01, m23), _mm256_or_si256(m45, m67));
		const __m256i cnt = _mm256_add_epi8(_mm256_shuffle_epi8(lut, _mm256_and_si256(m, nib)),
			_mm256_shuffle_epi8(lut, _mm256_and_si256(_mm256_srli_epi64(m, 4), nib)));
		sum = _mm256_add_epi64(sum, _mm256_sad_epu8(cnt, _mm256_setzero_si256()));
	}
	if (__builtin_expect(!_mm256_testz_si256(bad, bad), 0))
	{
		return solve_generic(buf, len);
	}
	const __m128i half = _mm_add_epi64(_mm256_castsi256_si128(sum), _mm256_extracti128_si256(sum, 1));
	return (u64) _mm_cvtsi128_si64(half) + (u64) _mm_extract_epi64(half, 1);
}
#else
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
