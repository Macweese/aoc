/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 9 Part 2
 * print time of the board when all traces are one closed loop
 *
 * Build:	gcc -O3 -march=native -fno-plt -o part2 Part2.c
 *				AVX2+BMI2 / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part2 path		argument that opens as a file is a PATH
 *			./part2 "<raw>"		any other argument is DATA
 *			./part2				input.txt, ../input.txt, ../../input.txt, 2026/DAY09/input.txt
 *
 * Intuition
 * The two rules of Part 1 and one more: all traces are one closed loop, so the two ends of a
 * path have no link between them as long as the path is not the whole loop. The two rules
 * run on the bit planes of Part 1. The loop rule needs the paths, and a path is kept by its
 * ends only: a table gives for an end the number of the tile at the other end. A link joins
 * two paths with two loads and two stores, and "the two ends are side by side" is a compare
 * of two numbers. The paths of the first 17,767 links are not made link by link: a run of
 * links in a row is two bits per tile and a run of links between rows is a count in a byte,
 * and both are made for 32 tiles at a time.
 *
 * Input structure (specific to my input)
 *   19,739 B: 140 rows of 140 tiles with LF, no line end at the end. 608 obstructions,
 *   5,767 known traces, 13,225 damaged traces
 *   the two rules give 17,767 of the 18,992 links: 861 paths, and 364 tiles with no link
 *   the links in a row are 5,963 runs: 4,259 of 1 link, 1,078 of 2, 344 of 3 and 282 longer
 *   ones. The links between rows are 5,895 runs: 4,148 of 1, 1,076 of 2, 356 of 3 and 315
 *   longer ones. No run has more than 13 links
 *   the loop rule fires 508 times in 5 rounds (374, 89, 32, 10, 3), and the two rules then
 *   give 909, 214, 76, 20 and 6 links: the 1,225 that were open
 *   no guess is needed: the rules fix all 18,992 traces
 *   my checkout has the text with CR LF (19,878 B): both forms take the fast path
 *
 *  1.	Two rules. The text, the planes, the sweeps and the marks are those of Part 1.
 *
 *  2.	Numbers. A tile has the number 160 * row + column: a row is 5 groups of 32 tiles, and
 *		a number is 16 bits. g_end[t] is the other end of the path that tile t is an end of.
 *		A tile with no link is a path of one tile. A tile that is no end keeps an old number:
 *		it has two links, and no join reads it again.
 *
 *  3.	Runs in a row. The two ends of a run of n links are n tiles apart. For n of 1, 2 and
 *		3 that is two bits per tile, made in the bit planes with shifts: the first tile of a
 *		run has a link to the right and none to the left, and the links 1 and 2 tiles to the
 *		right give the length. The last tile is the same from the other side with a minus.
 *		vpshufb and vpcmpeqb turn 32 bits into 32 bytes, and one subtract from the tile
 *		numbers makes 16 entries of g_end per store. The 282 runs of 4 links or more are a
 *		list: a window of 64 bits of the plane and tzcnt give the length.
 *
 *  4.	Runs between rows. A byte per tile counts the links up in one line: one more than the
 *		tile above has, or 0 for a tile with no link up. That is one subtract and one and for
 *		32 tiles. The tile at the low end of a run (a link up, no link down) joins the path
 *		of the tile at the top, which is that count of rows above it: one join per run, and
 *		no step through the tiles of the run.
 *
 *  5.	List with no jump. The low ends of a row are bits. For 16 tiles, pdep puts the bits
 *		into the low bits of 16 nibbles and a multiply by 15 fills the nibbles. pext with
 *		that mask takes the nibbles of 0xFEDCBA9876543210 that have a bit: the column numbers,
 *		packed. vpmovzxbd, a shift, an or and an and make 16 numbers of 16 bits, the number
 *		of the row is added, and one store writes 32 bytes at the end of the list. popcnt
 *		moves the end. No jump depends on a bit.
 *
 *  6.	Join. a = end[top], b = end[low], end[a] = b, end[b] = a. A join can read what the
 *		join in front of it writes, and the processor starts that load before it knows the
 *		address of the store: a wrong guess runs the join again. In row order, 2,248 of the
 *		5,895 joins read an entry that the join in front of them wrote. So the list is cut
 *		into 8 parts and the joins come from the 8 parts in turn: 4 joins of that kind are
 *		left, and tiles that are near in the list stay near in the cache.
 *
 *  7.	Closed loop. A join of the two ends of one path closes a loop. It is counted with a
 *		jump that is taken one time per board.
 *
 *  8.	Loop rule for all paths. The board is at rest, so a tile with an open link is an end
 *		and its entry is true. vpcmpeqw compares 16 entries with the numbers of the tiles to
 *		the right and with the numbers of the tiles below: a hit is a path with its two ends
 *		side by side. The link between them goes off if it is not known, and its rows get a
 *		mark. A path that has all tiles has its last link at that time: its ends have no
 *		other open link, so the two rules gave it.
 *
 *  9.	Rounds. The marked rows come to rest (point 6 of Part 1). The new links are the xor
 *		of the planes with the planes that the paths know. They are joined one by one in 8
 *		streams, the links in a row first. A join gives the two ends of the new path: a table
 *		by the 9 low bits of their difference says if they can be side by side, and that pair
 *		is kept. Behind all joins a pair is still a path if the two tiles name each other,
 *		and then the link between them goes off. My input needs 5 rounds.
 *
 * 10.	Proof. Every step of the fast path is one of the three rules, so every link that it
 *		sets is in every answer. At the end the score pass tests that every tile has two
 *		links and that no link is on and off, and the joins must have closed one loop. Then
 *		the board is an answer, so it is the only one, and the rules give it in any order. A
 *		board that fails goes to the generic path, which also counts the tiles that the rules
 *		leave open.
 *
 * 11.	Print time. As in Part 1, with one more test: every tile that is no obstruction has a
 *		base time.
 *
 * 12.	Measured and rejected (cycles of the stage, against the kept form in the same run):
 *		the joins of the runs in list order: 44,000 to 48,000 against 20,000 to 22,000
 *		4 streams: 21,100 to 24,600, 16 streams: 24,900 to 25,600, against 21,000 to 21,500
 *		the list in 2 to 16 blocks of rows with 4 or 8 streams per block: 23,900 to 35,200
 *		against 21,800 to 24,900
 *		the list in column order: 41,000 to 44,000
 *		a loop with no unroll over 8 to 96 places of the list: 23,000 to 38,000
 *		the two halves of each stream in turn: 25,000 to 26,000
 *		the addresses of the two stores in registers: 23,000 to 23,500 against 21,000 to
 *		21,500
 *		prefetch of the entries of the next joins: 33,000 against 26,000
 *		a table with the number of the top tile in place of the count: no gain in the joins,
 *		1,500 to 2,000 more for the rows
 *		the row planes read by the row that writes them, with no rows between: 25,200 to
 *		26,000 for the paths of the rows against 22,300 to 25,400
 *		the numbers of the new links with no jump, with 1, 2 or 3 slots per word that are
 *		always written: 17,100, 18,600 and 21,900 against 14,600
 *		new links from the rows that had a turn only: 30,706 ns against 30,402
 *		one more sweep over all rows at the start of the first round: 25,800 to 27,700 for
 *		the rows of the rounds against 26,600 to 27,100
 *		for the rows, see Part 1
 *
 * 13.	The generic path is the first solution: one tile and one link at a time with a stack,
 *		and the other end of the path per tile, for a board of 256 by 256 at most.
 *
 * 14.	Process floor: static aligned .bss storage, single short-terminated read(), write() out
 *
 * Measured on i7-7700K @ 4.20 GHz, Kaby Lake, GCC 16, steady state, i/o excluded:
 *   text to planes, two rules  :    27,980 tsc
 *   + paths of the rows        :    47,870 tsc
 *   + runs between rows        :    67,930 tsc
 *   + loop rule for all paths  :    73,570 tsc
 *   + 5 rounds                 :   119,490 tsc
 *   solve(input.txt)           :   124,730 tsc  ;; 30.0 us back to back  (CR LF: 124,350 tsc)
 *   after 2 ms of other work   :   144,910 tsc
 *   generic path               : 3,426,110 tsc  ;; 825 us, 27x
 *
 * NOTE: the fast path takes a board of 140 by 140 with the eight tile characters, with LF
 *       or CR LF, with or without a line end at the end, and it needs AVX2 and BMI2. Any
 *       other text goes to the generic path. A board that the rules do not fix gives
 *       "N tiles need a guess" and the return value 1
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
#if defined(__AVX2__) && defined(__BMI2__)
#include <immintrin.h>
#include <x86intrin.h>
#endif

