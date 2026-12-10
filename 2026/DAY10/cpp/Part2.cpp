/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 10 Part 2
 * the same product when one instruction moves all robots of a region
 *
 * Build:	g++ -O3 -march=native -fno-plt -o part2 Part2.cpp
 *				AVX2+BMI2 / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part2 path		argument that opens as a file is a PATH
 *			./part2 "<raw>"		any other argument is DATA
 *			./part2				input.txt, ../input.txt, ../../input.txt, 2026/DAY10/input.txt
 *
 * Intuition
 * A state is the tile of every robot of a region, and an instruction takes a state to one
 * other state. A region needs the shortest way from its first state to the state of the
 * shelters, and the states are too many for a table: 17 tiles for each of 12 robots in
 * region 1. Two robots alone are a small problem, and all robots need at least what any two
 * of them need. So the largest value of a pair is a bound for a state, and a search that
 * takes the state with the least depth plus bound first comes to the shelters after 74 to
 * 2,592 states in the regions of my input. The work is in the tables of the pairs. In the
 * small regions they are exact: a search backwards from the two shelters with the pairs of
 * tiles as bits, all pairs that have one robot in common in one vector. An area of the large
 * regions has 127 or 1,151 tiles, too many for the pairs of tiles. But an area is a tree: a
 * robot has one way to its shelter, and a tile off the way is behind one place of the way.
 * Two robots that go on, go back or stay on their ways are a table of 37 x 37 to 317 x 449
 * cells. Its values are a bound for the real robots, and a sweep over its diagonals makes 32
 * cells with a few vector operations.
 *
 * Input structure (specific to my input)
 *   the text of part 1: 6,857 B, 5 regions with 4, 12, 5, 3 and 2 areas side by side, of
 *   4 x 4, 3 x 3, 4 x 4, 8 x 8 and 24 x 24 rooms. An area is a tree of rooms and doors with
 *   the robot in the first room and the shelter in the last room
 *   an area has 31, 17, 31, 127 and 1,151 tiles (rooms and doors). The tiles of a small area
 *   are a square of 7 x 7 or 5 x 5 bits, and the number of a tile has 5 bits
 *   the regions have 6, 66, 10, 3 and 1 pairs of robots
 *   the ways of region 3 have 52, 36 and 36 instructions, the ways of region 4 have 316 and
 *   448: tables of 1,961, 1,961, 1,369 and 142,333 cells
 *   no two areas of a region are the same
 *   the regions need 31, 26, 28, 64 and 537 instructions. The bound of the first state is
 *   58 in region 3 and 534 in region 4
 *   the searches work on 74, 464, 129, 2,592 and 2,554 states
 *   a limit of 5/4 of the longest way (65 and 560) holds in the two large regions
 *   my checkout has the text with CR LF (6,951 B): both forms take the fast path
 *
 *  1.	Text. The reader of part 1: four lengths are possible, every row is at a constant
 *		place, vpmovmskb, pext and an xor make one bit per room for its door to the east and
 *		one for its door to the south, and sums over all rows say with one jump if the text
 *		has the form of my input. The doors are 8 rows of 4 words of 64 bits.
 *
 *  2.	Small areas. pdep puts the doors of a row of rooms between the rooms: the tiles of an
 *		area are the bits of a square of 5 x 5 or 7 x 7 in one word. The tiles with an open
 *		tile to the N, E, S and W are the and of the word with its shift. An area is a tree
 *		when it has one tile less than twice its rooms and a fill from the first tile takes
 *		all tiles.
 *
 *  3.	States. The tile of a robot is its number in the area, popcnt of the tiles in front
 *		of it: 5 bits, and 12 robots are 60 bits of one word. A table has, by robot and tile,
 *		the four tiles after it as 4 words of 64 bits at the place of the robot. The four
 *		states after a state are the or of one load of 32 bytes per robot.
 *
 *  4.	Pairs. The fewest instructions of two robots come from a search backwards from the
 *		two shelters. A level is a set of pairs of tiles: for every tile of robot a a row
 *		with the tiles of b as bits. An instruction moves the bits of b with a shift and two
 *		masks, and it takes a to another row: the pairs of the next level are 4 loads of
 *		rows, 4 shifts, 8 ands and an and with the pairs that have no level. A lane of the
 *		vector is a row of 25 bits (8 lanes) or 49 bits (4 lanes), and every lane has
 *		another robot b: all pairs with the same robot a are one search. Region 0 is 3
 *		searches, region 2 is 4. In region 1 every robot has the 5 or 6 robots after it on a
 *		circle: 12 searches for 66 pairs.
 *
 *  5.	Planes. The level of a pair goes to 7 planes of bits, one for each bit of the level:
 *		the pairs of a level are ored into the planes of its 1 bits. Two planes go with the
 *		loop of the rows, with a spare plane where the level has one bit, so that loop has
 *		no count of planes. A level with more bits has a loop for the others.
 *
 *  6.	Cut. The search of a group ends when the first tiles of all its pairs have a level.
 *		A pair with no level gets the next level. It is one level further at least, and the
 *		value of a pair is still never more than one above the value after an instruction,
 *		which is all that the search of the states needs. With the levels to their end the
 *		solve was 1.231M tsc against 1.151M.
 *
 *  7.	Cells. The search wants the bound of the four states after a state. So a cell of a
 *		table has 4 bytes: the level of the pair after each of the four instructions. The
 *		cell of the tiles a and b is a * tiles + b. vpshufb takes the two tiles of 16 pairs
 *		out of the state, vpmaddubsw makes the cells and vpgatherdd loads 8 of them. The
 *		largest bytes over all pairs are the four bounds: 9 gathers for the 66 pairs of
 *		region 1, and no load for a state after it. With one byte per pair of tiles and
 *		the loads of every state after it the search of region 1 was 148k tsc against
 *		74.5k. The planes go to bytes with pext, vpshufb and a compare per plane. For every
 *		tile of a and every instruction vpshufb moves the row of the tile after it by the
 *		move of b, and unpack puts the four rows together.
 *
 *  8.	Search. The open states are in lists by depth plus bound, and the list with the
 *		least sum goes first. A state goes into its list each time that it comes, with no
 *		look at a table; the table of the states that were in work says at the pop if the
 *		state is new. The sums do not go down, so the first pop of a state has its least
 *		depth. The four states after a state are one group of nodes, and nothing in the
 *		group has a jump: a state that is the state in work or the state before it, a state
 *		that the table has at the first place of its row (one gather) and a state with no
 *		schedule go to a list that nobody reads. The table has 2^11 places (2^13 in a large
 *		region); a search that needs more starts again with a larger table.
 *
 *  9.	Lag. The node behind the node in work comes out of the list before the states after
 *		the node in work go in. So the load of the next node does not wait for these stores,
 *		and the work on two states runs at the same time: 64.5k tsc against 74.5k for the
 *		search of region 1.
 *
 * 10.	Trees. In a large area the doors give, for every tile, the four tiles after it: a
 *		tile with no door stays, and only the doors are walked. A walk from the shelter
 *		gives every tile its steps to the shelter, the tile before it and the instruction
 *		to it. The walk is a queue with no jump on the tiles: all four tiles after a tile
 *		are stored, and the end of the queue goes on for a tile that is not the tile itself
 *		and not the tile before. A step waits for the step before it in the same area, so
 *		the areas of the region go side by side in one loop. An area is a tree when the
 *		queue has every tile one time.
 *
 * 11.	Ways. The way of a robot is the walk from the first tile along the tiles before:
 *		for every place the instruction that goes on, the instruction that goes back and a
 *		mark for a door off the way. A tile off the way has the place where its branch
 *		starts. A record of 32 bytes per tile has the four tiles after it, at the place of the
 *		robot in the state, and for each of them its place on the way and its steps to the
 *		shelter (one gather). The search loads two times 16 bytes per robot for the four
 *		states after a state.
 *
 * 12.	Way table. Two robots a and b are at the places x and y of their ways. An
 *		instruction takes a robot on (the instruction of its way), back (the opposite of
 *		the instruction before) or leaves it, and at a place with a door off the way every
 *		instruction can leave it. Every move of the real robots is a move here, so the
 *		fewest instructions here are a bound. The cells with one sum x + y are a row. A row
 *		takes its values from the next two rows: one robot goes on, or the two go on with
 *		one instruction. A cell is one byte, the fewest instructions less the half of the
 *		places that are left: 32 cells are 9 loads, 3 compares and a few ands, ors and mins.
 *
 * 13.	Lines. Inside a row a cell is one step from the next cell when the instruction that
 *		takes a on takes b back. In a line of such cells a cell takes the value of every
 *		other cell plus the steps between them. One pass over the row takes the cells that
 *		are 1, 2 and 3 steps away, a second pass the cells that are 4, 8 and 12 steps away:
 *		after it 15 steps are right. The bytes of the cells that are not one step from the
 *		next cell say with an or if a line is whole, and the first pass stores the or of 4
 *		of them for the second. A row with 16 steps in a line gets the last steps one by
 *		one: 1 of 1,012 rows in my input. A pass loads the row at other places than the
 *		pass before it stored it, and such a load waits until the store is in the cache.
 *		So the passes count, and not their loads: four passes with 1, 2, 4 and 8 steps were
 *		139.7k and 29.9k tsc for the regions 4 and 3 against 138.0k and 22.9k.
 *
 * 14.	Test. The sweep has no move that takes a robot back while the other robot does not
 *		go on. Such a move makes no cell less when a cell one place on, for a, for b or for
 *		the two, is one instruction more at most: two saturating subtractions per vector
 *		with the cells of the next two rows. If the test fails, the table is no bound: the
 *		sweep runs again with all cells (point 15), and after a second time the text goes
 *		to the generic path.
 *
 * 15.	Band. An instruction takes a robot one place on at most. So a state of a schedule of
 *		L instructions has max(x, y) + max(places left of a, places left of b) <= L: a band
 *		along the diagonal of the table, and the sweep leaves the cells outside it out. The
 *		first limit is 5/4 of the longest way: 65 and 560 for the regions 3 and 4, which
 *		need 64 and 537. A schedule within the limit is the answer. A longer one is a limit
 *		that holds, and the sweep and the search run again; with no schedule they run with
 *		all cells. The band has 71% of the cells of region 4: 152.1k tsc against 194.8k for
 *		its sweep. A state after a state of the band is one cell outside it at most, so one
 *		byte at each end of a row shows the search the end of the band (140.7k against
 *		150.6k with all cells outside it filled).
 *
 * 16.	Bound. In a large region the cells of a pair for the four states are one vpgatherdd:
 *		the cell of x and y is ((x + y) << shift) + x. The half of the places that are left
 *		is added again. The steps of every robot alone to its shelter are a bound too,
 *		and the largest of all is the bound of the state. A state with a cell outside the
 *		band goes to the list that nobody reads.
 *
 * 17.	Measured and rejected:
 *		the cut of the levels one level later: 1.177M tsc against 1.151M for the solve
 *		all planes of a level in loops of their own: 942.8k tsc against 930.3k for the
 *		solve. Three planes with the rows: 938.6k
 *		the way table of region 4 with 16 bits per cell and no vectors: 8.29M tsc for
 *		the sweep and 1.52M for its test
 *		a prefetch for the stores of the next rows of the sweep: 157.8k tsc against 152.1k
 *		the walk from the shelter with a stack, where the next tile comes out of the
 *		registers: 93.5k tsc against 87.3k for the trees of region 4, and 99.1k with a jump
 *		at a dead end
 *		in the search, when it was 697k and 404k tsc for the regions 3 and 4: the next
 *		state with the same sum kept in the registers 853k and 459k, the loads of the four
 *		states first and their stores after them 959k and 505k, the place in the table
 *		from the places on the ways with no hash 1.57M and 1.6M at best
 *
 * 18.	The other forms of the text go to a function of their own with the method of the
 *		first version: for every pair of robots a search backwards over the pairs of tiles,
 *		and a search over the states level by level with a limit that goes up. With no
 *		state over the limit the region has no schedule.
 *
 * 19.	Process floor: static aligned .bss storage, single short-terminated read(), write() out
 *
 * Measured on i7-7700K @ 4.20 GHz, Kaby Lake, GCC 16, steady state, i/o excluded:
 *   text to doors              :       1,070 tsc  (the stages are measured one by one)
 *   tiles and moves, 21 areas  :      12,110 tsc
 *   tables of 82 pairs         :     178,430 tsc
 *   searches of regions 0 to 2 :      80,000 tsc
 *   trees of 5 areas           :     104,440 tsc
 *   4 way tables               :     160,930 tsc
 *   search of region 3         :     184,830 tsc
 *   search of region 4         :     150,290 tsc
 *   solve(input.txt)           :     871,330 tsc  ;; 209 us back to back  (CR LF: 874,020 tsc)
 *   after 2 ms of other work   :     938,300 tsc
 *   generic path               : 237,398,100 tsc  ;; 56.5 ms, 272x
 *
 * NOTE: the fast path takes a text with the regions and the areas of my input, with a robot
 *       in the first room and a shelter in the last room of every area, with LF or CR LF,
 *       with or without a line end at the end. It needs AVX2 and BMI2. A text of another
 *       form, an area that is no tree, a way table that fails its test and a search that
 *       needs more than its tables go to the generic path, which takes a '\r' out of the
 *       text and puts walls around every region. The generic path takes one robot per
 *       closed area and the tiles of all robots of a region in 64 bits: a region with more
 *       says "region too large" and counts 0
 */
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <algorithm>
#include <array>
#include <string>
#include <unordered_set>
#include <vector>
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

