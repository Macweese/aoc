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

package DAY10.java;

import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.IntVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.ShortVector;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorSpecies;

/**
 *  Day 10: Icy Expanse  Part 2
 *  the same product when one instruction moves all robots of a region
 *
 *  a state is the tile of every robot of a region, far too many states for a table -> best-first
 *  search on depth + bound with bound = the worst pair of robots (all robots need at least what
 *  any two of them need); the states of one sum go deepest first
 *  rooms and doors are bits taken out of the text (movemasks + pext), the areas of a region are
 *  blocks of rooms side by side
 *  small areas (the box of an area fits a word): the table of a pair is exact. a search backwards
 *  from the two shelters, the tiles of one robot as rows and the tiles of the other as the bits
 *  of a word, so an instruction moves all states of a row with a shift and a blend, up to 8
 *  partners per vector. the levels come out as bit planes, pdep makes bytes of them, and a cell
 *  of the table is 4 bytes: the level behind each of the four instructions, so the search has
 *  all four with one load and one add tells if any of them is over the limit
 *  large areas are trees: the dead ends go (on the room bits), what is left is the one way of the
 *  robot. a schedule holds both ways of a pair as subsequences -> one table over the places of
 *  the two ways, shortest common supersequence + "the other robot is taken back", made by
 *  diagonals in bytes, 32 cells per step; the tiles off the ways get their records when the
 *  search first comes to them
 *
 *  NOTE: fast path = a region of closed areas of one size side by side, rooms at the odd rows and
 *  columns, one robot and one shelter per area, up to 127 x 127 tiles, and areas with a box of
 *  <= 64 tiles and <= 16 robots, or trees with <= 3 robots and <= 4,096 tiles. any other region,
 *  and a search that outgrows its tables, goes the generic way (the same search with walks and
 *  plain loops, far slower). needs AVX2 and BMI2 to be fast
 */
public class Part2
{
	private static final VectorSpecies<Byte> BYTES = ByteVector.SPECIES_256;
	private static final VectorSpecies<Byte> EIGHT = ByteVector.SPECIES_64;
	private static final VectorSpecies<Integer> INTS = IntVector.SPECIES_256;
	private static final VectorSpecies<Long> LANES = LongVector.SPECIES_256;
	private static final VarHandle WORD = MethodHandles.byteArrayViewVarHandle(long[].class, ByteOrder.LITTLE_ENDIAN);
	private static final long ODD = 0xAAAAAAAAAAAAAAAAL;
	private static final long EVEN = 0x5555555555555555L;
	private static final long ONES = 0x0101010101010101L;
	private static final long MIX = 0x9E3779B97F4A7C15L;
	// generic way: two robots get an exact table up to this many pairs of tiles
	private static final int PAIRS = 1 << 10;
	private static final int LIMIT = 1 << 16;
	private static final byte[] TEXT = new byte[LIMIT + 512];
	// per text row, columns 0..63 and 64..127: tiles that are no wall, robots, shelters
	private static final long[] FREE = new long[2 * 128];
	private static final long[] ROBOT = new long[2 * 128];
	private static final long[] SAFE = new long[2 * 128];
	// per row of rooms, a bit per room: door east, doors south (row 0 = the wall above), robots, shelters
	private static final long[] EAST = new long[64];
	private static final long[] SOUTH = new long[66];
	private static final long[] ROBOTS = new long[64];
	private static final long[] SHELTERS = new long[64];
	// per area: row and column of the room of its robot / of its shelter
	private static final int[] FROM = new int[2 * 64];
	private static final int[] TO = new int[2 * 64];
	// open states: one list per depth + bound, as the number of its first node; lists from SPAN on are never read
	private static final int SPAN = 64;
	private static final int[] HEADS = new int[2 * SPAN];
	private static final long[] NODE = new long[1 << 16];
	private static final int[] DEEP = new int[1 << 16];
	private static final int[] LINK = new int[1 << 16];
	// states that were in work (state + 1, 0 = free) + the places in use; the table starts with 2^11 places
	private static final long[] DONE = new long[1 << 15];
	private static final int[] USED = new int[(1 << 14) + 8];
	private static final long[] KEYS = new long[(1 << 14) + 8];
	// to sort a list by depth: nodes per depth, nodes in their new order
	private static final int[] SAME = new int[4097];
	private static final int[] ORDER = new int[1 << 16];