#ifndef O_BINARY
#define O_BINARY 0
#endif

#define BUFFER_SIZE (1 << 17)
/* the generic path: a board of MAX by MAX at most, with a border of obstructions around it */
#define MAX 256
#define W (MAX + 2)
/* the fast path: my board is SIDE by SIDE */
#define SIDE 140

#ifdef BENCH
#define KEEP __attribute__((noinline))
#else
#define KEEP
#endif

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

enum { UP = 1, RIGHT = 2, DOWN = 4, LEFT = 8 };

static char g_text[BUFFER_SIZE + 64] __attribute__((aligned(64)));

/* by direction: the step to the next tile, the same link seen from there */
static const int g_step[9] = {0, -W, 1, 0, W, 0, 0, 0, -1};
static const u8 g_back[9] = {0, DOWN, LEFT, 0, UP, 0, 0, 0, RIGHT};
/* by the two directions of a trace: its base print time (| - F 7 L J) */
static const u8 g_base[16] = {[UP | DOWN] = 2, [LEFT | RIGHT] = 3, [DOWN | RIGHT] = 5, [DOWN | LEFT] = 7,
							  [UP | RIGHT] = 11, [UP | LEFT] = 13};

/* generic path: obstructions, the directions of a tile with a link and with no link */
static u8 g_wall[W * W], g_on[W * W], g_off[W * W];
/* a link is set one time on and one time off at most, and each time for two tiles */
static int g_stack[8 * W * W], g_top;

/* generic path: the other end of the path that a tile is an end of */
static int g_other[W * W];
static int g_tiles, g_joined;
/* the count of tiles that the rules do not fix */
static int g_open;

/* the link of a tile in one direction is there (state 1) or not (state 0) */
static void set(const int tile, const int dir, const int state)
{
	u8 *const links = state ? g_on : g_off;
	const int next = tile + g_step[dir];
	if (links[tile] & dir)
	{
		return;
	}
	links[tile] |= (u8) dir;
	links[next] |= g_back[dir];
	g_stack[g_top++] = tile;
	g_stack[g_top++] = next;
	if (state)
	{
		const int a = g_other[tile], b = g_other[next];
		g_other[a] = b;
		g_other[b] = a;
		g_joined++;
		/* the two ends of a path that is not the whole loop: no link between them */
		const int gap = b - a;
		const int across = gap == 1 ? RIGHT : gap == -1 ? LEFT : gap == W ? DOWN : gap == -W ? UP : 0;
		if (g_joined < g_tiles - 1 && across && !((g_on[a] | g_off[a]) & across))
		{
			set(a, across, 0);
		}
	}
}

/* two links: no other one. Two directions with no link: the other two have one */
static void settle(const int tile)
{
	if (g_wall[tile])
	{
		return;
	}
	const int with = __builtin_popcount(g_on[tile]), without = __builtin_popcount(g_off[tile]);
	if (with + without == 4 || (with != 2 && without != 2))
	{
		return;
	}
	for (int dir = UP; dir <= LEFT; dir <<= 1)
	{
		if (!((g_on[tile] | g_off[tile]) & dir))
		{
			set(tile, dir, without == 2);
		}
	}
}

/* any board: one tile and one link at a time. The answer, or ~0 with the count of open tiles */
__attribute__((noinline, cold)) static u64 solve_generic(const char *text, const size_t length, int *const open)
{
	static u8 shape[W * W];
	static const u8 by_char[256] = {['|'] = UP | DOWN, ['-'] = LEFT | RIGHT, ['F'] = DOWN | RIGHT,
									['7'] = DOWN | LEFT, ['L'] = UP | RIGHT, ['J'] = UP | LEFT};
	memset(g_wall, 1, sizeof(g_wall));
	memset(g_on, 0, sizeof(g_on));
	memset(g_off, 0, sizeof(g_off));
	g_top = 0;
	int height = 0, width = 0;
	size_t at = 0;
	while (at < length && height < MAX)
	{
		size_t end = at;
		while (end < length && text[end] != '\n')
		{
			end++;
		}
		size_t size = 0;
		while (at + size < end && text[at + size] != '\r')
		{
			size++;
		}
		if (size)
		{
			width = size < MAX ? (int) size : MAX;
			for (int x = 0; x < width; x++)
			{
				const int tile = (height + 1) * W + x + 1;
				g_wall[tile] = text[at + (size_t) x] == '#';
				shape[tile] = by_char[(u8) text[at + (size_t) x]];
			}
			height++;
		}
		at = end + 1;
	}
	g_tiles = 0;
	g_joined = 0;
	for (int tile = 0; tile < W * W; tile++)
	{
		g_other[tile] = tile;
		g_tiles += !g_wall[tile];
	}
	for (int y = 1; y <= height; y++)
	{
		for (int x = 1; x <= width; x++)
		{
			const int tile = y * W + x;
			for (int dir = UP; dir <= LEFT; dir <<= 1)
			{
				if (g_wall[tile])
				{
					continue;
				}
				if (g_wall[tile + g_step[dir]])
				{
					g_off[tile] |= (u8) dir;
				}
				else if (shape[tile])
				{
					set(tile, dir, (shape[tile] & dir) != 0);
				}
			}
		}
	}
	for (int y = 1; y <= height; y++)
	{
		for (int x = 1; x <= width; x++)
		{
			g_stack[g_top++] = y * W + x;
			while (g_top)
			{
				settle(g_stack[--g_top]);
			}
		}
	}
	u64 total = 0;
	*open = 0;
	for (int y = 1; y <= height; y++)
	{
		for (int x = 1; x <= width; x++)
		{
			const int tile = y * W + x;
			if (!g_wall[tile] && (g_on[tile] | g_off[tile]) == 15)
			{
				total += (u64) g_base[g_on[tile]] * (u64) (y + 1000 * (x - 1));
			}
			else
			{
				*open += !g_wall[tile];
			}
		}
	}
	return total;
}

