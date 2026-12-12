/*
 * 	Copyright (C) 2026  Hugo N <hugo.n@linux.com>
 *
 * 	This program is free software: you can redistribute it and/or modify
 * 	it under the terms of the GNU General Public License as published by
 * 	the Free Software Foundation, either version 3 of the License, or
 * 	(at your option) any later version.
 *
 * 	This program is distributed in the hope that it will be useful,
 * 	but WITHOUT ANY WARRANTY; without even the implied warranty of
 * 	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * 	GNU General Public License for more details.
 *
 * 	You should have received a copy of the GNU General Public License
 * 	along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 */

// Day 12: Unfathomable Workshop  Part 1
// fewest steps from the west side to the east side of a map of 19^10 x 19^10 places
//
// Input structure (measured on input.txt)
//   36 room types: a title, a 19 x 19 grid of room names (the template) and a 19 x 19
//   map of '#' and '.': 774 B per room with LF, 817 B with CR LF, 27,861 B in all
//   map: 9 x 9 open cells, 8 x 8 posts between them, a door in the middle of each
//     outer wall. Only the 144 places between two posts, or a post and the outer
//     wall, change. Every post is joined to the outer wall: no loop, one path
//   joined doors per room: none 3, two 18 (each of the 6 pairs 3 times), three 12,
//     four 3 -> 72 states (room, pair of joined doors), 27 to 43 steps + 1 each
//   template: a joined door of a tile faces a joined door (18,224 times), a room with
//     no joined doors (3,791, each of them once) or, in the middle of an outer row
//     or column, the outside (144). The 9,205 tiles with joined doors and their 9,112
//     joins are a forest of 93 trees, and a template joins the same doors as the map
//     of its room -> one path of tiles for each state, 27 to 39 tiles, 2,178 in all;
//     the first room 'T' from west to east: 39
//
// 1. Sums, no search
//   Let u_k[s] be the steps + 1 between the doors of state s when its room is expanded
//   k times (+ 1 for the step into the next room). The path through a room one level up
//   is the path of tiles in its template, so
//       u_k[s] = sum of u_(k-1)[t] over the tiles t on the path of s
//   and the result is u_9[('T', west-east)] - 1. The 904,690,662,860,112 steps are 72
//   lists of states, 7 levels of sums for all states, level 8 for the 39 tiles of the
//   first room and level 9 for their sum.
//
// 2. Mundane rooms on boards of posts
//   A bit per post: one 64-bit load of a map row and one PEXT (Long.compress) give the
//   walls of 4 posts, 34 loads give the boards "wall to the next post" for both axes
//   and the walls to the outer wall.
//   The doors cut the outer wall into 4 arcs. 4 boards hold the posts joined to each
//   arc; they spread along the walls with shifts until every post has an arc (4 to 13
//   rounds, 7.2 on average). Two doors are joined when the walls on one side of them
//   touch no wall of the other side: one more spread of 3 boards and 6 tests give the
//   joined pairs, a 64-entry table gives the set of doors (or "two groups": generic).
//   A path between two doors runs between the walls of its two sides. It passes every
//   place with no wall between a post of one side and a post or outer wall of the other
//   side, 2 steps each: u_0 = 2 * (4 popcounts) + 3. No search inside a room.
//   Measured (36 rooms, C2 / Graal): multiply and shift in place of PEXT and a spread
//   per pair (6) 3.80 / 4.02 us against 3.18 / 3.49. On that older form (3.82 / 3.98):
//   8 fixed rounds 4.04 / 3.75, 2 rounds per test 3.87 / 3.70, masks shifted before
//   the loop 3.76 / 3.83: no clear gain on both JITs, rejected.
//
// 3. Paths of tiles by 51 wall walks
//   A walker with its left hand on the wall goes from a door to the next joined door
//   of its room and comes back out of every dead end. Each tile keeps the place where
//   the walker went when it left the tile the last time (the mark). From the first
//   door the marks give the path with no dead ends.
//   A walker is one 64-bit state: place in the bits 0..15, heading in the bits 61..63.
//   A step loads the name under the walker, loads the rule [name << 3 | heading] (the
//   move and the turn as one number), adds it to the state and stores the low 16 bits
//   as the mark. A byte that is no name has the rule "set bit 63": the walker stops
//   one step out of the grid with no bounds test, and a walk that ends at a wrong
//   place shows there. A room with joined doors has the same rule for its other
//   doors: one mark per tile is only enough when no walker comes in through them
//   (none of the 22,159 joined doors of the input faces such a door).
//   The two loads of a step depend on the step before, so 7 walks run in turns, 2 steps
//   each, every walk in its own copy of its grid; a lane takes the next walk when its
//   walker stops. The 51 walks have 10,943 steps (3,120 of them are the 1,560 visits
//   of rooms with no joined doors): 2.9 cycles a step.
//   The read-out follows the marks for 3 paths at a time; a table gives the state of a
//   tile from its name, the heading in and the heading out. A room with 3 or 4 joined
//   doors has 2 or 3 walks; the lists of its other pairs come from two lists that meet
//   at a door, with no tile of the part they share (21 joins).
//   Measured and rejected (the walks alone, C2 / Graal in us; this form 7.13 / 7.20):
//   6 lanes 7.26 / 8.38, 8 lanes 7.83 / 7.82; 1-byte marks with the heading (a shift
//   more per step) 8.04 / 8.89, and on that form: a 32-bit state 8.89 / 7.83, a last
//   phase that passes idle lanes 8.59 / 8.67. Helper methods for the step and for the
//   next walk: + 0.2 us or more on the run. Read-out with 2, 4, 5 lanes: 2.63 / 2.16,
//   2.23 / 2.20, 2.50 / 2.37 against 2.09 / 2.09. Not built, by count: a second walker
//   with its right hand on the wall, the first to arrive wins (8,152 steps for the
//   rooms with two doors against 4,268); the walk on the input bytes (a bounds test
//   per step, the marks of all walks of a room in one place).
//
// 4. Lists and levels
//   A list is the states of a path as bytes, zero after the end, 128 B per state. A
//   level is 72 sums of table loads: one 16-bit load gives two entries, 16 of them in
//   4 chains of adds cover 32 entries with no loop and no test (entry 0 adds 0). The
//   14 lists with more entries have one more word, done after.
//   Measured (one level, C2 / Graal in ns): this form 557 / 730; the two tables as
//   constants 643 / 740; a byte load per entry 602 / 878; a word and 8 shifts 700 /
//   766; a loop over the words 854 / 918; 8 chains 691 / 743.
//
// Contract (all hold for input.txt): 36 rooms of 19 x 19 in the layout of the puzzle,
// names from '0' up; a map has open cells, a wall on every post and on the outer wall,
// one door in the middle of each side, and joins one group of doors; the tiles of a
// template are a forest, its only joined doors to the outside are the 4 in the middle,
// and it joins the same doors as the map of its room; a path has less than 56 tiles.
// An O(1) gate (size, first and last title, LF or CR LF) routes the README example
// (4 rooms of 5 x 5) and every other layout to the generic solver: Dijkstra over
// (tile, door) per level, as in the first version. The fast path also leaves when a
// post has no arc, a room joins two groups, a walker comes into a room through a door
// that the room does not join or does not stop one step out of its door, a path is
// too long or two lists do not meet. These are sanity checks, not a validator: the
// fast path uses the 144 wall places of a map and the tiles that the walkers pass. A
// wall on a cell, an open post, a closed door, a loop of tiles or a joined door to
// the outside on a tile that no walker passes are not seen.
// run() keeps its tables in static arrays (256 KiB): it is not re-entrant.
//
// measured on i7-7700K @ 4.43 GHz, steady state, run(byte[]) per call, I/O excluded
//                                   original     this       speed-up
//   C2    (OpenJDK 25)              29.2 ms      19.1 us    1530x
//   Graal (GraalVM CE 25.0.2)       25.2 ms      20.6 us    1220x
// with timers (C2, mean of all calls, 20.5 us): rooms 3.9, copies of the grids 0.7,
//   walks 8.0, read-out 2.4, joins 0.6, words past 32 entries 0.1, levels 4.8
//   (original: the first version, breadth first search per room and Dijkstra over
//   (tile, door) for each of the 9 levels)
//
// TC: O(R * N^2 + W + K * L) , O(1) SC; R = 36 rooms, N = 19, W = 10,994 walk steps,
//   L = 2,178 list entries, K = 9 levels (7 of them for all states)

