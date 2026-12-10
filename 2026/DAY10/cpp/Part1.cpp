/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 10 Part 1
 * product over the regions of the fewest instructions that bring every robot to a shelter
 *
 * Build:	g++ -O3 -march=native -fno-plt -o part1 Part1.cpp
 *				AVX2+BMI2 / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part1 path		argument that opens as a file is a PATH
 *			./part1 "<raw>"		any other argument is DATA
 *			./part1				input.txt, ../input.txt, ../../input.txt, 2026/DAY10/input.txt
 *
 * Intuition
 * Every robot is alone in a closed area with one shelter: the robots never meet, and a region
 * needs the sum of its ways. An area is a maze with one way between any two rooms, a tree. In
 * a tree the way from the robot to the shelter is what is left when the dead ends are taken
 * away again and again. So no search is necessary, and no distance: the rooms that are left
 * are counted, and a way of n rooms is 2 (n - 1) instructions. With the doors of the rooms as
 * bits, one operation on a row takes a room from every dead end of the row, and a sweep over
 * the rows takes a whole corridor that goes with the sweep. For the small regions that is all.
 * The large region has corridors of 150 rooms with many turns: the sweeps stop early there,
 * and walkers go through the corridors that are left, one byte of a table per step.
 *
 * Input structure (specific to my input)
 *   6,857 B, 94 line feeds, no line end at the end. 5 regions of 33 x 9, 73 x 7, 41 x 9,
 *   49 x 17 and 97 x 49 tiles, with an empty line between two regions
 *   a room is a tile at an odd row and an odd column: 16 x 4, 36 x 3, 20 x 4, 24 x 8 and
 *   48 x 24 rooms. The tile between two rooms is a wall or a door, all other tiles are walls
 *   the areas are side by side with no door between them: 4 of 4 x 4 rooms, 12 of 3 x 3, 5
 *   of 4 x 4, 3 of 8 x 8 and 2 of 24 x 24. The robot is in the first room of its area and
 *   the shelter is in the last room: 26 robots
 *   an area of n rooms has n - 1 doors and no ring: 420 doors in the small regions, 1,150 in
 *   the large region
 *   the ways have 64, 104, 64, 124 and 764 instructions
 *   8 sweeps leave only the ways in the small regions. After 12 sweeps the large region has
 *   625 doors: the two ways (382) and five branches with a dead end, 12 corridors of 1 to
 *   150 rooms
 *   my checkout has the text with CR LF (6,951 B): both forms take the fast path
 *
 *  1.	Length. The text has 6,763 tiles and 94 line ends: four lengths are possible, with LF
 *		or CR LF and with or without a line end at the end. Behind that test every row of
 *		every region is at a constant place, and every loop has a constant count. The reader
 *		is compiled two times, for the two line ends.
 *
 *  2.	Rows. A row of tiles is one, two or three loads of 32 bytes (the parts overlap, and
 *		the last part ends in front of the last wall), a compare with '#' and vpmovmskb. In a
 *		row of rooms pext with 0x5555... takes the walls to the west of the rooms, in a row
 *		between them pext with 0xAAAA... takes the walls to the south: one bit per room.
 *
 *  3.	Tests. No row has a test of its own. Sums go through the rows of all regions: the or
 *		of the rows of rooms and the and of the rows between them (both as compares with
 *		'#'), the and of the first and the last rows, the and of all tiles (a '#' and a '.'
 *		have the bit 0x20, and '@', 'S', LF and CR have not), and the or and the and of the
 *		four bytes at every line end. The row of the robots and the row of the shelters are
 *		compared with their letter, and the mask with a constant. One jump at the end says if
 *		the text has the form of my input. The tiles of a part are loaded two times through
 *		two pointers that the compiler cannot join: each use is one instruction with its
 *		load, and the tiles need no register.
 *
 *  4.	Lanes. The doors are 8 rows of 4 words of 64 bits. Lanes 0 to 2 are the three bands
 *		of 8 rows of the large region, with 48 rooms per row. Lane 3 has the four small
 *		regions: 0 and 2 from bit 0, one above the other, the two halves of region 1 from bit
 *		20, and region 3 from bit 38. So a sweep is 8 row operations of 256 bits for all five
 *		regions, and vpermq takes the last row of a band to the first row of the next band.
 *		The reader takes a row of each band in turn: the three words of a row of the lanes
 *		are stored one after the other.
 *
 *  5.	Doors. The text gives walls. One xor with a constant per row makes them doors to the
 *		east and to the south, and one and says if a door goes out of an area.
 *
 *  6.	Turn. A room keeps its doors when it has two or more, or when it is the room of a
 *		robot or a shelter, and a door stays when the rooms on its two sides keep their
 *		doors. The door to the row that the sweep comes from goes into the terms last:
 *		keep = first | (late & side), where first and side do not depend on that row. From
 *		row to row the chain is and, or, and: 3 cycles per row for the four lanes.
 *
 *  7.	Two turns. One row operation can make two turns: the second turn takes its doors
 *		along the row from the rooms that the first turn keeps, and not from the doors that
 *		it leaves. A group is four sweeps: down with two turns, up, up, and up with two
 *		turns. Two groups leave only the ways in the small regions of my input, and the loop
 *		goes on until that is so: every room that is left has two doors, and a robot or a
 *		shelter has one. popcnt counts the rooms.
 *
 *  8.	Rings. A ring of rooms passes that test, and a tree has none. Two groups of two more
 *		sweeps with no room held in the small regions take their ways away: a door that is
 *		left then is a ring. The large region is in the same registers, so its dead ends get
 *		these turns for nothing.
 *
 *  9.	Steps. For the large region the sweeps are not the way to the end: of 1,150 doors
 *		625 are left after 18 turns, and a corridor that goes against the sweep loses one
 *		room per sweep. A state is a room and the heading of a walker that comes into it. A
 *		table has one byte per state: the step to the next state, and 0 where the walker
 *		stays (the room is no way through). A row of rooms is 123 bytes, four lines for the
 *		headings S, W, E and N that start at 0, 30, 62 and 92. With these numbers the 12
 *		steps are all different, all odd, and all in the range of a byte.
 *
 * 10.	Table. The door bits of 32 rooms go to the bytes of one register: vpshufb, vpand and
 *		vpcmpeqb for each of the three door words, and the four doors of a room are added
 *		with doubling. vpshufb with 16 bytes per heading gives the steps of a line: 4 stores
 *		per row of rooms, and each line goes over the end of the line before it. The loop is
 *		unrolled over a band, with constant places: 444 cycles against 541.
 *
 * 11.	Walkers. A round of a walker is movsbq and add, about 6 cycles from state to state,
 *		and 8 walkers go at the same time: 16 instructions per round. Walkers 0 to 3 start at
 *		the robot and at the shelter of the two areas, walkers 4 to 7 at dead ends. A walker
 *		with no work goes round two states behind the table.
 *
 * 12.	Block. 8 rounds are one asm statement with the walkers in 8 registers. In C the
 *		compiler puts walkers on the stack at the end of every block, and the load from the
 *		stack is on their chain (903 ns against 868). It also makes vectors of the walkers
 *		when it can: 3,697 cycles for the walk against 1,581. The steps of the last round
 *		are anded. Every step is odd, so bit 0 of the sum says if a walker stays: one jump
 *		per block, taken in 7 of the 18 blocks of my input.
 *
 * 13.	Look. A walker from a dead end stays at a room with three doors or more, or at a
 *		robot or a shelter. The door behind it goes away. If the room has two doors now, it
 *		is a way through: two stores in the table, and a walker 0 to 3 that stays there goes
 *		on. If it has one door, it is a dead end, and the same walker goes on. In all other
 *		cases the walker takes the next dead end.
 *
 * 14.	Count. A block has no counter. A walker 0 to 3 keeps the round of its start. For the
 *		block where it stays, the look takes its 8 steps again from the state that the block
 *		before left: an odd byte is a step.
 *
 * 15.	Meeting. The two walkers of an area go to each other in one corridor, and a round has
 *		no test for the other walker. Once per block the walker from the robot leaves a mark:
 *		a 0 at the state that the other walker has when it takes the same step the other
 *		way. The other walker stays there, and the look finds the mark in the record of its
 *		block: the two counts are the way. The place of the mark comes from a table of 256
 *		bytes by the step, and the store is at the start of the next block: its address is
 *		old by then, and no load of a walker waits for it. As a store in C at the end of the
 *		block a mark was 11 cycles: 864 ns against 844.
 *
 * 16.	Order. The four walkers have five dead ends in my input, so one dead end waits. In
 *		the order of the rows it is the end of a branch of 29 rooms, and 18 blocks are
 *		enough. In the opposite order the one that waits has 101 rooms to go: 19 blocks,
 *		858 ns against 844.
 *
 * 17.	Measured and rejected:
 *		a block of 4 rounds: 35 blocks, 888 ns against 864
 *		the end of the block in C with the steps in variables: the compiler keeps the steps
 *		on the stack, 920 ns against 903
 *		nine walkers: 1,063 ns against 1,029
 *		the look one block later: 1,152 ns against 1,029
 *		the count in two halves of 4 steps: 905 ns against 903
 *		a mask of the walkers that stay, from 8 stores of a byte and one load of 8 bytes
 *		(the load waits for the stores): 888 ns against 844. From the carry of every step
 *		with shr and adc: 861 ns
 *		the walkers in their registers through the look: 840 ns against 830
 *		the lines of the table at 0, 32, 64 and 96 in rows of 128 bytes: 585 cycles against
 *		541 for the table
 *
 * 18.	The other forms of the text go to a function of their own: one breadth first search
 *		per robot on the tiles, as in the first version. A robot with no way to a shelter
 *		counts 0.
 *
 * 19.	Process floor: static aligned .bss storage, single short-terminated read(), write() out
 *
 * Measured on i7-7700K @ 4.20 GHz, Kaby Lake, GCC 16, steady state, i/o excluded:
 *   text to doors              :     613 tsc  (the stages are measured one by one)
 *   8 sweeps and the count     :     582 tsc
 *   4 sweeps for the rings     :     273 tsc
 *   table of the steps         :     442 tsc
 *   dead ends, first states    :     119 tsc
 *   18 blocks, 7 looks         :   1,291 tsc
 *   solve(input.txt)           :   3,445 tsc  ;; 0.83 us back to back  (CR LF: 3,450 tsc)
 *   after 2 ms of other work   :   5,490 tsc
 *   generic path               : 209,230 tsc  ;; 51.3 us, 62x
 *
 * NOTE: the fast path takes a text with the regions and the areas of my input, with a robot
 *       in the first room and a shelter in the last room of every area, with LF or CR LF,
 *       with or without a line end at the end. It needs AVX2 and BMI2, and the block of the
 *       walkers is x86-64 assembly. A text of another form, an area with a ring or with no
 *       way, and a large region that needs more than 1,536 rounds go to the generic path,
 *       which takes a '\r' out of the text and puts walls around every region. One ring
 *       stays on the fast path: in the large region, in a branch that starts at the room of
 *       a robot or a shelter. The walker from the other end has the whole way then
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

