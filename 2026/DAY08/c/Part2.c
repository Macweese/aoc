/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 8 Part 2
 * password: the same 16 letters, 100000000000000 letters further into the string
 *
 * Build:	gcc -O3 -march=native -fno-plt -o part2 Part2.c
 *				SSE4.1 / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part2 path		argument that opens as a file is a PATH
 *			./part2 "<raw>"		any other argument is DATA
 *			./part2				input.txt, ../input.txt, ../../input.txt, 2026/DAY08/input.txt
 *
 * Intuition
 * A step copies letters and does not look at them: the place that a letter comes from depends
 * on the length of the seed alone. So the long string of the seed abcdefgh is the answer for
 * every seed of 8 letters: its letter at a place says which letter of the seed is there.
 * The password is 10^14 letters into the string, but every letter there is a copy of a copy:
 * two copies back it is a letter with a number below 15,000. The letters 13,088 .. 14,569 of
 * the string of abcdefgh are in the program, and the password is 16 of them put through the
 * seed: one load and one pshufb. No square root at run time.
 *
 * Input structure (specific to my input)
 *   55 B, no line end at the end: seed thbdfwsv (8 letters), start 1458 (4 digits), length 16
 *   letter 100000000001458 is a copy of letter 26,533,002, and that is a copy of letter 13,546
 *   my checkout has the text with CR LF (57 B): both forms take the fast path
 *
 *  1.	Two copies by hand. Step n makes n letters, and with a seed of 8 letters the steps in
 *		front of it leave 8 + n (n - 1) / 2: letter m is letter j = m - 8 - n (n - 1) / 2 of its
 *		step and a copy of letter 2n - j. Step 14,142,136 makes the letters 99,999,998,250,189
 *		.. 100,000,012,392,324: letter 10^14 + s is a copy of letter 26,534,460 - s. Step 7,285
 *		makes the letters 26,531,979 .. 26,539,263: that one is a copy of letter 12,088 + s
 *		for every start s up to 2,466 (with its 16 letters). Each copy turns the order of the
 *		letters, two copies give it back.
 *
 *  2.	Table. pshufb reads the low 4 bits of a byte: the letters a .. h pick the bytes 1 .. 8
 *		of a register. The seed is loaded from the byte in front of it, with the space of
 *		"Seed: " as byte 0. The table is plain text and the seed needs no shift.
 *
 *  3.	Start. The four digits are four byte loads at fixed places. 1000 a + 100 b + 10 c + d
 *		is two multiplies and a few lea; the '0' of the four digits and the first start of
 *		the table are one constant in a lea.
 *
 *  4.	Gate. Every byte of the text has a least value and a span above it: 0 for a fixed
 *		byte, 25 for a letter, 9 for a digit, 6 for the last digit of the length (10 .. 16),
 *		255 behind the text. Per 16 bytes: subtract the least value, subtract the span with
 *		saturation, or. One ptest says if a byte is out of its span: the words, the 8 letters,
 *		the digits and the length in 17 instructions. The jump is predicted, and the load of
 *		the table does not wait for it.
 *
 *  5.	No 256 bit register. The same gate in two steps of 32 bytes is not slower back to back
 *		(61 tsc, 2.9 against 3.1 ns). After 2 ms with no 256 bit instruction it measures 157 to
 *		291 tsc against 73 to 81: the wide half of the vector units is off by then, and a
 *		program that runs one time is in that state. One 256 bit vpor in every turn of the
 *		loop that waits the 2 ms keeps the wide gate at 75 tsc, a 128 bit vpor does not.
 *
 *  6.	The other forms of the text go to a function of their own. In one function with the
 *		fast path, its registers were saved and its constants were loaded in front of every
 *		call: 79 tsc against 65 (with the first gate of point 7). It follows every letter
 *		back to the seed with whole square roots: any seed of two letters or more, any start,
 *		any length.
 *
 *  7.	Measured and rejected:
 *		one 32 bit load and two multiplies for the four digits: 63 tsc against 61
 *		the last add of the start in the address of the load (a shorter chain on paper):
 *		61 tsc, the same, and 3.3 against 3.1 ns back to back
 *		the gate with pminub, pcmpeqb and a mask of the bytes: 65 tsc against 61, it needs
 *		9 registers and Windows wants three of them saved
 *
 *  8.	Process floor: static aligned .bss storage, single short-terminated read(), write() out.
 *		The password is made behind "Part 2: " in the buffer that write() gets
 *
 * Measured on i7-7700K @ 4.20 GHz, Kaby Lake, GCC 16, steady state, i/o excluded:
 *   solve(input.txt)           :     61 tsc  ;; 3.1 ns back to back  (CR LF: the same)
 *   an empty call in the timer :     43 tsc
 *   after 2 ms of other work   :     80 tsc
 *   generic path               :             ;; 2.22 us, 715x
 *
 * NOTE: the fast path takes a seed of 8 small letters, a start of 4 digits from 1000 to 2466
 *       (a start above it is in another step) and a length from 10 to 16,
 *       with LF or CR LF, with or without a line end at the end. Any other text goes to the
 *       generic path. A seed of one letter has no letter 3 for step 2: the password is empty.
 *       A length of more than 65,536 is cut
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
#if defined(__SSE4_1__)
#include <immintrin.h>
#include <x86intrin.h>
#endif