#if defined(__AVX2__) && defined(__BMI2__)
/* fast path: a row of links is 140 bits of 256, bit x is the tile at column x. on and off: the link is
 * there, the link is not there. h: the link of tile x and tile x + 1. v at index y: the link of row y - 1
 * and row y */
static u64 g_hon[SIDE][4] __attribute__((aligned(32))), g_hoff[SIDE][4] __attribute__((aligned(32)));
static u64 g_von[SIDE + 1][4] __attribute__((aligned(32))), g_voff[SIDE + 1][4] __attribute__((aligned(32)));
static u64 g_obstruction[SIDE][4] __attribute__((aligned(32)));
#define ROW(plane, y) (*(__m256i *) (plane)[y])
/* per row: the tiles with an up, a down and a right bit in their code */
static u64 g_code[SIDE][3][4] __attribute__((aligned(32)));
static const u64 g_full[4] __attribute__((aligned(32))) = {~0ULL, ~0ULL, (1ULL << (SIDE - 128)) - 1, 0};
static const u64 g_first[4] __attribute__((aligned(32))) = {1, 0, 0, 0};
static const u64 g_last[4] __attribute__((aligned(32))) = {0, 0, 1ULL << (SIDE - 129), 0};
/* by (c ^ c >> 4) & 15: the tile with that index, and its code: 128 up, 64 down, 32 right, all of them for
 * an obstruction, none for a damaged trace. A trace with one bit has its other link to the left */
static const u8 g_tile_of[16] __attribute__((aligned(16))) = {1, '#', 'F', 0, '7', 0, 0, 0,
															   'L', 0, 0, '|', '.', 0, 'J', '-'};
static const u8 g_code_of[16] __attribute__((aligned(16))) = {0, 224, 96, 0, 64, 0, 0, 0,
															   160, 0, 0, 192, 0, 0, 128, 32};

static inline __m256i left1(const __m256i bits)
{
	return _mm256_or_si256(_mm256_add_epi64(bits, bits),
						   _mm256_permute4x64_epi64(_mm256_srli_epi64(bits, 63), 0x93));
}

static inline __m256i right1(const __m256i bits)
{
	return _mm256_or_si256(_mm256_srli_epi64(bits, 1),
						   _mm256_permute4x64_epi64(_mm256_slli_epi64(bits, 63), 0xF9));
}

/* the links that the text gives. Not 0: the text is not 140 rows of 140 known tiles */
static inline u32 build(const char *const text, const size_t stride)
{
	const __m256i low4 = _mm256_set1_epi8(15);
	const __m256i code_of = _mm256_broadcastsi128_si256(_mm_load_si128((const __m128i *) g_code_of));
	const __m256i tile_of = _mm256_broadcastsi128_si256(_mm_load_si128((const __m128i *) g_tile_of));
	const char first = stride == SIDE + 1 ? '\n' : '\r';
	__m256i same = _mm256_set1_epi8(-1);
	u32 ends = 0;
	for (int y = 0; y < SIDE; y++)
	{
		const char *const row = text + (size_t) y * stride;
		u32 mask[3][5];
		for (int k = 0; k < 5; k++)
		{
			const __m256i tiles = _mm256_loadu_si256((const __m256i *) (row + (k < 4 ? 32 * k : SIDE - 32)));
			const __m256i index = _mm256_and_si256(_mm256_xor_si256(tiles, _mm256_srli_epi16(tiles, 4)), low4);
			const __m256i code = _mm256_shuffle_epi8(code_of, index);
			same = _mm256_and_si256(same, _mm256_cmpeq_epi8(_mm256_shuffle_epi8(tile_of, index), tiles));
			mask[0][k] = (u32) _mm256_movemask_epi8(code);
			mask[1][k] = (u32) _mm256_movemask_epi8(_mm256_add_epi8(code, code));
			mask[2][k] = (u32) _mm256_movemask_epi8(_mm256_slli_epi16(code, 2));
		}
		for (int k = 0; k < 3; k++)
		{
			g_code[y][k][0] = mask[k][0] | (u64) mask[k][1] << 32;
			g_code[y][k][1] = mask[k][2] | (u64) mask[k][3] << 32;
			g_code[y][k][2] = mask[k][4] >> (160 - SIDE);
		}
		if (y < SIDE - 1)
		{
			ends |= (u32) (row[SIDE] ^ first) | (u32) (row[stride - 1] ^ '\n');
		}
	}
	const __m256i full = _mm256_load_si256((const __m256i *) g_full);
	const __m256i last = _mm256_load_si256((const __m256i *) g_last);
	__m256i has_down = _mm256_setzero_si256(), no_down = full, edge = _mm256_setzero_si256();
	for (int y = 0; y < SIDE; y++)
	{
		const __m256i up = _mm256_load_si256((const __m256i *) g_code[y][0]);
		const __m256i down = _mm256_load_si256((const __m256i *) g_code[y][1]);
		const __m256i right = _mm256_load_si256((const __m256i *) g_code[y][2]);
		const __m256i wall = _mm256_and_si256(_mm256_and_si256(up, down), right);
		const __m256i any = _mm256_or_si256(_mm256_or_si256(up, down), right);
		const __m256i has_up = _mm256_andnot_si256(wall, up);
		const __m256i has_right = _mm256_andnot_si256(wall, right);
		const __m256i has_left = _mm256_andnot_si256(wall, _mm256_xor_si256(_mm256_xor_si256(up, down), right));
		ROW(g_von, y) = _mm256_or_si256(has_down, has_up);
		ROW(g_voff, y) = _mm256_or_si256(no_down, _mm256_andnot_si256(has_up, any));
		ROW(g_hon, y) = _mm256_or_si256(has_right, right1(has_left));
		ROW(g_hoff, y) = _mm256_or_si256(_mm256_or_si256(_mm256_andnot_si256(has_right, any), last),
									right1(_mm256_andnot_si256(has_left, any)));
		ROW(g_obstruction, y) = wall;
		edge = _mm256_or_si256(edge, has_left);
		has_down = _mm256_andnot_si256(wall, down);
		no_down = _mm256_andnot_si256(has_down, any);
	}
	ROW(g_von, SIDE) = has_down;
	ROW(g_voff, SIDE) = full;
	return ends | (u32) !_mm256_testc_si256(same, _mm256_set1_epi8(-1))
		   | (u32) !_mm256_testz_si256(edge, _mm256_load_si256((const __m256i *) g_first));
}