#define BUFFER_SIZE (1 << 16)
/* room in front of the text, so that a look behind stays in the buffer */
#define FRONT 64

#ifdef BENCH
#define KEEP __attribute__((noinline))
#else
#define KEEP
#endif
#define INLINE inline __attribute__((always_inline))

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

static char g_buf[FRONT + BUFFER_SIZE + 128] __attribute__((aligned(64)));
#define g_text (g_buf + FRONT)

#if defined(__AVX2__) && defined(__BMI2__)

/* the shape of my input: text columns and text rows of the five regions, rooms on a side of an area */
#define REGIONS 5
static constexpr int WIDE[REGIONS] = {33, 73, 41, 49, 97};
static constexpr int HIGH[REGIONS] = {9, 7, 9, 17, 49};
static constexpr int AREA[REGIONS] = {4, 3, 4, 8, 24};
/* tiles of all regions, and line ends: one per row but the last, one per blank line */
#define TILES 6763
#define ENDS 94

/* the 4 lanes: 3 bands of 8 rows of region 4, and the small regions in lane 3 */
#define LANE 3
static u64 g_east[8][4] __attribute__((aligned(64)));
static u64 g_south[8][4] __attribute__((aligned(64)));

static constexpr u64 low_bits(const int count)
{
	return count <= 0 ? 0 : count >= 64 ? ~0ULL : (1ULL << count) - 1;
}

/* rooms of the robots (text row 1) or of the shelters (last room row), as bits of text columns */
static constexpr u64 letter_columns(const int wide, const int area, const bool shelter, const int from)
{
	u64 bits = 0;
	for (int column = shelter ? 2 * area - 1 : 1; column < wide; column += 2 * area)
	{
		if (column >= from && column < from + 64)
		{
			bits |= 1ULL << (column - from);
		}
	}
	return bits;
}

/* rooms of the robots and the shelters of a region, as bits of rooms */
static constexpr u64 letter_rooms(const int rooms, const int area, const bool shelter)
{
	u64 bits = 0;
	for (int room = shelter ? area - 1 : 0; room < rooms; room += area)
	{
		bits |= 1ULL << room;
	}
	return bits;
}

/* what the rows of all regions have in common: the tests come at the end, on these sums */
struct Seen
{
	/* compares with '#': OR of the room rows, AND of the rows between them, AND of the first and
	 * the last row of a region */
	__m256i rooms, pillars, edges;
	/* AND of the tiles: '#' and '.' have the bit 0x20, and '@', 'S' and the line ends have not */
	__m256i all;
	/* OR and AND of the 4 bytes from the last tile of a row */
	u32 ends_or, ends_and;
	u64 bad;
};

/* the value is in a register and the compiler knows nothing more about it */
#define OWN(value) __asm__("" : "+r" (value))

#define ROW_EDGE 0
#define ROW_WALLS 1
#define ROW_ROOMS 2

/* one text row of COLUMNS tiles: its walls go to low and top, one bit per column. The parts start
 * at even columns, and they have all columns but the last one. A LETTER of the row reads as a
 * path, and its columns go to found. again is row once more: the compiler does not know it, and
 * each of the two uses of a part gets its own load, in one instruction with the use */
template <int COLUMNS, int KIND, int LETTER>
static INLINE void walls(const u8 *const row, const u8 *const again, Seen &seen, u64 &low, u64 &top,
		u64 &found_low, u64 &found_top)
{
	const __m256i hash = _mm256_set1_epi8('#');
	u32 found[3] = {0, 0, 0};
	const auto part = [&](const int at, const int index) -> u64
	{
		const __m256i here = _mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *) (row + at)), hash);
		const __m256i tiles = _mm256_loadu_si256((const __m256i *) (again + at));
		if constexpr (KIND == ROW_EDGE)
		{
			seen.edges = _mm256_and_si256(seen.edges, here);
			return 0;
		}
		else if constexpr (KIND == ROW_WALLS)
		{
			seen.pillars = _mm256_and_si256(seen.pillars, here);
			seen.all = _mm256_and_si256(seen.all, tiles);
		}
		else if constexpr (LETTER != 0)
		{
			const __m256i letter = _mm256_cmpeq_epi8(tiles, _mm256_set1_epi8((char) LETTER));
			found[index] = (u32) _mm256_movemask_epi8(letter);
			seen.rooms = _mm256_or_si256(seen.rooms, here);
			seen.all = _mm256_and_si256(seen.all, _mm256_or_si256(tiles, letter));
		}
		else
		{
			seen.rooms = _mm256_or_si256(seen.rooms, here);
			seen.all = _mm256_and_si256(seen.all, tiles);
		}
		return (u32) _mm256_movemask_epi8(here);
	};
	low = part(0, 0);
	top = 0;
	found_low = found[0];
	found_top = 0;
	if constexpr (COLUMNS > 33 && COLUMNS <= 64)
	{
		low |= part(COLUMNS - 33, 1) << (COLUMNS - 33);
		found_low |= (u64) found[1] << (COLUMNS - 33);
	}
	else if constexpr (COLUMNS > 64)
	{
		low |= part(32, 1) << 32;
		found_low |= (u64) found[1] << 32;
		top = part(COLUMNS - 33, 2) >> (97 - COLUMNS);
		found_top = found[2] >> (97 - COLUMNS);
	}
}

/* the last tile of a row is a wall, and a line end comes after it: 0 when it is so */
static INLINE u64 row_end(const u8 *const at, const u32 end, const u32 end_mask)
{
	u32 four;
	memcpy(&four, at, 4);
	return (four ^ end) & end_mask;
}

/* reads region R into wall bits: sink(row, band, walls to the west, walls to the south), a bit for
 * each room. NEWLINE is the length of a line end. With the tests on seen, the region has the shape of my
 * input: the outer wall and the pillars are walls, all rooms are paths, a robot is in the first
 * room of each area and a shelter is in the last room */
template <int R, int NEWLINE, typename Sink>
static INLINE void read_region(const u8 *const text, Seen &seen, const Sink sink)
{
	constexpr int wide = WIDE[R], high = HIGH[R], area = AREA[R], rows = high / 2, stride = wide + NEWLINE;
	/* the last tile of a row and the line end after it */
	constexpr u32 end = NEWLINE == 1 ? 0x0A23 : 0x0A0D23, end_mask = NEWLINE == 1 ? 0xFFFF : 0xFFFFFF;
	/* the walls to the west of the rooms are at the even columns, the walls to the south at the
	 * odd columns of the next row */
	constexpr u64 west_at = 0x5555555555555555ULL & low_bits(wide - 1);
	constexpr u64 south_at = 0xAAAAAAAAAAAAAAAAULL & low_bits(wide - 1);
	u64 low, top, found_low, found_top;
	const u8 *start = text;
	OWN(start);
	/* the last tile of a row, the line end, and the first tile of the next row */
	const auto next_row = [&](const long at)
	{
		u32 four, once_more;
		memcpy(&four, text + at + wide - 1, 4);
		memcpy(&once_more, start + at + wide - 1, 4);
		seen.ends_or |= four;
		seen.ends_and &= once_more;
	};
	walls<wide, ROW_EDGE, 0>(text, start, seen, low, top, found_low, found_top);
	next_row(0);
	/* region 4 goes in three bands, a row of each band in turn: the order of the sweeps */
	constexpr int bands = R == 4 ? 3 : 1, deep = rows / bands;
	for (int t = 0; t < deep; t++)
	{
#pragma GCC unroll 3
		for (int band = 0; band < bands; band++)
		{
			const int i = band * deep + t;
			long at = (2 * i + 1) * stride;
			if (i == 0)
			{
				walls<wide, ROW_ROOMS, '@'>(text + at, start + at, seen, low, top, found_low, found_top);
				seen.bad |= (found_low ^ letter_columns(wide, area, false, 0))
						| (found_top ^ letter_columns(wide, area, false, 64));
			}
			else if (i == rows - 1)
			{
				walls<wide, ROW_ROOMS, 'S'>(text + at, start + at, seen, low, top, found_low, found_top);
				seen.bad |= (found_low ^ letter_columns(wide, area, true, 0))
						| (found_top ^ letter_columns(wide, area, true, 64));
			}
			else
			{
				walls<wide, ROW_ROOMS, 0>(text + at, start + at, seen, low, top, found_low, found_top);
			}
			next_row(at);
			u64 west = _pext_u64(low, west_at);
			if (wide > 64)
			{
				west |= _pext_u64(top, west_at) << 32;
			}
			at += stride;
			u64 south = 0;
			if (i == rows - 1)
			{
				walls<wide, ROW_EDGE, 0>(text + at, start + at, seen, low, top, found_low, found_top);
				if (R < REGIONS - 1)
				{
					/* the blank line */
					seen.bad |= row_end(text + at + wide - 1, end, end_mask)
							| row_end(text + at + stride - 1, end & ~0xFFU, end_mask & ~0xFFU);
				}
				else
				{
					seen.bad |= (u64) (text[at + wide - 1] ^ '#');
				}
			}
			else
			{
				walls<wide, ROW_WALLS, 0>(text + at, start + at, seen, low, top, found_low, found_top);
				next_row(at);
				south = _pext_u64(low, south_at);
				if (wide > 64)
				{
					south |= _pext_u64(top, south_at) << 32;
				}
			}
			sink(t, band, west, south);
		}
	}
}

/* the text gives wall bits. west and south have the rooms of each row and turn them into door
 * bits; between has the first room of each area: no door goes to the west of it */
struct Hold
{
	u64 between[8][4];
	u64 west[8][4], south[8][4];
};

static constexpr Hold held()
{
	Hold hold = {};
	for (int t = 0; t < 8; t++)
	{
		/* regions 0 and 2 from bit 0, the halves of region 1 from bit 20, region 3 from bit 38 */
		u64 first = (t < 4 ? letter_rooms(16, 4, false) : letter_rooms(20, 4, false))
				| letter_rooms(24, 8, false) << 38;
		u64 west = (t < 4 ? low_bits(16) : low_bits(20)) | low_bits(24) << 38;
		u64 south = t < 7 ? low_bits(24) << 38 : 0;
		if (t % 4 < 3)
		{
			first |= (t < 4 ? letter_rooms(36, 3, false) & low_bits(18) : letter_rooms(36, 3, false) >> 18) << 20;
			west |= low_bits(18) << 20;
			south |= t < 4 ? low_bits(16) : low_bits(20);
			south |= t % 4 < 2 ? low_bits(18) << 20 : 0;
		}
		for (int lane = 0; lane < LANE; lane++)
		{
			hold.between[t][lane] = letter_rooms(48, 24, false);
			hold.west[t][lane] = low_bits(48);
			hold.south[t][lane] = lane == 2 && t == 7 ? 0 : low_bits(48);
		}
		hold.between[t][LANE] = first;
		hold.west[t][LANE] = west;
		hold.south[t][LANE] = south;
	}
	return hold;
}

alignas(64) static constexpr Hold g_hold = held();

#define ROW(p) _mm256_load_si256((const __m256i *) (p))
#define PUT(p, v) _mm256_store_si256((__m256i *) (p), v)