#ifndef O_BINARY
#define O_BINARY 0
#endif

#define BUFFER_SIZE (1 << 16)
#define WORD_MAX (1 << 16)
/* letters between the start in the text and the password */
#define OFFSET 100000000000000ULL

#ifdef BENCH
#define KEEP __attribute__((noinline))
#else
#define KEEP
#endif

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;

static char g_buf[BUFFER_SIZE + 64] __attribute__((aligned(64)));
/* "Part 2: ", the password and a line feed */
static char g_out[8 + WORD_MAX + 64] __attribute__((aligned(64)));
#define g_word (g_out + 8)

/* floor of the square root */
static u64 root(const u64 x)
{
	if (x == 0)
	{
		return 0;
	}
	u64 r = 1ULL << ((65 - __builtin_clzll(x)) / 2);
	for (;;)
	{
		const u64 next = (r + x / r) / 2;
		if (next >= r)
		{
			return r;
		}
		r = next;
	}
}

/* the place in the seed of the letter at place p (from 0) of the long string. Step n appends
 * n letters and the steps in front of it n (n - 1) / 2: letter k of step n is at the place
 * size + n (n - 1) / 2 + k, and it is a copy of the letter at 2n - 2 - k */
static u64 origin(u64 p, const u64 size)
{
	while (p >= size)
	{
		const u64 q = p - size;
		const u64 n = (1 + root(8 * q + 1)) / 2;
		p = 2 * n - 2 - (q - n * (n - 1) / 2);
	}
	return p;
}

/* any seed of two letters or more, any start below 10^18, any length. The function is apart
 * from solve(): in one function its registers were saved and its constants were loaded in
 * front of the fast path */
static __attribute__((noinline, cold)) u64 solve_generic(const char *const buf, const size_t len)
{
	size_t i = 0;
	while (i < len && buf[i] != ':')
	{
		i++;
	}
	i += i < len;
	while (i < len && buf[i] == ' ')
	{
		i++;
	}
	const size_t seed = i;
	while (i < len && (u8) buf[i] > ' ')
	{
		i++;
	}
	const u64 size = i - seed;
	u64 value[2] = {0, 0};
	for (int k = 0; k < 2; k++)
	{
		while (i < len && (u8) (buf[i] - '0') > 9)
		{
			i++;
		}
		const size_t from = i;
		while (i < len && (u8) (buf[i] - '0') <= 9)
		{
			value[k] = value[k] * 10 + (u64) (buf[i] - '0');
			i++;
		}
		if (i == from || i - from > 18)
		{
			return 0;
		}
	}
	if (size < 2 || value[0] == 0)
	{
		return 0;
	}
	const u64 count = value[1] < WORD_MAX ? value[1] : WORD_MAX;
	const u64 first = value[0] - 1 + OFFSET;
	for (u64 k = 0; k < count; k++)
	{
		g_word[k] = buf[seed + origin(first + k, size)];
	}
	return count;
}

#if defined(__SSE4_1__)
/* the fast path takes a start from FIRST to LAST */
#define FIRST 1000u
#define LAST 2466u

/* the letters 13,088 .. 14,569 of the long string of the seed abcdefgh: the answer of this part for
 * that seed with the start 1000 and the length 1482 */