/* two of three */
static inline __m256i two_of(const __m256i a, const __m256i b, const __m256i c)
{
	return _mm256_or_si256(_mm256_and_si256(a, b), _mm256_and_si256(c, _mm256_or_si256(a, b)));
}

/* the links of a row for the two rules, in registers */
struct row
{
	__m256i both_on, any_on, both_off, any_off, both_edge, hon, hoff, lon, loff, fresh;
};

static inline __attribute__((always_inline)) void take_row(struct row *const r, const int y)
{
	const __m256i wall = ROW(g_obstruction, y);
	const __m256i uon = ROW(g_von, y), uoff = ROW(g_voff, y), don = ROW(g_von, y + 1), doff = ROW(g_voff, y + 1);
	r->both_on = _mm256_and_si256(uon, don);
	r->any_on = _mm256_or_si256(uon, don);
	r->both_off = _mm256_andnot_si256(wall, _mm256_and_si256(uoff, doff));
	r->any_off = _mm256_andnot_si256(wall, _mm256_or_si256(uoff, doff));
	/* the tile at the left edge has no link to the left */
	r->both_edge = _mm256_or_si256(r->both_off, _mm256_and_si256(r->any_off,
																  _mm256_load_si256((const __m256i *) g_first)));
	r->hon = ROW(g_hon, y);
	r->hoff = ROW(g_hoff, y);
}

/* the two rules for all tiles of a row at a time: a link is off if two of the other three links of its
 * tile are on, and on if two of the other three are off */
static inline __attribute__((always_inline)) void turn_row(struct row *const r)
{
	r->lon = left1(r->hon);
	r->loff = left1(r->hoff);
	const __m256i right_on = _mm256_or_si256(r->both_edge, _mm256_and_si256(r->any_off, r->loff));
	const __m256i left_on = _mm256_or_si256(r->both_off, _mm256_and_si256(r->any_off, r->hoff));
	const __m256i right_off = _mm256_or_si256(r->both_on, _mm256_and_si256(r->any_on, r->lon));
	const __m256i left_off = _mm256_or_si256(r->both_on, _mm256_and_si256(r->any_on, r->hon));
	const __m256i more_on = _mm256_or_si256(right_on, right1(left_on));
	const __m256i more_off = _mm256_or_si256(right_off, right1(left_off));
	r->fresh = _mm256_or_si256(_mm256_andnot_si256(r->hon, more_on), _mm256_andnot_si256(r->hoff, more_off));
	r->hon = _mm256_or_si256(r->hon, more_on);
	r->hoff = _mm256_or_si256(r->hoff, more_off);
}

/* the links up and down do not change the links of the row, so they are set one time behind the turns.
 * mark[y + 1] is for row y: a row with a new link to it is marked, by marks the row above (1) and the
 * row below (2), and with self the row itself if its last turn gave a link */
static inline __attribute__((always_inline)) void leave_row(const struct row *const r, const int y,
															const int self, const int marks, u8 *const mark)
{
	const __m256i wall = ROW(g_obstruction, y);
	const __m256i uon = ROW(g_von, y), uoff = ROW(g_voff, y), don = ROW(g_von, y + 1), doff = ROW(g_voff, y + 1);
	/* lon and loff are the links in front of the last turn */
	const __m256i edge_off = _mm256_or_si256(r->loff, _mm256_load_si256((const __m256i *) g_first));
	const __m256i up_on = _mm256_or_si256(uon, _mm256_andnot_si256(wall, two_of(r->hoff, edge_off, doff)));
	const __m256i down_on = _mm256_or_si256(don, _mm256_andnot_si256(wall, two_of(r->hoff, edge_off, uoff)));
	const __m256i up_off = _mm256_or_si256(uoff, two_of(r->hon, r->lon, don));
	const __m256i down_off = _mm256_or_si256(doff, two_of(r->hon, r->lon, uon));
	if (self)
	{
		mark[y + 1] = (u8) !_mm256_testz_si256(r->fresh, r->fresh);
	}
	if (marks & 1)
	{
		const __m256i above = _mm256_or_si256(_mm256_xor_si256(up_on, uon), _mm256_xor_si256(up_off, uoff));
		mark[y] |= (u8) !_mm256_testz_si256(above, above);
	}
	if (marks & 2)
	{
		const __m256i below = _mm256_or_si256(_mm256_xor_si256(down_on, don),
											  _mm256_xor_si256(down_off, doff));
		mark[y + 2] |= (u8) !_mm256_testz_si256(below, below);
	}
	ROW(g_hon, y) = r->hon;
	ROW(g_hoff, y) = r->hoff;
	ROW(g_von, y) = up_on;
	ROW(g_voff, y) = up_off;
	ROW(g_von, y + 1) = down_on;
	ROW(g_voff, y + 1) = down_off;
}

/* a row with a fixed count of turns */
static inline __attribute__((always_inline)) void settle_fixed(const int y, const int turns, const int marks,
															   u8 *const mark)
{
	struct row r;
	take_row(&r, y);
	for (int turn = 0; turn < turns; turn++)
	{
		turn_row(&r);
	}
	leave_row(&r, y, marks != 0, marks, mark);
}

/* two rows that are not side by side, turn by turn: the turns of a row wait for each other, and the
 * turns of the other row fill the wait */
static inline __attribute__((always_inline)) void settle_pair(const int ya, const int yb, const int turns,
															  const int marks_a, const int marks_b,
															  u8 *const mark)
{
	struct row a, b;
	take_row(&a, ya);
	take_row(&b, yb);
	for (int turn = 0; turn < turns; turn++)
	{
		turn_row(&a);
		turn_row(&b);
	}
	leave_row(&a, ya, marks_a != 0, marks_a, mark);
	leave_row(&b, yb, marks_b != 0, marks_b, mark);
}

/* a row as long as a link of the row is new */
static inline __attribute__((always_inline)) void settle_row(const int y, u8 *const mark)
{
	struct row r;
	take_row(&r, y);
	do
	{
		turn_row(&r);
	}
	while (!_mm256_testz_si256(r.fresh, r.fresh));
	leave_row(&r, y, 0, 3, mark);
}

#define TURNS1 2
#define TURNS2 3
#define TURNS3 2