private static final VarHandle LONGS = MethodHandles.byteArrayViewVarHandle(long[].class, ByteOrder.LITTLE_ENDIAN);
private static final VarHandle CHARS = MethodHandles.byteArrayViewVarHandle(char[].class, ByteOrder.LITTLE_ENDIAN);
private static final long ROOM = 0x22206D6F6F52L; // "Room \""
private static final long POST = 0x0001000100010001L; // bit 0 of the bytes 0, 2, 4, 6
private static final long CELL = 0x0100010001000100L; // bit 0 of the bytes 1, 3, 5, 7
private static final long ONES = 0x0101010101010101L;
private static final long LOW7 = 0x7F7F7F7F7F7F7F7FL;
private static final long HIGH = 0x8080808080808080L;
private static final long ROWS = 0xFF000000000000FFL; // the posts next to the north and south wall
private static final long COLS = 0x8181818181818181L; // the posts next to the west and east wall
private static final long STOP = 1L << 63; // a walker with this bit has left its grid
private static final long INF = Long.MAX_VALUE >> 2;
private static final int ROOMS = 36;
private static final int PARK = 1; // the place of a lane with no walk: the rule of its name changes nothing
private static final int REST = 4; // the place of a read-out lane with no list: its mark is the place itself
private static final int CAP = 56; // a list has less entries than this
private static final int[] DR = {-1, 0, 1, 0};
private static final int[] DC = {0, 1, 0, -1};

// doors and headings: 0 = E, 1 = N, 2 = S, 3 = W, the other way is 3 - h; a set of doors has bit h
// the six pairs N-E, E-S, S-W, W-N, N-S, W-E: a walk with the left hand on the wall goes from A to B
private static final int[] DOOR_A = {1, 0, 2, 3, 1, 3};
private static final int[] DOOR_B = {0, 2, 3, 1, 2, 0};
// [doors]: the pairs to walk, 4 bits each from the low end, 0xF = no more
private static final int[] WALKS = {0xF, 0xF, 0xF, 0xF0, 0xF, 0xF1, 0xF4, 0xF10,
	0xF, 0xF5, 0xF3, 0xF03, 0xF2, 0xF21, 0xF32, 0xF310};
// [doors]: the other pairs, 12 bits each: pair, first list, second list (the first ends where the second starts)
private static final long[] JOINS = {0, 0, 0, 0, 0, 0, 0, 0x104, 0, 0, 0, 0x035, 0, 0x215, 0x324, 0x432035104L};
// [joined pairs]: the set of doors, -1 = the pairs are not one group
private static final byte[] GROUP = groups();
// [doors << 3 | pair]: the place of the list of the pair among the lists of its room, 128 = no list
private static final int[] OFF = offsets();
// [doors]: walks | lists << 2 | (more lists than walks) << 5
private static final int[] INFO = info();
// [doors << 3 | heading out]: 1 in the byte [heading in] of each pair; [.. | 4 + heading out]: its place
private static final long[] ROW = rows();
// [doors]: the two doors of each list, a byte per place
private static final long[] MASKS = masks();
// [doors]: JOINS with places, 12 bits each: result, first list, second list
private static final long[] DER = derived();
// [doors << 2 | walk]: its first place in the grid | heading << 61; the place where it must stop
private static final long[] FROM_LF = starts(20);
private static final long[] FROM_CRLF = starts(21);
private static final int[] TO_LF = ends(20);
private static final int[] TO_CRLF = ends(21);
// [doors << 3 | heading]: what a walker adds to its state (place | heading << 61) on a tile with these doors
private static final long[] MOVE_LF = moves(20);
private static final long[] MOVE_CRLF = moves(21);
// [name << 3 | heading]: MOVE of the room with this name; a byte that is no name: STOP
private static final long[] RULE = stops();

// all bytes of a call are in one array, so every load and store has the same base:
//   from 0      512 B per walk: its own copy of its name grid at 32; a place is an offset from here (16 bits)
//   from MARK   2 B per place: where the walker went when it left this place the last time
//   from LISTS  128 B per state: the states of the tiles on its path, zero after the end; 120 to 122: read-out
//   from STATE  [name << 6 | heading out << 3 | heading in]: the state of a tile on a path, 0 = none
//   from DIR    [step & 63]: the heading of a step from a place to a place, 4 = no step
private static final int MARK = 1 << 16;
private static final int LISTS = 3 << 16;
private static final int STATE = LISTS + (128 << 7);
private static final int DIR = STATE + (256 << 6);
private static final byte[] MEM = memory();
// [state]: the name of its room and its two doors
private static final byte[] LET = new byte[256];
private static final byte[] PM = new byte[256];
// [state]: steps + 1 at the even and at the odd levels; from 128: scratch
private static final long[] V0 = new long[512];
private static final long[] V1 = new long[512];
// the names of the last call, their rules and states are cleared first
private static final int[] NAMES = new int[ROOMS];
// [walk]: its grid in the input, its first state, where it must stop and where it did, its list
private static final int[] GRID = new int[128];
private static final long[] FROM = new long[128];
private static final int[] GOAL = new int[128];
private static final int[] DONE = new int[128];
private static final int[] SLOT = new int[128];
// the rooms with more lists than walks: first state | doors << 8
private static final int[] MULTI = new int[40];
// the words of the lists past 32 entries, and their lists
private static final long[] XW = new long[384];
private static final int[] XS = new int[384];
// [lane]: its walk; [16]: the next walk; [17]: the count of finished walks
private static final int[] LANE = new int[18];