#define BUFFER_SIZE (1 << 16)
/* room in front of the text, so that a look behind stays in the buffer */
#define FRONT 64

#ifdef BENCH
#define KEEP __attribute__((noinline))
#else
#define KEEP
#endif
#define INLINE inline __attribute__((always_inline))

typedef int8_t i8;
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int64_t i64;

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
/* the doors to the west, as bits of the room: g_east one bit up */
static u64 g_west[8][4] __attribute__((aligned(64)));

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

/* rooms that keep their doors: the robots and the shelters. In bits[1] the small regions hold none.
 * west and south have the rooms of each row: the text gives wall bits, and these turn them into
 * door bits. between has the first room of each area: no door goes to the west of it */
struct Hold
{
	u64 bits[2][8][4];
	u64 between[8][4];
	u64 west[8][4], south[8][4];
};

static constexpr Hold held()
{
	Hold hold = {};
	for (int set = 0; set < 2; set++)
	{
		hold.bits[set][0][0] = letter_rooms(48, 24, false);
		hold.bits[set][7][2] = letter_rooms(48, 24, true);
	}
	u64 (*const small)[4] = hold.bits[0];
	small[0][LANE] = letter_rooms(16, 4, false) | (letter_rooms(36, 3, false) & low_bits(18)) << 20
			| letter_rooms(24, 8, false) << 38;
	small[2][LANE] = (letter_rooms(36, 3, true) & low_bits(18)) << 20;
	small[3][LANE] = letter_rooms(16, 4, true);
	small[4][LANE] = letter_rooms(20, 4, false) | (letter_rooms(36, 3, false) >> 18) << 20;
	small[6][LANE] = (letter_rooms(36, 3, true) >> 18) << 20;
	small[7][LANE] = letter_rooms(20, 4, true) | letter_rooms(24, 8, true) << 38;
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
/* the row above row 0 of a band is row 7 of the band before it */
#define FROM_ABOVE(v) _mm256_and_si256(_mm256_permute4x64_epi64(v, 0x90), _mm256_setr_epi64x(0, -1, -1, -1))
#define TO_ABOVE(v) _mm256_permute4x64_epi64(v, 0x39)

/* the value is in a register and the compiler knows nothing more about it */
#define HIDE(value) __asm__("" : "+x" (value))

/* which rooms of a row keep their doors: the rooms with two doors or more, and the held rooms.
 * `late` has the doors to the row that the sweep comes from: it goes last into the terms, and the
 * chain from row to row is three operations long. The empty statement keeps this order */
#define KEEP_ROOMS(keep, left, right, late, early, hold) \
	{ \
		const __m256i both = _mm256_or_si256(left, right); \
		__m256i first = _mm256_or_si256(_mm256_or_si256(hold, _mm256_and_si256(left, right)), \
				_mm256_and_si256(both, early)); \
		__m256i side = _mm256_or_si256(both, early); \
		HIDE(first); \
		HIDE(side); \
		keep = _mm256_or_si256(first, _mm256_and_si256(late, side)); \
	}

/* one turn of a row: a room with less than two doors, that is not held, loses its door */
#define TURN(late, early, right, hold) \
	{ \
		const __m256i left = _mm256_slli_epi64(right, 1); \
		__m256i keep; \
		KEEP_ROOMS(keep, left, right, late, early, hold) \
		right = _mm256_and_si256(_mm256_and_si256(right, keep), _mm256_srli_epi64(keep, 1)); \
		late = _mm256_and_si256(late, keep); \
		early = _mm256_and_si256(early, keep); \
	}

/* two turns of a row. The doors along the row of the second turn come from the rooms that the
 * first turn keeps, and not from the doors that it leaves: a shorter chain */
#define TURNS(late, early, right, hold) \
	{ \
		const __m256i left = _mm256_slli_epi64(right, 1); \
		__m256i keep; \
		KEEP_ROOMS(keep, left, right, late, early, hold) \
		const __m256i left2 = _mm256_and_si256(left, _mm256_slli_epi64(keep, 1)); \
		const __m256i right2 = _mm256_and_si256(right, _mm256_srli_epi64(keep, 1)); \
		KEEP_ROOMS(keep, left2, right2, late, early, hold) \
		right = _mm256_and_si256(_mm256_and_si256(right, keep), _mm256_srli_epi64(keep, 1)); \
		late = _mm256_and_si256(late, keep); \
		early = _mm256_and_si256(early, keep); \
	}

/* DOUBLE: one turn or two turns per row, from the first row of the bands to the last */
template <int DOUBLE>
static INLINE void sweep_down(const u64 (*const hold)[4])
{
	__m256i up = FROM_ABOVE(ROW(g_south[7]));
#pragma GCC unroll 8
	for (int t = 0; t < 8; t++)
	{
		__m256i down = ROW(g_south[t]), right = ROW(g_east[t]);
		const __m256i here = ROW(hold[t]);
		if (DOUBLE)
		{
			TURNS(up, down, right, here)
		}
		else
		{
			TURN(up, down, right, here)
		}
		PUT(g_east[t], right);
		if (t)
		{
			PUT(g_south[t - 1], up);
		}
		else
		{
			PUT(g_south[7], TO_ABOVE(up));
		}
		up = down;
	}
	PUT(g_south[7], up);
}

/* from the last row of the bands to the first */
template <int DOUBLE>
static INLINE void sweep_up(const u64 (*const hold)[4])
{
	__m256i down = ROW(g_south[7]);
#pragma GCC unroll 8
	for (int t = 7; t >= 0; t--)
	{
		__m256i up = t ? ROW(g_south[t - 1]) : FROM_ABOVE(ROW(g_south[7])), right = ROW(g_east[t]);
		const __m256i here = ROW(hold[t]);
		if (DOUBLE)
		{
			TURNS(down, up, right, here)
		}
		else
		{
			TURN(down, up, right, here)
		}
		PUT(g_east[t], right);
		PUT(g_south[t], down);
		if (!t)
		{
			PUT(g_south[7], TO_ABOVE(up));
		}
		down = up;
	}
}

/* the small regions after the sweeps: when every room that is left has two doors, and every robot
 * and shelter has one, the rooms are the ways (and rings, which the later sweeps find). The result
 * is 0 then, and sums has the instructions of the four regions */
static INLINE u64 small_ways(u64 *const sums)
{
	u64 bad = 0, up = 0, rooms[4] = {0, 0, 0, 0};
	for (int t = 0; t < 8; t++)
	{
		const u64 down = g_south[t][LANE], right = g_east[t][LANE], left = right << 1;
		const u64 hold = g_hold.bits[0][t][LANE];
		const u64 some = left | right | up | down;
		const u64 two = (left & right) | (up & down) | ((left | right) & (up | down));
		const u64 three = (left & right & (up | down)) | (up & down & (left | right));
		bad |= (some & ~hold & (~two | three)) | (hold & (two | ~some));
		rooms[t < 4 ? 0 : 2] += (u64) _mm_popcnt_u64(some & low_bits(20));
		rooms[1] += (u64) _mm_popcnt_u64(some >> 20 & low_bits(18));
		rooms[3] += (u64) _mm_popcnt_u64(some >> 38);
		up = down;
	}
	/* a way of n rooms is 2 * (n - 1) tiles long */
	sums[0] = 2 * (rooms[0] - 4);
	sums[1] = 2 * (rooms[1] - 12);
	sums[2] = 2 * (rooms[2] - 5);
	sums[3] = 2 * (rooms[3] - 3);
	return bad;
}

static INLINE u64 small_doors(void)
{
	u64 doors = 0;
	for (int t = 0; t < 8; t++)
	{
		doors |= g_east[t][LANE] | g_south[t][LANE];
	}
	return doors;
}

/* region 4 after the sweeps: walkers on a table of steps. A state is a room and the heading of the
 * walker that comes into it, and the table has the step to the next state: one byte, 0 where the
 * walker stays. The states of a row of rooms are 4 lines, one per heading, in the order S, W, E, N.
 * The lines start at 0, 30, 62 and 92 and a row is 123 bytes: with these numbers every step is in
 * the range of a byte, and every step is odd */
#define STRIDE 123
#define GROUND 48
static i8 g_step_room[64 + GROUND * STRIDE + 128] __attribute__((aligned(64)));
#define g_step (g_step_room + 64)
/* the doors of a room: bit 0 N, bit 1 E, bit 2 S, bit 3 W */
static u8 g_door[GROUND][32] __attribute__((aligned(64)));
/* the rooms with one door, without the robots and the shelters: the dead ends */
static u64 g_one[8][4] __attribute__((aligned(64)));

static constexpr int PLANE[4] = {3, 2, 0, 1};
static constexpr int HEADING[4] = {2, 3, 1, 0};
static constexpr int LINE_AT[4] = {0, 30, 62, 92};
static constexpr int ROW_STEP[4] = {-1, 0, 1, 0};
static constexpr int COLUMN_STEP[4] = {0, 1, 0, -1};

struct Steps
{
	/* [plane][doors]: the step of a walker in a room with two doors, twice for the two halves */
	i8 through[4][32];
	/* [heading][door]: from a state to the state in the next room through the door */
	i8 stride[4][4];
	/* [state % STRIDE]: plane * 32 + column */
	u8 where[128];
	/* [step + 128]: from the state behind a step to the state of a walker that takes the same step
	 * the other way. The 12 steps are all different, and 0 for no step */
	i8 back[256];
};

static constexpr Steps steps()
{
	Steps table = {};
	for (int heading = 0; heading < 4; heading++)
	{
		for (int door = 0; door < 4; door++)
		{
			table.stride[heading][door] = (i8) (STRIDE * ROW_STEP[door] + COLUMN_STEP[door]
					+ LINE_AT[PLANE[door]] - LINE_AT[PLANE[heading]]);
			if (door != (heading ^ 2))
			{
				table.back[128 + table.stride[heading][door]] = (i8) (-STRIDE * ROW_STEP[door]
						- COLUMN_STEP[door] + LINE_AT[PLANE[door ^ 2]] - LINE_AT[PLANE[door]]);
			}
		}
	}
	for (int plane = 0; plane < 4; plane++)
	{
		const int heading = HEADING[plane], behind = 1 << (heading ^ 2);
		for (int doors = 0; doors < 16; doors++)
		{
			i8 step = 0;
			for (int door = 0; door < 4; door++)
			{
				if ((doors & behind) && (doors ^ behind) == 1 << door)
				{
					step = table.stride[heading][door];
				}
			}
			table.through[plane][doors] = table.through[plane][doors + 16] = step;
		}
		for (int at = LINE_AT[plane]; at < (plane < 3 ? LINE_AT[plane + 1] : STRIDE); at++)
		{
			table.where[at] = (u8) (plane * 32 + at - LINE_AT[plane]);
		}
	}
	return table;
}

alignas(64) static constexpr Steps g_steps = steps();

/* the state of a walker that comes into the next room through a door of the room (ground, column) */
static INLINE i8 *next_room(const int ground, const int column, const int door)
{
	return g_step + STRIDE * (ground + ROW_STEP[door]) + LINE_AT[PLANE[door]] + column + COLUMN_STEP[door];
}

/* makes the tables of region 4 from the door bits */
static INLINE void big_states(void)
{
	const __m256i spread = _mm256_setr_epi8(0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1,
			2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3);
	const __m256i bit = _mm256_set1_epi64x((long long) 0x8040201008040201ULL);
#define DOORS(bits) _mm256_cmpeq_epi8(_mm256_and_si256(_mm256_shuffle_epi8( \
			_mm256_broadcastd_epi32(_mm_loadu_si32(bits)), spread), bit), bit)
	__m256i up = FROM_ABOVE(ROW(g_south[7]));
	for (int t = 0; t < 8; t++)
	{
		const __m256i down = ROW(g_south[t]), right = ROW(g_east[t]), left = _mm256_slli_epi64(right, 1);
		PUT(g_west[t], left);
		/* one door: one of a pair, and none of the other pair */
		PUT(g_one[t], _mm256_andnot_si256(
				_mm256_or_si256(ROW(g_hold.bits[1][t]),
						_mm256_or_si256(_mm256_and_si256(up, down), _mm256_and_si256(left, right))),
				_mm256_xor_si256(_mm256_xor_si256(up, down), _mm256_xor_si256(left, right))));
		up = down;
	}
	for (int area = 0; area < 2; area++)
	{
		__m256i north = _mm256_setzero_si256();
		u8 *door = g_door[24 * area];
		i8 *line = g_step + STRIDE * 24 * area;
		for (int band = 0; band < 3; band++)
		{
			const u8 *const south_at = (const u8 *) &g_south[0][band] + 3 * area;
			const u8 *const east_at = (const u8 *) &g_east[0][band] + 3 * area;
			const u8 *const west_at = (const u8 *) &g_west[0][band] + 3 * area;
			/* 8 rows in a line: no counting, and the doors to the north stay where they are */
#pragma GCC unroll 8
			for (int t = 0; t < 8; t++)
			{
				const __m256i south = DOORS(south_at + 32 * t);
				const __m256i east = DOORS(east_at + 32 * t);
				const __m256i west = DOORS(west_at + 32 * t);
				/* a door is -1: 8 W + 4 S + 2 E + N by doubling, and no constants */
				__m256i doors = _mm256_add_epi8(_mm256_add_epi8(west, west), south);
				doors = _mm256_add_epi8(_mm256_add_epi8(doors, doors), east);
				doors = _mm256_abs_epi8(_mm256_add_epi8(_mm256_add_epi8(doors, doors), north));
				north = south;
				PUT(door + 32 * t, doors);
				/* each line goes over the end of the line before it, so the order counts */
				for (int plane = 0; plane < 4; plane++)
				{
					_mm256_storeu_si256((__m256i *) (line + STRIDE * t + LINE_AT[plane]),
							_mm256_shuffle_epi8(ROW(g_steps.through[plane]), doors));
				}
			}
			door += 8 * 32;
			line += 8 * STRIDE;
		}
		/* the robot and the shelter: a walker that comes in stays */
		for (int plane = 0; plane < 4; plane++)
		{
			g_step[STRIDE * 24 * area + LINE_AT[plane]] = 0;
			g_step[STRIDE * (24 * area + 23) + LINE_AT[plane] + 23] = 0;
		}
	}