static const char g_text[] __attribute__((aligned(64))) =
		"gebcahgfdebcahggcdebcahefebcahgfdebcahggcdebcagfebcahgfdebcahggcdebhgfebcahgfdebcahggcdahgfebcahgfde"
		"bcahggdahgfebcahgfdebcahcahggcdebcahefgcdbcahgfdebcahggcdebcahefgebcahgfdebcahggcdebcahefebcahgfdebc"
		"ahggcdebcagfebcahgfdebcahggcdebhgfebcahgfdebcahggcdahgfebcahgfdebcahggdahgfebcahgfdebcaebcahggcdebca"
		"hefgcdbcahgfdebcahggcdebcahefgebcahgfdebcahggcdebcahefebcahgfdebcahggcdebcagfebcahgfdebcahggcdebhgfe"
		"bcahgfdebcahggcdahgfebcahgfdebcahggdahgfebcahgfdebcfdebcahggcdebcahefgcdbcahgfdebcahggcdebcahefgebca"
		"hgfdebcahggcdebcahefebcahgfdebcahggcdebcagfebcahgfdebcahggcdebhgfebcahgfdebcahggcdahgfebcahgfdebcahg"
		"gdahgfebcahgfdebhgfdebcahggcdebcahefgcdbcahgfdebcahggcdebcahefgebcahgfdebcahggcdebcahefebcahgfdebcah"
		"ggcdebcagfebcahgfdebcahggcdebhgfebcahgfdebcahggcdahgfebcahgfdebcahggdahgfebcahgfdecahgfdebcahggcdebc"
		"ahefgcdbcahgfdebcahggcdebcahefgebcahgfdebcahggcdebcahefebcahgfdebcahggcdebcagfebcahgfdebcahggcdebhgf"
		"ebcahgfdebcahggcdahgfebcahgfdebcahggdahgfebcahgfdebcahgfdebcahggcdebcahefgcdbcahgfdebcahggcdebcahefg"
		"ebcahgfdebcahggcdebcahefebcahgfdebcahggcdebcagfebcahgfdebcahggcdebhgfebcahgfdebcahggcdahgfebcahgfdeb"
		"cahggdahgfebcahgfcdebcahgfdebcahggcdebcahefgcdbcahgfdebcahggcdebcahefgebcahgfdebcahggcdebcahefebcahg"
		"fdebcahggcdebcagfebcahgfdebcahggcdebhgfebcahgfdebcahggcdahgfebcahgfdebcahggdahgfebcahgfgcdebcahgfdeb"
		"cahggcdebcahefgcdbcahgfdebcahggcdebcahefgebcahgfdebcahggcdebcahefebcahgfdebcahggcdebcagfebcahgfdebca"
		"hggcdebhgfebcahgfdebcahggcdahgfebcahgfdebcahggdahgfebcahhefgcdebcahgfdebcahggcdebc";

/* my input with LF and with CR LF: the least value of every byte, and how far above it a byte
 * can be: 0 for a fixed byte, 25 for a letter, 9 for a digit, 6 for the last digit of the
 * length (10 .. 16), 255 behind the text */
static const char g_low[2][64] __attribute__((aligned(64))) = {
			"Seed: aaaaaaaa\nPassword start: 0000\nPassword length: 10",
			"Seed: aaaaaaaa\r\nPassword start: 0000\r\nPassword length: 10"
		};
static const u8 g_span[2][64] __attribute__((aligned(64))) = {
			{[6 ... 13] = 25, [31 ... 34] = 9, [54] = 6, [55 ... 63] = 255},
			{[6 ... 13] = 25, [32 ... 35] = 9, [56] = 6, [57 ... 63] = 255}
		};

static inline __attribute__((always_inline)) u64 solve_fast(const char *const buf, const size_t len, const u32 cr)
{
	const u8 *const digit = (const u8 *) buf + 31 + cr;
	const u32 high = 1000u * digit[0] + 100u * digit[1];
	const u32 low = 10u * digit[2] + digit[3];
	const u32 at = high + low - (1111u * '0' + FIRST);
	__m128i out = _mm_setzero_si128();
	for (u32 i = 0; i < 64; i += 16)
	{
		const __m128i above = _mm_sub_epi8(_mm_loadu_si128((const __m128i *) (buf + i)),
											_mm_load_si128((const __m128i *) (g_low[cr] + i)));
		out = _mm_or_si128(out, _mm_subs_epu8(above, _mm_load_si128((const __m128i *) (g_span[cr] + i))));
	}
	if (__builtin_expect(!_mm_testz_si128(out, out) || at > LAST - FIRST, 0))
	{
		return solve_generic(buf, len);
	}
	const __m128i seed = _mm_loadu_si128((const __m128i *) (buf + 5));
	const __m128i from = _mm_loadu_si128((const __m128i *) (g_text + at));
	_mm_storeu_si128((__m128i *) g_word, _mm_shuffle_epi8(seed, from));
	return (u64) (u8) buf[54 + 2 * cr] - ('0' - 10);
}

static KEEP u64 solve(const char *const buf, size_t len)
{
	/* one line end behind the text is no part of it */
	len -= (size_t) (len > 0 && buf[len - 1] == '\n');
	len -= (size_t) (len > 0 && buf[len - 1] == '\r');
	if (len == 55)
	{
		return solve_fast(buf, len, 0);
	}
	if (len == 57)
	{
		return solve_fast(buf, len, 1);
	}
	return solve_generic(buf, len);
}
#else
static KEEP u64 solve(const char *const buf, const size_t len)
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
				"input.txt", "../input.txt", "../../input.txt", "2026/DAY08/input.txt"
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

static void print(const u64 count)
{
	memcpy(g_out, "Part 2: ", 8);
	g_word[count] = '\n';
	const ssize_t written = write(1, g_out, (size_t) count + 9);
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
#if defined(__SSE4_1__)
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