private static byte[] memory()
{
	final byte[] m = new byte[1 << 18];
	m[PARK] = PARK;
	m[MARK + 2 * REST] = REST;
	Arrays.fill(m, DIR, DIR + 64, (byte) 4);
	return m;
}

private static int turn(final int g, final int h)
{
	// left hand on the wall: left, ahead, right, back
	final int[] left = {1, 3, 0, 2};
	final int[] right = {2, 0, 3, 1};
	for (final int k : new int[] {left[h], h, right[h]})
	{
		if ((g >> k & 1) != 0)
		{
			return k;
		}
	}
	return 3 - h;
}

private static byte[] groups()
{
	final byte[] t = new byte[64];
	for (int j = 0; j < 64; j++)
	{
		int g = 0;
		for (int k = 0; k < 6; k++)
		{
			if ((j >> k & 1) != 0)
			{
				g |= 1 << DOOR_A[k] | 1 << DOOR_B[k];
			}
		}
		// all pairs of the set must be joined
		int all = 0;
		for (int k = 0; k < 6; k++)
		{
			final int pair = 1 << DOOR_A[k] | 1 << DOOR_B[k];
			all |= (g & pair) == pair ? 1 << k : 0;
		}
		t[j] = (byte) (all == j ? g : -1);
	}
	return t;
}

private static int[] offsets()
{
	final int[] t = new int[128];
	Arrays.fill(t, 128);
	for (int g = 0; g < 16; g++)
	{
		int k = 0;
		for (int w = WALKS[g]; (w & 15) != 15; w >>= 4)
		{
			t[g << 3 | w & 15] = k++;
		}
		for (long j = JOINS[g]; j != 0; j >>= 12)
		{
			t[g << 3 | (int) j & 15] = k++;
		}
	}
	return t;
}

private static int[] info()
{
	final int[] t = new int[16];
	for (int g = 0; g < 16; g++)
	{
		int walks = 0;
		for (int w = WALKS[g]; (w & 15) != 15; w >>= 4)
		{
			walks++;
		}
		int lists = 0;
		for (int k = 0; k < 6; k++)
		{
			lists += OFF[g << 3 | k] < 128 ? 1 : 0;
		}
		t[g] = walks | lists << 2 | (lists > walks ? 1 << 5 : 0);
	}
	return t;
}

private static long[] rows()
{
	final long[] t = new long[128];
	for (int g = 0; g < 16; g++)
	{
		for (int k = 0; k < 6; k++)
		{
			final long off = OFF[g << 3 | k];
			if (off == 128)
			{
				continue;
			}
			// in through door A and out through door B, or the other way
			final int[] at = {DOOR_B[k] << 3 | 3 - DOOR_A[k], DOOR_A[k] << 3 | 3 - DOOR_B[k]};
			for (final int i : at)
			{
				t[g << 3 | i >> 3] |= 1L << 8 * (i & 7);
				t[g << 3 | 4 | i >> 3] |= off << 8 * (i & 7);
			}
		}
	}
	return t;
}

private static long[] masks()
{
	final long[] t = new long[16];
	for (int g = 0; g < 16; g++)
	{
		for (int k = 0; k < 6; k++)
		{
			if (OFF[g << 3 | k] < 128)
			{
				t[g] |= (1L << DOOR_A[k] | 1L << DOOR_B[k]) << 8 * OFF[g << 3 | k];
			}
		}
	}
	return t;
}

private static long[] derived()
{
	final long[] t = new long[16];
	for (int g = 0; g < 16; g++)
	{
		int shift = 0;
		for (long j = JOINS[g]; j != 0; j >>= 12, shift += 12)
		{
			final int k8 = g << 3;
			final int pair = OFF[k8 | (int) j & 15];
			final int first = OFF[k8 | (int) (j >> 4) & 15];
			final int second = OFF[k8 | (int) (j >> 8) & 15];
			t[g] |= (long) (pair | first << 4 | second << 8) << shift;
		}
	}
	return t;
}

private static long[] starts(final int stride)
{
	// the tile at each door
	final int[] tile = {9 * stride + 18, 9, 18 * stride + 9, 9 * stride};
	final long[] t = new long[64];
	for (int g = 0; g < 16; g++)
	{
		int k = 0;
		for (int w = WALKS[g]; (w & 15) != 15; w >>= 4)
		{
			t[g << 2 | k++] = tile[DOOR_A[w & 15]] | (long) (3 - DOOR_A[w & 15]) << 61;
		}
	}
	return t;
}

private static int[] ends(final int stride)
{
	final int[] tile = {9 * stride + 18, 9, 18 * stride + 9, 9 * stride};
	final int[] delta = {1, -stride, stride, -1};
	final int[] t = new int[64];
	for (int g = 0; g < 16; g++)
	{
		int k = 0;
		for (int w = WALKS[g]; (w & 15) != 15; w >>= 4)
		{
			// one step out of the door
			t[g << 2 | k++] = tile[DOOR_B[w & 15]] + delta[DOOR_B[w & 15]];
		}
	}
	return t;
}

private static long[] moves(final int stride)
{
	final int[] delta = {1, -stride, stride, -1};
	final long[] t = new long[128];
	for (int g = 0; g < 16; g++)
	{
		for (int h = 0; h < 4; h++)
		{
			// a walker that comes into a room with joined doors through one of its other doors stops: it
			// would go on as if the door was joined, and one mark per tile is not enough for the way back
			final int next = turn(g, h);
			t[g << 3 | h] = g != 0 && (g >> 3 - h & 1) == 0 ? STOP : delta[next] + ((long) (next - h & 7) << 61);
		}
	}
	return t;
}

private static long[] stops()
{
	final long[] t = new long[2048];
	for (int i = 0; i < 2048; i++)
	{
		// the headings 4 to 7 belong to a walker that has stopped: nothing more happens to it
		t[i] = i >> 3 == PARK || (i & 4) != 0 ? 0 : STOP;
	}
	return t;
}

void main() throws IOException
{
	final FastIO io = new FastIO("input.txt");
	final byte[] bytes = io.readFileBytes();

	IO.println("Result: " + run(bytes));
}

static long run(final byte[] b)
{
	final int n = b.length;

	// O(1) gate: 36 rooms of 19 x 19 with LF or CR LF, the last line end is free; first and last title in place
	if (n > 27000)
	{
		final int e = b[9] == '\r' ? 2 : 1;
		final int rec = 731 + 43 * e;
		final int size = 35 * rec + 731 + 40 * e;
		if ((n == size || n == size + e) && b[8 + e] == '\n' && (word(b, 0) << 16) == ROOM << 16
			&& (word(b, 35 * rec) << 16) == ROOM << 16)
		{
			final long r = fast(b, e);
			if (r >= 0)
			{
				return r;
			}
		}
	}
	return generic(b);
}