#undef DOORS
}

/* rounds between two looks at the walkers, and the most blocks before the text goes the long way */
#define BLOCK 8
#define BLOCKS (1536 / BLOCK)
/* the most dead ends that the sweeps can leave */
#define ENDS_MOST 64
/* where a walker with no work goes round: two states behind the table, +1 and -1 */
#define IDLE (g_step + GROUND * STRIDE + 40)
/* one round with no assembly: OWN keeps the walkers apart, the compiler makes no vector of them */
#define STEP(w) \
	{ \
		w += *w; \
		OWN(w); \
	}

/* the room of a state, as ground * 32 + column, and its plane */
static INLINE int state_room(const i8 *const at, int *const plane)
{
	/* state / STRIDE with one multiplication: the state is less than 2 ^ 15 */
	const u32 state = (u32) (at - g_step), ground = state * ((1U << 22) / STRIDE + 1) >> 22;
	const u32 where = g_steps.where[state - STRIDE * ground];
	*plane = (int) (where >> 5);
	return (int) (ground * 32 + (where & 31));
}

/* one round of a walker, and the round at the end of a block: the steps of all walkers go into
 * one word. Every step is odd, and a walker that stays has a 0 under it */
#define WALK(w) "movsbq (%[" #w "]), %[step]\n\taddq %[step], %[" #w "]\n\t"
#define LAST(w) WALK(w) "andq %[step], %[all]\n\t"
#define ROUND WALK(w0) WALK(w1) WALK(w2) WALK(w3) WALK(w4) WALK(w5) WALK(w6) WALK(w7)
/* the round where walkers 0 and 2 make the marks of the next block: the walker from the shelter
 * stays where it takes the step of this round the other way. The mark is a store at the start of
 * the next block: its place is not new there, and no load waits for it */
