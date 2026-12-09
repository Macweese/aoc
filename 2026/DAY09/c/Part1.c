/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 9 Part 1
 * print time of the board with every trace that the rules give
 *
 * Build:	gcc -O3 -march=native -fno-plt -o part1 Part1.c
 *				AVX2 / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part1 path		argument that opens as a file is a PATH
 *			./part1 "<raw>"		any other argument is DATA
 *			./part1				input.txt, ../input.txt, ../../input.txt, 2026/DAY09/input.txt
 *
 * Intuition
 * A tile has four possible links (up, right, down, left) and a trace uses two of them. A
 * link is on, off or not known. Two rules give the rest: a tile with two links on has the
 * other two off, and a tile with two links off has the other two on. A link is one bit in a
 * plane "on" and one bit in a plane "off", and a row of the board is 140 bits: one register
 * of 256. So the two rules are done for the 140 tiles of a row at the same time with and, or
 * and a shift by one bit, and no tile is looked at alone. The print time comes from the same
 * planes: the base time of a tile is four bits, and small tables turn four tiles at a time
 * into their part of the sum.
 *
 * Input structure (specific to my input)
 *   19,739 B: 140 rows of 140 tiles with LF, no line end at the end
 *   608 obstructions, 13,225 damaged traces and 5,767 known traces: 1,224 '|', 1,085 '-',
 *   873 'F', 898 '7', 844 'L', 843 'J'
 *   the text gives 10,566 links (4,987 in a row, 5,579 between rows): 7,715 tiles have two
 *   the rules give 17,767 (8,839 and 8,928): 16,906 tiles have two links, 1,722 have one
 *   three sweeps over all rows with 2, 3 and 2 turns per row bring the board near its rest:
 *   158 visits of single rows with 286 turns are left
 *   my checkout has the text with CR LF (19,878 B): both forms take the fast path
 *
 *  1.	Text. (c ^ c >> 4) & 15 is a different number for each of the eight tile characters.
 *		vpshufb turns it into a code: 128 for a link up, 64 for a link down, 32 for a link to
 *		the right, all three for an obstruction and none for a damaged trace. A trace has two
 *		links, so a code with one bit says that the other link goes to the left: left is up
 *		xor down xor right. vpmovmskb of the code, of the code added to itself and of the
 *		code shifted by two give three planes for 32 tiles. A second vpshufb gives the
 *		character back, and one compare with the text proves that every byte is a tile.
 *
 *  2.	Planes. Four planes hold the links: on and off for the link of a tile and the tile to
 *		its right, on and off for the link of a tile and the tile above it. The two tiles of
 *		a link write the same bit. An obstruction and the edge of the board set their links
 *		to off.
 *
 *  3.	Turn. In a row, U and D are the links up and down of the tiles, R is the link to the
 *		right and L the link to the left: R shifted by one bit. R is on if two of U, D and L
 *		are off, and off if two of them are on. L is the same with R in the place of L, and
 *		it is the R of the tile to the left: one shift back joins the two. U and D do not
 *		change in a turn, so "both" and "any" of them are made one time per row. A turn is
 *		about 30 vector instructions for 140 tiles. A shift by one bit over 256 bits is an
 *		add, a shift by 63, vpermq and an or.
 *
 *  4.	Links up and down. A turn changes the links of the row only. The links up and down
 *		follow one time behind the last turn (two of three), and they give nothing new to the
 *		row: a tile that gets a link up or down from two of its other links had its links in
 *		the row fixed by the same two. They are news for the row above and the row below.
 *
 *  5.	Sweeps. A row gets a fixed count of turns: no jump depends on the board. A turn waits
 *		for the turn in front of it, and two shifts over the 64-bit lanes are in that chain:
 *		about 14 cycles. So two rows that are not side by side are done together, turn by
 *		turn: row y and row 139 - y, from the edges to the middle with 2 turns, back with 3
 *		and to the middle again with 2.
 *
 *  6.	Marks. The third sweep sets a byte per row. A row is marked if its last turn gave a
 *		link, or if a row that was done later changed a link that the two have in common. A
 *		marked row turns until a turn gives nothing, and marks the rows around it in the same
 *		way. The marked rows are done up and down in turn until no mark is left. A row with
 *		no mark is at rest with the links around it. So the board is at rest, and that state
 *		is the same for every order of the rules.
 *
 *  7.	Print time. The sum of base * (1 + row + 1000 * column) is the sum of base * (1 + row)
 *		plus 1000 times the sum of base * column. The base time of a tile is four bits, and
 *		each bit is a short term of its four links (| 2, - 3, F 5, 7 7, L 11, J 13, and 0 for
 *		a tile that has not two links). For 4 tiles at a time, vpshufb with two tables per bit
 *		gives the sum of the times and the sum of time * place in the 4. vpsadbw adds them per
 *		row. The rows are done from the last one up with a running sum that is added to the
 *		total at every row: a row counts one time for itself and one time for every row above
 *		it. vpmaddubsw with the numbers of the groups of 4 gives the column part.
 *
 *  8.	Gate. The length must be one of four (LF or CR LF, with or without the last line end),
 *		every row must end at its place and every byte must be a tile. A link over the left
 *		edge is tested with the text. A link over one of the other edges is a link that is on
 *		and off: the score pass tests that for all links, and also a tile with three links
 *		and a trace with one link at most. A text that fails goes to the generic path.
 *
 *  9.	CR LF. The step from row to row is 141 or 142 bytes, and nothing else changes.
 *
 * 10.	Measured and rejected:
 *		one row at a time in the three sweeps: 8,292 ns against 7,694
 *		other counts of turns for the three sweeps: 3, 3, 2: 7,770 ns, 1, 2, 3: 7,867,
 *		2, 2, 2: 7,878, 1, 2, 2: 7,903, 2, 3, 1: 7,979 and 1, 1, 1: 8,635, against 7,706
 *		no sweep, marked rows only: 9,483 ns against 8,292 (one row at a time)
 *		the masks of the tiles where a rule fires, kept from turn to turn: 10,117 ns against
 *		8,292
 *		two marked rows together until both are at rest: 8,240 ns against 7,694
 *		a marked row with 1, 2 or 3 turns at least: 8,372, 8,605 and 9,016 ns
 *		the marked rows from a list of bits, with 1, 2 or 3 turns per visit and no test for
 *		rest: 8,862, 8,713 and 8,733 ns
 *
 * 11.	The generic path is the first solution: one tile and one link at a time with a stack,
 *		for a board of 256 by 256 at most.
 *
 * 12.	Process floor: static aligned .bss storage, single short-terminated read(), write() out
 *
 * Measured on i7-7700K @ 4.20 GHz, Kaby Lake, GCC 16, steady state, i/o excluded:
 *   text to planes             :     6,490 tsc
 *   + rules                    :    27,850 tsc
 *   solve(input.txt)           :    32,480 tsc  ;; 7.70 us back to back  (CR LF: 32,490 tsc)
 *   after 2 ms of other work   :    34,990 tsc
 *   generic path               : 2,960,560 tsc  ;; 722 us, 94x
 *
 * NOTE: the fast path takes a board of 140 by 140 with the eight tile characters, with LF
 *       or CR LF, with or without a line end at the end. Any other text goes to the generic
 *       path, which reads a byte that is no tile as a damaged trace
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

#if defined(__AVX2__)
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
#endif

KEEP static u64 solve(const char *const text, const size_t length)
{
	int open;
#if defined(__AVX2__)
	const size_t stride = length == SIDE * (SIDE + 1) - 1 || length == SIDE * (SIDE + 1) ? SIDE + 1
						  : length == SIDE * (SIDE + 2) - 2 || length == SIDE * (SIDE + 2) ? SIDE + 2 : 0;
	if (stride && (length < SIDE * stride || (text[length - 1] == '\n' && text[SIDE * stride - stride + SIDE]
				   == (stride == SIDE + 1 ? '\n' : '\r'))) && !build(text, stride))
	{
		u8 mark[SIDE + 2];
		u32 wrong;
		settle_board(mark);
		const u64 total = print_time(0, &wrong);
		if (!wrong)
		{
			return total;
		}
	}
#endif
	return solve_generic(text, length, &open);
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
#if defined(__AVX2__)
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
	char out[40] = "Part 1: ";
	size_t size = 8 + number(out + 8, total);
	out[size++] = '\n';
	const ssize_t written = write(1, out, size);
	(void) written;
	return 0;
}