// -1: the input is not as the fast path needs it
private static long fast(final byte[] b, final int e)
{
	final int counts = rooms(b, e);
	if (counts < 0)
	{
		return -1;
	}
	final int ns = counts & 0xFF;
	final int walks = counts >> 8 & 0xFF;
	final int nm = counts >> 16;
	// the first room, from its west door to its east door
	final int root = MEM[STATE + ('T' << 6)];
	if (root == 0)
	{
		return -1;
	}
	// every walk has its own copy of its grid: the marks of two walks do not mix
	for (int t = 0; t < walks; t++)
	{
		System.arraycopy(b, GRID[t], MEM, (t + 1 << 9) + 32, 400);
	}
	if (!walk(walks) || !read(walks))
	{
		return -1;
	}
	// the lists of the pairs with no walk
	for (int j = 0; j < nm; j++)
	{
		final int base = MULTI[j] & 0xFF;
		for (long d = DER[MULTI[j] >> 8]; d != 0; d >>>= 12)
		{
			if (!join(base + ((int) d >> 4 & 15), base + ((int) d >> 8 & 15), base + ((int) d & 15)))
			{
				return -1;
			}
		}
	}
	final int nx = extras(ns);
	// 7 levels for all states
	for (int k = 0; k < 7; k++)
	{
		level(k, ns, nx & 0xFFFF);
	}
	// level 8 only for the tiles on the path of the first room, level 9 is their sum
	final int bytes = nx >> 16;
	long sum = 0;
	for (int i = LISTS + (root << 7); MEM[i] != 0; i++)
	{
		final int at = LISTS + (MEM[i] << 7);
		for (int k = 0; k < bytes; k += 8)
		{
			sum += eight(V1, word(MEM, at + k));
		}
	}
	return sum - 1;
}

// the mundane rooms: joined doors, steps between them, states, rules of the walkers, walks
// returns states + 1 | walks << 8 | (rooms with more lists than walks) << 16
private static int rooms(final byte[] b, final int e)
{
	final int S = 19 + e; // bytes per row
	final int H = 9 + 2 * e; // title and blank line
	final int R = 731 + 43 * e; // bytes per room
	final int M = H + 19 * S + e; // from a room to its map
	final long[] from = e == 1 ? FROM_LF : FROM_CRLF;
	final int[] to = e == 1 ? TO_LF : TO_CRLF;
	final long[] move = e == 1 ? MOVE_LF : MOVE_CRLF;
	// the steps of this row length, and not the steps of the other one
	MEM[DIR + 1] = 0;
	MEM[DIR + 64 - S] = 1;
	MEM[DIR + S] = 2;
	MEM[DIR + 63] = 3;
	MEM[DIR + 41 - S] = 4;
	MEM[DIR + 23 + S] = 4;
	// the names of the last call are no names now
	for (int i = 0; i < ROOMS; i++)
	{
		final int row = STATE + (NAMES[i] << 6);
		LONGS.set(MEM, row, 0L);
		LONGS.set(MEM, row + 8, 0L);
		LONGS.set(MEM, row + 16, 0L);
		LONGS.set(MEM, row + 24, 0L);
		final int w = NAMES[i] << 3;
		RULE[w] = STOP;
		RULE[w + 1] = STOP;
		RULE[w + 2] = STOP;
		RULE[w + 3] = STOP;
	}

	int ns = 1;
	int walks = 0;
	int nm = 0;
	for (int i = 0, o = 0; i < ROOMS; i++, o += R)
	{
		final int name = b[o + 6] & 0xFF;
		final int base = ns;
		// the bytes around a grid are below '0'; the lists from 120 are not for states
		final int g = name < '0' || base > 109 ? -1 : room(b, o + M, S, base);
		if (g < 0)
		{
			return -1;
		}
		NAMES[i] = name;

		// the states of the room: one for each pair of joined doors
		final int k8 = g << 3;
		final int row = STATE + (name << 6);
		LONGS.set(MEM, row, ROW[k8] * base + ROW[k8 + 4]);
		LONGS.set(MEM, row + 8, ROW[k8 + 1] * base + ROW[k8 + 5]);
		LONGS.set(MEM, row + 16, ROW[k8 + 2] * base + ROW[k8 + 6]);
		LONGS.set(MEM, row + 24, ROW[k8 + 3] * base + ROW[k8 + 7]);
		LONGS.set(LET, base, name * ONES);
		LONGS.set(PM, base, MASKS[g]);

		// what a walker does on a tile with this name
		final int w = name << 3;
		RULE[w] = move[k8];
		RULE[w + 1] = move[k8 + 1];
		RULE[w + 2] = move[k8 + 2];
		RULE[w + 3] = move[k8 + 3];

		// its walks: 3 are written with no test, the count comes after
		final int k4 = g << 2;
		final int at = (walks + 1 << 9) + 32;
		GRID[walks] = o + H;
		GRID[walks + 1] = o + H;
		GRID[walks + 2] = o + H;
		FROM[walks] = at + from[k4];
		FROM[walks + 1] = at + 512 + from[k4 + 1];
		FROM[walks + 2] = at + 1024 + from[k4 + 2];
		GOAL[walks] = at + to[k4];
		GOAL[walks + 1] = at + 512 + to[k4 + 1];
		GOAL[walks + 2] = at + 1024 + to[k4 + 2];
		SLOT[walks] = base;
		SLOT[walks + 1] = base + 1;
		SLOT[walks + 2] = base + 2;
		MULTI[nm] = base | g << 8;
		final int info = INFO[g];
		walks += info & 3;
		ns += info >> 2 & 7;
		nm += info >> 5;
	}
	return ns | walks << 8 | nm << 16;
}