/* where region `region` starts in a text with line ends of NEWLINE bytes */
template <int NEWLINE>
static constexpr long region_at(const int region)
{
	long at = 0;
	for (int r = 0; r < region; r++)
	{
		at += HIGH[r] * (WIDE[r] + NEWLINE) + NEWLINE;
	}
	return at;
}

/* reads the five regions into door bits. The result is 0 when the text has not the shape of my
 * input */
template <int NEWLINE>
static INLINE int read_text(const u8 *const text)
{
	Seen seen;
	seen.rooms = _mm256_setzero_si256();
	seen.pillars = seen.edges = seen.all = _mm256_set1_epi8(-1);
	seen.ends_or = 0;
	seen.ends_and = ~0U;
	seen.bad = 0;
	read_region<0, NEWLINE>(text + region_at<NEWLINE>(0), seen,
			[](const int i, const int, const u64 west, const u64 south)
			{
				g_east[i][LANE] = west;
				g_south[i][LANE] = south;
			});
	read_region<2, NEWLINE>(text + region_at<NEWLINE>(2), seen,
			[](const int i, const int, const u64 west, const u64 south)
			{
				g_east[i + 4][LANE] = west;
				g_south[i + 4][LANE] = south;
			});
	read_region<1, NEWLINE>(text + region_at<NEWLINE>(1), seen,
			[](const int i, const int, const u64 west, const u64 south)
			{
				g_east[i][LANE] |= (west & low_bits(18)) << 20;
				g_east[i + 4][LANE] |= west >> 18 << 20;
				g_south[i][LANE] |= (south & low_bits(18)) << 20;
				g_south[i + 4][LANE] |= south >> 18 << 20;
			});
	read_region<3, NEWLINE>(text + region_at<NEWLINE>(3), seen,
			[](const int i, const int, const u64 west, const u64 south)
			{
				g_east[i][LANE] |= west << 38;
				g_south[i][LANE] |= south << 38;
			});
	read_region<4, NEWLINE>(text + region_at<NEWLINE>(4), seen,
			[](const int i, const int band, const u64 west, const u64 south)
			{
				g_east[i][band] = west;
				g_south[i][band] = south;
			});
	/* the text gave wall bits, to the west and to the south of each room: here they turn into
	 * door bits, to the east and to the south. No door goes out of an area */
	__m256i wrong = _mm256_setzero_si256();
	for (int t = 0; t < 8; t++)
	{
		const __m256i west = _mm256_xor_si256(ROW(g_east[t]), ROW(g_hold.west[t]));
		PUT(g_east[t], _mm256_srli_epi64(west, 1));
		PUT(g_south[t], _mm256_xor_si256(ROW(g_south[t]), ROW(g_hold.south[t])));
		wrong = _mm256_or_si256(wrong, _mm256_and_si256(west, ROW(g_hold.between[t])));
	}
	/* the rooms (odd columns) are no walls, the pillars (even columns) and the edges are walls,
	 * and every tile is a wall or a path */
	wrong = _mm256_or_si256(wrong, _mm256_and_si256(seen.rooms, _mm256_set1_epi16((short) 0xFF00)));
	wrong = _mm256_or_si256(wrong, _mm256_andnot_si256(seen.pillars, _mm256_set1_epi16(0x00FF)));
	wrong = _mm256_or_si256(wrong, _mm256_andnot_si256(seen.edges, _mm256_set1_epi8(-1)));
	wrong = _mm256_or_si256(wrong, _mm256_andnot_si256(seen.all, _mm256_set1_epi8(0x20)));
	/* a wall, the line end, and the first wall of the next row */
	constexpr u32 next = NEWLINE == 1 ? 0x230A23 : 0x230A0D23, next_mask = NEWLINE == 1 ? 0xFFFFFF : 0xFFFFFFFF;
	seen.bad |= ((seen.ends_or ^ next) | (seen.ends_and ^ next)) & next_mask;
	return !seen.bad && _mm256_testz_si256(wrong, wrong);
}

/* areas side by side in a region */
static constexpr int COUNT[REGIONS] = {4, 12, 5, 3, 2};

/* the doors to the east and to the south of the rooms of a row of an area of region R */
template <int R>
static INLINE void room_doors(const int area, const int row, u64 *const east, u64 *const south)
{
	constexpr int n = AREA[R];
	int t = row, lane = LANE, shift = 4 * area;
	if constexpr (R == 4)
	{
		lane = row >> 3;
		t = row & 7;
		shift = 24 * area;
	}
	else if constexpr (R == 3)
	{
		shift = 38 + 8 * area;
	}
	else if constexpr (R == 1)
	{
		t = row + (area >= 6 ? 4 : 0);
		shift = 20 + 3 * (area >= 6 ? area - 6 : area);
	}
	else if constexpr (R == 2)
	{
		t = row + 4;
	}
	*east = g_east[t][lane] >> shift & low_bits(n);
	*south = g_south[t][lane] >> shift & low_bits(n);
}

/* the search: a state has the tiles of all robots of a region. The open states are in lists by
 * the sum of their depth and their bound, and the list with the least sum goes first. A state
 * goes into its list each time that it comes, with no look at a table; the table of the states
 * that were in work says at the pop if the state is new. The bound of a state is never more
 * than one above the bound of the state after an instruction, so the sums do not go down, and
 * the first pop of a state has its least depth.
 * The four states after a state are one group: node 4 * group + instruction */
#define POOL (1 << 20)
#define SUMS 2048
#define LISTS 4096
/* the list of the states that go into no list */
#define LIST_NONE (LISTS + 8)

/* the state of a node of a small region */
static u64 g_node[POOL + 8] __attribute__((aligned(64)));
/* the node after a node in its list */
static u32 g_after[POOL + 8] __attribute__((aligned(64)));
/* by group: the depth of its states, and in a small region the state before them */
static u32 g_depth[POOL / 4 + 8] __attribute__((aligned(64)));
static u64 g_from[POOL / 4 + 8] __attribute__((aligned(64)));
/* the first node of every list */
static u32 g_list[LISTS + 16] __attribute__((aligned(64)));

/* the small regions: the tiles of an area are the bits of a square of G by G in one word, G is
 * 5 or 7. A room is at an even row and an even column of the square */
#define EVEN 0x5555555555555555ULL
#define ODD 0xAAAAAAAAAAAAAAAAULL
/* the most levels of a table of two robots; a pair of tiles with no schedule has PAIR_DEAD */
#define PAIR_MOST 126
#define PAIR_DEAD 127

static constexpr u64 column_bits(const int side, const int column)
{
	u64 bits = 0;
	for (int row = 0; row < side; row++)
	{
		bits |= 1ULL << (row * side + column);
	}
	return bits;
}

/* the tiles of an area, and the tiles with an open tile to the N, E, S and W. The result is 0
 * when the area is no tree */
template <int R>
static INLINE int small_area(const int area, u64 *const pass, u64 *const open)
{
	constexpr int n = AREA[R], G = 2 * n - 1;
	u64 tiles = 0;
	for (int row = 0; row < n; row++)
	{
		u64 east, south;
		room_doors<R>(area, row, &east, &south);
		tiles |= (_pdep_u64(east, ODD) | (EVEN & low_bits(G))) << (2 * row * G);
		if (row < n - 1)
		{
			tiles |= _pdep_u64(south, EVEN) << ((2 * row + 1) * G);
		}
	}
	*pass = tiles;
	open[0] = tiles & tiles << G;
	open[1] = tiles & tiles >> 1 & ~column_bits(G, G - 1);
	open[2] = tiles & tiles >> G;
	open[3] = tiles & tiles << 1 & ~column_bits(G, 0);
	/* a tree has one door less than rooms, and every tile has a way to the first tile */
	u64 reach = 1, before;
	do
	{
		before = reach;
		reach |= (reach & open[0]) >> G | (reach & open[1]) << 1 | (reach & open[2]) << G | (reach & open[3]) >> 1;
	}
	while (reach != before);
	return _mm_popcnt_u64(tiles) == 2 * n * n - 1 && reach == tiles;
}

/* the tile after an instruction */
template <int G>
static INLINE int small_step(const u64 *const open, const int tile, const int d)
{
	constexpr int STEP[4] = {-G, 1, G, -1};
	return open[d] >> tile & 1 ? tile + STEP[d] : tile;
}

/* the pairs of the robots of a region, in groups with one robot in common: the tables of a
 * group come out of one search, a lane of the vector for every pair */
struct Stars
{
	int groups, pairs;
	int center[12], lanes[12], first[12], partner[12][8];
};

static constexpr Stars stars_of(const int robots, const int most)
{
	Stars s = {};
	for (int i = 0; i < robots; i++)
	{
		const int group = s.groups;
		s.center[group] = i;
		s.first[group] = s.pairs;
		if (robots - 1 <= most)
		{
			/* every robot with the robots after it */
			for (int j = i + 1; j < robots; j++)
			{
				s.partner[group][s.lanes[group]++] = j;
			}
		}
		else
		{
			/* every robot with the half of the others that comes after it on a circle */
			for (int step = 1; 2 * step <= robots; step++)
			{
				if (2 * step < robots || 2 * i < robots)
				{
					s.partner[group][s.lanes[group]++] = (i + step) % robots;
				}
			}
		}
		s.pairs += s.lanes[group];
		s.groups += s.lanes[group] > 0;
	}
	return s;
}

/* for the bound of the states after a state, 16 pairs per vector: the places of the two tiles
 * of every pair in the bytes of the tiles of a state, and the first cell of the table of the
 * pair. A place with no pair reads a cell of its own behind the tables, with 0 */
struct Cells
{
	u8 pick[5][32];
	u16 base[5][16];
} __attribute__((aligned(32)));

static constexpr Cells cells_of(const Stars &stars, const int size, const int zero)
{
	Cells c = {};
	for (int v = 0; v < 5; v++)
	{
		for (int q = 0; q < 16; q++)
		{
			c.pick[v][2 * q] = c.pick[v][2 * q + 1] = 0x80;
			c.base[v][q] = (u16) zero;
		}
	}
	for (int group = 0; group < stars.groups; group++)
	{
		for (int lane = 0; lane < stars.lanes[group]; lane++)
		{
			const int pair = stars.first[group] + lane;
			c.pick[pair / 16][2 * (pair % 16)] = (u8) stars.center[group];
			c.pick[pair / 16][2 * (pair % 16) + 1] = (u8) stars.partner[group][lane];
			c.base[pair / 16][pair % 16] = (u16) (pair * size);
		}
	}
	return c;
}

template <int R>
struct Small
{
	static constexpr int G = 2 * AREA[R] - 1, K = COUNT[R], SQUARE = G * G, PAIRS = K * (K - 1) / 2;
	/* the tiles of an area. In a state a tile has its number in the area, in the order of the square */
	static constexpr int SPOTS = 2 * AREA[R] * AREA[R] - 1;
	/* the cells of the table of a pair, and the pairs of one search */
	static constexpr int SIZE = SPOTS * SPOTS, LANES = SQUARE > 32 ? 4 : 8;
	/* the cell with 0 behind the tables: the last row of a table goes up to 7 cells over its end */
	static constexpr int ZERO = PAIRS * SIZE + 16;
	static constexpr Stars STARS = stars_of(K, LANES);
	static constexpr Cells CELLS = cells_of(STARS, SIZE, ZERO);
};

/* the place of a robot in a state has 5 bits */
#define SMALL_BITS 5

/* by robot and tile: the four tiles after it, one for each instruction, at the place of the robot
 * in a state; and the same as numbers */
static __m256i g_move[12][32] __attribute__((aligned(64)));
static u8 g_onward[12][32][4] __attribute__((aligned(64)));
/* by robot and instruction: the tile after every tile, as a shuffle of the first 16 bytes of a
 * row of 32 and a shuffle of the last 16 */
static u8 g_shuffle[12][4][2][32] __attribute__((aligned(64)));
/* the tables of the pairs of a region. A cell is for the tiles of two robots: the fewest
 * instructions that bring the two to their shelters after each of the four instructions, one
 * byte for each. The cell of the tiles a and b of pair p is p * SIZE + a * SPOTS + b, a is the
 * robot that the pairs of a group have in common */
static u32 g_pair[66 * 289 + 64] __attribute__((aligned(64)));