#define MARK(w, at) \
	"movsbq 128(%[back],%[step]), %[all]\n\taddq %[" #w "], %[all]\n\tmovq %[all], " #at "(%[now])\n\t"
#define ROUND_MARKS \
	WALK(w0) MARK(w0, 32) WALK(w1) WALK(w2) MARK(w2, 40) WALK(w3) WALK(w4) WALK(w5) WALK(w6) WALK(w7)
/* the mark of a walker with no work, behind the table */
#define NO_MARK (IDLE - 32)

/* what a block of rounds leaves for the look at the walkers */
struct Block
{
	/* walkers 0..3 behind the first round of the next block, for the count of their steps: a walker
	 * that goes has clock + 1 - zero steps there */
	const i8 *at[4];
	/* the two marks that the block makes, from the round before its last round */
	const i8 *mark[2];
	/* zero of walkers 0..3 in the block */
	int zero[4];
};

/* the ways of region 4. Walkers 0..3 go from the robot and from the shelter of the two areas,
 * walkers 4..7 go from dead ends and take the rooms behind them out of the maze. The result is 0
 * when the walkers do not come to an end: a maze with a ring, or with no way */
static INLINE int big_ways(u64 *const sum)
{
	big_states();
	i8 *ends[ENDS_MOST];
	int waiting = 0;
	/* the words of g_one with a dead end, 4 bits per row */
	u32 some = 0;
	for (int t = 0; t < 8; t++)
	{
		const __m256i none = _mm256_cmpeq_epi64(ROW(g_one[t]), _mm256_setzero_si256());
		some |= (u32) _mm256_movemask_pd(_mm256_castsi256_pd(none)) << (4 * t);
	}
	for (some = ~some & 0x77777777; some; some &= some - 1)
	{
		const int word = __builtin_ctz(some), t = word >> 2, band = word & 3;
		for (u64 one = g_one[t][band]; one; one &= one - 1)
		{
			const int bit = __builtin_ctzll(one), ground = bit < 24 ? 8 * band + t : 24 + 8 * band + t;
			const int column = bit < 24 ? bit : bit - 24;
			if (waiting == ENDS_MOST || bit >= 48)
			{
				return 0;
			}
			ends[waiting++] = next_room(ground, column, __builtin_ctz(g_door[ground][column]));
		}
	}
	IDLE[0] = 1;
	IDLE[1] = -1;
	const i8 *walker[8] = {IDLE, IDLE, IDLE, IDLE, IDLE, IDLE, IDLE, IDLE};
	/* walkers 0..3: clock - zero is the number of steps from their room. For one that stays:
	 * the state (0: none), its room, and the number of steps */
	int zero[4] = {0, 0, 0, 0}, room[4] = {0, 0, 0, 0}, kept[4] = {0, 0, 0, 0};
	const i8 *stay[4] = {0, 0, 0, 0};
	int length[2] = {0, 0}, started = 0, found = 0, ways = 0;
	for (int who = 0; who < 4; who++)
	{
		const int ground = 24 * (who >> 1) + 23 * (who & 1), column = 23 * (who & 1);
		const u32 doors = g_door[ground][column];
		if (!doors)
		{
			return 0;
		}
		if (!(doors & (doors - 1)))
		{
			walker[who] = next_room(ground, column, __builtin_ctz(doors));
			zero[who] = -1;
			started |= 1 << who;
		}
	}
	/* the dead ends go to the walkers in the order of the rows */
	int taken = 0;
	for (int slot = 4; slot < 8 && taken < waiting; slot++)
	{
		walker[slot] = ends[taken++];
	}
	const i8 *w0 = walker[0], *w1 = walker[1], *w2 = walker[2], *w3 = walker[3];
	const i8 *w4 = walker[4], *w5 = walker[5], *w6 = walker[6], *w7 = walker[7];
	/* the first round */
	for (int who = 0; who < 4; who++)
	{
		zero[who] += !*walker[who];
	}
	STEP(w0)
	STEP(w1)
	STEP(w2)
	STEP(w3)
	STEP(w4)
	STEP(w5)
	STEP(w6)
	STEP(w7)
	Block blocks[BLOCKS + 1];
	blocks[0].at[0] = w0;
	blocks[0].at[1] = w1;
	blocks[0].at[2] = w2;
	blocks[0].at[3] = w3;
	blocks[0].mark[0] = blocks[0].mark[1] = NO_MARK;
	for (Block *now = blocks + 1; now <= blocks + BLOCKS; now++)
	{
		now->zero[0] = zero[0];
		now->zero[2] = zero[2];
		/* the marks of the block before, the other rounds of the block and the first round of the
		 * next block. Only the walkers are in registers here, and no walker waits for a value from
		 * the stack */
		i64 step, all;
		__asm__("movq -32(%[now]), %[step]\n\tmovq -24(%[now]), %[all]\n\t"
				"movb $0, (%[step])\n\tmovb $0, (%[all])\n\t"
				ROUND ROUND ROUND ROUND ROUND ROUND_MARKS ROUND
				"movsbq (%[w0]), %[all]\n\taddq %[all], %[w0]\n\t"
				LAST(w1) LAST(w2) LAST(w3) LAST(w4) LAST(w5) LAST(w6) LAST(w7)
				"movq %[w0], (%[now])\n\tmovq %[w1], 8(%[now])\n\t"
				"movq %[w2], 16(%[now])\n\tmovq %[w3], 24(%[now])"
				: [w0] "+r" (w0), [w1] "+r" (w1), [w2] "+r" (w2), [w3] "+r" (w3), [w4] "+r" (w4),
				  [w5] "+r" (w5), [w6] "+r" (w6), [w7] "+r" (w7), [step] "=&r" (step), [all] "=&r" (all)
				: [now] "r" (now), [back] "r" (g_steps.back)
				: "cc", "memory");
		if (__builtin_expect(!(all & 1), 0))
		{
			/* the rounds that all walkers have behind them, without the round of this look */
			const int clock = BLOCK * (int) (now - blocks);
			walker[0] = w0;
			walker[1] = w1;
			walker[2] = w2;
			walker[3] = w3;
			walker[4] = w4;
			walker[5] = w5;
			walker[6] = w6;
			walker[7] = w7;
			/* a walker with a new place takes the step of this round there. For walkers 0..3 the
			 * place behind the step starts the next count, and a step of 0 is not a step */
#define GO(slot, to) \
			{ \
				const i8 *const place = to; \
				const int first = *place; \
				walker[slot] = place + first; \
				if ((slot) < 4) \
				{ \
					now->at[slot] = place + first; \
					zero[slot] += !first; \
				} \
			}
			for (int who = 0; who < 4; who++)
			{
				const i8 *const at = walker[who];
				if (*at)
				{
					continue;
				}
				/* it came to a room where it stays: count the steps of this block again, and the
				 * step of the round that all walkers have behind them here */
				int steps = 0;
				const i8 *p = now[-1].at[who];
#pragma GCC unroll 16
				for (int k = 0; k < BLOCK; k++)
				{
					const int step = *p;
					steps += step & 1;
					p += step;
				}
				const int moves = clock - BLOCK + 1 - zero[who] + steps;
				const int area = who >> 1, other = 23 * (~who & 1);
				int plane;
				const int here = state_room(at, &plane);
				walker[who] = IDLE;
				if (here == (24 * area + other) * 32 + other)
				{
					/* the room of the other walker: the way is complete */
					length[area] = moves;
					continue;
				}
				if (who & 1)
				{
					/* a state that the other walker closed: the two have the two halves of the way */
					for (const Block *b = now - 1; b > blocks; b--)
					{
						if (b->mark[area] == at)
						{
							/* the walker from the robot had one round less than the block there */
							length[area] = BLOCK * (int) (b - blocks) - 1 - b->zero[2 * area] + moves - 1;
							break;
						}
					}
				}
				stay[who] = at;
				room[who] = here;
				kept[who] = moves;
			}
			for (int slot = 4; slot < 8; slot++)
			{
				i8 *const at = (i8 *) walker[slot];
				if (*at)
				{
					continue;
				}
				/* the walker came to a room that is no way through: the door behind it is gone. The
				 * other states of the room and of the rooms next to it are a step of the table away */
				int plane;
				const int here = state_room(at, &plane), ground = here >> 5, column = here & 31;
				const int heading = HEADING[plane];
				const u32 doors = g_door[ground][column] & ~(1U << (heading ^ 2));
				g_door[ground][column] = (u8) doors;
				const int one = doors && !(doors & (doors - 1));
				const int row = ground >= 24 ? ground - 24 : ground;
				if ((row == 0 && column == 0) || (row == 23 && column == 23))
				{
					const int who = 2 * (ground >= 24) + (row == 23);
					if (!doors)
					{
						return 0;
					}
					if (one && !(started >> who & 1))
					{
						zero[who] = clock - 1;
						started |= 1 << who;
						GO(who, at + g_steps.stride[heading][__builtin_ctz(doors)])
					}
				}
				else if (one)
				{
					/* a dead end now: the walker goes on */
					GO(slot, at + g_steps.stride[heading][__builtin_ctz(doors)])
					continue;
				}
				else if (__builtin_popcount(doors) == 2)
				{
					/* a way through now */
					const int first = __builtin_ctz(doors), second = __builtin_ctz(doors & (doors - 1));
					i8 *const line = at - LINE_AT[plane];
					line[LINE_AT[PLANE[first ^ 2]]] = g_steps.stride[first ^ 2][second];
					line[LINE_AT[PLANE[second ^ 2]]] = g_steps.stride[second ^ 2][first];
					/* the walkers that stay here go on; two of one area have the whole way */
					for (int area = 0; area < 2; area++)
					{
						const int a = 2 * area, b = a + 1;
						const int first_here = stay[a] && room[a] == here, second_here = stay[b] && room[b] == here;
						if (first_here && second_here)
						{
							length[area] = kept[a] + kept[b];
						}
						else if (first_here || second_here)
						{
							const int who = first_here ? a : b;
							if (now->mark[area] == stay[who])
							{
								/* no mark where the walker did not go: the state is a way now */
								now->mark[area] = NO_MARK;
							}
							zero[who] = clock - kept[who];
							GO(who, stay[who])
							stay[who] = 0;
						}
					}
				}
				if (taken < waiting)
				{
					GO(slot, ends[taken++])
				}
				else
				{
					walker[slot] = IDLE;
				}
			}
			if (length[0] + length[1] != ways)
			{
				/* an area has its way: its walkers have no more work */
				ways = length[0] + length[1];
				for (int area = 0; area < 2; area++)
				{
					if (length[area] && !(found >> area & 1))
					{
						found |= 1 << area;
						walker[2 * area] = walker[2 * area + 1] = IDLE;
						stay[2 * area] = stay[2 * area + 1] = 0;
					}
				}
				if (found == 3)
				{
					*sum = 2 * (u64) ways;
					return 1;
				}
			}
#undef GO
			w0 = walker[0];
			w1 = walker[1];
			w2 = walker[2];
			w3 = walker[3];
			w4 = walker[4];
			w5 = walker[5];
			w6 = walker[6];
			w7 = walker[7];
		}
	}
	return 0;
}