// one mundane room: its joined doors (-1: not one group); the steps + 1 between them go to V0[base + place]
private static int room(final byte[] b, final int at, final int S, final int base)
{
	// the walls (bit 0 of '#') of the 144 places between two of the 8 x 8 posts or a post and the outer wall
	// va [post]: the wall to the north of it, ha: to the west of it; right and bot: past the last posts
	long ha = 0;
	long va = 0;
	long right = 0;
	int m = at + S + 1;
	for (int k = 0; k < 64; k += 8, m += 2 * S)
	{
		va |= (Long.compress(word(b, m), CELL) | Long.compress(word(b, m + 8), CELL) << 4) << k;
		ha |= (Long.compress(word(b, m + S), POST) | Long.compress(word(b, m + S + 8), POST) << 4) << k;
		right |= (long) (b[m + S + 16] & 1) << k;
	}
	final long bot = Long.compress(word(b, m), CELL) | Long.compress(word(b, m + 8), CELL) << 4;
	final long hw = ha >>> 1 & LOW7; // [post]: the wall to the post east of it
	final long vw = va >>> 8; // [post]: the wall to the post south of it
	final long lr = ha & ONES | right << 7; // the walls to the west and east outer wall
	final long tb = va & 0xFF | bot << 56; // the walls to the north and south outer wall

	// the posts joined to the arcs NE, SE, SW, NW of the outer wall: they spread along the walls until every
	// post has an arc
	long fa = tb & 0xF0L | lr & 0x0000000080808080L;
	long fb = tb & 0xF0L << 56 | lr & 0x8080808000000000L;
	long fc = tb & 0x0FL << 56 | lr & 0x0101010100000000L;
	long fd = tb & 0x0FL | lr & 0x0000000001010101L;
	for (int round = 0; (fa | fb | fc | fd) != -1L; round++)
	{
		if (round == 64)
		{
			return -1;
		}
		fa |= (fa & hw) << 1 | fa >>> 1 & hw | (fa & vw) << 8 | fa >>> 8 & vw;
		fb |= (fb & hw) << 1 | fb >>> 1 & hw | (fb & vw) << 8 | fb >>> 8 & vw;
		fc |= (fc & hw) << 1 | fc >>> 1 & hw | (fc & vw) << 8 | fc >>> 8 & vw;
		fd |= (fd & hw) << 1 | fd >>> 1 & hw | (fd & vw) << 8 | fd >>> 8 & vw;
	}
	// two doors are joined when the walls on one side of them touch no wall of the other side; the boards
	// stopped early, one step more of three of them shows every touch
	final long pa = fa | (fa & hw) << 1 | fa >>> 1 & hw | (fa & vw) << 8 | fa >>> 8 & vw;
	final long pb = fb | (fb & hw) << 1 | fb >>> 1 & hw | (fb & vw) << 8 | fb >>> 8 & vw;
	final long pc = fc | (fc & hw) << 1 | fc >>> 1 & hw | (fc & vw) << 8 | fc >>> 8 & vw;
	final long ab = fa | fb;
	final long bc = fb | fc;
	final long cd = fc | fd;
	final long xa = pa & (fb | cd);
	final long xb = pb & cd | pa & fb;
	final long xc = pc & fd | (pa | pb) & fc;
	final long xd = (pa | pb | pc) & fd;
	final long xe = (pa | pb) & cd;
	final long xf = (pb | pc) & fd | pa & bc;
	final int joined = (int) ((xa | -xa) >>> 63 | (xb | -xb) >>> 63 << 1 | (xc | -xc) >>> 63 << 2
		| (xd | -xd) >>> 63 << 3 | (xe | -xe) >>> 63 << 4 | (xf | -xf) >>> 63 << 5) ^ 63;
	final int g = GROUP[joined];
	if (g < 0)
	{
		return -1;
	}

	// a path runs between the walls of its two sides: it passes every place with no wall between a post of
	// one side and a post or outer wall of the other side, 2 steps each
	final long nh = ~hw & LOW7;
	final long nv = ~vw & 0x00FFFFFFFFFFFFFFL;
	final long nt = ~tb & ROWS;
	final long nl = ~lr & COLS;
	final int k8 = g << 3;
	V0[base + OFF[k8]] = ring(fa, nh, nv, nt, nl, 0xF0L, 0x0000000080808080L);
	V0[base + OFF[k8 + 1]] = ring(fb, nh, nv, nt, nl, 0xF0L << 56, 0x8080808000000000L);
	V0[base + OFF[k8 + 2]] = ring(fc, nh, nv, nt, nl, 0x0FL << 56, 0x0101010100000000L);
	V0[base + OFF[k8 + 3]] = ring(fd, nh, nv, nt, nl, 0x0FL, 0x0000000001010101L);
	V0[base + OFF[k8 + 4]] = ring(ab, nh, nv, nt, nl, 0xF0L | 0xF0L << 56, 0x8080808080808080L);
	V0[base + OFF[k8 + 5]] = ring(bc, nh, nv, nt, nl, 0xFFL << 56, 0x8181818100000000L);
	return g;
}

// steps + 1 between two doors: u = the posts of one side, arcTB and arcLR = the outer wall of that side
private static long ring(final long u, final long nh, final long nv, final long nt, final long nl, final long arcTB,
	final long arcLR)
{
	return 2 * (Long.bitCount((u ^ u >>> 1) & nh) + Long.bitCount((u ^ u >>> 8) & nv)
		+ Long.bitCount((u ^ arcTB) & nt) + Long.bitCount((u ^ arcLR) & nl)) + 3;
}