/* the marked rows only, up and down in turn, until no row is marked. Not 0: a row was marked */
static inline u32 settle_marked(u8 *const mark)
{
	int y = SIDE - 1, step = -1;
	u32 any = 0;
	for (;;)
	{
		u32 work = 0;
		for (int count = 0; count < SIDE; count++, y += step)
		{
			if (mark[y + 1])
			{
				mark[y + 1] = 0;
				settle_row(y, mark);
				work = 1;
			}
		}
		if (!work)
		{
			break;
		}
		any = 1;
		step = -step;
		y += step;
	}
	return any;
}

/* all rows, two at a time, from the first and the last row to the middle, with a fixed count of turns.
 * The marks say what is left to do */
static inline __attribute__((always_inline)) void sweep_in(const int turns, u8 *const mark)
{
	for (int y = 0; y < SIDE / 2 - 1; y++)
	{
		settle_pair(y, SIDE - 1 - y, turns, 1, 2, mark);
	}
	settle_fixed(SIDE / 2 - 1, turns, 1, mark);
	settle_fixed(SIDE / 2, turns, 3, mark);
}

/* all rows with a fixed count of turns: no jump there depends on the board. Two rows at a time, from
 * the first and the last row to the middle, back, and to the middle again. Then the marked rows */
static inline void settle_board(u8 *const mark)
{
	memset(mark, 0, SIDE + 2);
	for (int y = 0; y < SIDE / 2 - 1; y++)
	{
		settle_pair(y, SIDE - 1 - y, TURNS1, 0, 0, mark);
	}
	settle_fixed(SIDE / 2 - 1, TURNS1, 0, mark);
	settle_fixed(SIDE / 2, TURNS1, 0, mark);
	for (int y = SIDE / 2 - 2; y >= 0; y--)
	{
		settle_pair(y, SIDE - 1 - y, TURNS2, 0, 0, mark);
	}
	sweep_in(TURNS3, mark);
	settle_marked(mark);
}

/* by plane of the base print time (1, 2, 4, 8) and by 4 tiles: the sum of the times, and the sum of
 * time by place in the 4 */
static const u8 g_count_of[4][16] __attribute__((aligned(16))) = {
	{0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4},
	{0, 2, 2, 4, 2, 4, 4, 6, 2, 4, 4, 6, 4, 6, 6, 8},
	{0, 4, 4, 8, 4, 8, 8, 12, 4, 8, 8, 12, 8, 12, 12, 16},
	{0, 8, 8, 16, 8, 16, 16, 24, 8, 16, 16, 24, 16, 24, 24, 32}};
static const u8 g_place_of[4][16] __attribute__((aligned(16))) = {
	{0, 0, 1, 1, 2, 2, 3, 3, 3, 3, 4, 4, 5, 5, 6, 6},
	{0, 0, 2, 2, 4, 4, 6, 6, 6, 6, 8, 8, 10, 10, 12, 12},
	{0, 0, 4, 4, 8, 8, 12, 12, 12, 12, 16, 16, 20, 20, 24, 24},
	{0, 0, 8, 8, 16, 16, 24, 24, 24, 24, 32, 32, 40, 40, 48, 48}};
/* the number of a group of 4 tiles in its row: 0, 2, 4.. for the low half of a byte, 1, 3, 5.. for the
 * high half */
static const u8 g_even[32] __attribute__((aligned(32))) = {
	0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30,
	32, 34, 36, 38, 40, 42, 44, 46, 48, 50, 52, 54, 56, 58, 60, 62};
static const u8 g_odd[32] __attribute__((aligned(32))) = {
	1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31,
	33, 35, 37, 39, 41, 43, 45, 47, 49, 51, 53, 55, 57, 59, 61, 63};

static inline u64 sum64(const __m256i lanes)
{
	const __m128i half = _mm_add_epi64(_mm256_castsi256_si128(lanes), _mm256_extracti128_si256(lanes, 1));
	return (u64) _mm_cvtsi128_si64(half) + (u64) _mm_extract_epi64(half, 1);
}

/* the print time of the tiles with two links. *wrong is not 0 for a board with no answer: a link that is
 * there and not there, a tile with three links, a trace with one link at most. With whole, also for a
 * trace that has not two links */
static inline __attribute__((always_inline)) u64 print_time(const int whole, u32 *const wrong)
{
	const __m256i first = _mm256_load_si256((const __m256i *) g_first);
	const __m256i low4 = _mm256_set1_epi8(15);
	const __m256i even = _mm256_load_si256((const __m256i *) g_even);
	const __m256i odd = _mm256_load_si256((const __m256i *) g_odd);
	const __m256i zero = _mm256_setzero_si256();
	__m256i count_of[4], place_of[4];
	for (int k = 0; k < 4; k++)
	{
		count_of[k] = _mm256_broadcastsi128_si256(_mm_load_si128((const __m128i *) g_count_of[k]));
		place_of[k] = _mm256_broadcastsi128_si256(_mm_load_si128((const __m128i *) g_place_of[k]));
	}
	__m256i bad = _mm256_and_si256(ROW(g_von, SIDE), ROW(g_voff, SIDE));
	__m256i below = zero, rows = zero, groups = zero, places = zero;
	const __m256i all = _mm256_load_si256((const __m256i *) g_full);
	for (int y = SIDE - 1; y >= 0; y--)
	{
		const __m256i hon = ROW(g_hon, y), hoff = ROW(g_hoff, y);
		const __m256i uon = ROW(g_von, y), uoff = ROW(g_voff, y), don = ROW(g_von, y + 1), doff = ROW(g_voff, y + 1);
		const __m256i lon = left1(hon), loff = _mm256_or_si256(left1(hoff), first);
		const __m256i both_v = _mm256_and_si256(uon, don), any_v = _mm256_or_si256(uon, don);
		const __m256i both_h = _mm256_and_si256(hon, lon), any_h = _mm256_or_si256(hon, lon);
		const __m256i three = _mm256_or_si256(_mm256_and_si256(both_v, any_h), _mm256_and_si256(both_h, any_v));
		const __m256i none = _mm256_or_si256(
			_mm256_and_si256(_mm256_and_si256(uoff, doff), _mm256_or_si256(hoff, loff)),
			_mm256_and_si256(_mm256_and_si256(hoff, loff), _mm256_or_si256(uoff, doff)));
		bad = _mm256_or_si256(bad, _mm256_or_si256(_mm256_and_si256(hon, hoff), _mm256_and_si256(uon, uoff)));
		bad = _mm256_or_si256(bad, _mm256_or_si256(three, _mm256_andnot_si256(ROW(g_obstruction, y), none)));
		/* the base print time of a tile as 4 bits: 2 | 3 - 5 F 7 7 11 L 13 J */
		__m256i plane[4];
		plane[0] = _mm256_or_si256(both_h, _mm256_and_si256(any_v, any_h));
		plane[1] = _mm256_or_si256(_mm256_or_si256(both_v, both_h),
								   _mm256_or_si256(_mm256_and_si256(don, lon), _mm256_and_si256(uon, hon)));
		plane[2] = _mm256_or_si256(_mm256_and_si256(don, any_h), _mm256_and_si256(uon, lon));
		plane[3] = _mm256_and_si256(uon, any_h);
		if (whole)
		{
			bad = _mm256_or_si256(bad, _mm256_andnot_si256(
				_mm256_or_si256(_mm256_or_si256(plane[0], plane[1]), ROW(g_obstruction, y)), all));
		}
		__m256i count_low = zero, count_high = zero, place = zero;
		for (int k = 0; k < 4; k++)
		{
			const __m256i low = _mm256_and_si256(plane[k], low4);
			const __m256i high = _mm256_and_si256(_mm256_srli_epi16(plane[k], 4), low4);
			count_low = _mm256_add_epi8(count_low, _mm256_shuffle_epi8(count_of[k], low));
			count_high = _mm256_add_epi8(count_high, _mm256_shuffle_epi8(count_of[k], high));
			place = _mm256_add_epi8(place, _mm256_add_epi8(_mm256_shuffle_epi8(place_of[k], low),
														   _mm256_shuffle_epi8(place_of[k], high)));
		}
		/* a row counts one time for itself and one time for every row above it */
		below = _mm256_add_epi64(below, _mm256_sad_epu8(_mm256_add_epi8(count_low, count_high), zero));
		rows = _mm256_add_epi64(rows, below);
		groups = _mm256_add_epi32(groups, _mm256_madd_epi16(
			_mm256_add_epi16(_mm256_maddubs_epi16(count_low, even), _mm256_maddubs_epi16(count_high, odd)),
			_mm256_set1_epi16(1)));
		places = _mm256_add_epi64(places, _mm256_sad_epu8(place, zero));
	}
	const __m256i wide = _mm256_add_epi64(_mm256_and_si256(groups, _mm256_set1_epi64x(0xFFFFFFFF)),
										  _mm256_srli_epi64(groups, 32));
	*wrong = (u32) !_mm256_testz_si256(bad, bad);
	return sum64(rows) + 1000 * (4 * sum64(wide) + sum64(places));
}