/* pairs of sweeps more than my input needs, before the text goes the long way */
#define SWEEPS_MOST 48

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
	u64 sums[REGIONS];
	for (int group = 0;; group++)
	{
		sweep_down<1>(g_hold.bits[0]);
		sweep_up<0>(g_hold.bits[0]);
		sweep_up<0>(g_hold.bits[0]);
		sweep_up<1>(g_hold.bits[0]);
		if (group && !small_ways(sums))
		{
			break;
		}
		if (group == SWEEPS_MOST)
		{
			return 0;
		}
	}
	/* no room of the small regions is held now: the ways go, a ring stays */
	for (int group = 0;; group++)
	{
		sweep_down<0>(g_hold.bits[1]);
		sweep_up<1>(g_hold.bits[1]);
		if (group && !small_doors())
		{
			break;
		}
		if (group == SWEEPS_MOST)
		{
			return 0;
		}
	}
	if (!big_ways(&sums[4]))
	{
		return 0;
	}
	*value = sums[0] * sums[1] * sums[2] * sums[3] * sums[4];
	return 1;
}
#endif

#define GRID (4 * BUFFER_SIZE)
static u8 g_grid[GRID] __attribute__((aligned(64)));
static u32 g_seen[GRID] __attribute__((aligned(64)));
static u32 g_queue[GRID] __attribute__((aligned(64)));
static u32 g_stamp;