// all walks, 7 at a time: each lane makes 2 steps per round and takes the next walk when its walker stops.
// A step: the rule of the name under the walker moves and turns it, the place it goes to is the mark.
// The lanes are written out and have a block each: with helper methods, or with the steps of all lanes
// in one block, the JITs make slower code
private static boolean walk(final int walks)
{
	LANE[16] = 0;
	LANE[17] = 0;
	long q;
	// a lane with no walk stays on PARK
	long s0 = PARK;
	if (LANE[16] < walks)
	{
		LANE[0] = LANE[16];
		s0 = FROM[LANE[16]++];
	}
	long s1 = PARK;
	if (LANE[16] < walks)
	{
		LANE[1] = LANE[16];
		s1 = FROM[LANE[16]++];
	}
	long s2 = PARK;
	if (LANE[16] < walks)
	{
		LANE[2] = LANE[16];
		s2 = FROM[LANE[16]++];
	}
	long s3 = PARK;
	if (LANE[16] < walks)
	{
		LANE[3] = LANE[16];
		s3 = FROM[LANE[16]++];
	}
	long s4 = PARK;
	if (LANE[16] < walks)
	{
		LANE[4] = LANE[16];
		s4 = FROM[LANE[16]++];
	}
	long s5 = PARK;
	if (LANE[16] < walks)
	{
		LANE[5] = LANE[16];
		s5 = FROM[LANE[16]++];
	}
	long s6 = PARK;
	if (LANE[16] < walks)
	{
		LANE[6] = LANE[16];
		s6 = FROM[LANE[16]++];
	}
	// a walk has less steps than this: a walker that goes in circles ends here
	for (int round = 0; round < 1 << 16; round++)
	{
		q = s0 & 0xFFFF;
		s0 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s0 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s0);
		q = s0 & 0xFFFF;
		s0 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s0 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s0);
		if (s0 < 0)
		{
			DONE[LANE[0]] = (int) s0 & 0xFFFF;
			s0 = PARK;
			if (LANE[16] < walks)
			{
				LANE[0] = LANE[16];
				s0 = FROM[LANE[16]++];
			}
			if (++LANE[17] == walks)
			{
				break;
			}
		}
		q = s1 & 0xFFFF;
		s1 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s1 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s1);
		q = s1 & 0xFFFF;
		s1 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s1 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s1);
		if (s1 < 0)
		{
			DONE[LANE[1]] = (int) s1 & 0xFFFF;
			s1 = PARK;
			if (LANE[16] < walks)
			{
				LANE[1] = LANE[16];
				s1 = FROM[LANE[16]++];
			}
			if (++LANE[17] == walks)
			{
				break;
			}
		}
		q = s2 & 0xFFFF;
		s2 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s2 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s2);
		q = s2 & 0xFFFF;
		s2 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s2 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s2);
		if (s2 < 0)
		{
			DONE[LANE[2]] = (int) s2 & 0xFFFF;
			s2 = PARK;
			if (LANE[16] < walks)
			{
				LANE[2] = LANE[16];
				s2 = FROM[LANE[16]++];
			}
			if (++LANE[17] == walks)
			{
				break;
			}
		}
		q = s3 & 0xFFFF;
		s3 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s3 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s3);
		q = s3 & 0xFFFF;
		s3 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s3 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s3);
		if (s3 < 0)
		{
			DONE[LANE[3]] = (int) s3 & 0xFFFF;
			s3 = PARK;
			if (LANE[16] < walks)
			{
				LANE[3] = LANE[16];
				s3 = FROM[LANE[16]++];
			}
			if (++LANE[17] == walks)
			{
				break;
			}
		}
		q = s4 & 0xFFFF;
		s4 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s4 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s4);
		q = s4 & 0xFFFF;
		s4 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s4 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s4);
		if (s4 < 0)
		{
			DONE[LANE[4]] = (int) s4 & 0xFFFF;
			s4 = PARK;
			if (LANE[16] < walks)
			{
				LANE[4] = LANE[16];
				s4 = FROM[LANE[16]++];
			}
			if (++LANE[17] == walks)
			{
				break;
			}
		}
		q = s5 & 0xFFFF;
		s5 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s5 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s5);
		q = s5 & 0xFFFF;
		s5 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s5 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s5);
		if (s5 < 0)
		{
			DONE[LANE[5]] = (int) s5 & 0xFFFF;
			s5 = PARK;
			if (LANE[16] < walks)
			{
				LANE[5] = LANE[16];
				s5 = FROM[LANE[16]++];
			}
			if (++LANE[17] == walks)
			{
				break;
			}
		}
		q = s6 & 0xFFFF;
		s6 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s6 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s6);
		q = s6 & 0xFFFF;
		s6 += RULE[(int) (((long) (MEM[(int) q] & 0xFF) << 3) + (s6 >>> 61))];
		CHARS.set(MEM, (int) ((q << 1) + MARK), (char) s6);
		if (s6 < 0)
		{
			DONE[LANE[6]] = (int) s6 & 0xFFFF;
			s6 = PARK;
			if (LANE[16] < walks)
			{
				LANE[6] = LANE[16];
				s6 = FROM[LANE[16]++];
			}
			if (++LANE[17] == walks)
			{
				break;
			}
		}
	}
	// every walk must stop one step out of its door
	int wrong = LANE[17] ^ walks;
	for (int t = 0; t < walks; t++)
	{
		wrong |= DONE[t] ^ GOAL[t];
	}
	return wrong == 0;
}

// the path of each walk: from its first place along the marks, 3 lists at a time
private static boolean read(final int walks)
{
	// a lane with no walk stays on REST and writes zeros to a spare list
	for (int t = walks; t < walks + 3; t++)
	{
		FROM[t] = REST;
		SLOT[t] = 127;
	}
	final int l0 = LISTS + (120 << 7);
	final int l1 = LISTS + (121 << 7);
	final int l2 = LISTS + (122 << 7);
	int bad = 0;
	long to;
	long h;
	for (int t = 0; t < walks; t += 3)
	{
		long q0 = FROM[t] & 0xFFFF;
		long h0 = FROM[t] >>> 61;
		long q1 = FROM[t + 1] & 0xFFFF;
		long h1 = FROM[t + 1] >>> 61;
		long q2 = FROM[t + 2] & 0xFFFF;
		long h2 = FROM[t + 2] >>> 61;
		for (int k = 32; k < CAP; k += 8)
		{
			LONGS.set(MEM, l0 + k, 0L);
			LONGS.set(MEM, l1 + k, 0L);
			LONGS.set(MEM, l2 + k, 0L);
		}
		// an entry is the state of the tile for its heading in and its heading out; past the last tile the
		// mark is the place itself: no step, no state. The first 32 entries need no test
		for (int i = 0; i < 32; i++)
		{
			to = (long) (char) CHARS.get(MEM, (int) ((q0 << 1) + MARK));
			h = MEM[DIR + ((int) (to - q0) & 63)] & 0xFFL;
			MEM[l0 + i] = MEM[(int) (STATE + ((long) (MEM[(int) q0] & 0xFF) << 6) + (h << 3) + h0)];
			q0 = to;
			h0 = h;
			to = (long) (char) CHARS.get(MEM, (int) ((q1 << 1) + MARK));
			h = MEM[DIR + ((int) (to - q1) & 63)] & 0xFFL;
			MEM[l1 + i] = MEM[(int) (STATE + ((long) (MEM[(int) q1] & 0xFF) << 6) + (h << 3) + h1)];
			q1 = to;
			h1 = h;
			to = (long) (char) CHARS.get(MEM, (int) ((q2 << 1) + MARK));
			h = MEM[DIR + ((int) (to - q2) & 63)] & 0xFFL;
			MEM[l2 + i] = MEM[(int) (STATE + ((long) (MEM[(int) q2] & 0xFF) << 6) + (h << 3) + h2)];
			q2 = to;
			h2 = h;
		}
		for (int i = 32; i < CAP && (MEM[l0 + i - 1] | MEM[l1 + i - 1] | MEM[l2 + i - 1]) != 0; i++)
		{
			to = (long) (char) CHARS.get(MEM, (int) ((q0 << 1) + MARK));
			h = MEM[DIR + ((int) (to - q0) & 63)] & 0xFFL;
			MEM[l0 + i] = MEM[(int) (STATE + ((long) (MEM[(int) q0] & 0xFF) << 6) + (h << 3) + h0)];
			q0 = to;
			h0 = h;
			to = (long) (char) CHARS.get(MEM, (int) ((q1 << 1) + MARK));
			h = MEM[DIR + ((int) (to - q1) & 63)] & 0xFFL;
			MEM[l1 + i] = MEM[(int) (STATE + ((long) (MEM[(int) q1] & 0xFF) << 6) + (h << 3) + h1)];
			q1 = to;
			h1 = h;
			to = (long) (char) CHARS.get(MEM, (int) ((q2 << 1) + MARK));
			h = MEM[DIR + ((int) (to - q2) & 63)] & 0xFFL;
			MEM[l2 + i] = MEM[(int) (STATE + ((long) (MEM[(int) q2] & 0xFF) << 6) + (h << 3) + h2)];
			q2 = to;
			h2 = h;
		}
		bad |= MEM[l0 + CAP - 1] | MEM[l1 + CAP - 1] | MEM[l2 + CAP - 1];
		copy(l0, LISTS + ((SLOT[t] & 127) << 7));
		copy(l1, LISTS + ((SLOT[t + 1] & 127) << 7));
		copy(l2, LISTS + ((SLOT[t + 2] & 127) << 7));
	}
	return bad == 0;
}