/* the tables of the pairs of a group. The levels of a search from the two shelters are sets of
 * pairs of tiles: a row for every tile of a with the tiles of b as bits, and the rows of all
 * pairs of the group side by side in one vector. The level of a pair is its fewest
 * instructions. `first` goes up to the level of the first tiles. The result is 0 when the
 * levels do not end */
template <int R>
static INLINE int group_tables(const int group, const u64 *const pass, const u64 (*const open)[4], u32 *const first)
{
	typedef Small<R> S;
	typedef typename std::conditional<S::LANES == 8, u32, u64>::type Lane;
	constexpr int G = S::G, SQUARE = S::SQUARE, LANES = S::LANES, SPOTS = S::SPOTS;
	const int a = S::STARS.center[group], lanes = S::STARS.lanes[group];
	const auto up = [](const __m256i v, const int by)
	{
		return LANES == 8 ? _mm256_slli_epi32(v, by) : _mm256_slli_epi64(v, by);
	};
	const auto down = [](const __m256i v, const int by)
	{
		return LANES == 8 ? _mm256_srli_epi32(v, by) : _mm256_srli_epi64(v, by);
	};
	Lane of_b[5][LANES] __attribute__((aligned(32)));
	memset(of_b, 0, sizeof of_b);
	for (int lane = 0; lane < lanes; lane++)
	{
		const int b = S::STARS.partner[group][lane];
		of_b[4][lane] = (Lane) pass[b];
		for (int d = 0; d < 4; d++)
		{
			of_b[d][lane] = (Lane) open[b][d];
		}
	}
	const __m256i tiles = _mm256_load_si256((const __m256i *) of_b[4]);
	const __m256i open_north = _mm256_load_si256((const __m256i *) of_b[0]);
	const __m256i open_east = _mm256_load_si256((const __m256i *) of_b[1]);
	const __m256i open_south = _mm256_load_si256((const __m256i *) of_b[2]);
	const __m256i open_west = _mm256_load_si256((const __m256i *) of_b[3]);
	const __m256i shut_north = _mm256_andnot_si256(open_north, tiles);
	const __m256i shut_east = _mm256_andnot_si256(open_east, tiles);
	const __m256i shut_south = _mm256_andnot_si256(open_south, tiles);
	const __m256i shut_west = _mm256_andnot_si256(open_west, tiles);
	Lane room[2][SPOTS][LANES] __attribute__((aligned(32))), unseen[SPOTS][LANES] __attribute__((aligned(32)));
	Lane plane[7][SPOTS][LANES] __attribute__((aligned(32))), spare[SPOTS][LANES] __attribute__((aligned(32)));
	for (int r = 0; r < SPOTS; r++)
	{
		_mm256_store_si256((__m256i *) room[0][r], _mm256_setzero_si256());
		_mm256_store_si256((__m256i *) unseen[r], tiles);
		for (int p = 0; p < 7; p++)
		{
			_mm256_store_si256((__m256i *) plane[p][r], _mm256_setzero_si256());
		}
	}
	const __m256i goal = _mm256_and_si256(tiles, LANES == 8 ? _mm256_set1_epi32(1 << (SQUARE - 1))
			: _mm256_set1_epi64x((long long) (1ULL << (SQUARE - 1))));
	_mm256_store_si256((__m256i *) room[0][SPOTS - 1], goal);
	_mm256_store_si256((__m256i *) unseen[SPOTS - 1], _mm256_andnot_si256(goal, tiles));
	const __m256i starts = LANES == 8 ? _mm256_set1_epi32(1) : _mm256_set1_epi64x(1);
	Lane (*now)[LANES] = room[0], (*then)[LANES] = room[1];
	int level = 1;
	for (;; level++)
	{
		if (level >= PAIR_MOST)
		{
			return 0;
		}
		/* the planes of the level, one for each bit of the level: two go with the rows, with a
		 * spare plane where the level has one bit */
		Lane (*mine[8])[LANES];
		int count = 0;
		mine[0] = mine[1] = spare;
		for (int p = 0; p < 7; p++)
		{
			mine[count] = level >> p & 1 ? plane[p] : spare;
			count += level >> p & 1;
		}
		__m256i any = _mm256_setzero_si256();
		for (int r = 0; r < SPOTS; r++)
		{
			/* the pairs of the level before, for the tile of a after each instruction */
			const __m256i north = _mm256_load_si256((const __m256i *) now[g_onward[a][r][0]]);
			const __m256i east = _mm256_load_si256((const __m256i *) now[g_onward[a][r][1]]);
			const __m256i south = _mm256_load_si256((const __m256i *) now[g_onward[a][r][2]]);
			const __m256i west = _mm256_load_si256((const __m256i *) now[g_onward[a][r][3]]);
			/* the tiles of b that an instruction brings to them */
			__m256i pairs = _mm256_or_si256(_mm256_and_si256(up(north, G), open_north),
					_mm256_and_si256(north, shut_north));
			pairs = _mm256_or_si256(pairs, _mm256_or_si256(_mm256_and_si256(down(east, 1), open_east),
					_mm256_and_si256(east, shut_east)));
			pairs = _mm256_or_si256(pairs, _mm256_or_si256(_mm256_and_si256(down(south, G), open_south),
					_mm256_and_si256(south, shut_south)));
			pairs = _mm256_or_si256(pairs, _mm256_or_si256(_mm256_and_si256(up(west, 1), open_west),
					_mm256_and_si256(west, shut_west)));
			const __m256i left = _mm256_load_si256((const __m256i *) unseen[r]);
			const __m256i fresh = _mm256_and_si256(pairs, left);
			_mm256_store_si256((__m256i *) then[r], fresh);
			_mm256_store_si256((__m256i *) unseen[r], _mm256_andnot_si256(fresh, left));
			any = _mm256_or_si256(any, fresh);
			_mm256_store_si256((__m256i *) mine[0][r],
					_mm256_or_si256(_mm256_load_si256((const __m256i *) mine[0][r]), fresh));
			_mm256_store_si256((__m256i *) mine[1][r],
					_mm256_or_si256(_mm256_load_si256((const __m256i *) mine[1][r]), fresh));
		}
		if (_mm256_testz_si256(any, any))
		{
			break;
		}
		for (int c = 2; c < count; c++)
		{
			for (int r = 0; r < SPOTS; r++)
			{
				_mm256_store_si256((__m256i *) mine[c][r], _mm256_or_si256(
						_mm256_load_si256((const __m256i *) mine[c][r]),
						_mm256_load_si256((const __m256i *) then[r])));
			}
		}
		/* all pairs of the group have the level of their first tiles: the search ends here, and a
		 * pair with no level gets the next level. It is one level further at least, and the level
		 * of a pair stays one above the level after an instruction at most */
		if (_mm256_testz_si256(_mm256_load_si256((const __m256i *) unseen[0]), starts))
		{
			level++;
			for (int r = 0; r < SPOTS; r++)
			{
				const __m256i left = _mm256_load_si256((const __m256i *) unseen[r]);
				for (int p = 0; p < 7; p++)
				{
					if (level >> p & 1)
					{
						_mm256_store_si256((__m256i *) plane[p][r],
								_mm256_or_si256(_mm256_load_si256((const __m256i *) plane[p][r]), left));
					}
				}
				_mm256_store_si256((__m256i *) unseen[r], _mm256_setzero_si256());
			}
			level++;
			break;
		}
		Lane (*const swap)[LANES] = now;
		now = then;
		then = swap;
	}
	/* a pair with no level has no schedule: all planes */
	int planes = level > 1 ? 32 - __builtin_clz((u32) level - 1) : 0;
	__m256i dead = _mm256_setzero_si256();
	for (int r = 0; r < SPOTS; r++)
	{
		dead = _mm256_or_si256(dead, _mm256_load_si256((const __m256i *) unseen[r]));
	}
	if (!_mm256_testz_si256(dead, dead))
	{
		planes = 7;
		for (int p = 0; p < 7; p++)
		{
			for (int r = 0; r < SPOTS; r++)
			{
				_mm256_store_si256((__m256i *) plane[p][r], _mm256_or_si256(
						_mm256_load_si256((const __m256i *) plane[p][r]),
						_mm256_load_si256((const __m256i *) unseen[r])));
			}
		}
	}
	const __m256i spread = _mm256_setr_epi8(0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1,
			2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3);
	const __m256i each = _mm256_set1_epi64x((long long) 0x8040201008040201ULL);
	for (int lane = 0; lane < lanes; lane++)
	{
		const int b = S::STARS.partner[group][lane];
		/* the planes to bytes, by the tile of a and the tile of b */
		u8 level_of[SPOTS][32] __attribute__((aligned(32)));
		for (int r = 0; r < SPOTS; r++)
		{
			__m256i bytes = _mm256_setzero_si256();
			for (int p = planes - 1; p >= 0; p--)
			{
				/* the bits of the tiles of b side by side, then a byte goes to 2 * byte + bit */
				const __m256i word = _mm256_set1_epi32((int) _pext_u64(plane[p][r][lane], pass[b]));
				bytes = _mm256_sub_epi8(_mm256_add_epi8(bytes, bytes),
						_mm256_cmpeq_epi8(_mm256_and_si256(_mm256_shuffle_epi8(word, spread), each), each));
			}
			_mm256_store_si256((__m256i *) level_of[r], bytes);
		}
		*first = level_of[0][0] > *first ? level_of[0][0] : *first;
		/* a cell: the levels of the two tiles after each instruction */
		u32 *const table = g_pair + (size_t) S::SIZE * (S::STARS.first[group] + lane);
		for (int r = 0; r < SPOTS; r++)
		{
			__m256i after[4];
			for (int d = 0; d < 4; d++)
			{
				const u8 *const row = level_of[g_onward[a][r][d]];
				const __m256i low = _mm256_broadcastsi128_si256(_mm_load_si128((const __m128i *) row));
				const __m256i high = _mm256_broadcastsi128_si256(_mm_load_si128((const __m128i *) (row + 16)));
				after[d] = _mm256_or_si256(
						_mm256_shuffle_epi8(low, _mm256_load_si256((const __m256i *) g_shuffle[b][d][0])),
						_mm256_shuffle_epi8(high, _mm256_load_si256((const __m256i *) g_shuffle[b][d][1])));
			}
			const __m256i ne_low = _mm256_unpacklo_epi8(after[0], after[1]);
			const __m256i ne_high = _mm256_unpackhi_epi8(after[0], after[1]);
			const __m256i sw_low = _mm256_unpacklo_epi8(after[2], after[3]);
			const __m256i sw_high = _mm256_unpackhi_epi8(after[2], after[3]);
			const __m256i c0 = _mm256_unpacklo_epi16(ne_low, sw_low), c1 = _mm256_unpackhi_epi16(ne_low, sw_low);
			const __m256i c2 = _mm256_unpacklo_epi16(ne_high, sw_high), c3 = _mm256_unpackhi_epi16(ne_high, sw_high);
			u32 *const out = table + r * SPOTS;
			_mm256_storeu_si256((__m256i *) out, _mm256_permute2x128_si256(c0, c1, 0x20));
			_mm256_storeu_si256((__m256i *) (out + 8), _mm256_permute2x128_si256(c2, c3, 0x20));
			_mm256_storeu_si256((__m256i *) (out + 16), _mm256_permute2x128_si256(c0, c1, 0x31));
			if (SPOTS > 24)
			{
				_mm256_storeu_si256((__m256i *) (out + 24), _mm256_permute2x128_si256(c2, c3, 0x31));
			}
		}
	}
	return 1;
}

/* the table of the states of a small region that were in work, as state + 1: 2 ^ WIDE_FIRST
 * places in the first run, then more */
#define WIDE_FIRST 11
#define WIDE_NEXT 15
#define WIDE_MOST 20

static u64 g_shut_wide[(1 << WIDE_MOST) + 8] __attribute__((aligned(64)));

/* the search of a small region, `first` is the bound of its first state. The result is 0 when
 * the tables have no room */