/* a row of g_end and g_run: 5 groups of 32 tiles. The number of a tile is PITCH * row + column */
#define PITCH 160
/* the planes of a row are read DELAY rows behind the row that writes them: a small load from a wide
 * store that is not yet in the cache waits for it */
#define DELAY 2
/* the other end of the path that a tile is an end of. The count of links up in one line above a tile.
 * The tiles with a link up and no link down. The first tiles of the runs of 4 links or more. The new
 * links, beside and above. The pairs of path ends that are side by side */
static u16 g_end[SIDE * PITCH] __attribute__((aligned(64)));
static u8 g_run[(SIDE + 1) * PITCH] __attribute__((aligned(64)));
static u16 g_low[SIDE * SIDE / 2 + 64] __attribute__((aligned(64)));
static u16 g_far[SIDE * SIDE / 4 + 8];
static u16 g_new[2][SIDE * SIDE + 8];
static u32 g_pair[2 * SIDE * SIDE];
/* the links that the paths know */
static u64 g_hseen[SIDE][4] __attribute__((aligned(32))), g_vseen[SIDE][4] __attribute__((aligned(32)));

struct planes
{
	u32 bit0[8], bit1[8], back[8], above[8];
	u16 ends[16];
	u64 far[4];
};

/* 32 bits of a row as 32 bytes, 0 or -1 */
static inline __m256i spread(const u32 *const bits, const int group)
{
	const __m256i lanes = _mm256_setr_epi64x(0, 0x0101010101010101LL, 0x0202020202020202LL,
											 0x0303030303030303LL);
	const __m256i select = _mm256_set1_epi64x((long long) 0x8040201008040201ULL);
	const __m256i wide = _mm256_shuffle_epi8(_mm256_set1_epi32((int) bits[group]), lanes);
	return _mm256_cmpeq_epi8(_mm256_and_si256(wide, select), select);
}

/* the number of the lowest bit, 64 for no bit */
static inline u32 lowest(const u64 bits)
{
	return bits ? (u32) __builtin_ctzll(bits) : 64;
}

/* the numbers of the bits of a word, plus first, to a list */
static inline size_t take(u16 *const list, size_t count, u64 bits, const u32 first)
{
	for (; bits; bits &= bits - 1)
	{
		list[count++] = (u16) (first + (u32) __builtin_ctzll(bits));
	}
	return count;
}

/* the paths of the links of a row, and the vertical runs, with no jump per tile: a run of 1, 2 or 3 links
 * is 2 bits per tile, and the other end is the number of the tile plus or minus the length. Returns the
 * count of tiles in g_low */