// the 56 bytes of a list
private static void copy(final int from, final int to)
{
	for (int k = 0; k < CAP; k += 8)
	{
		LONGS.set(MEM, to + k, word(MEM, from + k));
	}
}

// the entries of a list
private static int length(final int at)
{
	int n = 0;
	for (int k = 0; k < CAP; k += 8)
	{
		n += Long.bitCount(word(MEM, at + k) + LOW7 & HIGH);
	}
	return n;
}

// list a ends at the door where list b starts: a up to the tile where they part, that tile, b after it
private static boolean join(final int sa, final int sb, final int sc)
{
	final int a = LISTS + (sa << 7);
	final int b = LISTS + (sb << 7);
	final int c = LISTS + (sc << 7);
	final int na = length(a);
	final int nb = length(b);
	// the tiles that a walks back and b walks again
	int t = 0;
	while (t < na && t < nb && MEM[a + na - 1 - t] == MEM[b + t])
	{
		t++;
	}
	final int ia = na - 1 - t;
	if (ia < 0 || t >= nb)
	{
		return false;
	}
	// the same tile in both lists, each with the door to the shared tiles and one door of its own
	final int x = MEM[a + ia];
	final int y = MEM[b + t];
	final int mask = PM[x] ^ PM[y];
	if (LET[x] != LET[y] || Integer.bitCount(mask) != 2)
	{
		return false;
	}
	// a state does not depend on the way: in through the lower door, out through the higher door
	final int first = Integer.numberOfTrailingZeros(mask);
	final int second = 31 - Integer.numberOfLeadingZeros(mask);
	final byte s = MEM[STATE + ((LET[x] & 0xFF) << 6) + (second << 3) + 3 - first];
	if (s == 0 || ia + nb - t >= CAP)
	{
		return false;
	}
	copy(a, c);
	MEM[c + ia] = s;
	copy(b + t + 1, c + ia + 1);
	return true;
}

// the words past 32 entries, with their lists; returns their count | the bytes of the longest list << 16
private static int extras(final int ns)
{
	int nx = 0;
	long more = 0;
	for (int t = 1; t < ns; t++)
	{
		final long x = word(MEM, LISTS + (t << 7) + 32);
		XW[nx] = x;
		XS[nx] = t;
		nx += (int) ((x | -x) >>> 63);
		more |= word(MEM, LISTS + (t << 7) + 40);
	}
	if (more == 0)
	{
		return nx | 40 << 16;
	}
	for (int t = 1; t < ns; t++)
	{
		for (int k = 40; k < CAP; k += 8)
		{
			final long x = word(MEM, LISTS + (t << 7) + k);
			XW[nx] = x;
			XS[nx] = t;
			nx += (int) ((x | -x) >>> 63);
		}
	}
	return nx | CAP << 16;
}

// one level up for all states: steps + 1 of a state = the sum over the states of its list
private static void level(final int k, final int ns, final int nx)
{
	// the vectors come from a test and their sizes are tested once (never true): both JITs keep the two
	// addresses in registers and leave out the range checks of the loads
	final long[] src = (k & 1) == 0 ? V0 : V1;
	final long[] dst = (k & 1) == 0 ? V1 : V0;
	if (src.length < 256 || dst.length < 256 || ns > 128)
	{
		return;
	}
	// 32 entries with no loop and no test: entry 0 adds src[0] = 0. The 16 loads stay written out: with a
	// helper for them this method has 280 bytes of bytecode, C2 inlines it into fast() (it does so up to
	// 325) and the test above is of no use there: + 0.5 us
	for (int t = 1; t < ns; t++)
	{
		final int at = LISTS + (t << 7);
		dst[t] = (two(src, (char) CHARS.get(MEM, at)) + two(src, (char) CHARS.get(MEM, at + 2))
			+ two(src, (char) CHARS.get(MEM, at + 4)) + two(src, (char) CHARS.get(MEM, at + 6)))
			+ (two(src, (char) CHARS.get(MEM, at + 8)) + two(src, (char) CHARS.get(MEM, at + 10))
			+ two(src, (char) CHARS.get(MEM, at + 12)) + two(src, (char) CHARS.get(MEM, at + 14)))
			+ (two(src, (char) CHARS.get(MEM, at + 16)) + two(src, (char) CHARS.get(MEM, at + 18))
			+ two(src, (char) CHARS.get(MEM, at + 20)) + two(src, (char) CHARS.get(MEM, at + 22)))
			+ (two(src, (char) CHARS.get(MEM, at + 24)) + two(src, (char) CHARS.get(MEM, at + 26))
			+ two(src, (char) CHARS.get(MEM, at + 28)) + two(src, (char) CHARS.get(MEM, at + 30)));
	}
	// the lists with more entries
	for (int j = 0; j < nx; j++)
	{
		dst[XS[j]] += eight(src, XW[j]);
	}
}

// the sum for two entries of a list, both from one 16-bit load
private static long two(final long[] v, final int p)
{
	return v[p & 0xFF] + v[p >>> 8];
}

// the sum for the eight entries of a word
private static long eight(final long[] v, final long w)
{
	return v[(int) (w & 0xFF)] + v[(int) (w >>> 8 & 0xFF)] + v[(int) (w >>> 16 & 0xFF)]
		+ v[(int) (w >>> 24 & 0xFF)] + v[(int) (w >>> 32 & 0xFF)] + v[(int) (w >>> 40 & 0xFF)]
		+ v[(int) (w >>> 48 & 0xFF)] + v[(int) (w >>> 56 & 0xFF)];
}

private static long word(final byte[] a, final int j)
{
	return (long) LONGS.get(a, j);
}