/* tiles of the line at *at, a '\r' is no tile; *at goes to the next line */
static size_t line_tiles(const u8 *const text, const size_t len, size_t *const at)
{
	size_t tiles = 0, scan = *at;
	while (scan < len && text[scan] != '\n')
	{
		tiles += text[scan++] != '\r';
	}
	*at = scan + (scan < len);
	return tiles;
}

/* any text, in the way of the first version: one breadth first search per robot */
static __attribute__((noinline, cold)) u64 solve_generic(const u8 *const text, const size_t len)
{
	u64 product = 1;
	size_t at = 0;
	while (at < len)
	{
		const size_t first = at;
		size_t rows = 0, wide = 0;
		while (at < len)
		{
			const size_t tiles = line_tiles(text, len, &at);
			if (!tiles)
			{
				break;
			}
			rows++;
			wide = tiles > wide ? tiles : wide;
		}
		if (!rows)
		{
			continue;
		}
		const size_t stride = wide + 2;
		u64 sum = 0;
		if ((rows + 2) * stride <= GRID)
		{
			/* the region with a wall around it */
			memset(g_grid, '#', (rows + 2) * stride);
			size_t scan = first;
			for (size_t row = 1; row <= rows; row++)
			{
				u8 *tile = g_grid + row * stride + 1;
				for (; scan < len && text[scan] != '\n'; scan++)
				{
					if (text[scan] != '\r')
					{
						*tile++ = text[scan];
					}
				}
				scan++;
			}
			const long step[4] = {-(long) stride, 1, (long) stride, -1};
			for (size_t robot = stride; robot < (rows + 1) * stride; robot++)
			{
				if (g_grid[robot] != '@')
				{
					continue;
				}
				const u32 stamp = ++g_stamp;
				size_t head = 0, tail = 1;
				u64 steps = 0;
				int found = 0;
				g_queue[0] = (u32) robot;
				g_seen[robot] = stamp;
				while (head < tail && !found)
				{
					for (const size_t level = tail; head < level; head++)
					{
						const u32 tile = g_queue[head];
						if (g_grid[tile] == 'S')
						{
							found = 1;
							break;
						}
						for (int k = 0; k < 4; k++)
						{
							const u32 next = (u32) ((long) tile + step[k]);
							if (g_grid[next] != '#' && g_seen[next] != stamp)
							{
								g_seen[next] = stamp;
								g_queue[tail++] = next;
							}
						}
					}
					steps += !found;
				}
				sum += found ? steps : 0;
			}
		}
		product *= sum;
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
	char out[32] = "Part 1: ";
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
				const double ns = bench_batch((size_t) length, 2000, &checksum);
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