template <int R>
static INLINE int search_small(const int slots, const u32 first, const u64 goal, u64 *const fewest)
{
	typedef Small<R> S;
	constexpr int K = S::K, PAIRS = S::PAIRS;
	constexpr u64 FIELDS = 0x1F1F1F1F1F1F1F1FULL;
	const u32 wrap = (1U << slots) - 1;
	/* a group of four states for every state in work: the table is half full at most */
	const u32 room = 8 + (2U << slots) < POOL - 4 ? 8 + (2U << slots) : POOL - 4;
	const __m256i scale = _mm256_set1_epi16((short) (0x0100 | S::SPOTS));
	const __m128i none = _mm_set1_epi32(LIST_NONE), alive = _mm_set1_epi32(PAIR_DEAD - 1);
	__m128i tops = _mm_set1_epi32((int) first);
	*fewest = 0;
	if (first >= PAIR_DEAD)
	{
		return 1;
	}
	const auto leave = [&]()
	{
		memset(g_shut_wide, 0, ((size_t) wrap + 1) * sizeof(u64));
		tops = _mm_max_epi32(tops, _mm_shuffle_epi32(tops, 0x4E));
		tops = _mm_max_epi32(tops, _mm_shuffle_epi32(tops, 0xB1));
		const u32 top = (u32) _mm_cvtsi128_si32(tops);
		for (u32 sum = first; sum <= top; sum++)
		{
			g_list[sum] = 0;
		}
		g_list[LIST_NONE] = 0;
	};
	u32 used = 8;
	g_node[4] = 0;
	g_after[4] = 0;
	g_from[1] = ~0ULL;
	g_depth[1] = 0;
	g_list[first] = 4;
	for (u32 sum = first; sum < SUMS - 136; sum++)
	{
		u32 node = g_list[sum];
		g_list[sum] = g_after[node];
		while (node)
		{
			/* the state behind it, before the states after `node` come: the work on two states
			 * runs at the same time */
			const u32 then = g_list[sum];
			g_list[sum] = g_after[then];
#define NEXT_NODE() { node = then; if (!node) { node = g_list[sum]; g_list[sum] = g_after[node]; } }
			const u64 state = g_node[node];
			u32 slot = (u32) (state ^ state >> 32) * 0x9E3779B1U >> (32 - slots);
			u64 key;
			while ((key = g_shut_wide[slot]) && key != state + 1)
			{
				slot = (slot + 1) & wrap;
			}
			if (key)
			{
				NEXT_NODE();
				continue;
			}
			g_shut_wide[slot] = state + 1;
			const u32 depth = g_depth[node >> 2];
			if (state == goal)
			{
				*fewest = depth;
				leave();
				return 1;
			}
			if (used >= room)
			{
				leave();
				return 0;
			}
			__m256i to = g_move[0][state & 31];
			for (int k = 1; k < K; k++)
			{
				to = _mm256_or_si256(to, g_move[k][state >> (SMALL_BITS * k) & 31]);
			}
			_mm256_store_si256((__m256i *) (g_node + used), to);
			g_from[used >> 2] = state;
			g_depth[used >> 2] = depth + 1;
			/* the bound of the four states: the cells of the state, a byte for each of the four */
			__m128i bytes = _mm_cvtsi64_si128((long long) _pdep_u64(state, FIELDS));
			if (K > 8)
			{
				bytes = _mm_insert_epi64(bytes, (long long) _pdep_u64(state >> (8 * SMALL_BITS), FIELDS), 1);
			}
			const __m256i tiles = _mm256_broadcastsi128_si256(bytes);
			__m256i most = _mm256_setzero_si256();
			for (int v = 0; 16 * v < PAIRS; v++)
			{
				const __m256i cells = _mm256_add_epi16(_mm256_maddubs_epi16(
						_mm256_shuffle_epi8(tiles, _mm256_load_si256((const __m256i *) S::CELLS.pick[v])), scale),
						_mm256_load_si256((const __m256i *) S::CELLS.base[v]));
				most = _mm256_max_epu8(most, _mm256_i32gather_epi32((const int *) g_pair,
						_mm256_cvtepu16_epi32(_mm256_castsi256_si128(cells)), 4));
				if (PAIRS > 16 * v + 8)
				{
					most = _mm256_max_epu8(most, _mm256_i32gather_epi32((const int *) g_pair,
							_mm256_cvtepu16_epi32(_mm256_extracti128_si256(cells, 1)), 4));
				}
			}
			__m128i one = _mm_max_epu8(_mm256_castsi256_si128(most), _mm256_extracti128_si256(most, 1));
			one = _mm_max_epu8(one, _mm_shuffle_epi32(one, 0x4E));
			one = _mm_max_epu8(one, _mm_shuffle_epi32(one, 0xB1));
			const __m128i left = _mm_cvtepu8_epi32(one);
			const __m128i sums = _mm_add_epi32(left, _mm_set1_epi32((int) depth + 1));
			/* a state that is the state before it or the state in work goes into no list, and a
			 * state that was in work, when it is at the first place of its row in the table, and
			 * a state with no schedule */
			const __m256i fold = _mm256_xor_si256(to, _mm256_srli_epi64(to, 32));
			const __m256i rows = _mm256_srli_epi64(_mm256_slli_epi64(
					_mm256_mul_epu32(fold, _mm256_set1_epi64x(0x9E3779B1LL)), 32), 64 - slots);
			const __m256i same = _mm256_or_si256(_mm256_or_si256(
					_mm256_cmpeq_epi64(to, _mm256_set1_epi64x((long long) state)),
					_mm256_cmpeq_epi64(to, _mm256_set1_epi64x((long long) g_from[node >> 2]))),
					_mm256_cmpeq_epi64(_mm256_i64gather_epi64((const long long *) g_shut_wide, rows, 8),
					_mm256_sub_epi64(to, _mm256_set1_epi64x(-1))));
			const __m128i out = _mm_or_si128(_mm_cmpgt_epi32(left, alive), _mm256_castsi256_si128(
					_mm256_permutevar8x32_epi32(same, _mm256_setr_epi32(0, 2, 4, 6, 0, 2, 4, 6))));
			u32 lists[4] __attribute__((aligned(16)));
			_mm_store_si128((__m128i *) lists, _mm_blendv_epi8(sums, none, out));
			tops = _mm_max_epi32(tops, _mm_andnot_si128(out, sums));
			for (int d = 0; d < 4; d++)
			{
				g_after[used + d] = g_list[lists[d]];
				g_list[lists[d]] = used + d;
			}
			used += 4;
			NEXT_NODE();
		}
#undef NEXT_NODE
		tops = _mm_max_epi32(tops, _mm_shuffle_epi32(tops, 0x4E));
		tops = _mm_max_epi32(tops, _mm_shuffle_epi32(tops, 0xB1));
		if (sum >= (u32) _mm_cvtsi128_si32(tops))
		{
			/* no state is left: no schedule */
			leave();
			return 1;
		}
	}
	leave();
	return 0;
}

/* the fewest instructions of a small region, 0 when there is no schedule. The result is 0 when
 * the region is not for this path */
template <int R>
static INLINE int small_region(u64 *const fewest)
{
	typedef Small<R> S;
	constexpr int G = S::G, K = S::K;
	u64 pass[K], open[K][4];
	for (int k = 0; k < K; k++)
	{
		if (!small_area<R>(k, &pass[k], open[k]))
		{
			return 0;
		}
		/* the tile after every instruction, as its number in the area: a byte for each instruction */
		int tile = 0;
		for (u64 tiles = pass[k]; tiles; tiles &= tiles - 1, tile++)
		{
			const int x = (int) _tzcnt_u64(tiles);
			u32 four = 0;
			for (int d = 0; d < 4; d++)
			{
				four |= (u32) _mm_popcnt_u64(_bzhi_u64(pass[k], (u32) small_step<G>(open[k], x, d))) << (8 * d);
			}
			memcpy(g_onward[k][tile], &four, 4);
			g_move[k][tile] = _mm256_sll_epi64(_mm256_cvtepu8_epi64(_mm_cvtsi32_si128((int) four)),
					_mm_cvtsi32_si128(SMALL_BITS * k));
		}
	}
	for (int k = 0; k < K; k++)
	{
		/* the bytes of one instruction side by side, 8 tiles at a time */
		const __m256i sort = _mm256_setr_epi8(0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14, 3, 7, 11, 15,
				0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14, 3, 7, 11, 15);
		const __m256i halves = _mm256_setr_epi32(0, 4, 1, 5, 2, 6, 3, 7);
		__m256i part[4];
		for (int q = 0; q < 4; q++)
		{
			part[q] = _mm256_permutevar8x32_epi32(_mm256_shuffle_epi8(
					_mm256_load_si256((const __m256i *) g_onward[k][8 * q]), sort), halves);
		}
		const __m256i low_01 = _mm256_unpacklo_epi64(part[0], part[1]);
		const __m256i low_23 = _mm256_unpacklo_epi64(part[2], part[3]);
		const __m256i high_01 = _mm256_unpackhi_epi64(part[0], part[1]);
		const __m256i high_23 = _mm256_unpackhi_epi64(part[2], part[3]);
		const __m256i after[4] = {_mm256_permute2x128_si256(low_01, low_23, 0x20),
				_mm256_permute2x128_si256(high_01, high_23, 0x20), _mm256_permute2x128_si256(low_01, low_23, 0x31),
				_mm256_permute2x128_si256(high_01, high_23, 0x31)};
		for (int d = 0; d < 4; d++)
		{
			/* a number of 16 or more is in the last 16 bytes of a row: a shuffle has 0 for a byte
			 * with the top bit */
			_mm256_store_si256((__m256i *) g_shuffle[k][d][0],
					_mm256_or_si256(after[d], _mm256_cmpgt_epi8(after[d], _mm256_set1_epi8(15))));
			_mm256_store_si256((__m256i *) g_shuffle[k][d][1], _mm256_sub_epi8(after[d], _mm256_set1_epi8(16)));
		}
	}
	u32 first = 0;
	for (int group = 0; group < S::STARS.groups; group++)
	{
		if (!group_tables<R>(group, pass, open, &first))
		{
			return 0;
		}
	}
	g_pair[S::ZERO] = 0;
	u64 goal = 0;
	for (int k = 0; k < K; k++)
	{
		goal |= (u64) (S::SPOTS - 1) << (SMALL_BITS * k);
	}
	const int found = search_small<R>(WIDE_FIRST, first, goal, fewest)
			|| search_small<R>(WIDE_NEXT, first, goal, fewest) || search_small<R>(WIDE_MOST, first, goal, fewest);
	return found;
}

/* the large regions: the tiles of an area have numbers in the order of the text, the robot is
 * tile 0 and the shelter is the last tile */
#define LARGE_MOST 1152

/* room behind a way: a vector of the sweep reads up to 63 places behind the end */
#define WAY_ROOM 64

/* the four instructions from a tile: the tile after each at the place of the robot in a state,
 * its place on the way and its steps to the shelter */
struct Step
{
	u32 to[4];
	/* the place on the way in the low half, one more than the steps to the shelter in the high half */
	u32 both[4];
} __attribute__((aligned(32)));

struct Tree
{
	/* the tile after an instruction */
	u16 next[LARGE_MOST][4];
	/* by tile, for the search: the four instructions in one line of the cache */
	Step step[LARGE_MOST];
	/* by tile: the place on the way where the tile is or where its branch starts in the low half,
	 * one more than the steps to the shelter in the high half */
	u32 both[LARGE_MOST];
	/* the way from the robot to the shelter: the instruction from a place to the next place, the
	 * instruction back to the place before it, and 0xFF when a branch starts at the place. [0]
	 * has the places from the robot on, [1] from the shelter back. The ends and the room behind
	 * have values that are no instruction, and no two of them are equal */
	u8 forth[2][LARGE_MOST + WAY_ROOM], back[2][LARGE_MOST + WAY_ROOM], branch[2][LARGE_MOST + WAY_ROOM];
	int way;
};

static Tree g_tree[3];

/* the tile after every instruction, for the tiles of an area: an instruction leaves a tile
 * where it is, and a door changes this for the door and for the rooms at its two sides. The
 * result is 0 when the area has not one tile less than twice its rooms */