	static void main(String[] args) throws java.io.IOException
	{
		assert solve(("###################\n#@#...#@....#@....#\n#.#.#.#.###.#.#####\n#...#.#.#.#.#.#...#\n#.#####.#.#.#.#.#.#\n#....S#...#S#...#S#\n###################\n\n"
			+ "#########################\n#@..#.#@....#@..#.#@....#\n#.###.#.#####.#.#.#####.#\n#.....#.#...#.#.#.#.#...#\n#####.#.#.###.###.#.#.###\n#....S#....S#....S#....S#\n#########################\n\n"
			+ "#########################\n#@..#...#@....#.#@......#\n#.#.#.#.#.#####.#.#.#####\n#.#...#.#.#.....#.#.....#\n#.#######.#.###.#.#####.#\n#...#...#.#...#.#.#...#.#\n#.#.#.###.###.#.#.###.#.#\n#.#....S#.....#S#...#..S#\n#########################\n").getBytes()) == 21 * 16 * 34;

		final byte[] in = args.length > 0
			? java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0]))
			: System.in.readAllBytes();
		IO.println(solve(in));
	}

	static long solve(final byte[] in)
	{
		final int n = in.length;
		if (n > LIMIT)
		{
			return generic(in);
		}

		System.arraycopy(in, 0, TEXT, 0, n);
		Arrays.fill(TEXT, n, n + 256, (byte) '\n');
		long product = 1;
		int at = 0;
		while (true)
		{
			while (at < n && (TEXT[at] == '\n' || TEXT[at] == '\r'))
			{
				at++;
			}

			if (at >= n)
			{
				return product;
			}

			int end = at;
			while (TEXT[end] != '\n')
			{
				end++;
			}

			final int cr = TEXT[end - 1] == '\r' ? 1 : 0;
			final int wide = end - at - cr;
			final int stride = end - at + 1;
			int high = 1;
			while (at + high * stride < n && TEXT[at + high * stride] != '\n' && TEXT[at + high * stride] != '\r')
			{
				high++;
			}

			long steps = quick(at, wide, high, stride, cr, n);
			if (steps == -2)
			{
				return generic(in);
			}

			if (steps < 0)
			{
				steps = slow(at, wide, high, stride);
			}

			product *= steps;
			at += high * stride;
		}
	}

	// closed table x 4; returns the new hash shift, 0 when it's full
	private static int grow(final int shift, final int used)
	{
		if (shift <= 50)
		{
			return 0;
		}

		for (int i = 0; i < used; i++)
		{
			KEYS[i] = DONE[USED[i]];
			DONE[USED[i]] = 0;
		}

		for (int i = 0; i < used; i++)
		{
			int slot = (int) ((KEYS[i] - 1) * MIX >>> shift - 2);
			while (DONE[slot] != 0)
			{
				slot = slot + 1 & (1 << 66 - shift) - 1;
			}

			DONE[slot] = KEYS[i];
			USED[i] = slot;
		}

		return shift - 2;
	}

	// a region the fast code doesn't take: its tiles with a wall around them
	private static long slow(final int at, final int wide, final int high, final int stride)
	{
		final int w = wide + 2;
		final byte[] grid = new byte[w * (high + 2)];
		Arrays.fill(grid, (byte) '#');
		for (int y = 0; y < high; y++)
		{
			System.arraycopy(TEXT, at + y * stride, grid, w * (y + 1) + 1, wide);
		}

		return region(grid, w);
	}

	// region of rooms: rooms at the odd rows / columns, doors between them, closed areas of one size side by side,
	// one robot and one shelter in a room of every area. -1: not of this form, -2: lines of other lengths
	private static long quick(final int at, final int wide, final int high, final int stride, final int cr, final int n)
	{
		if (wide > 127 || high > 127)
		{
			return -2;
		}

		final long low = wide >= 64 ? -1L : (1L << wide) - 1;
		final long top = wide <= 64 ? 0 : (1L << wide - 64) - 1;
		for (int r = 0; r < high; r++)
		{
			final int row = at + r * stride;
			final int end = row + wide;
			if (end < n && (cr == 0 ? TEXT[end] != '\n' : TEXT[end] != '\r' || end + 1 < n && TEXT[end + 1] != '\n'))
			{
				return -2;
			}

			final ByteVector a = ByteVector.fromArray(BYTES, TEXT, row);
			final ByteVector b = ByteVector.fromArray(BYTES, TEXT, row + 32);
			final ByteVector c = ByteVector.fromArray(BYTES, TEXT, row + 64);
			final ByteVector d = ByteVector.fromArray(BYTES, TEXT, row + 96);
			final long wall = a.compare(VectorOperators.EQ, (byte) '#').toLong() | b.compare(VectorOperators.EQ, (byte) '#').toLong() << 32;
			final long path = a.compare(VectorOperators.EQ, (byte) '.').toLong() | b.compare(VectorOperators.EQ, (byte) '.').toLong() << 32;
			final long robot = a.compare(VectorOperators.EQ, (byte) '@').toLong() | b.compare(VectorOperators.EQ, (byte) '@').toLong() << 32;
			final long safe = a.compare(VectorOperators.EQ, (byte) 'S').toLong() | b.compare(VectorOperators.EQ, (byte) 'S').toLong() << 32;
			final long wall2 = c.compare(VectorOperators.EQ, (byte) '#').toLong() | d.compare(VectorOperators.EQ, (byte) '#').toLong() << 32;
			final long path2 = c.compare(VectorOperators.EQ, (byte) '.').toLong() | d.compare(VectorOperators.EQ, (byte) '.').toLong() << 32;
			final long robot2 = c.compare(VectorOperators.EQ, (byte) '@').toLong() | d.compare(VectorOperators.EQ, (byte) '@').toLong() << 32;
			final long safe2 = c.compare(VectorOperators.EQ, (byte) 'S').toLong() | d.compare(VectorOperators.EQ, (byte) 'S').toLong() << 32;
			if (((wall | path | robot | safe) & low) != low || ((wall2 | path2 | robot2 | safe2) & top) != top)
			{
				return -2;
			}

			FREE[2 * r] = ~wall & low;
			FREE[2 * r + 1] = ~wall2 & top;
			ROBOT[2 * r] = robot & low;
			ROBOT[2 * r + 1] = robot2 & top;
			SAFE[2 * r] = safe & low;
			SAFE[2 * r + 1] = safe2 & top;
		}

		if ((wide & high & 1) == 0 || wide < 3 || high < 3 || (FREE[0] | FREE[1] | FREE[2 * high - 2] | FREE[2 * high - 1]) != 0)
		{
			return -1;
		}

		// pext takes the odd columns (rooms, doors south) and the even columns (doors east) out of a row
		final int rooms = wide >> 1;
		final int rows = high >> 1;
		final long all = (1L << rooms) - 1;
		long doors = 0;
		SOUTH[0] = 0;
		for (int i = 0; i < rows; i++)
		{
			final int r = 4 * i + 2;
			final long even = Long.compress(FREE[r], EVEN) | Long.compress(FREE[r + 1], EVEN) << 32;
			if ((Long.compress(FREE[r], ODD) | Long.compress(FREE[r + 1], ODD) << 32) != all
				|| (even & 1) != 0
				|| (even >>> rooms & 1) != 0
				|| (Long.compress(ROBOT[r] | SAFE[r], EVEN) | Long.compress(ROBOT[r + 1] | SAFE[r + 1], EVEN)) != 0
				|| (Long.compress(FREE[r + 2], EVEN) | Long.compress(FREE[r + 3], EVEN)) != 0
				|| (ROBOT[r + 2] | ROBOT[r + 3] | SAFE[r + 2] | SAFE[r + 3]) != 0)
			{
				return -1;
			}

			EAST[i] = even >>> 1;
			doors |= even >>> 1;
			SOUTH[i + 1] = Long.compress(FREE[r + 2], ODD) | Long.compress(FREE[r + 3], ODD) << 32;
			ROBOTS[i] = Long.compress(ROBOT[r], ODD) | Long.compress(ROBOT[r + 1], ODD) << 32;
			SHELTERS[i] = Long.compress(SAFE[r], ODD) | Long.compress(SAFE[r + 1], ODD) << 32;
		}

		// areas: a column of rooms with no door east is the last column of an area
		final long gaps = ~doors & all >>> 1;
		final int across = gaps == 0 ? rooms : Long.numberOfTrailingZeros(gaps) + 1;
		final int areas = rooms / across;
		long want = 0;
		for (int t = 1; t < areas; t++)
		{
			want |= 1L << t * across - 1;
		}

		if (areas * across != rooms || gaps != want)
		{
			return -1;
		}

		final long block = (1L << across) - 1;
		for (int t = 0; t < areas; t++)
		{
			int robots = 0;
			int shelters = 0;
			for (int i = 0; i < rows; i++)
			{
				final long x = ROBOTS[i] >>> t * across & block;
				final long y = SHELTERS[i] >>> t * across & block;
				robots += Long.bitCount(x);
				shelters += Long.bitCount(y);
				if (x != 0)
				{
					FROM[2 * t] = i;
					FROM[2 * t + 1] = Long.numberOfTrailingZeros(x);
				}

				if (y != 0)
				{
					TO[2 * t] = i;
					TO[2 * t + 1] = Long.numberOfTrailingZeros(y);
				}
			}

			if (robots != 1 || shelters != 1)
			{
				return -1;
			}
		}

		return (2 * across - 1) * (2 * rows - 1) <= 64 ? small(areas, across, rows) : large(areas, across, rows, true);
	}

	// small areas. per robot: tiles of its area as bits of a rectangle, the tiles that have a tile
	// to the north, east, south, west, its first tile and its shelter
	private static final long[] TILES = new long[16];
	private static final long[] OPEN = new long[4 * 16];
	private static final int[] START = new int[16];
	private static final int[] GOAL = new int[16];
	// per robot (<< 8): tile after an instruction as a number among the area's tiles (number << 2 + instruction) and as
	// state bits (tile << 2 + instruction), tile of a number, per instruction (<< 6) + tile: 0xFF where it moves
	private static final int[] NEXT = new int[16 << 8];
	private static final int[] ROWS = new int[16 << 8];
	private static final long[] AFTER = new long[16 << 8];
	private static final int[] SPOT = new int[16 << 6];
	private static final int[] NUMBER = new int[16 << 6];
	private static final byte[] FAR = new byte[(16 << 6) + 1];
	private static final byte[] CAN = new byte[(16 << 8) + 64];
	// a group of pairs with one robot in common: that robot, how many others, the others, the first cell
	private static final int[] CENTRE = new int[64];
	private static final int[] COUNT = new int[64];
	private static final int[] PARTNER = new int[8 * 64];
	private static final int[] BASE = new int[64];
	private static final int[] SIZE = new int[64];
	private static final int[] TURN = new int[64];
	// per word of a vector: masks of the partners (open by instruction, shelter, first tile, tiles)
	private static final long[] LANE = new long[44];
	// pairs of a level and of the level before, pairs with a level, bits of the levels: 4 words per tile of the centre
	private static final long[] ROW = new long[2 * 256];
	private static final long[] SEEN = new long[256];
	private static final long[] PLANE = new long[7 * 256];
	private static final byte[] LEVEL = new byte[64 + 64 * 64 + 128];
	private static final byte[] FOUR = new byte[4 * 64 + 64];
	// per pair, tile of the centre and tile of the partner: the level after each of the four instructions
	private static final int[] CELL = new int[1 << 18];
	private static final int[] TILE = new int[32 + 8];
	private static final long[] MOVED = new long[4];
	private static final int[] WORST = new int[4];

	private static long small(final int k, final int across, final int down)
	{
		final int wide = 2 * across - 1;
		final int high = 2 * down - 1;
		final int tiles = wide * high;
		final int bits = 32 - Integer.numberOfLeadingZeros(tiles - 1);
		if (k > 16 || k * bits > 62)
		{
			return -1;
		}

		long unit = 0;
		for (int row = 0; row < high; row++)
		{
			unit |= 1L << row * wide;
		}

		final long left = unit * ((1L << wide - 1) - 1);
		final long block = (1L << across) - 1;
		for (int i = 0; i < k; i++)
		{
			// pdep puts the doors of a row of rooms between the rooms, and the doors south under the rooms
			long area = 0;
			for (int r = 0; r < down; r++)
			{
				area |= (Long.expand(EAST[r] >>> i * across & block, ODD) | EVEN & (1L << wide) - 1) << 2 * r * wide;
				area |= Long.expand(SOUTH[r + 1] >>> i * across & block, EVEN) << (2 * r + 1) * wide;
			}

			TILES[i] = area;
			OPEN[4 * i] = area & area << wide;
			OPEN[4 * i + 1] = area & area >>> 1 & left;
			OPEN[4 * i + 2] = area & area >>> wide;
			OPEN[4 * i + 3] = area & area << 1 & left << 1;
			START[i] = 2 * FROM[2 * i] * wide + 2 * FROM[2 * i + 1];
			GOAL[i] = 2 * TO[2 * i] * wide + 2 * TO[2 * i + 1];
			// tiles are numbered in the order of their steps to the shelter: a row of the pair search is
			// empty before the level of these steps
			int number = 0;
			int steps = 0;
			long seen = 0;
			for (long next = 1L << GOAL[i]; next != 0; steps++)
			{
				seen |= next;
				for (long rest = next; rest != 0; rest &= rest - 1, number++)
				{
					SPOT[(i << 6) + number] = Long.numberOfTrailingZeros(rest);
					NUMBER[(i << 6) + Long.numberOfTrailingZeros(rest)] = number;
					FAR[(i << 6) + number] = (byte) steps;
				}

				next = (next << wide | next >>> wide | (next & left) << 1 | next >>> 1 & left) & area & ~seen;
			}

			for (long rest = area & ~seen; rest != 0; rest &= rest - 1, number++)
			{
				SPOT[(i << 6) + number] = Long.numberOfTrailingZeros(rest);
				NUMBER[(i << 6) + Long.numberOfTrailingZeros(rest)] = number;
				FAR[(i << 6) + number] = 127;
			}

			FAR[(i << 6) + number] = 127;
			for (int r = 0; r < number; r++)
			{
				final int tile = SPOT[(i << 6) + r];
				for (int d = 0; d < 4; d++)
				{
					final int to = tile + (int) (OPEN[4 * i + d] >>> tile & 1) * ((d & 1) == 0 ? (d - 1) * wide : 2 - d);
					NEXT[(i << 8) + 4 * r + d] = NUMBER[(i << 6) + to];
					ROWS[(i << 8) + 4 * r + d] = 4 * NUMBER[(i << 6) + to];
					AFTER[(i << 8) + 4 * tile + d] = (long) to << i * bits;
				}
			}

			for (int d = 0; d < 4; d++)
			{
				for (int j = 0; j < 64; j += 8)
				{
					WORD.set(CAN, (i << 8) + (d << 6) + j, Long.expand(OPEN[4 * i + d] >>> j, ONES) * 0xFF);
				}
			}
		}

		if (k == 1)
		{
			final int steps = FAR[NUMBER[START[0]]];
			return steps == 127 ? 0 : steps;
		}

		// every pair gets one of its robots as centre: the robots after it (triangle) or the next half of a circle,
		// whichever makes fewer groups. a 64-bit lane = the row of one partner, or of two when two rows and a shift fit
		final int lanes = tiles + wide <= 32 ? 8 : 4;
		int triangle = 0;
		int circle = 0;
		for (int a = 0; a < k; a++)
		{
			triangle += (k - 1 - a + lanes - 1) / lanes;
			circle += ((a < (k + 1) / 2 ? k / 2 : (k - 1) / 2) + lanes - 1) / lanes;
		}

		int stars = 0;
		int cells = 0;
		for (int a = 0; a < k; a++)
		{
			final int count = circle < triangle ? a < (k + 1) / 2 ? k / 2 : (k - 1) / 2 : k - 1 - a;
			for (int first = 0; first < count; first += lanes)
			{
				CENTRE[stars] = a;
				COUNT[stars] = Math.min(lanes, count - first);
				BASE[stars] = cells;
				SIZE[stars] = Long.bitCount(TILES[a]) * tiles;
				TURN[stars] = (a + 1 + first) % k;
				for (int l = 0; l < COUNT[stars]; l++)
				{
					PARTNER[8 * stars + l] = (a + 1 + first + l) % k;
				}

				cells += COUNT[stars] * SIZE[stars];
				stars++;
			}
		}

		if (cells + 64 > CELL.length)
		{
			return -1;
		}

		int root = 0;
		for (int s = 0; s < stars; s++)
		{
			Arrays.fill(LANE, 0);
			for (int l = 0; l < COUNT[s]; l++)
			{
				final int b = PARTNER[8 * s + l];
				final int word = lanes == 8 ? l >> 1 : l;
				final int up = lanes == 8 ? (l & 1) << 5 : 0;
				for (int d = 0; d < 4; d++)
				{
					LANE[4 * d + word] |= OPEN[4 * b + d] << up;
				}

				LANE[32 + word] |= 1L << up + GOAL[b];
				LANE[36 + word] |= 1L << up + START[b];
				LANE[40 + word] |= TILES[b] << up;
			}

			final int rows = Long.bitCount(TILES[CENTRE[s]]);
			final int last = levels(CENTRE[s], rows, wide);
			if (last < 0)
			{
				return -1;
			}

			root = Math.max(root, cells(s, rows, last + 1, tiles, wide, lanes == 8));
		}

		return hunt(k, bits, tiles, stars, root);
	}

	// levels of all pairs of one centre, back from the shelters: per centre tile a row with the partner's tiles as bits
	// one instruction back = centre takes the row of its tile after it, partner bits shift where it moves, else stay
	// stops when the first tiles of all pairs have a level (a pair with none is >= one further: enough for the search)
	private static int levels(final int centre, final int rows, final int wide)
	{
		final LongVector openN = LongVector.fromArray(LANES, LANE, 0);
		final LongVector openE = LongVector.fromArray(LANES, LANE, 4);
		final LongVector openS = LongVector.fromArray(LANES, LANE, 8);
		final LongVector openW = LongVector.fromArray(LANES, LANE, 12);
		final LongVector goal = LongVector.fromArray(LANES, LANE, 32);
		final LongVector start = LongVector.fromArray(LANES, LANE, 36);
		final LongVector area = LongVector.fromArray(LANES, LANE, 40);
		Arrays.fill(ROW, 0, 4 * rows, 0);
		Arrays.fill(ROW, 256, 256 + 4 * rows, 0);
		Arrays.fill(SEEN, 0, 4 * rows, 0);
		for (int bit = 0; bit < 7; bit++)
		{
			Arrays.fill(PLANE, bit << 8, (bit << 8) + 4 * rows, 0);
		}

		final int home = 4 * NUMBER[(centre << 6) + GOAL[centre]];
		final int first = 4 * NUMBER[(centre << 6) + START[centre]];
		goal.intoArray(ROW, home);
		goal.intoArray(SEEN, home);
		final int next = centre << 8;
		int cur = 0;
		int reach = 0;
		for (int level = 1; level <= 100; level++)
		{
			// rows that can have a pair of this level: tiles of the centre with no more steps to its shelter
			while (FAR[(centre << 6) + reach] <= level)
			{
				reach++;
			}

			final int to = 256 - cur;
			for (int r = 0; r < reach; r++)
			{
				final LongVector n = LongVector.fromArray(LANES, ROW, cur + ROWS[next + 4 * r]);
				final LongVector e = LongVector.fromArray(LANES, ROW, cur + ROWS[next + 4 * r + 1]);
				final LongVector s = LongVector.fromArray(LANES, ROW, cur + ROWS[next + 4 * r + 2]);
				final LongVector w = LongVector.fromArray(LANES, ROW, cur + ROWS[next + 4 * r + 3]);
				final LongVector seen = LongVector.fromArray(LANES, SEEN, 4 * r);
				// x ^ ((x ^ moved) & open): the bit one tile on where the partner moves, the same bit where it stays
				final LongVector fresh = n.lanewise(VectorOperators.XOR, n.lanewise(VectorOperators.XOR, n.lanewise(VectorOperators.LSHL, wide)).and(openN))
					.or(e.lanewise(VectorOperators.XOR, e.lanewise(VectorOperators.XOR, e.lanewise(VectorOperators.LSHR, 1)).and(openE)))
					.or(s.lanewise(VectorOperators.XOR, s.lanewise(VectorOperators.XOR, s.lanewise(VectorOperators.LSHR, wide)).and(openS)))
					.or(w.lanewise(VectorOperators.XOR, w.lanewise(VectorOperators.XOR, w.lanewise(VectorOperators.LSHL, 1)).and(openW)))
					.lanewise(VectorOperators.AND_NOT, seen);
				fresh.intoArray(ROW, to + 4 * r);
				seen.or(fresh).intoArray(SEEN, 4 * r);
			}

			for (int bit = 0; bit < 7; bit++)
			{
				if ((level >> bit & 1) != 0)
				{
					for (int r = 0; r < 4 * reach; r += 4)
					{
						LongVector.fromArray(LANES, PLANE, (bit << 8) + r).or(LongVector.fromArray(LANES, ROW, to + r))
							.intoArray(PLANE, (bit << 8) + r);
					}
				}
			}

			cur = to;
			if (LongVector.fromArray(LANES, SEEN, first).and(start).eq(start).allTrue())
			{
				for (int bit = 0; bit < 7; bit++)
				{
					if ((level + 1 >> bit & 1) != 0)
					{
						for (int r = 0; r < 4 * rows; r += 4)
						{
							area.lanewise(VectorOperators.AND_NOT, LongVector.fromArray(LANES, SEEN, r))
								.or(LongVector.fromArray(LANES, PLANE, (bit << 8) + r))
								.intoArray(PLANE, (bit << 8) + r);
						}
					}
				}

				return level;
			}
		}

		return -1;
	}

	// cells of one group's pairs, returns the largest level of a first state. pdep: byte per pair from its level bits,
	// cell = level after each of the 4 instructions (centre's next tile -> row, byte one tile on if the partner moves)
	private static int cells(final int star, final int rows, final int top, final int tiles, final int wide, final boolean halves)
	{
		final int centre = CENTRE[star];
		final int planes = 32 - Integer.numberOfLeadingZeros(top);
		final int first = NUMBER[(centre << 6) + START[centre]];
		int root = 0;
		for (int l = 0; l < COUNT[star]; l++)
		{
			final int partner = PARTNER[8 * star + l];
			final int word = halves ? l >> 1 : l;
			final int low = halves ? (l & 1) << 5 : 0;
			for (int r = 0; r < rows; r++)
			{
				final long p0 = PLANE[4 * r + word] >>> low;
				final long p1 = PLANE[(1 << 8) + 4 * r + word] >>> low;
				final long p2 = PLANE[(2 << 8) + 4 * r + word] >>> low;
				final long p3 = PLANE[(3 << 8) + 4 * r + word] >>> low;
				final long p4 = PLANE[(4 << 8) + 4 * r + word] >>> low;
				for (int j = 0; j < tiles; j += 8)
				{
					WORD.set(LEVEL, 64 + (r << 6) + j, Long.expand(p0 >>> j, ONES) | Long.expand(p1 >>> j, ONES << 1) | Long.expand(p2 >>> j, ONES << 2)
						| Long.expand(p3 >>> j, ONES << 3) | Long.expand(p4 >>> j, ONES << 4));
				}

				if (planes > 5)
				{
					final long p5 = PLANE[(5 << 8) + 4 * r + word] >>> low;
					final long p6 = PLANE[(6 << 8) + 4 * r + word] >>> low;
					for (int j = 0; j < tiles; j += 8)
					{
						WORD.set(LEVEL, 64 + (r << 6) + j, (long) WORD.get(LEVEL, 64 + (r << 6) + j)
							| Long.expand(p5 >>> j, ONES << 5) | Long.expand(p6 >>> j, ONES << 6));
					}
				}
			}

			root = Math.max(root, LEVEL[64 + (first << 6) + START[partner]]);
			final int base = BASE[star] + l * SIZE[star];
			for (int r = 0; r < rows; r++)
			{
				for (int d = 0; d < 4; d++)
				{
					final int from = 64 + (NEXT[(centre << 8) + 4 * r + d] << 6);
					final int step = (d & 1) == 0 ? (d - 1) * wide : 2 - d;
					final ByteVector stay = ByteVector.fromArray(BYTES, LEVEL, from);
					final ByteVector move = ByteVector.fromArray(BYTES, LEVEL, from + step);
					final ByteVector can = ByteVector.fromArray(BYTES, CAN, (partner << 8) + (d << 6));
					stay.lanewise(VectorOperators.XOR, stay.lanewise(VectorOperators.XOR, move).and(can)).intoArray(FOUR, d << 6);
					if (tiles > 32)
					{
						final ByteVector stay2 = ByteVector.fromArray(BYTES, LEVEL, from + 32);
						final ByteVector move2 = ByteVector.fromArray(BYTES, LEVEL, from + step + 32);
						final ByteVector can2 = ByteVector.fromArray(BYTES, CAN, (partner << 8) + (d << 6) + 32);
						stay2.lanewise(VectorOperators.XOR, stay2.lanewise(VectorOperators.XOR, move2).and(can2)).intoArray(FOUR, (d << 6) + 32);
					}
				}

				final int to = base + r * tiles;
				for (int j = 0; j < tiles; j += 8)
				{
					final IntVector north = (IntVector) ByteVector.fromArray(EIGHT, FOUR, j).convertShape(VectorOperators.ZERO_EXTEND_B2I, INTS, 0);
					final IntVector east = (IntVector) ByteVector.fromArray(EIGHT, FOUR, 64 + j).convertShape(VectorOperators.ZERO_EXTEND_B2I, INTS, 0);
					final IntVector south = (IntVector) ByteVector.fromArray(EIGHT, FOUR, 128 + j).convertShape(VectorOperators.ZERO_EXTEND_B2I, INTS, 0);
					final IntVector west = (IntVector) ByteVector.fromArray(EIGHT, FOUR, 192 + j).convertShape(VectorOperators.ZERO_EXTEND_B2I, INTS, 0);
					north.or(east.lanewise(VectorOperators.LSHL, 8)).or(south.lanewise(VectorOperators.LSHL, 16)).or(west.lanewise(VectorOperators.LSHL, 24))
						.intoArray(CELL, to + j);
				}
			}
		}

		return root;
	}

	// search, region of small areas: state = tile of every robot, bound = largest level of a pair. after an instruction
	// bound is -1, 0 or +1: 2 SWAR tests over all cells (c + 127 - bound has bit 7 iff c > bound), 2+ above = long way
	private static long hunt(final int k, final int bits, final int tiles, final int stars, final int root)
	{
		Arrays.fill(HEADS, 0);
		final long field = (1L << bits) - 1;
		long state = 0;
		for (int i = 0; i < k; i++)
		{
			state |= (long) START[i] << i * bits;
		}

		NODE[1] = state;
		DEEP[1] = 0;
		LINK[1] = 0;
		HEADS[0] = 1;
		int nodes = 2;
		int used = 0;
		int hash = 53;
		long answer = -1;
		search:
		for (int layer = 0; layer < SPAN; layer++)
		{
			// deepest state first: counting sort of the list when its layer starts, states after a state then go on top
			if (HEADS[layer] != 0 && LINK[HEADS[layer]] != 0)
			{
				int low = Integer.MAX_VALUE;
				int high = 0;
				int count = 0;
				for (int node = HEADS[layer]; node != 0; node = LINK[node])
				{
					SAME[DEEP[node]]++;
					low = Math.min(low, DEEP[node]);
					high = Math.max(high, DEEP[node]);
					count++;
				}

				int sum = 0;
				for (int depth = high; depth >= low; depth--)
				{
					sum += SAME[depth];
					SAME[depth] = sum;
				}

				for (int node = HEADS[layer]; node != 0; node = LINK[node])
				{
					ORDER[--SAME[DEEP[node]]] = node;
				}

				Arrays.fill(SAME, low, high + 1, 0);
				ORDER[count] = 0;
				for (int i = 0; i < count; i++)
				{
					LINK[ORDER[i]] = ORDER[i + 1];
				}

				HEADS[layer] = ORDER[0];
			}

			for (int node = HEADS[layer]; node != 0; node = HEADS[layer])
			{
				HEADS[layer] = LINK[node];
				state = NODE[node];
				final int depth = DEEP[node];
				int slot = (int) (state * MIX >>> hash);
				while (DONE[slot] != 0 && DONE[slot] != state + 1)
				{
					slot = slot + 1 & (1 << 64 - hash) - 1;
				}

				if (DONE[slot] != 0)
				{
					continue;
				}

				DONE[slot] = state + 1;
				USED[used++] = slot;
				final int bound = root + layer - depth;
				if (bound == 0)
				{
					answer = depth;
					break search;
				}

				if (2 * used > 1 << 64 - hash)
				{
					hash = grow(hash, used);
				}

				if (hash == 0 || nodes + 4 > NODE.length)
				{
					break search;
				}

				long north = 0;
				long east = 0;
				long south = 0;
				long west = 0;
				for (int i = 0; i < k; i++)
				{
					final int tile = (int) (state >>> i * bits & field);
					TILE[i] = tile;
					TILE[i + k] = tile;
					north |= AFTER[(i << 8) + 4 * tile];
					east |= AFTER[(i << 8) + 4 * tile + 1];
					south |= AFTER[(i << 8) + 4 * tile + 2];
					west |= AFTER[(i << 8) + 4 * tile + 3];
				}

				MOVED[0] = north;
				MOVED[1] = east;
				MOVED[2] = south;
				MOVED[3] = west;
				// byte of a cell + 128 - bound has bit 7 iff the level >= bound; same for one and two more
				final int one = (128 - bound) * 0x01010101;
				final int two = (127 - bound) * 0x01010101;
				final int three = (126 - bound) * 0x01010101;
				int same = 0;
				int some = 0;
				int more = 0;
				for (int s = 0; s < stars; s++)
				{
					final int row = BASE[s] + NUMBER[(CENTRE[s] << 6) + TILE[CENTRE[s]]] * tiles;
					final int size = SIZE[s];
					final int p = TURN[s];
					int cell;
					switch (COUNT[s])
					{
						case 8:
							cell = CELL[row + 7 * size + TILE[p + 7]];
							same |= cell + one;
							some |= cell + two;
							more |= cell + three;
						case 7:
							cell = CELL[row + 6 * size + TILE[p + 6]];
							same |= cell + one;
							some |= cell + two;
							more |= cell + three;
						case 6:
							cell = CELL[row + 5 * size + TILE[p + 5]];
							same |= cell + one;
							some |= cell + two;
							more |= cell + three;
						case 5:
							cell = CELL[row + 4 * size + TILE[p + 4]];
							same |= cell + one;
							some |= cell + two;
							more |= cell + three;
						case 4:
							cell = CELL[row + 3 * size + TILE[p + 3]];
							same |= cell + one;
							some |= cell + two;
							more |= cell + three;
						case 3:
							cell = CELL[row + 2 * size + TILE[p + 2]];
							same |= cell + one;
							some |= cell + two;
							more |= cell + three;
						case 2:
							cell = CELL[row + size + TILE[p + 1]];
							same |= cell + one;
							some |= cell + two;
							more |= cell + three;
						default:
							cell = CELL[row + TILE[p]];
							same |= cell + one;
							some |= cell + two;
							more |= cell + three;
					}
				}

				if ((more & 0x80808080) != 0)
				{
					WORST[0] = 0;
					WORST[1] = 0;
					WORST[2] = 0;
					WORST[3] = 0;
					for (int s = 0; s < stars; s++)
					{
						int row = BASE[s] + NUMBER[(CENTRE[s] << 6) + TILE[CENTRE[s]]] * tiles;
						for (int l = 8 * s; l < 8 * s + COUNT[s]; l++)
						{
							final int cell = CELL[row + TILE[PARTNER[l]]];
							WORST[0] = Math.max(WORST[0], cell & 0xFF);
							WORST[1] = Math.max(WORST[1], cell >>> 8 & 0xFF);
							WORST[2] = Math.max(WORST[2], cell >>> 16 & 0xFF);
							WORST[3] = Math.max(WORST[3], cell >>> 24);
							row += SIZE[s];
						}
					}
				}

				for (int d = 0; d < 4; d++)
				{
					final int far = more >>> 8 * d + 7 & 1;
					final int step = far != 0 ? WORST[d] - bound + 1 : (same >>> 8 * d + 7 & 1) + (some >>> 8 * d + 7 & 1);
					// the state in work again, or one far off: to a list nobody reads, and its node is used again
					final int list = Math.min(layer + step, SPAN) | (int) ((MOVED[d] ^ state) - 1 >>> 63) << 6;
					NODE[nodes] = MOVED[d];
					DEEP[nodes] = depth + 1;
					LINK[nodes] = HEADS[list];
					HEADS[list] = nodes;
					nodes += SPAN - 1 - list >>> 31 ^ 1;
				}
			}
		}

		while (used > 0)
		{
			DONE[USED[--used]] = 0;
		}

		return answer;
	}

	// large areas are trees. per area and row of rooms: every door east and south (row 0: none),
	// and the doors that are left when the dead ends are gone
	private static final long[] DOORE = new long[4 * 64];
	private static final long[] DOORS = new long[4 * 66];
	private static final long[] LEFTE = new long[64];
	private static final long[] LEFTS = new long[66];
	private static final long[] KEEP = new long[64];
	// per area: places of its way, tiles that have a number
	// per area (<< 12) and place: the instruction that goes on, 1 for a door off the way
	private static final int[] WAY = new int[4];
	private static final int[] IDS = new int[4];
	private static final byte[] MOVE = new byte[4 << 12];
	private static final byte[] SIDE = new byte[4 << 12];
	// tile number = its place if on the way, else the next free one (given when the tile before it gets its record)
	// RECORD [area << 14 | tile << 2 | instruction]: tile after it at the robot's 12 bits of the state | steps << 40
	// CELLS [same]: what that tile's place adds to the cells of the three pairs, 21 bits each
	// KNOWN [tile off the way]: row, column, instruction + tile back to the way, place, steps (till a state gets there)
	private static final long[] RECORD = new long[4 << 14];
	private static final long[] CELLS = new long[4 << 14];
	private static final long[] SUMS = new long[4];
	private static final int[] ALONE = new int[8];
	private static final long[] PART = new long[4 << 12];
	private static final long[] KNOWN = new long[4 << 12];
	private static final boolean[] MADE = new boolean[4 << 12];
	// per pair: area of the x axis (the shorter way) and of the y axis, first cell, shift of a row
	private static final int[] XAREA = new int[3];
	private static final int[] YAREA = new int[3];
	private static final int[] TBASE = new int[3];
	private static final int[] TSHIFT = new int[3];
	// table of two ways by rows of one sum x + y. a cell is a signed byte: the instructions from
	// the two places - half of the places that are left - 128; 115 and up = no value
	private static final byte[] TABLE = new byte[(1 << 20) + 256];
	// same cells for the search: the instructions as they are, 2^14 = no value; cell 0 is 0 = a pair that isn't there
	private static final short[] WIDE = new short[1 << 21];
	private static final VectorSpecies<Byte> HALF = ByteVector.SPECIES_128;
	private static final VectorSpecies<Short> SHORTS = ShortVector.SPECIES_256;
	private static final byte NONE = 115;
	private static final ByteVector NOTHING = ByteVector.broadcast(BYTES, NONE);
	private static final ByteVector FLIP = ByteVector.broadcast(BYTES, (byte) 0xF3);
	private static final ByteVector FREED = ByteVector.broadcast(BYTES, (byte) 0x80);
	private static final byte[] XL = new byte[4096 + 256];
	private static final byte[] XR = new byte[4096 + 256];
	private static final byte[] XN = new byte[4096 + 256];
	private static final byte[] YL = new byte[4096 + 256];
	private static final byte[] YR = new byte[4096 + 256];
	private static final byte[] YN = new byte[4096 + 256];
	private static final byte[] W0 = new byte[4096 + 256];
	private static final byte[] W1 = new byte[4096 + 256];
	private static final byte[] MA = new byte[4096 + 256];
	private static final byte[] MB = new byte[4096 + 256];
	private static final byte[] QA = new byte[4096 + 256];
	private static final byte[] QB = new byte[4096 + 256];

	private static long large(final int k, final int across, final int down, final boolean band)
	{
		if (k > 3 || 2 * across * down - 1 > 1 << 12)
		{
			return -1;
		}

		final long block = (1L << across) - 1;
		for (int i = 0; i < k; i++)
		{
			LEFTS[0] = 0;
			DOORS[66 * i] = 0;
			for (int r = 0; r < down; r++)
			{
				LEFTE[r] = EAST[r] >>> i * across & block;
				LEFTS[r + 1] = SOUTH[r + 1] >>> i * across & block;
				DOORE[64 * i + r] = LEFTE[r];
				DOORS[66 * i + r + 1] = LEFTS[r + 1];
				KEEP[r] = 0;
			}

			KEEP[FROM[2 * i]] |= 1L << FROM[2 * i + 1];
			KEEP[TO[2 * i]] |= 1L << TO[2 * i + 1];
			// dead ends go: a room with one door loses the door, the room behind the door is next
			for (int r = 0; r < down; r++)
			{
				final long e = LEFTE[r];
				final long w = e << 1;
				final long s = LEFTS[r + 1];
				final long n = LEFTS[r];
				for (long ends = (e ^ w ^ s ^ n) & ~(e & w) & ~(s & n) & ~KEEP[r]; ends != 0; ends &= ends - 1)
				{
					int y = r;
					int x = Long.numberOfTrailingZeros(ends);
					while (true)
					{
						final long row = LEFTE[y];
						final long east = row >>> x & 1;
						final long west = row << 1 >>> x & 1;
						final long south = LEFTS[y + 1] >>> x & 1;
						final long north = LEFTS[y] >>> x & 1;
						if (east + west + south + north != 1 || (KEEP[y] >>> x & 1) != 0)
						{
							break;
						}

						LEFTE[y] = row ^ (east | west) << x - (int) west;
						LEFTS[y + (int) south] ^= (south | north) << x;
						x += (int) (east - west);
						y += (int) (south - north);
					}
				}
			}

			// what's left is the way if the area is a tree: one door on from every room,
			// no door more than the doors of the way
			int y = FROM[2 * i];
			int x = FROM[2 * i + 1];
			int came = 0;
			int places = 0;
			while (true)
			{
				final long row = LEFTE[y];
				final long all = DOORE[64 * i + y];
				final int ways = (int) (LEFTS[y] >>> x & 1 | (row >>> x & 1) << 1 | (LEFTS[y + 1] >>> x & 1) << 2
					| (row << 1 >>> x & 1) << 3) & ~came;
				final int doors = (int) (DOORS[66 * i + y] >>> x & 1 | (all >>> x & 1) << 1 | (DOORS[66 * i + y + 1] >>> x & 1) << 2
					| (all << 1 >>> x & 1) << 3) & ~came;
				SIDE[(i << 12) + places] = (byte) (-(doors & ~ways) >>> 31);
				SIDE[(i << 12) + places + 1] = 0;
				if (y == TO[2 * i] && x == TO[2 * i + 1])
				{
					if (ways != 0)
					{
						return -1;
					}

					break;
				}

				if (Integer.bitCount(ways) != 1 || places > 4000)
				{
					return -1;
				}

				final int d = Integer.numberOfTrailingZeros(ways);
				MOVE[(i << 12) + places] = (byte) d;
				MOVE[(i << 12) + places + 1] = (byte) d;
				places += 2;
				x += (d & 1) * (2 - d);
				y += (~d & 1) * (d - 1);
				came = 1 << (d ^ 2);
			}

			int left = 0;
			for (int r = 0; r < down; r++)
			{
				left += Long.bitCount(LEFTE[r]) + Long.bitCount(LEFTS[r + 1]);
			}

			if (2 * left != places)
			{
				return -1;
			}

			WAY[i] = places;
			if (k == 1)
			{
				return places;
			}
		}

		// pairs: where their tables are + what a place of a robot adds to the three cells of a state
		int cells = 64;
		int pairs = 0;
		for (int i = 0; i < k; i++)
		{
			Arrays.fill(PART, i << 12, (i << 12) + WAY[i] + 1, 0);
		}

		for (int i = 0; i < k; i++)
		{
			for (int j = i + 1; j < k; j++)
			{
				final int a = WAY[i] <= WAY[j] ? i : j;
				final int b = i + j - a;
				final int shift = 32 - Integer.numberOfLeadingZeros(WAY[a] + 40);
				if (cells + (WAY[a] + WAY[b] + 3 << shift) > 1 << 20)
				{
					return -1;
				}

				XAREA[pairs] = a;
				YAREA[pairs] = b;
				TBASE[pairs] = cells;
				TSHIFT[pairs] = shift;
				for (int x = 0; x <= WAY[a]; x++)
				{
					PART[(a << 12) + x] += (long) (cells + (x << shift) + x) << 21 * pairs;
				}

				for (int y = 0; y <= WAY[b]; y++)
				{
					PART[(b << 12) + y] += (long) (y << shift) << 21 * pairs;
				}

				cells += WAY[a] + WAY[b] + 3 << shift;
				pairs++;
			}
		}

		// records of the way tiles: on, back, into a branch (a new tile) or no move
		for (int i = 0; i < k; i++)
		{
			Arrays.fill(MADE, i << 12, (i << 12) + 2 * across * down, false);
			final int places = WAY[i];
			final int at = 12 * i;
			int free = places + 1;
			int y = FROM[2 * i];
			int x = FROM[2 * i + 1];
			for (int place = 0; place <= places; place += 2)
			{
				final int on = place < places ? MOVE[(i << 12) + place] : -1;
				final int back = place > 0 ? MOVE[(i << 12) + place - 1] ^ 2 : -1;
				final long row = DOORE[64 * i + y];
				final int doors = (int) (DOORS[66 * i + y] >>> x & 1 | (row >>> x & 1) << 1 | (DOORS[66 * i + y + 1] >>> x & 1) << 2
					| (row << 1 >>> x & 1) << 3);
				for (int d = 0; d < 4; d++)
				{
					int to = place;
					long record = (long) place << at | (long) (places - place) << 40;
					if (d == on)
					{
						to = place + 1;
						record = (long) to << at | (long) (places - to) << 40;
					}
					else if (d == back)
					{
						to = place - 1;
						record = (long) to << at | (long) (places - to) << 40;
					}
					else if ((doors >>> d & 1) != 0)
					{
						KNOWN[(i << 12) + free] = 2 * y + (~d & 1) * (d - 1) | 2 * x + (d & 1) * (2 - d) << 7 | (d ^ 2) << 14 | place << 16
							| (long) place << 28 | (long) (places - place + 1) << 40;
						record = (long) free++ << at | (long) (places - place + 1) << 40;
					}

					RECORD[(i << 14) + 4 * place + d] = record;
					CELLS[(i << 14) + 4 * place + d] = PART[(i << 12) + to];
				}

				MADE[(i << 12) + place] = true;
				if (place < places)
				{
					final int door = place + 1;
					for (int d = 0; d < 4; d++)
					{
						final int to = d == on ? door + 1 : d == (on ^ 2) ? door - 1 : door;
						RECORD[(i << 14) + 4 * door + d] = (long) to << at | (long) (places - to) << 40;
						CELLS[(i << 14) + 4 * door + d] = PART[(i << 12) + to];
					}

					MADE[(i << 12) + door] = true;
					x += (on & 1) * (2 - on);
					y += (~on & 1) * (on - 1);
				}
			}

			IDS[i] = free;
		}

		// tables; a large one only has the cells that a schedule of 5/4 of the longer way can reach
		int root = 0;
		int most = Integer.MAX_VALUE;
		for (int p = 0; p < pairs; p++)
		{
			final int m = WAY[XAREA[p]];
			final int n = WAY[YAREA[p]];
			final int limit = band && (m + 1) * (n + 1) > 1 << 14 ? 5 * n >> 2 : 1 << 20;
			final int first = table(p, limit);
			if (first < 0)
			{
				return first == -2 && limit < 1 << 20 ? large(k, across, down, false) : -1;
			}

			root = Math.max(root, first);
			most = Math.min(most, limit);
		}

		final long steps = chase(k, root);
		return most < 1 << 20 && (steps < 0 || steps > most) ? large(k, across, down, false) : steps;
	}

	// record of a tile off the way + numbers for the tiles behind it
	private static boolean make(final int i, final int id)
	{
		final long known = KNOWN[(i << 12) + id];
		final int row = (int) known & 127;
		final int column = (int) (known >>> 7) & 127;
		final int from = (int) (known >>> 14) & 3;
		final int before = (int) (known >>> 16) & 0xFFF;
		final int place = (int) (known >>> 28) & 0xFFF;
		final long steps = known >>> 40 & 0xFFF;
		final int at = 12 * i;
		final long east = DOORE[64 * i + (row >> 1)];
		// a door has the two rooms of its line, a room has its doors
		final int doors = (row & 1) != 0 ? 5 : (column & 1) != 0 ? 10
			: (int) (DOORS[66 * i + (row >> 1)] >>> (column >> 1) & 1 | (east >>> (column >> 1) & 1) << 1
				| (DOORS[66 * i + (row >> 1) + 1] >>> (column >> 1) & 1) << 2 | (east << 1 >>> (column >> 1) & 1) << 3);
		int free = IDS[i];
		for (int d = 0; d < 4; d++)
		{
			long record = (long) id << at | steps << 40;
			if (d == from)
			{
				record = (long) before << at | steps - 1 << 40;
			}
			else if ((doors >>> d & 1) != 0)
			{
				if (free >= 1 << 12)
				{
					return false;
				}

				KNOWN[(i << 12) + free] = row + (~d & 1) * (d - 1) | column + (d & 1) * (2 - d) << 7 | (d ^ 2) << 14 | id << 16
					| (long) place << 28 | steps + 1 << 40;
				record = (long) free++ << at | steps + 1 << 40;
			}

			RECORD[(i << 14) + 4 * id + d] = record;
			CELLS[(i << 14) + 4 * id + d] = PART[(i << 12) + place];
		}

		IDS[i] = free;
		MADE[(i << 12) + id] = true;
		return true;
	}

	// table of a pair of ways = a bound. robots at places x, y: an instruction takes a robot on, back or leaves it
	// (always possible at a door off the way). row = cells of one sum x + y, from the next two rows (a on, b on, both
	// on); inside a row: one step to the neighbour where one robot goes on and the other back -> two more passes
	// (1, 2, 3 steps, then 4, 8, 12), 16+ cell by cell. values - half of the places left (fits a byte), disallowed
	// = max with 115. returns first state's instructions, -1: no bound (cell one place on is > 1 more), -2: no value
	private static int table(final int p, final int limit)
	{
		final int a = XAREA[p];
		final int b = YAREA[p];
		final int m = WAY[a];
		final int n = WAY[b];
		final int base = TBASE[p];
		final int shift = TSHIFT[p];
		final int total = m + n;
		WIDE[0] = 0;
		// by x: the instruction on (16: none), the instruction back (17: none), ones for no door off
		// the way; same for b from its end (32, 33)
		Arrays.fill(XL, 0, m + 192, (byte) 16);
		Arrays.fill(XR, 0, m + 192, (byte) 17);
		Arrays.fill(XN, 0, m + 192, (byte) -1);
		Arrays.fill(YL, 0, n + 192, (byte) 32);
		Arrays.fill(YR, 0, n + 192, (byte) 33);
		Arrays.fill(YN, 0, n + 192, (byte) -1);
		for (int x = 0; x < m; x++)
		{
			XL[64 + x] = MOVE[(a << 12) + x];
			XR[65 + x] = (byte) (MOVE[(a << 12) + x] ^ 2);
		}

		for (int x = 0; x <= m; x++)
		{
			XN[64 + x] = (byte) (SIDE[(a << 12) + x] - 1);
		}

		for (int y = 0; y < n; y++)
		{
			YL[64 + n - y] = MOVE[(b << 12) + y];
			YR[63 + n - y] = (byte) (MOVE[(b << 12) + y] ^ 2);
		}

		for (int y = 0; y <= n; y++)
		{
			YN[64 + n - y] = (byte) (SIDE[(b << 12) + y] - 1);
		}

		final int end = base + (total << shift);
		NOTHING.intoArray(TABLE, end + (1 << shift) + m - 1);
		NOTHING.intoArray(TABLE, end + m - 1);
		TABLE[end + m] = -128;
		WIDE[end + m - 1] = 1 << 14;
		WIDE[end + m] = 0;
		WIDE[end + m + 1] = 1 << 14;
		long fail = 0;
		for (int k = total - 1; k >= 0; k--)
		{
			final int lo = Math.max(Math.max(0, k - n), k + m - limit + 1 >> 1);
			final int hi = Math.min(Math.min(m, k), limit - n + k >> 1);
			if (lo > hi)
			{
				return -2;
			}

			final int row = base + (k << shift);
			final int row1 = row + (1 << shift);
			final int row2 = row1 + (1 << shift);
			final int turn = 64 + n - k;
			final int odd = total - k & 1;
			final ByteVector more = ByteVector.broadcast(BYTES, (byte) odd);
			final ByteVector slack = ByteVector.broadcast(BYTES, (byte) (2 - odd));
			final short half = (short) (128 + (total - k >> 1));
			for (int x = lo; x <= hi; x += 32)
			{
				final ByteVector xl = ByteVector.fromArray(BYTES, XL, 64 + x);
				final ByteVector yl = ByteVector.fromArray(BYTES, YL, turn + x);
				final ByteVector same = (ByteVector) xl.compare(VectorOperators.EQ, yl).toVector();
				final ByteVector pushB = (ByteVector) xl.compare(VectorOperators.EQ, ByteVector.fromArray(BYTES, YR, turn + x)).toVector();
				final ByteVector pushA = (ByteVector) yl.compare(VectorOperators.EQ, ByteVector.fromArray(BYTES, XR, 64 + x)).toVector();
				final ByteVector aloneA = same.or(pushB).and(ByteVector.fromArray(BYTES, YN, turn + x)).and(FLIP).lanewise(VectorOperators.XOR, FREED);
				final ByteVector aloneB = same.or(pushA).and(ByteVector.fromArray(BYTES, XN, 64 + x)).and(FLIP).lanewise(VectorOperators.XOR, FREED);
				ByteVector.fromArray(BYTES, TABLE, row2 + x + 1).max(same.and(FLIP).lanewise(VectorOperators.XOR, NOTHING))
					.min(ByteVector.fromArray(BYTES, TABLE, row1 + x + 1).add(more).max(aloneA))
					.min(ByteVector.fromArray(BYTES, TABLE, row1 + x).add(more).max(aloneB))
					.intoArray(W0, 64 + x);
				pushB.and(FLIP).lanewise(VectorOperators.XOR, NOTHING).intoArray(MA, 64 + x);
				pushA.and(FLIP).lanewise(VectorOperators.XOR, NOTHING).intoArray(MB, 64 + x);
			}

			NOTHING.intoArray(W0, 32 + lo);
			NOTHING.intoArray(W0, 65 + hi);
			for (int x = lo; x <= hi; x += 32)
			{
				final ByteVector a0 = ByteVector.fromArray(BYTES, MA, 64 + x);
				final ByteVector a1 = a0.max(ByteVector.fromArray(BYTES, MA, 65 + x));
				final ByteVector a2 = a1.max(ByteVector.fromArray(BYTES, MA, 66 + x));
				final ByteVector b0 = ByteVector.fromArray(BYTES, MB, 64 + x);
				final ByteVector b1 = b0.max(ByteVector.fromArray(BYTES, MB, 63 + x));
				final ByteVector b2 = b1.max(ByteVector.fromArray(BYTES, MB, 62 + x));
				ByteVector.fromArray(BYTES, W0, 64 + x)
					.min(ByteVector.fromArray(BYTES, W0, 65 + x).add((byte) 1).max(a0))
					.min(ByteVector.fromArray(BYTES, W0, 66 + x).add((byte) 2).max(a1))
					.min(ByteVector.fromArray(BYTES, W0, 67 + x).add((byte) 3).max(a2))
					.min(ByteVector.fromArray(BYTES, W0, 63 + x).add((byte) 1).max(b0))
					.min(ByteVector.fromArray(BYTES, W0, 62 + x).add((byte) 2).max(b1))
					.min(ByteVector.fromArray(BYTES, W0, 61 + x).add((byte) 3).max(b2))
					.min(NOTHING)
					.intoArray(W1, 64 + x);
				a2.max(ByteVector.fromArray(BYTES, MA, 67 + x)).intoArray(QA, 64 + x);
				b2.max(ByteVector.fromArray(BYTES, MB, 61 + x)).intoArray(QB, 64 + x);
			}

			NOTHING.intoArray(W1, 32 + lo);
			NOTHING.intoArray(W1, 65 + hi);
			long chain = 0;
			for (int x = lo; x <= hi; x += 32)
			{
				final ByteVector q0 = ByteVector.fromArray(BYTES, QA, 64 + x);
				final ByteVector q1 = q0.max(ByteVector.fromArray(BYTES, QA, 68 + x));
				final ByteVector q2 = q1.max(ByteVector.fromArray(BYTES, QA, 72 + x));
				final ByteVector p0 = ByteVector.fromArray(BYTES, QB, 64 + x);
				final ByteVector p1 = p0.max(ByteVector.fromArray(BYTES, QB, 60 + x));
				final ByteVector p2 = p1.max(ByteVector.fromArray(BYTES, QB, 56 + x));
				final ByteVector v = ByteVector.fromArray(BYTES, W1, 64 + x)
					.min(ByteVector.fromArray(BYTES, W1, 68 + x).add((byte) 4).max(q0))
					.min(ByteVector.fromArray(BYTES, W1, 72 + x).add((byte) 8).max(q1))
					.min(ByteVector.fromArray(BYTES, W1, 76 + x).add((byte) 12).max(q2))
					.min(ByteVector.fromArray(BYTES, W1, 60 + x).add((byte) 4).max(p0))
					.min(ByteVector.fromArray(BYTES, W1, 56 + x).add((byte) 8).max(p1))
					.min(ByteVector.fromArray(BYTES, W1, 52 + x).add((byte) 12).max(p2))
					.min(NOTHING);
				v.intoArray(TABLE, row + x);
				final ShortVector first = (ShortVector) ByteVector.fromArray(HALF, TABLE, row + x).convertShape(VectorOperators.B2S, SHORTS, 0);
				final ShortVector second = (ShortVector) ByteVector.fromArray(HALF, TABLE, row + x + 16).convertShape(VectorOperators.B2S, SHORTS, 0);
				first.add(half).blend((short) (1 << 14), first.compare(VectorOperators.GE, NONE)).intoArray(WIDE, row + x);
				second.add(half).blend((short) (1 << 14), second.compare(VectorOperators.GE, NONE)).intoArray(WIDE, row + x + 16);
				final long in = hi - x >= 31 ? 0xFFFFFFFFL : (1L << hi - x + 1) - 1;
				chain |= q2.max(ByteVector.fromArray(BYTES, QA, 76 + x)).min(p2.max(ByteVector.fromArray(BYTES, QB, 52 + x)))
					.compare(VectorOperators.LT, (byte) 0).toLong() & in;
				final ByteVector on1 = ByteVector.fromArray(BYTES, TABLE, row1 + x + 1);
				final ByteVector on2 = ByteVector.fromArray(BYTES, TABLE, row1 + x);
				final ByteVector on3 = ByteVector.fromArray(BYTES, TABLE, row2 + x + 1);
				final ByteVector most = v.add(slack);
				fail |= on1.compare(VectorOperators.GT, most).and(on1.compare(VectorOperators.LT, NOTHING))
					.or(on2.compare(VectorOperators.GT, most).and(on2.compare(VectorOperators.LT, NOTHING)))
					.or(on3.compare(VectorOperators.GT, v.add((byte) 2)).and(on3.compare(VectorOperators.LT, NOTHING)))
					.toLong() & in;
			}

			TABLE[row + lo - 1] = NONE;
			TABLE[row + hi + 1] = NONE;
			WIDE[row + lo - 1] = 1 << 14;
			WIDE[row + hi + 1] = 1 << 14;
			if (chain != 0)
			{
				for (int x = hi - 1; x >= lo; x--)
				{
					if (MA[64 + x] < 0 && TABLE[row + x + 1] + 1 < TABLE[row + x])
					{
						TABLE[row + x] = (byte) (TABLE[row + x + 1] + 1);
					}
				}

				for (int x = lo + 1; x <= hi; x++)
				{
					if (MB[64 + x] < 0 && TABLE[row + x - 1] + 1 < TABLE[row + x])
					{
						TABLE[row + x] = (byte) (TABLE[row + x - 1] + 1);
					}
				}

				for (int x = lo; x <= hi; x++)
				{
					final int v = TABLE[row + x];
					WIDE[row + x] = (short) (v >= NONE ? 1 << 14 : v + half);
					final int on1 = TABLE[row1 + x + 1];
					final int on2 = TABLE[row1 + x];
					final int on3 = TABLE[row2 + x + 1];
					if (on1 < NONE && on1 > v + 2 - odd || on2 < NONE && on2 > v + 2 - odd || on3 < NONE && on3 > v + 2)
					{
						fail = 1;
					}
				}
			}
		}

		return fail != 0 ? -1 : TABLE[base] >= NONE ? -2 : TABLE[base] + 128 + (total >> 1);
	}

	// search, region of large areas: bound = largest table value of two robots, or the most
	// steps of a robot alone. always three robots (with two, the third sits at tile 0 with empty records)
	// node = state (3 x 12 bits) | depth << 36 | next node of its list << 48
	private static long chase(final int k, final int root)
	{
		Arrays.fill(HEADS, 0);
		for (int i = k; i < 3; i++)
		{
			for (int d = 0; d < 4; d++)
			{
				RECORD[(i << 14) + d] = 0;
				CELLS[(i << 14) + d] = 0;
			}

			MADE[i << 12] = true;
		}

		NODE[1] = 0;
		HEADS[0] = 1;
		int nodes = 2;
		int used = 0;
		int hash = 53;
		long answer = -1;
		search:
		for (int layer = 0; layer < SPAN; layer++)
		{
			HEADS[layer] = deepest(HEADS[layer]);

			for (int node = HEADS[layer]; node != 0; node = HEADS[layer])
			{
				final long entry = NODE[node];
				HEADS[layer] = (int) (entry >>> 48);
				final long state = entry & (1L << 36) - 1;
				final int depth = (int) (entry >>> 36) & 0xFFF;
				int slot = (int) (state * MIX >>> hash);
				while (DONE[slot] != 0 && DONE[slot] != state + 1)
				{
					slot = slot + 1 & (1 << 64 - hash) - 1;
				}

				if (DONE[slot] != 0)
				{
					continue;
				}

				DONE[slot] = state + 1;
				USED[used++] = slot;
				if (root + layer == depth)
				{
					answer = depth;
					break search;
				}

				if (2 * used > 1 << 64 - hash)
				{
					hash = grow(hash, used);
				}

				if (hash == 0 || nodes + 4 > NODE.length || depth > 4000)
				{
					break search;
				}

				final int id0 = (int) state & 0xFFF;
				final int id1 = (int) (state >>> 12) & 0xFFF;
				final int id2 = (int) (state >>> 24) & 0xFFF;
				if (!(MADE[id0] & MADE[(1 << 12) + id1] & MADE[(2 << 12) + id2]))
				{
					if (!MADE[id0] && !make(0, id0) || !MADE[(1 << 12) + id1] && !make(1, id1) || !MADE[(2 << 12) + id2] && !make(2, id2))
					{
						break search;
					}
				}

				// the four instructions side by side: the states after them, their cells, and the most steps
				// of a robot alone (high half of a word)
				final LongVector a = LongVector.fromArray(LANES, RECORD, 4 * id0);
				final LongVector b = LongVector.fromArray(LANES, RECORD, (1 << 14) + 4 * id1);
				final LongVector c = LongVector.fromArray(LANES, RECORD, (2 << 14) + 4 * id2);
				a.or(b).or(c).and((1L << 36) - 1).intoArray(MOVED, 0);
				LongVector.fromArray(LANES, CELLS, 4 * id0).add(LongVector.fromArray(LANES, CELLS, (1 << 14) + 4 * id1))
					.add(LongVector.fromArray(LANES, CELLS, (2 << 14) + 4 * id2)).intoArray(SUMS, 0);
				a.reinterpretAsInts().max(b.reinterpretAsInts()).max(c.reinterpretAsInts()).intoArray(ALONE, 0);
				final long deeper = (long) (depth + 1) << 36;
				final int ahead = depth + 1 - root;
				for (int d = 0; d < 4; d++)
				{
					final long next = MOVED[d];
					final long cells = SUMS[d];
					final int pair = Math.max(Math.max(WIDE[(int) cells & 0x1FFFFF], WIDE[(int) (cells >>> 21) & 0x1FFFFF]),
						WIDE[(int) (cells >>> 42) & 0x1FFFFF]);
					// to a list nobody reads: a state with no value, and a state that was in work
					final int list = Math.max(layer, Math.min(ahead + Math.max(ALONE[2 * d + 1] >>> 8, pair), SPAN))
						| (int) ((DONE[(int) (next * MIX >>> hash)] ^ next + 1) - 1 >>> 63) << 6;
					NODE[nodes] = next | deeper | (long) HEADS[list] << 48;
					HEADS[list] = nodes;
					nodes += SPAN - 1 - list >>> 31 ^ 1;
				}
			}
		}

		while (used > 0)
		{
			DONE[USED[--used]] = 0;
		}

		return answer;
	}

	// nodes of a list, deepest first (a state deep down is near the shelters): counting sort, returns the first node
	private static int deepest(final int head)
	{
		if (head == 0 || NODE[head] >>> 48 == 0)
		{
			return head;
		}

		int low = 4095;
		int high = 0;
		int count = 0;
		for (int node = head; node != 0; node = (int) (NODE[node] >>> 48))
		{
			final int depth = (int) (NODE[node] >>> 36) & 0xFFF;
			SAME[depth]++;
			low = Math.min(low, depth);
			high = Math.max(high, depth);
			count++;
		}

		// SAME[depth] -> the place behind the last node of this depth
		int sum = 0;
		for (int depth = high; depth >= low; depth--)
		{
			sum += SAME[depth];
			SAME[depth] = sum;
		}

		for (int node = head; node != 0; node = (int) (NODE[node] >>> 48))
		{
			ORDER[--SAME[(int) (NODE[node] >>> 36) & 0xFFF]] = node;
		}

		Arrays.fill(SAME, low, high + 1, 0);
		ORDER[count] = 0;
		for (int i = 0; i < count; i++)
		{
			NODE[ORDER[i]] = NODE[ORDER[i]] & (1L << 48) - 1 | (long) ORDER[i + 1] << 48;
		}

		return ORDER[0];
	}

	private static long generic(final byte[] in)
	{
		final String[] lines = new String(in, StandardCharsets.ISO_8859_1).replace("\r", "").split("\n", -1);
		long product = 1;
		for (int first = 0; first < lines.length; )
		{
			if (lines[first].isEmpty())
			{
				first++;
				continue;
			}

			int last = first;
			int wide = 0;
			while (last < lines.length && !lines[last].isEmpty())
			{
				wide = Math.max(wide, lines[last++].length());
			}

			final int high = last - first;
			final int w = wide + 2;
			final byte[] grid = new byte[w * (high + 2)];
			Arrays.fill(grid, (byte) '#');
			for (int y = 0; y < high; y++)
			{
				System.arraycopy(lines[first + y].getBytes(StandardCharsets.ISO_8859_1), 0, grid, w * (y + 1) + 1, lines[first + y].length());
			}

			product *= region(grid, w);
			first = last;
		}

		return product;
	}

	private static final class Area
	{
		int tiles;
		int way;
		int bits;
		int shift;
		// per tile and instruction: the tile after it, the tile before it or -1
		// per tile: the instructions to the nearest shelter or -1
		int[] next;
		int[] back;
		int[] steps;
		// a tree with one shelter: the instructions of the way robot -> shelter, and per tile the place
		// where the tile comes to that way
		byte[] move;
		boolean[] side;
		int[] place;
	}

	// fewest instructions for all robots of a region, 0 if there's no schedule or no robot
	private static long region(final byte[] grid, final int w)
	{
		final int[] step = {-w, 1, w, -1};
		final int[] number = new int[grid.length];
		final int[] queue = new int[grid.length];
		Arrays.fill(number, -1);
		final ArrayList<Area> areas = new ArrayList<>();
		int shift = 0;
		for (int at = 0; at < grid.length; at++)
		{
			if (grid[at] != '@')
			{
				continue;
			}

			if (number[at] >= 0)
			{
				throw new IllegalArgumentException("two robots in one area");
			}

			int tail = 0;
			queue[tail++] = at;
			number[at] = 0;
			for (int head = 0; head < tail; head++)
			{
				for (int d = 0; d < 4; d++)
				{
					final int to = queue[head] + step[d];
					if (grid[to] != '#' && number[to] < 0)
					{
						if (grid[to] == '@')
						{
							throw new IllegalArgumentException("two robots in one area");
						}

						number[to] = tail;
						queue[tail++] = to;
					}
				}
			}

			final Area a = new Area();
			a.tiles = tail;
			a.next = new int[4 * tail];
			a.back = new int[4 * tail];
			a.steps = new int[tail];
			Arrays.fill(a.steps, -1);
			int doors = 0;
			int shelters = 0;
			int shelter = -1;
			final int[] walk = new int[tail];
			for (int t = 0; t < tail; t++)
			{
				for (int d = 0; d < 4; d++)
				{
					final int to = queue[t] + step[d];
					final int from = queue[t] - step[d];
					a.next[4 * t + d] = grid[to] != '#' ? number[to] : t;
					a.back[4 * t + d] = grid[from] != '#' ? number[from] : -1;
					doors += grid[to] != '#' ? 1 : 0;
				}

				if (grid[queue[t]] == 'S')
				{
					a.steps[t] = 0;
					walk[shelters++] = t;
					shelter = t;
				}
			}

			for (int head = 0, end = shelters; head < end; head++)
			{
				final int t = walk[head];
				for (int d = 0; d < 4; d++)
				{
					final int from = a.back[4 * t + d];
					if (from >= 0 && a.steps[from] < 0)
					{
						a.steps[from] = a.steps[t] + 1;
						walk[end++] = from;
					}
				}
			}

			if (a.steps[0] < 0)
			{
				return 0;
			}

			// a tree with one shelter has one way from every tile to the shelter
			if (doors == 2 * (tail - 1) && shelters == 1)
			{
				a.way = a.steps[0];
				a.move = new byte[a.way + 1];
				a.side = new boolean[a.way + 1];
				a.place = new int[tail];
				Arrays.fill(a.place, -1);
				for (int t = 0, x = 0; ; x++)
				{
					// a door off the way: more doors than the door on and the door back
					int open = 0;
					int on = t;
					for (int d = 0; d < 4; d++)
					{
						final int to = a.next[4 * t + d];
						open += to != t ? 1 : 0;
						if (to != t && a.steps[to] < a.steps[t])
						{
							a.move[x] = (byte) d;
							on = to;
						}
					}

					a.place[t] = x;
					a.side[x] = open > (x == 0 || t == shelter ? 1 : 2);
					if (t == shelter)
					{
						break;
					}

					t = on;
				}

				// a tile off the way comes to the way where the tile before it does (tiles in the order of their steps)
				for (int i = 0; i < tail; i++)
				{
					final int t = walk[i];
					if (a.place[t] < 0)
					{
						for (int d = 0; d < 4; d++)
						{
							final int to = a.next[4 * t + d];
							if (to != t && a.steps[to] < a.steps[t])
							{
								a.place[t] = a.place[to];
							}
						}
					}
				}
			}

			a.bits = Math.max(1, 32 - Integer.numberOfLeadingZeros(tail - 1));
			a.shift = shift;
			shift += a.bits;
			areas.add(a);
			for (int t = 0; t < tail; t++)
			{
				number[queue[t]] = Integer.MAX_VALUE;
			}
		}

		final int robots = areas.size();
		if (robots == 0)
		{
			return 0;
		}

		if (robots == 1)
		{
			return areas.get(0).steps[0];
		}

		if (shift > 63)
		{
			throw new IllegalArgumentException("region too large");
		}

		// per two robots a table of a bound: the fewest instructions for the two from every pair of
		// tiles, or, when the pairs are too many and the areas are trees, a bound from their two ways
		final Area[] area = areas.toArray(new Area[0]);
		final int pairs = robots * (robots - 1) / 2;
		final short[][] table = new short[pairs][];
		final short[][] other = new short[pairs][];
		final boolean[] ways = new boolean[pairs];
		final int[] one = new int[pairs];
		final int[] two = new int[pairs];
		final int[] width = new int[pairs];
		for (int i = 0, p = 0; i < robots; i++)
		{
			for (int j = i + 1; j < robots; j++, p++)
			{
				final Area a = area[i];
				final Area b = area[j];
				one[p] = i;
				two[p] = j;
				if ((long) a.tiles * b.tiles > PAIRS && a.move != null && b.move != null)
				{
					ways[p] = true;
					width[p] = b.way + 1;
					table[p] = together(a, b, true);
					other[p] = together(b, a, true);
				}
				else
				{
					if ((long) a.tiles * b.tiles > 1 << 22)
					{
						throw new IllegalArgumentException("region too large");
					}

					width[p] = b.tiles;
					table[p] = exact(a, b);
				}
			}
		}

		if (robots == 2 && !ways[0])
		{
			final int steps = table[0][0];
			return steps < 0 ? 0 : steps;
		}

		return search(area, table, other, ways, one, two, width);
	}

	// fewest instructions for two robots from every pair of tiles: a walk backwards from the
	// pairs of shelters. -1: no schedule
	private static short[] exact(final Area a, final Area b)
	{
		final int n = b.tiles;
		final short[] steps = new short[a.tiles * n];
		Arrays.fill(steps, (short) -1);
		// a pair in the queue = its place in the table, with the tile of a above it
		final long[] queue = new long[a.tiles * n];
		final int[] back = a.back;
		final int[] next = a.next;
		final int[] other = b.back;
		final int[] after = b.next;
		int tail = 0;
		for (int s = 0; s < a.tiles; s++)
		{
			for (int t = 0; t < n && a.steps[s] == 0; t++)
			{
				if (b.steps[t] == 0)
				{
					steps[s * n + t] = 0;
					queue[tail++] = (long) s << 32 | s * n + t;
				}
			}
		}

		for (int head = 0; head < tail; head++)
		{
			final int s = (int) (queue[head] >>> 32);
			final int cell = (int) queue[head];
			final int t = cell - s * n;
			final short more = (short) (steps[cell] + 1);
			for (int d = 0; d < 4; d++)
			{
				// before the instruction a robot was one tile back, or it was here and stood at a wall
				final int s1 = back[4 * s + d];
				final int t1 = other[4 * t + d];
				final boolean wall = next[4 * s + d] == s;
				final boolean stood = after[4 * t + d] == t;
				if (s1 >= 0)
				{
					if (t1 >= 0 && steps[s1 * n + t1] < 0)
					{
						steps[s1 * n + t1] = more;
						queue[tail++] = (long) s1 << 32 | s1 * n + t1;
					}

					if (stood && steps[s1 * n + t] < 0)
					{
						steps[s1 * n + t] = more;
						queue[tail++] = (long) s1 << 32 | s1 * n + t;
					}
				}

				if (wall && t1 >= 0 && steps[cell - t + t1] < 0)
				{
					steps[cell - t + t1] = more;
					queue[tail++] = (long) s << 32 | cell - t + t1;
				}
			}
		}

		return steps;
	}

	// bound for 2 robots in two trees: any walk to the shelter passes the doors of the one way in order, so a schedule
	// holds both ways as subsequences -> >= their shortest common supersequence. [x, y] = that length for what's left
	// (tile off the way = the place where it joins). on top: an instruction that takes a on and is b's way back takes
	// b one back if b's tile has no door off the way; only a bound if no cell < the cell one place on, else plain SCS
	private static short[] together(final Area a, final Area b, final boolean back)
	{
		final int rows = a.way + 1;
		final int n = b.way + 1;
		final short[] steps = new short[rows * n];
		// per instruction and place of b: where the instruction takes b when it takes a on: one place
		// on, one place back or nowhere
		final byte[][] shift = new byte[4][n];
		for (int d = 0; d < 4; d++)
		{
			for (int y = 0; y < n; y++)
			{
				shift[d][y] = (byte) (y < b.way && b.move[y] == d ? 1 : back && y > 0 && (b.move[y - 1] ^ 2) == d && !b.side[y] ? -1 : 0);
			}
		}

		for (int y = b.way - 1, row = a.way * n; y >= 0; y--)
		{
			steps[row + y] = (short) (b.way - y);
		}

		int bad = 0;
		for (int x = a.way - 1; x >= 0; x--)
		{
			final byte[] s = shift[a.move[x]];
			final int row = x * n;
			final int below = row + n;
			int next = steps[below + b.way + s[b.way]] + 1;
			bad |= next - steps[below + b.way];
			steps[row + b.way] = (short) next;
			for (int y = b.way - 1; y >= 0; y--)
			{
				// a goes on, or b goes on and a stays
				final int least = Math.min(steps[below + y + s[y]], next) + 1;
				bad |= least - steps[below + y] | least - next;
				steps[row + y] = (short) least;
				next = least;
			}
		}

		return bad >= 0 || !back ? steps : together(a, b, false);
	}

	// state = tile of every robot, bound = largest bound of two of its robots; least instructions + bound goes first
	// the bound never drops by more than one per instruction -> a state is done the first time it comes out
	private static long search(final Area[] area, final short[][] table, final short[][] other, final boolean[] ways, final int[] one, final int[] two, final int[] width)
	{
		final int robots = area.length;
		final int pairs = table.length;
		final int[] tile = new int[robots];
		final int[] to = new int[robots];
		long first = 0;
		long[][] open = new long[1024][];
		int[][] depth = new int[1024][];
		int[] count = new int[1024];
		long[] done = new long[1 << 12];
		int used = 0;
		int sum = bound(area, table, other, ways, one, two, width, tile);
		if (sum < 0)
		{
			return 0;
		}

		open[sum] = new long[16];
		depth[sum] = new int[16];
		open[sum][0] = first;
		count[sum] = 1;
		for (; sum < open.length; sum++)
		{
			while (count[sum] > 0)
			{
				final long state = open[sum][--count[sum]];
				final int steps = depth[sum][count[sum]];
				// a state is done when it comes out the first time
				// slot: state * 2^64 / golden ratio, top bits (Fibonacci hash)
				int slot = (int) (state * 0x9E3779B97F4A7C15L >>> 40) & done.length - 1;
				while (done[slot] != 0 && done[slot] != state + 1)
				{
					slot = slot + 1 & done.length - 1;
				}

				if (done[slot] != 0)
				{
					continue;
				}

				done[slot] = state + 1;
				if (2 * ++used > done.length)
				{
					final long[] old = done;
					done = new long[2 * old.length];
					for (final long key : old)
					{
						if (key != 0)
						{
							int s = (int) ((key - 1) * 0x9E3779B97F4A7C15L >>> 40) & done.length - 1;
							while (done[s] != 0)
							{
								s = s + 1 & done.length - 1;
							}

							done[s] = key;
						}
					}
				}

				if (sum == steps)
				{
					return steps;
				}

				for (int i = 0; i < robots; i++)
				{
					tile[i] = (int) (state >>> area[i].shift) & (1 << area[i].bits) - 1;
				}

				for (int d = 0; d < 4; d++)
				{
					long after = 0;
					for (int i = 0; i < robots; i++)
					{
						to[i] = area[i].next[4 * tile[i] + d];
						after |= (long) to[i] << area[i].shift;
					}

					if (after == state)
					{
						continue;
					}

					final int rest = bound(area, table, other, ways, one, two, width, to);
					if (rest < 0)
					{
						continue;
					}

					final int f = steps + 1 + rest;
					if (f >= open.length)
					{
						final int size = Math.max(2 * open.length, f + 1);
						open = Arrays.copyOf(open, size);
						depth = Arrays.copyOf(depth, size);
						count = Arrays.copyOf(count, size);
					}

					if (open[f] == null)
					{
						open[f] = new long[16];
						depth[f] = new int[16];
					}
					else if (count[f] == open[f].length)
					{
						open[f] = Arrays.copyOf(open[f], 2 * count[f]);
						depth[f] = Arrays.copyOf(depth[f], 2 * count[f]);
					}

					open[f][count[f]] = after;
					depth[f][count[f]++] = steps + 1;
				}
			}
		}

		return 0;
	}

	// bound of a state: the most a robot alone or two robots need. -1: two of them have no schedule
	private static int bound(final Area[] area, final short[][] table, final short[][] other, final boolean[] ways, final int[] one, final int[] two, final int[] width, final int[] tile)
	{
		int most = 0;
		for (int i = 0; i < area.length; i++)
		{
			most = Math.max(most, area[i].steps[tile[i]]);
		}

		for (int p = 0; p < table.length; p++)
		{
			final int s = tile[one[p]];
			final int t = tile[two[p]];
			final int x = ways[p] ? area[one[p]].place[s] : s;
			final int y = ways[p] ? area[two[p]].place[t] : t;
			final int steps = ways[p] ? Math.max(table[p][x * width[p] + y], other[p][y * (area[one[p]].way + 1) + x]) : table[p][x * width[p] + y];
			if (steps < 0)
			{
				return -1;
			}

			most = Math.max(most, steps);
		}

		return most;
	}
}