static inline size_t pair_rows(void)
{
	const __m256i sixteen = _mm256_set1_epi16(16), ones = _mm256_set1_epi8(-1);
	const __m256i nibble = _mm256_set1_epi32(0x000F000F);
	struct planes ring[4] __attribute__((aligned(32)));
	size_t count = 0, far_count = 0;
	for (int i = 0; i < SIDE + DELAY; i++)
	{
		if (i < SIDE)
		{
			struct planes *const to = ring + (i & 3);
			const __m256i hon = ROW(g_hon, i), lon = left1(hon), up = ROW(g_von, i);
			const __m256i start = _mm256_andnot_si256(lon, hon), stop = _mm256_andnot_si256(hon, lon);
			const __m256i next1 = right1(hon), next2 = right1(next1), next3 = right1(next2);
			const __m256i start2 = _mm256_and_si256(start, next1), start3 = _mm256_and_si256(start2, next2);
			const __m256i last1 = left1(lon), last2 = left1(last1);
			const __m256i stop2 = _mm256_and_si256(stop, last1), stop3 = _mm256_and_si256(stop2, last2);
			_mm256_store_si256((__m256i *) to->bit0, _mm256_or_si256(
				_mm256_or_si256(_mm256_andnot_si256(start2, start), start3),
				_mm256_or_si256(_mm256_andnot_si256(stop2, stop), stop3)));
			_mm256_store_si256((__m256i *) to->bit1, _mm256_or_si256(start2, stop2));
			_mm256_store_si256((__m256i *) to->back, stop);
			_mm256_store_si256((__m256i *) to->above, up);
			_mm256_store_si256((__m256i *) to->ends, _mm256_andnot_si256(ROW(g_von, i + 1), up));
			_mm256_store_si256((__m256i *) to->far, _mm256_and_si256(start3, next3));
			ROW(g_hseen, i) = hon;
			ROW(g_vseen, i) = up;
		}
		if (i < DELAY)
		{
			continue;
		}
		const int y = i - DELAY;
		const struct planes *const from = ring + (y & 3);
		u16 *const end = g_end + y * PITCH;
		u8 *const run = g_run + (y + 1) * PITCH;
		__m256i ids = _mm256_add_epi16(_mm256_setr_epi16(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15),
									   _mm256_set1_epi16((short) (y * PITCH)));
		for (int group = 0; group < 5; group++)
		{
			const __m256i twice = spread(from->bit1, group);
			const __m256i minus = _mm256_add_epi8(spread(from->bit0, group), _mm256_add_epi8(twice, twice));
			const __m256i ended = spread(from->back, group), linked = spread(from->above, group);
			/* minus the length at the first tile of a run, the length at its last tile */
			const __m256i step = _mm256_sub_epi8(_mm256_xor_si256(minus, ended), ended);
			_mm256_store_si256((__m256i *) (end + 32 * group), _mm256_sub_epi16(
				ids, _mm256_cvtepi8_epi16(_mm256_castsi256_si128(step))));
			ids = _mm256_add_epi16(ids, sixteen);
			_mm256_store_si256((__m256i *) (end + 32 * group + 16), _mm256_sub_epi16(
				ids, _mm256_cvtepi8_epi16(_mm256_extracti128_si256(step, 1))));
			ids = _mm256_add_epi16(ids, sixteen);
			/* one more link up than the tile above has, or none */
			_mm256_store_si256((__m256i *) (run + 32 * group), _mm256_and_si256(linked, _mm256_sub_epi8(
				_mm256_load_si256((const __m256i *) (run + 32 * group - PITCH)), ones)));
		}
		for (int word = 0; word < 3; word++)
		{
			far_count = take(g_far, far_count, from->far[word], (u32) (y * PITCH + 64 * word));
		}
		/* the numbers of the bits of 16 tiles as 16 nibbles, then as 16 tile numbers */
		__m256i base = _mm256_set1_epi16((short) (y * PITCH));
		for (int group = 0; group < 9; group++)
		{
			const u64 mask = from->ends[group];
			const u64 nibbles = _pdep_u64(mask, 0x1111111111111111ULL) * 15;
			const __m256i packed = _mm256_cvtepu8_epi32(
				_mm_cvtsi64_si128((long long) _pext_u64(0xFEDCBA9876543210ULL, nibbles)));
			const __m256i places = _mm256_and_si256(_mm256_or_si256(packed, _mm256_slli_epi32(packed, 12)), nibble);
			_mm256_storeu_si256((__m256i *) (g_low + count), _mm256_add_epi16(places, base));
			base = _mm256_add_epi16(base, sixteen);
			count += (size_t) __builtin_popcountll(mask);
		}
	}
	/* a run of 4 links or more: its end is the first tile with no link to the right */
	for (size_t i = 0; i < far_count; i++)
	{
		const u32 first = g_far[i], row = first / PITCH, at = first % PITCH + 4;
		u64 window;
		memcpy(&window, (const char *) g_hseen[row] + (at >> 3), sizeof(window));
		u32 more = lowest(~(window >> (at & 7)));
		if (__builtin_expect(more >= 56, 0))
		{
			more = 0;
			while (g_hseen[row][(at + more) >> 6] >> ((at + more) & 63) & 1)
			{
				more++;
			}
		}
		g_end[first] = (u16) (first + 4 + more);
		g_end[first + 4 + more] = (u16) first;
	}
	return count;
}

/* a link of tile one and tile two: the two paths are one path. A closed loop is seen one time per board
 * at most: a jump for it, and the empty statement keeps it a jump. Returns the two ends */
static inline __attribute__((always_inline)) size_t join(u16 *const end, const size_t one, const size_t two,
														 size_t *const closed)
{
	const size_t a = end[one], b = end[two];
	end[a] = (u16) b;
	end[b] = (u16) a;
	if (__builtin_expect(a == two, 0))
	{
		(*closed)++;
		__asm__("");
	}
	return a | b << 16;
}

/* all vertical runs, in turn from STREAMS places of the list: a join that reads what the join in front
 * of it writes, before the address of that write is known, is run again, and tiles that are near in the
 * list are near on the board. Returns the count of closed loops */
#define STREAMS 8
static inline u32 join_runs(const size_t count)
{
	const u8 *const run = g_run + PITCH;
	u16 *const end = g_end;
	size_t closed = 0;
	const size_t part = count / STREAMS;
	for (size_t i = 0; i < part; i++)
	{
#pragma GCC unroll 16
		for (size_t k = 0; k < STREAMS; k++)
		{
			const size_t low = g_low[k * part + i];
			join(end, low - PITCH * (size_t) run[low], low, &closed);
		}
	}
	for (size_t i = STREAMS * part; i < count; i++)
	{
		const size_t low = g_low[i];
		join(end, low - PITCH * (size_t) run[low], low, &closed);
	}
	return (u32) closed;
}

/* by the 9 low bits of the space of two tiles: 1 for 1 and PITCH, to the two sides. Tiles with more
 * space can have these bits: the pairs are tested again */
static const u8 g_near[512] = {[1] = 1, [511] = 1, [PITCH] = 1, [512 - PITCH] = 1};

/* the links of a list, in turn from STREAMS places as above. A pair of ends that can be side by side
 * goes to g_pair. Returns the new count of pairs */
static inline __attribute__((always_inline)) size_t join_list(const u16 *const list, const size_t count,
															  const size_t step, size_t pairs,
															  size_t *const closed)
{
	const size_t part = count / STREAMS;
	u16 *const end = g_end;
	for (size_t i = 0; i < part; i++)
	{
#pragma GCC unroll 16
		for (size_t k = 0; k < STREAMS; k++)
		{
			const size_t one = list[k * part + i], ends = join(end, one, one + step, closed);
			g_pair[pairs] = (u32) ends;
			pairs += g_near[((ends >> 16) - ends) & 511];
		}
	}
	for (size_t i = STREAMS * part; i < count; i++)
	{
		const size_t one = list[i], ends = join(end, one, one + step, closed);
		g_pair[pairs] = (u32) ends;
		pairs += g_near[((ends >> 16) - ends) & 511];
	}
	return pairs;
}

/* the loop rule for all paths: the two ends of a path that is not the whole loop have no link between
 * them. The board is at rest here, so a path that is the whole loop has its last link. A tile with an
 * open link is an end, and its entry in g_end is true. Not 0: a link is new */