template <int R>
static INLINE int large_doors(const int area, Tree &tree)
{
	constexpr int n = AREA[R], G = 2 * n - 1, ALL = 2 * n * n - 1;
	u64 rows[G];
	int base[G], count = 0;
	for (int row = 0; row < n; row++)
	{
		u64 east, south;
		room_doors<R>(area, row, &east, &south);
		rows[2 * row] = _pdep_u64(east & low_bits(n - 1), ODD) | (EVEN & low_bits(G));
		if (row < n - 1)
		{
			rows[2 * row + 1] = _pdep_u64(south, EVEN);
		}
	}
	for (int r = 0; r < G; r++)
	{
		base[r] = count;
		count += (int) _mm_popcnt_u64(rows[r]);
	}
	if (count != ALL)
	{
		return 0;
	}
	__m256i ids = _mm256_setr_epi16(0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3);
	for (int id = 0; id < ALL; id += 4)
	{
		_mm256_storeu_si256((__m256i *) tree.next[id], ids);
		ids = _mm256_add_epi16(ids, _mm256_set1_epi16(4));
	}
	for (int r = 0; r < G; r += 2)
	{
		/* a door to the east of a room is in the row of the rooms */
		for (u64 doors = rows[r] & ODD; doors; doors &= doors - 1)
		{
			const int id = base[r] + (int) _mm_popcnt_u64(_bzhi_u64(rows[r], (u32) _tzcnt_u64(doors)));
			tree.next[id][1] = (u16) (id + 1);
			tree.next[id][3] = (u16) (id - 1);
			tree.next[id - 1][1] = (u16) id;
			tree.next[id + 1][3] = (u16) id;
		}
	}
	for (int r = 1; r < G; r += 2)
	{
		/* the doors to the south of the rooms have a row of their own */
		int id = base[r];
		for (u64 doors = rows[r]; doors; doors &= doors - 1, id++)
		{
			const u32 c = (u32) _tzcnt_u64(doors);
			const int north = base[r - 1] + (int) _mm_popcnt_u64(_bzhi_u64(rows[r - 1], c));
			const int south = base[r + 1] + (int) _mm_popcnt_u64(_bzhi_u64(rows[r + 1], c));
			tree.next[id][0] = (u16) north;
			tree.next[id][2] = (u16) south;
			tree.next[north][2] = (u16) id;
			tree.next[south][0] = (u16) id;
		}
	}
	return 1;
}

/* from the shelter to every tile, with no jump on the tiles: a tile of the queue has the tile
 * before it in bits 11..21 and the instruction to that tile in bits 22..23, and a tile after it
 * is every tile but itself and the tile before it. A step waits for the step before it in the
 * same area, so the areas of the region go side by side. What a tile gets: its steps to the
 * shelter in bits 0..15, the tile before it and the instruction from bit 16 on and its place in
 * the queue from bit 32 on. The result is 0 when a queue ends early or runs over */
template <int R>
static INLINE int large_queues(u32 (*const queue)[LARGE_MOST + 8], u64 (*const info)[LARGE_MOST])
{
	constexpr int n = AREA[R], K = COUNT[R], ALL = 2 * n * n - 1;
	int tail[K];
	for (int k = 0; k < K; k++)
	{
		queue[k][0] = (u32) (ALL - 1) | (u32) (ALL - 1) << 11;
		info[k][ALL - 1] = 0xFFFF;
		tail[k] = 1;
	}
	for (int head = 0; head < ALL; head++)
	{
		for (int k = 0; k < K; k++)
		{
			if (head >= tail[k] || tail[k] > ALL)
			{
				return 0;
			}
			const u32 entry = queue[k][head];
			const u32 tile = entry & 2047, before = entry >> 11 & 2047;
			info[k][tile] = (u16) ((u16) info[k][before] + 1) | (u64) (entry >> 11) << 16 | (u64) head << 32;
			for (u32 d = 0; d < 4; d++)
			{
				const u32 from = g_tree[k].next[tile][d];
				queue[k][tail[k]] = from | tile << 11 | (d ^ 2) << 22;
				tail[k] += (int) ((from != tile) & (from != before));
			}
		}
	}
	for (int k = 0; k < K; k++)
	{
		if (tail[k] != ALL)
		{
			return 0;
		}
	}
	return 1;
}

/* the way of an area and the tables for the search, from its queue. An area has one tile less
 * than twice its rooms, so it is a tree when its queue has every tile one time: the result is 0
 * when a tile is at two places of the queue */
template <int R>
static INLINE int large_ways(const int area, Tree &tree, const u32 *const queue, const u64 *const info)
{
	constexpr int n = AREA[R], ALL = 2 * n * n - 1, BITS = ALL < 128 ? 7 : 11;
	u8 on_way[ALL];
	memset(on_way, 0, sizeof on_way);
	const int way = (int) (info[0] & 0xFFFF);
	tree.way = way;
	for (int x = 0, tile = 0; x <= way; x++)
	{
		const u64 mine = info[tile];
		int doors = 0;
		for (int d = 0; d < 4; d++)
		{
			doors += tree.next[tile][d] != tile;
		}
		on_way[tile] = 1;
		const u8 forth = x < way ? (u8) (mine >> 27 & 3) : 4, back = x > 0 ? (u8) (tree.forth[0][x - 1] ^ 2) : 5;
		const u8 branch = doors > (x > 0) + (x < way) ? 0xFF : 0;
		tree.forth[0][x] = forth;
		tree.back[0][x] = back;
		tree.branch[0][x] = branch;
		tree.forth[1][way - x] = x < way ? forth : 7;
		tree.back[1][way - x] = x > 0 ? back : 8;
		tree.branch[1][way - x] = branch;
		tile = (int) (mine >> 16 & 2047);
	}
	for (int x = way + 1; x < way + WAY_ROOM; x++)
	{
		tree.forth[0][x] = 4;
		tree.back[0][x] = 5;
		tree.branch[0][x] = 0;
		tree.forth[1][x] = 10;
		tree.back[1][x] = 11;
		tree.branch[1][x] = 0;
	}
	u32 twice = 0;
	for (int i = 0; i < ALL; i++)
	{
		const u32 tile = queue[i] & 2047, before = queue[i] >> 11 & 2047;
		const u64 mine = info[tile];
		const u32 togo = (u32) mine & 0xFFFF;
		const u32 at = on_way[tile] ? (u32) way - togo : tree.both[before] & 0xFFFF;
		tree.both[tile] = at | (togo + 1) << 16;
		twice |= (u32) (mine >> 32) ^ (u32) i;
	}
	if (twice)
	{
		return 0;
	}
	const __m128i place_of = _mm_cvtsi32_si128(BITS * area);
	for (int tile = 0; tile < ALL; tile++)
	{
		const __m128i to = _mm_cvtepu16_epi32(_mm_loadl_epi64((const __m128i *) tree.next[tile]));
		_mm_store_si128((__m128i *) tree.step[tile].to, _mm_sll_epi32(to, place_of));
		_mm_store_si128((__m128i *) tree.step[tile].both, _mm_i32gather_epi32((const int *) tree.both, to, 4));
	}
	return 1;
}

/* the trees of a large region. The result is 0 when an area is no tree */
template <int R>
static INLINE int large_trees()
{
	constexpr int K = COUNT[R];
	u32 queue[K][LARGE_MOST + 8];
	u64 info[K][LARGE_MOST];
	for (int k = 0; k < K; k++)
	{
		if (!large_doors<R>(k, g_tree[k]))
		{
			return 0;
		}
	}
	if (!large_queues<R>(queue, info))
	{
		return 0;
	}
	for (int k = 0; k < K; k++)
	{
		if (!large_ways<R>(k, g_tree[k], queue[k], info[k]))
		{
			return 0;
		}
	}
	return 1;
}

/* a bound for two robots from their ways alone. A robot at place x of its way goes on with the
 * instruction of its way and back with the opposite of the instruction before; every other
 * instruction leaves it at its place, and at a place with a branch each instruction can leave
 * it there. A tile of a branch counts as the place where the branch starts, so every move of
 * the two robots is a move here, and the fewest instructions here are a lower bound.
 * The places x and y with one sum x + y are a row. A cell has the fewest instructions less the
 * half of the places that are left, cut off at 254; 255 is no cell. A row needs the next two
 * rows, and then its cells need each other: the instruction that takes a on takes b back when
 * it is the opposite of the instruction before of b, and the next instruction of b takes a
 * back again, so the two cells are one step from each other */
struct Bound
{
	/* the cell of the places x and y is cells[((x + y) << shift) + x] */
	const u8 *cells;
	int sum, shift;
};

#define ROW_FRONT 32
#define ROW_ROOM 1536
/* a row in work, two times, and the cells of the row that are not one step and not four steps
 * from the cell behind them: four rooms in one, so that one pointer with a fixed offset gives
 * every one of them */
#define ROW_E0 0
#define ROW_E1 ROW_ROOM
#define ROW_N1 (2 * ROW_ROOM)
#define ROW_N4 (3 * ROW_ROOM)
static u8 g_work[4 * ROW_ROOM] __attribute__((aligned(64)));

/* a row with 16 cells or more that are one step from each other: the last steps one by one */
static __attribute__((noinline, cold)) int mend_row(u8 *const out, const u8 *const fa, const u8 *const bb,
		const u8 *const up1, const u8 *const up2, const int len, const int delta)
{
	for (int i = 0; i + 1 < len; i++)
	{
		if (fa[i] == bb[i] && out[i + 1] > out[i] + 1)
		{
			out[i + 1] = (u8) (out[i] + 1);
		}
	}
	for (int i = len - 2; i >= 0; i--)
	{
		if (fa[i] == bb[i] && out[i] > out[i + 1] + 1)
		{
			out[i] = (u8) (out[i + 1] + 1);
		}
	}
	for (int i = 0; i < len; i++)
	{
		const int e = out[i];
		if ((up1[i + 1] != 255 && up1[i + 1] > e + 2 - delta) || (up1[i] != 255 && up1[i] > e + 2 - delta)
				|| (up2[i + 1] != 255 && up2[i + 1] > e + 2))
		{
			return 0;
		}
	}
	return 1;
}

/* the rows of a and b go to cells. The result is 0 when a move that takes a robot back and the
 * other robot not on makes a cell less: the sweep leaves these moves out.
 * An instruction takes a robot one place on at most, and a robot needs one instruction or more
 * for each place that is left. So a state of a schedule of `limit` instructions or less has
 * max(x, y) + max(places left of a, places left of b) <= limit: the cells with more are no
 * cells, a band at each side of the table that the sweep leaves out */