private static long generic(final byte[] b)
{
	final String[] lines = new String(b, StandardCharsets.ISO_8859_1).split("\r?\n");
	final int[] id = new int[256];
	Arrays.fill(id, -1);
	// per room: the grid of room names, then the grid of walls and floor
	final List<String[]> grids = new ArrayList<>();
	int n = 0;
	for (int i = 0; i < lines.length; i++)
	{
		if (!lines[i].startsWith("Room \""))
		{
			continue;
		}
		id[lines[i].charAt(6)] = grids.size() / 2;
		for (int g = 0; g < 2; g++)
		{
			do
			{
				i++;
			}
			while (lines[i].isEmpty());
			n = lines[i].length();
			grids.add(Arrays.copyOfRange(lines, i, i + n));
			i += n - 1;
		}
	}

	final int rooms = grids.size() / 2;
	final int[][] tile = new int[rooms][n * n];
	// every room has one door per wall, all at the same place
	final int doorCol = grids.get(1)[0].indexOf('.');
	int doorRow = 0;
	while (grids.get(1)[doorRow].charAt(0) != '.')
	{
		doorRow++;
	}
	final int[] port = {doorCol, doorRow * n + n - 1, (n - 1) * n + doorCol, doorRow * n};

	// steps between the doors of a room, [from * 4 + to]
	long[][] dist = new long[rooms][16];
	for (int x = 0; x < rooms; x++)
	{
		final String[] names = grids.get(2 * x);
		final String[] floor = grids.get(2 * x + 1);
		final boolean[] open = new boolean[n * n];
		int doors = 0;
		for (int k = 0; k < n * n; k++)
		{
			tile[x][k] = id[names[k / n].charAt(k % n)];
			open[k] = floor[k / n].charAt(k % n) == '.';
			final boolean wall = k / n == 0 || k / n == n - 1 || k % n == 0 || k % n == n - 1;
			doors += wall && open[k] ? 1 : 0;
		}
		if (doors != 4 || !(open[port[0]] && open[port[1]] && open[port[2]] && open[port[3]]))
		{
			throw new IllegalArgumentException("doors do not line up");
		}
		for (int a = 0; a < 4; a++)
		{
			final long[] steps = flood(open, n, port[a]);
			for (int c = 0; c < 4; c++)
			{
				dist[x][a * 4 + c] = steps[port[c]];
			}
		}
	}

	// a room one level up is a grid of rooms of the level below
	for (int level = 0; level < 9; level++)
	{
		final long[][] next = new long[rooms][16];
		for (int x = 0; x < rooms; x++)
		{
			checkSideDoors(tile[x], dist, n, port);
			for (int a = 0; a < 4; a++)
			{
				final long[] best = shortest(tile[x], dist, n, port[a] * 4 + a);
				for (int c = 0; c < 4; c++)
				{
					next[x][a * 4 + c] = best[port[c] * 4 + c];
				}
			}
		}
		dist = next;
	}
	return dist[id['T']][3 * 4 + 1];
}

// breadth first search over the floor of one room
private static long[] flood(final boolean[] open, final int n, final int src)
{
	final long[] steps = new long[n * n];
	Arrays.fill(steps, INF);
	final int[] queue = new int[n * n];
	int head = 0;
	int tail = 0;
	steps[src] = 0;
	queue[tail++] = src;
	while (head < tail)
	{
		final int k = queue[head++];
		for (int d = 0; d < 4; d++)
		{
			final int r = k / n + DR[d];
			final int c = k % n + DC[d];
			if (r < 0 || r >= n || c < 0 || c >= n || !open[r * n + c] || steps[r * n + c] != INF)
			{
				continue;
			}
			steps[r * n + c] = steps[k] + 1;
			queue[tail++] = r * n + c;
		}
	}
	return steps;
}

// Dijkstra over (tile, door); a tile costs the door to door steps of its room, a doorway costs 1
private static long[] shortest(final int[] tile, final long[][] inner, final int n, final int src)
{
	final int bits = 32 - Integer.numberOfLeadingZeros(4 * n * n - 1);
	final long[] best = new long[4 * n * n];
	Arrays.fill(best, INF);
	// binary heap of (steps << bits | node)
	long[] heap = new long[64];
	int size = 0;
	best[src] = 0;
	heap[size++] = src;
	while (size > 0)
	{
		final long top = heap[0];
		final long last = heap[--size];
		int i = 0;
		while (2 * i + 1 < size)
		{
			int j = 2 * i + 1;
			if (j + 1 < size && heap[j + 1] < heap[j])
			{
				j++;
			}
			if (heap[j] >= last)
			{
				break;
			}
			heap[i] = heap[j];
			i = j;
		}
		heap[i] = last;

		final int node = (int) (top & ((1 << bits) - 1));
		final long steps = top >>> bits;
		if (steps > best[node])
		{
			continue;
		}
		final int k = node >> 2;
		final int p = node & 3;
		for (int q = 0; q < 4; q++)
		{
			final long w;
			final int to;
			if (q != p)
			{
				// to another door of the same tile
				w = inner[tile[k]][p * 4 + q];
				to = k * 4 + q;
			}
			else
			{
				// through the doorway to the neighbour
				final int r = k / n + DR[p];
				final int c = k % n + DC[p];
				if (r < 0 || r >= n || c < 0 || c >= n)
				{
					continue;
				}
				w = 1;
				to = (r * n + c) * 4 + (p ^ 2);
			}
			if (steps + w >= best[to])
			{
				continue;
			}
			best[to] = steps + w;
			if (size == heap.length)
			{
				heap = Arrays.copyOf(heap, 2 * size);
			}
			int j = size++;
			final long key = best[to] << bits | to;
			while (j > 0 && heap[(j - 1) / 2] > key)
			{
				heap[j] = heap[(j - 1) / 2];
				j = (j - 1) / 2;
			}
			heap[j] = key;
		}
	}
	return best;
}

// only the door in the middle of a wall may lead to another wall, the 4 x 4 table has no room for more
private static void checkSideDoors(final int[] tile, final long[][] inner, final int n, final int[] port)
{
	final int[] parent = new int[4 * n * n];
	for (int i = 0; i < parent.length; i++)
	{
		parent[i] = i;
	}
	for (int k = 0; k < n * n; k++)
	{
		for (int p = 0; p < 4; p++)
		{
			for (int q = p + 1; q < 4; q++)
			{
				if (inner[tile[k]][p * 4 + q] < INF)
				{
					parent[find(parent, k * 4 + p)] = find(parent, k * 4 + q);
				}
			}
			final int r = k / n + DR[p];
			final int c = k % n + DC[p];
			if (r >= 0 && r < n && c >= 0 && c < n)
			{
				parent[find(parent, k * 4 + p)] = find(parent, (r * n + c) * 4 + (p ^ 2));
			}
		}
	}
	// [root]: 1 = a door in the wall, 2 = a side door in the wall
	final int[] seen = new int[4 * n * n];
	for (int k = 0; k < n * n; k++)
	{
		for (int p = 0; p < 4; p++)
		{
			final int r = k / n + DR[p];
			final int c = k % n + DC[p];
			if (r >= 0 && r < n && c >= 0 && c < n)
			{
				continue;
			}
			final int root = find(parent, k * 4 + p);
			final int side = k == port[p] ? 0 : 2;
			if (seen[root] != 0 && (seen[root] | side) >= 2)
			{
				throw new IllegalStateException("a side door leads to another wall");
			}
			seen[root] |= 1 | side;
		}
	}
}

private static int find(final int[] parent, int i)
{
	while (parent[i] != i)
	{
		parent[i] = parent[parent[i]];
		i = parent[i];
	}
	return i;
}