static inline u64 part_ends(u8 *const mark)
{
	const __m256i sixteen = _mm256_set1_epi16(16);
	u64 fired = 0;
	for (int y = 0; y < SIDE; y++)
	{
		const u16 *const end = g_end + y * PITCH;
		__m256i beside_ids = _mm256_add_epi16(
			_mm256_setr_epi16(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15),
			_mm256_set1_epi16((short) (y * PITCH + 1)));
		__m256i below_ids = _mm256_add_epi16(beside_ids, _mm256_set1_epi16(PITCH - 1));
		u32 beside[5], below[5];
		for (int group = 0; group < 5; group++)
		{
			__m256i beside16[2], below16[2];
			for (int half = 0; half < 2; half++)
			{
				const __m256i other = _mm256_load_si256((const __m256i *) (end + 32 * group + 16 * half));
				beside16[half] = _mm256_cmpeq_epi16(other, beside_ids);
				below16[half] = _mm256_cmpeq_epi16(other, below_ids);
				beside_ids = _mm256_add_epi16(beside_ids, sixteen);
				below_ids = _mm256_add_epi16(below_ids, sixteen);
			}
			beside[group] = (u32) _mm256_movemask_epi8(_mm256_permute4x64_epi64(
				_mm256_packs_epi16(beside16[0], beside16[1]), 0xD8));
			below[group] = (u32) _mm256_movemask_epi8(_mm256_permute4x64_epi64(
				_mm256_packs_epi16(below16[0], below16[1]), 0xD8));
		}
		const u64 right[3] = {beside[0] | (u64) beside[1] << 32, beside[2] | (u64) beside[3] << 32, beside[4]};
		const u64 down[3] = {below[0] | (u64) below[1] << 32, below[2] | (u64) below[3] << 32, below[4]};
		u64 any_right = 0, any_down = 0;
		for (int word = 0; word < 3; word++)
		{
			const u64 new_right = right[word] & ~(g_hon[y][word] | g_hoff[y][word]);
			const u64 new_down = down[word] & ~(g_von[y + 1][word] | g_voff[y + 1][word]);
			g_hoff[y][word] |= new_right;
			g_voff[y + 1][word] |= new_down;
			any_right |= new_right;
			any_down |= new_down;
		}
		mark[y + 1] |= (u8) ((any_right | any_down) != 0);
		mark[y + 2] |= (u8) (any_down != 0);
		fired |= any_right | any_down;
	}
	return fired;
}

/* the new links, one at a time: the two paths are one path. Then the loop rule for the new paths with
 * ends side by side. Not 0: a link is new */
static inline u64 join_new(u8 *const mark, u32 *const closed)
{
	size_t count[2] = {0, 0}, pairs = 0, loops = 0;
	for (int y = 0; y < SIDE; y++)
	{
		const __m256i hon = ROW(g_hon, y), von = ROW(g_von, y);
		const __m256i beside = _mm256_xor_si256(hon, ROW(g_hseen, y));
		/* no row above the first row */
		const __m256i above = y ? _mm256_xor_si256(von, ROW(g_vseen, y)) : _mm256_setzero_si256();
		const __m256i any = _mm256_or_si256(beside, above);
		if (_mm256_testz_si256(any, any))
		{
			continue;
		}
		for (int word = 0; word < 3; word++)
		{
			count[0] = take(g_new[0], count[0], g_hon[y][word] ^ g_hseen[y][word],
							(u32) (y * PITCH + 64 * word));
			count[1] = take(g_new[1], count[1], y ? g_von[y][word] ^ g_vseen[y][word] : 0,
							(u32) ((y - 1) * PITCH + 64 * word));
		}
		ROW(g_hseen, y) = hon;
		ROW(g_vseen, y) = von;
	}
	pairs = join_list(g_new[0], count[0], 1, pairs, &loops);
	pairs = join_list(g_new[1], count[1], PITCH, pairs, &loops);
	*closed += (u32) loops;
	u64 fired = 0;
	for (size_t i = 0; i < pairs; i++)
	{
		const u32 a = g_pair[i] & 0xFFFF, b = g_pair[i] >> 16;
		/* one of them is no end now: they are not the ends of one path */
		if (g_end[a] != b || g_end[b] != a)
		{
			continue;
		}
		const u32 low = a < b ? a : b, gap = a + b - 2 * low, row = low / PITCH, column = low % PITCH;
		const u64 bit = 1ULL << (column & 63);
		if (gap == 1)
		{
			if (!((g_hon[row][column >> 6] | g_hoff[row][column >> 6]) & bit))
			{
				g_hoff[row][column >> 6] |= bit;
				mark[row + 1] = 1;
				fired = 1;
			}
		}
		else if (gap == PITCH && !((g_von[row + 1][column >> 6] | g_voff[row + 1][column >> 6]) & bit))
		{
			g_voff[row + 1][column >> 6] |= bit;
			mark[row + 1] = 1;
			mark[row + 2] = 1;
			fired = 1;
		}
	}
	return fired;
}
#endif

KEEP static u64 solve(const char *const text, const size_t length)
{
#if defined(__AVX2__) && defined(__BMI2__)
	const size_t stride = length == SIDE * (SIDE + 1) - 1 || length == SIDE * (SIDE + 1) ? SIDE + 1
						  : length == SIDE * (SIDE + 2) - 2 || length == SIDE * (SIDE + 2) ? SIDE + 2 : 0;
	if (stride && (length < SIDE * stride || (text[length - 1] == '\n' && text[SIDE * stride - stride + SIDE]
				   == (stride == SIDE + 1 ? '\n' : '\r'))) && !build(text, stride))
	{
		u8 mark[SIDE + 2];
		u32 wrong;
		settle_board(mark);
		const size_t count = pair_rows();
		u32 closed = join_runs(count);
		u64 fired = part_ends(mark);
		while (fired)
		{
			settle_marked(mark);
			fired = join_new(mark, &closed);
		}
		const u64 total = print_time(1, &wrong);
		if (!wrong && closed == 1)
		{
			g_open = 0;
			return total;
		}
	}
#endif
	return solve_generic(text, length, &g_open);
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
				"input.txt", "../input.txt", "../../input.txt", "2026/DAY09/input.txt"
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

static size_t number(char *const out, u64 value)
{
	char digit[24];
	size_t count = 0, size = 0;
	do
	{
		digit[count++] = (char) ('0' + value % 10);
		value /= 10;
	}
	while (value);
	while (count)
	{
		out[size++] = digit[--count];
	}
	return size;
}

#ifdef BENCH
#ifndef BENCH_REPS
#define BENCH_REPS 1000
#endif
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
				const double ns = bench_batch((size_t) length, BENCH_REPS, &checksum);
				if (ns < best_ns)
				{
					best_ns = ns;
				}
			}
		}
#if defined(__AVX2__) && defined(__BMI2__)
	u64 best_tsc = ~0ULL;
	for (int i = 0; i < 2 * BENCH_REPS; i++)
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
	const u64 total = solve(g_text, (size_t) length);
	if (g_open)
	{
		char note[48];
		size_t at = number(note, (u64) g_open);
		memcpy(note + at, " tiles need a guess\n", 20);
		const ssize_t noted = write(2, note, at + 20);
		(void) noted;
		return 1;
	}
	char out[40] = "Part 2: ";
	size_t size = 8 + number(out + 8, total);
	out[size++] = '\n';
	const ssize_t written = write(1, out, size);
	(void) written;
	return 0;
}