static int way_table(const Tree &a, const Tree &b, u8 *const cells, Bound &bound, const int limit)
{
	const int la = a.way, lb = b.way, all = la + lb;
	const __m256i ones = _mm256_set1_epi8(-1), zero = _mm256_setzero_si256();
	const __m256i most = _mm256_set1_epi8((char) 254), one = _mm256_set1_epi8(1), three = _mm256_set1_epi8(3);
	u8 *const e0 = g_work + ROW_FRONT, *const n1 = e0 + ROW_N1;
	_mm256_store_si256((__m256i *) (g_work + ROW_N1), ones);
	_mm256_store_si256((__m256i *) (g_work + ROW_N4), ones);
	/* a row has room for no cell in front of its cells and 64 times no cell behind them */
	const int shift = 32 - __builtin_clz((u32) la + 65);
	bound.cells = cells;
	bound.sum = all;
	bound.shift = shift;
	/* a row of no cells over the row of the two shelters */
	for (int i = -1; i < 95; i += 32)
	{
		_mm256_storeu_si256((__m256i *) (cells + ((size_t) (all + 1) << shift) + la + i), ones);
	}
	{
		u8 *const row = cells + ((size_t) all << shift) + la;
		row[-1] = 255;
		row[0] = 0;
		_mm256_storeu_si256((__m256i *) (row + 1), ones);
		_mm256_storeu_si256((__m256i *) (row + 33), ones);
	}
	__m256i bad = zero;
	for (int s = all - 1; s >= 0; s--)
	{
		/* 2 * x - s is the place of a less the place of b: limit - lb at most, la - limit at least */
		const int from = (s + la - limit + 1) >> 1, to = (s + limit - lb) >> 1;
		const int first = std::max(s > lb ? s - lb : 0, from), last = std::min(s < la ? s : la, to);
		const int len = last - first + 1;
		if (len < 1)
		{
			return 0;
		}
		const int off = lb - s + first;
		const u8 *const fa = a.forth[0] + first, *const ba = a.back[0] + first, *const ka = a.branch[0] + first;
		const u8 *const fb = b.forth[1] + off, *const bb = b.back[1] + off, *const kb = b.branch[1] + off;
		u8 *const out = cells + ((size_t) s << shift) + first;
		const u8 *const up1 = out + ((size_t) 1 << shift), *const up2 = out + ((size_t) 2 << shift);
		/* the half of the places that are left goes down by one in every second row */
		const int even = !((all - s) & 1);
		const __m256i delta = even ? one : zero, slack = even ? _mm256_set1_epi8(2) : three;
		for (int i = 0; i < len; i += 32)
		{
			const __m256i a_f = _mm256_loadu_si256((const __m256i *) (fa + i));
			const __m256i b_f = _mm256_loadu_si256((const __m256i *) (fb + i));
			/* the two robots go on with one instruction; the instruction of a takes b back */
			const __m256i same = _mm256_cmpeq_epi8(a_f, b_f);
			const __m256i link = _mm256_cmpeq_epi8(a_f, _mm256_loadu_si256((const __m256i *) (bb + i)));
			const __m256i turn = _mm256_cmpeq_epi8(b_f, _mm256_loadu_si256((const __m256i *) (ba + i)));
			/* a goes on and b can not stay; b goes on and a can not stay */
			const __m256i no_a = _mm256_andnot_si256(_mm256_loadu_si256((const __m256i *) (kb + i)),
					_mm256_or_si256(same, link));
			const __m256i no_b = _mm256_andnot_si256(_mm256_loadu_si256((const __m256i *) (ka + i)),
					_mm256_or_si256(same, turn));
			__m256i e = _mm256_min_epu8(_mm256_or_si256(_mm256_loadu_si256((const __m256i *) (up1 + i + 1)), no_a),
					_mm256_or_si256(_mm256_loadu_si256((const __m256i *) (up1 + i)), no_b));
			e = _mm256_adds_epu8(e, delta);
			e = _mm256_min_epu8(e, _mm256_or_si256(_mm256_loadu_si256((const __m256i *) (up2 + i + 1)),
					_mm256_xor_si256(same, ones)));
			_mm256_store_si256((__m256i *) (e0 + i), e);
			_mm256_store_si256((__m256i *) (n1 + i), _mm256_xor_si256(link, ones));
		}
		/* the last cell of the band is one step from no cell behind it */
		_mm256_storeu_si256((__m256i *) (n1 + len - 1), ones);
		/* a cell takes the cells that are 1, 2 and 3 steps from it, and then the cells that are 4, 8
		 * and 12 steps from it: after it 15 steps are right. A line of steps is right when no cell
		 * of it is apart from the next cell, the OR of its cells */
#define CELLS(room, at) _mm256_loadu_si256((const __m256i *) (p + (room) + (at)))
#define REACH(room, at, by, apart) _mm256_or_si256(_mm256_adds_epu8(CELLS(room, at), _mm256_set1_epi8(by)), apart)
		const u8 *const stop = e0 + len;
		for (const u8 *p = e0; p < stop; p += 32)
		{
			const __m256i low1 = CELLS(ROW_N1, -1), low2 = _mm256_or_si256(low1, CELLS(ROW_N1, -2));
			const __m256i low3 = _mm256_or_si256(low2, CELLS(ROW_N1, -3));
			const __m256i high1 = CELLS(ROW_N1, 0), high2 = _mm256_or_si256(high1, CELLS(ROW_N1, 1));
			const __m256i high3 = _mm256_or_si256(high2, CELLS(ROW_N1, 2));
			const __m256i e = _mm256_min_epu8(_mm256_min_epu8(
					_mm256_min_epu8(REACH(ROW_E0, -1, 1, low1), REACH(ROW_E0, 1, 1, high1)),
					_mm256_min_epu8(REACH(ROW_E0, -2, 2, low2), REACH(ROW_E0, 2, 2, high2))), _mm256_min_epu8(
					_mm256_min_epu8(REACH(ROW_E0, -3, 3, low3), REACH(ROW_E0, 3, 3, high3)), CELLS(ROW_E0, 0)));
			_mm256_store_si256((__m256i *) (p + ROW_E1), e);
			_mm256_store_si256((__m256i *) (p + ROW_N4), _mm256_or_si256(high3, CELLS(ROW_N1, 3)));
		}
		__m256i far = zero;
		for (int i = 0; i < len; i += 32)
		{
			const u8 *const p = e0 + i;
			const __m256i low4 = CELLS(ROW_N4, -4), low8 = _mm256_or_si256(low4, CELLS(ROW_N4, -8));
			const __m256i low12 = _mm256_or_si256(low8, CELLS(ROW_N4, -12));
			const __m256i high4 = CELLS(ROW_N4, 0), high8 = _mm256_or_si256(high4, CELLS(ROW_N4, 4));
			const __m256i high12 = _mm256_or_si256(high8, CELLS(ROW_N4, 8));
			const __m256i e = _mm256_min_epu8(_mm256_min_epu8(_mm256_min_epu8(
					_mm256_min_epu8(REACH(ROW_E1, -4, 4, low4), REACH(ROW_E1, 4, 4, high4)),
					_mm256_min_epu8(REACH(ROW_E1, -8, 8, low8), REACH(ROW_E1, 8, 8, high8))), _mm256_min_epu8(
					_mm256_min_epu8(REACH(ROW_E1, -12, 12, low12), REACH(ROW_E1, 12, 12, high12)),
					CELLS(ROW_E1, 0))), most);
			_mm256_storeu_si256((__m256i *) (out + i), e);
			/* 16 steps in a line: 15 steps are not all */
			far = _mm256_or_si256(far, _mm256_cmpeq_epi8(_mm256_or_si256(high12, CELLS(ROW_N4, 12)), zero));
			/* the cells one place on in a, in b and in the two: one more instruction at most. No
			 * cell is 0 here */
			const __m256i on_a = _mm256_add_epi8(_mm256_loadu_si256((const __m256i *) (up1 + i + 1)), one);
			const __m256i on_b = _mm256_add_epi8(_mm256_loadu_si256((const __m256i *) (up1 + i)), one);
			const __m256i on_two = _mm256_add_epi8(_mm256_loadu_si256((const __m256i *) (up2 + i + 1)), one);
			bad = _mm256_or_si256(bad, _mm256_or_si256(
					_mm256_subs_epu8(_mm256_max_epu8(on_a, on_b), _mm256_adds_epu8(e, slack)),
					_mm256_subs_epu8(on_two, _mm256_adds_epu8(e, three))));
		}
#undef CELLS
#undef REACH
		_mm256_storeu_si256((__m256i *) (out + len), ones);
		_mm256_storeu_si256((__m256i *) (out + len + 32), ones);
		out[-1] = 255;
		if (__builtin_expect(!_mm256_testz_si256(far, far), 0) && !mend_row(out, fa, bb, up1, up2, len, even))
		{
			return 0;
		}
	}
	return _mm256_testz_si256(bad, bad);
}

static Bound g_bound[3];
static u8 g_cells[2304 * 2048 + 4096] __attribute__((aligned(64)));

/* the table of the states of a large region that were in work, as state + 1: 2 ^ SHUT_FIRST
 * places in the first run, then more */
#define SHUT_FIRST 13
#define SHUT_NEXT 17
#define SHUT_MOST 21

static u32 g_shut[(1 << SHUT_MOST) + 8] __attribute__((aligned(64)));
/* the state of a node of a large region, and by group the state before its states */
static u32 g_state[POOL + 8] __attribute__((aligned(64)));
static u32 g_before[POOL / 4 + 8] __attribute__((aligned(64)));

/* the search of a large region. The result is 0 when the tables have no room */
template <int K, int BITS>
static INLINE int search_large(const int slots, const u32 goal, u64 *const fewest)
{
	constexpr int PAIRS = K * (K - 1) / 2;
	const u32 wrap = (1U << slots) - 1;
	/* a group of four states for every state in work: the table is half full at most */
	const u32 room = 8 + (2U << slots) < POOL - 4 ? 8 + (2U << slots) : POOL - 4;
	const __m128i byte = _mm_set1_epi32(0xFF), none = _mm_set1_epi32(LIST_NONE), low_half = _mm_set1_epi32(0xFFFF);
	const __m128i ones = _mm_set1_epi32(-1);
	__m128i tops = _mm_setzero_si128(), half[PAIRS], shift[PAIRS];
	const u8 *cells[PAIRS];
	int first = 0;
	for (int k = 0; k < K; k++)
	{
		first = g_tree[k].way > first ? g_tree[k].way : first;
	}
	for (int p = 0; p < PAIRS; p++)
	{
		const int left = ((g_bound[p].sum + 1) >> 1) + g_bound[p].cells[0];
		first = left > first ? left : first;
		/* one more than the half of the places that are left: the depth of the states after it */
		half[p] = _mm_set1_epi32(g_bound[p].sum + 3);
		shift[p] = _mm_cvtsi32_si128(g_bound[p].shift);
		cells[p] = g_bound[p].cells;
	}
	const auto leave = [&](const int from)
	{
		memset(g_shut, 0, ((size_t) wrap + 1) * sizeof(u32));
		tops = _mm_max_epi32(tops, _mm_shuffle_epi32(tops, 0x4E));
		tops = _mm_max_epi32(tops, _mm_shuffle_epi32(tops, 0xB1));
		const int top = _mm_cvtsi128_si32(tops);
		for (int sum = from; sum <= top; sum++)
		{
			g_list[sum] = 0;
		}
		g_list[LIST_NONE] = 0;
	};
	*fewest = 0;
	u32 used = 8;
	g_state[4] = 0;
	g_before[1] = ~0U;
	g_after[4] = 0;
	g_depth[1] = 0;
	g_list[first] = 4;
	for (int sum = first; sum < SUMS - 8; sum++)
	{
		u32 node = g_list[sum];
		g_list[sum] = g_after[node];
		while (node)
		{
			/* the state behind it, before the states after `node` come: the work on two states
			 * runs at the same time */
			const u32 then = g_list[sum];
			g_list[sum] = g_after[then];
#define NEXT_NODE() { node = then; if (!node) { node = g_list[sum]; g_list[sum] = g_after[node]; } }
			const u32 state = g_state[node];
			u32 slot = state * 0x9E3779B1U >> (32 - slots);
			u32 key;
			while ((key = g_shut[slot]) && key != state + 1)
			{
				slot = (slot + 1) & wrap;
			}
			if (key)
			{
				NEXT_NODE();
				continue;
			}
			g_shut[slot] = state + 1;
			const u32 depth = g_depth[node >> 2];
			if (state == goal)
			{
				*fewest = depth;
				leave(first);
				return 1;
			}
			if (used >= room)
			{
				leave(first);
				return 0;
			}
			__m128i to = _mm_setzero_si128(), far = _mm_setzero_si128(), at[K];
			for (int k = 0; k < K; k++)
			{
				const Step *const step = &g_tree[k].step[state >> (BITS * k) & ((1 << BITS) - 1)];
				const __m128i words = _mm_load_si128((const __m128i *) step->both);
				to = _mm_or_si128(to, _mm_load_si128((const __m128i *) step->to));
				far = _mm_max_epu16(far, words);
				at[k] = _mm_and_si128(words, low_half);
			}
			/* one more than the bound of the four states, and the states at a place with no cell */
			__m128i most = _mm_srli_epi32(far, 16), gone = _mm_setzero_si128();
			for (int i = 0, p = 0; i < K; i++)
			{
				for (int j = i + 1; j < K; j++, p++)
				{
					const __m128i places = _mm_add_epi32(at[i], at[j]);
					const __m128i cell = _mm_add_epi32(_mm_sll_epi32(places, shift[p]), at[i]);
					const __m128i value = _mm_and_si128(_mm_i32gather_epi32((const int *) cells[p], cell, 1), byte);
					most = _mm_max_epi32(most,
							_mm_add_epi32(_mm_srli_epi32(_mm_sub_epi32(half[p], places), 1), value));
					gone = _mm_or_si128(gone, _mm_cmpeq_epi32(value, byte));
				}
			}
			const __m128i sums = _mm_add_epi32(most,
					_mm_castps_si128(_mm_broadcast_ss((const float *) &g_depth[node >> 2])));
			/* a state that is the state before it or the state in work goes into no list, and a
			 * state that was in work, when it is at the first place of its row in the table, and a
			 * state with no cell */
			const __m128i rows = _mm_srli_epi32(_mm_mullo_epi32(to, _mm_set1_epi32((int) 0x9E3779B1U)), 32 - slots);
			const __m128i same = _mm_or_si128(_mm_or_si128(_mm_or_si128(
					_mm_cmpeq_epi32(to, _mm_castps_si128(_mm_broadcast_ss((const float *) &g_state[node]))),
					_mm_cmpeq_epi32(to, _mm_castps_si128(_mm_broadcast_ss((const float *) &g_before[node >> 2])))),
					_mm_cmpeq_epi32(_mm_i32gather_epi32((const int *) g_shut, rows, 4), _mm_sub_epi32(to, ones))),
					gone);
			u32 lists[4] __attribute__((aligned(16)));
			_mm_store_si128((__m128i *) lists, _mm_blendv_epi8(sums, none, same));
			tops = _mm_max_epi32(tops, _mm_andnot_si128(gone, sums));
			_mm_storeu_si128((__m128i *) (g_state + used), to);
			g_before[used >> 2] = state;
			g_depth[used >> 2] = depth + 1;
			for (int d = 0; d < 4; d++)
			{
				g_after[used + d] = g_list[lists[d]];
				g_list[lists[d]] = used + d;
			}
			used += 4;
			NEXT_NODE();
		}
#undef NEXT_NODE
		tops = _mm_max_epi32(tops, _mm_shuffle_epi32(tops, 0x4E));
		tops = _mm_max_epi32(tops, _mm_shuffle_epi32(tops, 0xB1));
		if (sum >= _mm_cvtsi128_si32(tops))
		{
			/* no state is left: no schedule */
			leave(first);
			return 1;
		}
	}
	leave(first);
	return 0;
}

/* the limit that has all cells */
#define LIMIT_ALL (1 << 20)

/* the fewest instructions of a large region, 0 when there is no schedule. The result is 0 when
 * the region is not for this path */
template <int R>
static INLINE int large_region(u64 *const fewest)
{
	constexpr int n = AREA[R], K = COUNT[R], ALL = 2 * n * n - 1, BITS = ALL < 128 ? 7 : 11;
	if (!large_trees<R>())
	{
		return 0;
	}
	u32 goal = 0;
	int longest = 0;
	for (int k = 0; k < K; k++)
	{
		goal |= (u32) (ALL - 1) << (BITS * k);
		longest = g_tree[k].way > longest ? g_tree[k].way : longest;
	}
	/* the first limit: a quarter more than the longest way. A schedule within the limit is the
	 * answer. A longer schedule is a limit that holds, and with no schedule all cells go in */
	for (int limit = longest + (longest >> 2);;)
	{
		int swept = 1;
		for (int i = 0, pair = 0; i < K && swept; i++)
		{
			for (int j = i + 1; j < K && swept; j++, pair++)
			{
				swept = way_table(g_tree[i], g_tree[j], g_cells + (size_t) pair * 65536, g_bound[pair], limit);
			}
		}
		if (swept)
		{
			const int found = search_large<K, BITS>(SHUT_FIRST, goal, fewest)
					|| search_large<K, BITS>(SHUT_NEXT, goal, fewest)
					|| search_large<K, BITS>(SHUT_MOST, goal, fewest);
			if (!found)
			{
				return 0;
			}
			if (*fewest && *fewest <= (u64) limit)
			{
				return 1;
			}
			if (limit == LIMIT_ALL)
			{
				/* the first version has no 0 for two robots with no schedule */
				return K > 2;
			}
			limit = *fewest ? (int) *fewest : LIMIT_ALL;
		}
		else
		{
			if (limit == LIMIT_ALL)
			{
				return 0;
			}
			limit = LIMIT_ALL;
		}
	}
}

/* the text of my shape: the product of the instructions of the five regions goes to value */
static INLINE int solve_fast(const u8 *const text, const size_t len, u64 *const value)
{
	int ends;
	if (len == TILES + ENDS || len == TILES + ENDS + 1)
	{
		ends = 1;
	}
	else if (len == TILES + 2 * ENDS || len == TILES + 2 * ENDS + 2)
	{
		ends = 2;
	}
	else
	{
		return 0;
	}
	/* the last tile of a row and the line end after it */
	const u32 end = ends == 1 ? 0x0A23 : 0x0A0D23, end_mask = ends == 1 ? 0xFFFF : 0xFFFFFF;
	if (len != (size_t) (TILES + ENDS * ends) && row_end(text + len - ends - 1, end, end_mask))
	{
		return 0;
	}
	if (!(ends == 1 ? read_text<1>(text) : read_text<2>(text)))
	{
		return 0;
	}
	u64 fewest[REGIONS];
	if (!small_region<0>(&fewest[0]) || !small_region<1>(&fewest[1]) || !small_region<2>(&fewest[2])
			|| !large_region<3>(&fewest[3]) || !large_region<4>(&fewest[4]))
	{
		return 0;
	}
	*value = fewest[0] * fewest[1] * fewest[2] * fewest[3] * fewest[4];
	return 1;
}
#endif

/* the closed part of a region that one robot can reach */
struct Area
{
	/* by tile and instruction: the tile after it, and the tiles before it */
	std::vector<std::array<int, 4>> next;
	std::vector<std::array<std::vector<int>, 4>> before;
	int start = 0, goal = 0;
};

static Area area_of(const std::vector<std::string> &region, const int row, const int column)
{
	const int width = (int) region[0].size();
	const int steps[4] = {-width, 1, width, -1};
	std::vector<int> id(region.size() * width, -1);
	std::vector<int> tiles{row * width + column};
	id[tiles[0]] = 0;
	for (size_t head = 0; head < tiles.size(); head++)
	{
		for (const int step : steps)
		{
			const int next = tiles[head] + step;
			if (region[next / width][next % width] != '#' && id[next] < 0)
			{
				id[next] = (int) tiles.size();
				tiles.push_back(next);
			}
		}
	}
	Area a;
	a.next.resize(tiles.size());
	a.before.resize(tiles.size());
	for (size_t tile = 0; tile < tiles.size(); tile++)
	{
		if (region[tiles[tile] / width][tiles[tile] % width] == 'S')
		{
			a.goal = (int) tile;
		}
		for (int d = 0; d < 4; d++)
		{
			const int next = tiles[tile] + steps[d];
			/* a robot that can not move stays */
			a.next[tile][d] = id[next] < 0 ? (int) tile : id[next];
			a.before[a.next[tile][d]][d].push_back((int) tile);
		}
	}
	return a;
}

/* fewest instructions from every pair of tiles of two areas to the two shelters, -1 for none */
static std::vector<int> pair_steps(const Area &a, const Area &b)
{
	const int width = (int) b.next.size();
	std::vector<int> left(a.next.size() * width, -1);
	std::vector<int> queue{a.goal * width + b.goal};
	left[queue[0]] = 0;
	for (size_t head = 0; head < queue.size(); head++)
	{
		const int state = queue[head];
		for (int d = 0; d < 4; d++)
		{
			for (const int x : a.before[state / width][d])
			{
				for (const int y : b.before[state % width][d])
				{
					if (left[x * width + y] < 0)
					{
						left[x * width + y] = left[state] + 1;
						queue.push_back(x * width + y);
					}
				}
			}
		}
	}
	return left;
}

/* a region of any form, in the way of the first version: the largest value of two robots alone
 * is the bound, and the search goes level by level with a limit that goes up */
static u64 region_generic(const std::vector<std::string> &region)
{
	std::vector<Area> areas;
	for (size_t row = 0; row < region.size(); row++)
	{
		for (size_t column = 0; column < region[row].size(); column++)
		{
			if (region[row][column] == '@')
			{
				areas.push_back(area_of(region, (int) row, (int) column));
			}
		}
	}
	const int robots = (int) areas.size();
	if (robots == 0)
	{
		return 0;
	}
	if (robots == 1)
	{
		areas.push_back(areas[0]);
	}
	std::vector<std::vector<int>> tables;
	std::vector<std::array<int, 2>> pairs;
	for (int i = 0; i < (int) areas.size(); i++)
	{
		for (int j = i + 1; j < (int) areas.size(); j++)
		{
			tables.push_back(pair_steps(areas[i], areas[j]));
			pairs.push_back({i, j});
		}
	}
	if (robots <= 2)
	{
		return (u64) tables[0][areas[0].start * (int) areas[1].next.size() + areas[1].start];
	}
	/* a state: the tiles of all robots, bits for each */
	int bits = 1;
	for (const Area &a : areas)
	{
		while ((1u << bits) < a.next.size())
		{
			bits++;
		}
	}
	if (robots * bits > 64)
	{
		const ssize_t written = write(2, "region too large\n", 17);
		(void) written;
		return 0;
	}
	const u64 mask = (1ULL << bits) - 1;
	const auto bound = [&](const u64 state)
	{
		int most = 0;
		for (size_t p = 0; p < pairs.size(); p++)
		{
			const int x = (int) (state >> (pairs[p][0] * bits) & mask);
			const int y = (int) (state >> (pairs[p][1] * bits) & mask);
			const int left = tables[p][x * (int) areas[pairs[p][1]].next.size() + y];
			most = std::max(most, left < 0 ? 1 << 30 : left);
		}
		return most;
	};
	u64 start = 0, goal = 0;
	for (int i = 0; i < robots; i++)
	{
		start |= (u64) areas[i].start << (i * bits);
		goal |= (u64) areas[i].goal << (i * bits);
	}
	if (start == goal)
	{
		return 0;
	}
	for (int limit = bound(start); limit < 1 << 30; limit++)
	{
		std::unordered_set<u64> seen{start};
		std::vector<u64> level{start}, after;
		/* with no state over the limit, a higher limit finds no more */
		bool cut = false;
		for (int depth = 1; depth <= limit && !level.empty(); depth++)
		{
			after.clear();
			for (const u64 state : level)
			{
				for (int d = 0; d < 4; d++)
				{
					u64 moved = 0;
					for (int i = 0; i < robots; i++)
					{
						moved |= (u64) areas[i].next[state >> (i * bits) & mask][d] << (i * bits);
					}
					if (moved == goal)
					{
						return (u64) depth;
					}
					const int left = bound(moved);
					if (left >= 1 << 30)
					{
						/* two of the robots have no schedule from here */
						continue;
					}
					if (depth + left > limit)
					{
						cut = true;
					}
					else if (seen.insert(moved).second)
					{
						after.push_back(moved);
					}
				}
			}
			level.swap(after);
		}
		if (!cut)
		{
			break;
		}
	}
	return 0;
}

/* any text: a '\r' is no tile, an empty line ends a region, and every region gets walls around it */
static __attribute__((noinline, cold)) u64 solve_generic(const u8 *const text, const size_t len)
{
	u64 product = 1;
	std::vector<std::string> lines;
	std::string line;
	for (size_t at = 0; at <= len + 1; at++)
	{
		const char c = at < len ? (char) text[at] : '\n';
		if (c == '\r')
		{
			continue;
		}
		if (c != '\n')
		{
			line += c;
			continue;
		}
		if (!line.empty())
		{
			lines.push_back(line);
			line.clear();
			continue;
		}
		if (!lines.empty())
		{
			size_t wide = 0;
			for (const std::string &row : lines)
			{
				wide = std::max(wide, row.size());
			}
			std::vector<std::string> region{std::string(wide + 2, '#')};
			for (const std::string &row : lines)
			{
				region.push_back('#' + row + std::string(wide + 1 - row.size(), '#'));
			}
			region.push_back(std::string(wide + 2, '#'));
			product *= region_generic(region);
			lines.clear();
		}
	}
	return product;
}

static KEEP u64 solve(const char *const text, const size_t len)
{
#if defined(__AVX2__) && defined(__BMI2__)
	u64 value;
	if (solve_fast((const u8 *) text, len, &value))
	{
		return value;
	}
#endif
	return solve_generic((const u8 *) text, len);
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
				"input.txt", "../input.txt", "../../input.txt", "2026/DAY10/input.txt"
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

static void print(const u64 value)
{
	char out[32] = "Part 2: ";
	char digit[24];
	u64 rest = value;
	size_t count = 0, size = 8;
	do
	{
		digit[count++] = (char) ('0' + rest % 10);
		rest /= 10;
	}
	while (rest);
	while (count)
	{
		out[size++] = digit[--count];
	}
	out[size++] = '\n';
	const ssize_t written = write(1, out, size);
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
				const double ns = bench_batch((size_t) length, 25, &checksum);
				if (ns < best_ns)
				{
					best_ns = ns;
				}
			}
		}
#if defined(__AVX2__)
	u64 best_tsc = ~0ULL;
	for (int i = 0; i < 400; i++)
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
	print(solve(g_text, (size_t) length));
	return 0;
}
