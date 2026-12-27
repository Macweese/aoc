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

import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.VectorMask;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorShuffle;
import jdk.incubator.vector.VectorSpecies;

/**
 *  Day 10: Icy Expanse  Part 1
 *  product over the regions of the fewest instructions that bring every robot to a shelter
 *
 *  every robot is alone in a closed area with one shelter and the area is a tree of rooms, so the
 *  way from robot to shelter is what is left when the dead ends are pruned again and again
 *  -> no search, no distances, only a count of the rooms that are left: a way of n rooms is
 *  2 (n - 1) instructions
 *  the doors of a row of rooms are the bits of two words (east, south), taken out of the text
 *  with movemasks + pext
 *  a step works on four rows at once: a dead end along a row goes in one piece (the vpaddq carry
 *  runs through the corridor) and every room with one door goes; odd and even positions by turns
 *  until two half turns change nothing
 *  no walk over what is left: the areas are side by side, so "one robot and one shelter in every
 *  area" is a few masks over the columns, and with n - 1 doors for n rooms the way that is left
 *  in an area can only be the one from its robot to its shelter
 *
 *  NOTE: a region is up to 127 x 503 tiles, areas side by side, the text up to 64 regions and
 *  65,536 bytes; any other text, or an area that is no tree with one robot and one shelter, goes
 *  the generic way (a search from every robot to its nearest shelter, tile by tile)
 *  "tree" is a count (n rooms, n - 1 doors), a gate and no validator: rooms that are closed off
 *  from the robot AND hold exactly one ring pass it, and that ring is then counted as a way
 */
public class Part1
{
	private static final VectorSpecies<Byte> BYTES = ByteVector.SPECIES_256;
	private static final VectorSpecies<Long> LANES = LongVector.SPECIES_256;
	// text sits in a copy with room around it; a region has 4 DEPTH rows of rooms at most
	private static final int FRONT = 256;
	private static final int LENGTH = 1 << 16;
	private static final int REGIONS = 64;
	private static final int DEPTH = 63;
	private static final int JUNK = 4 * (DEPTH + 2) + 3;
	private static final byte[] TEXT = new byte[FRONT + LENGTH + 512];
	private static final int[] START = new int[REGIONS];
	private static final int[] WIDE = new int[REGIONS];
	private static final int[] HIGH = new int[REGIONS];
	private static final int[] STRIDE = new int[REGIONS];
	// rooms of one region, a word per row and a bit per room: doors east, doors south, rooms with a robot or shelter
	// four rows side by side: row r = lane r / k of position r % k + 1, a position = four words
	// position 0 of SOUTH has, per lane, the row above its first row a second time
	private static final long[] EAST = new long[4 * (DEPTH + 3)];
	private static final long[] SOUTH = new long[4 * (DEPTH + 3)];
	private static final long[] HOLD = new long[4 * (DEPTH + 3)];
	private static final int[] IN = new int[DEPTH + 1];
	private static final long[] SUMS = new long[8];
	private static final long EVEN = 0x5555555555555555L;
	private static final long ODD = 0xAAAAAAAAAAAAAAAAL;

	private static final ByteVector WALL = ByteVector.broadcast(BYTES, (byte) '#');
	private static final ByteVector PATH = ByteVector.broadcast(BYTES, (byte) '.');
	private static final ByteVector SPACE = ByteVector.broadcast(BYTES, (byte) ' ');
	private static final ByteVector ROBOT = ByteVector.broadcast(BYTES, (byte) '@');
	private static final ByteVector SAFE = ByteVector.broadcast(BYTES, (byte) 'S');
	private static final LongVector ZERO = LongVector.zero(LANES);
	private static final LongVector ONES = LongVector.broadcast(LANES, -1L);
	private static final VectorShuffle<Long> UP = VectorShuffle.fromValues(LANES, 0, 0, 1, 2);
	private static final VectorShuffle<Long> DOWN = VectorShuffle.fromValues(LANES, 1, 2, 3, 3);
	private static final LongVector LAST = LongVector.fromArray(LANES, new long[]{0, 0, 0, -1L}, 0);

	static void main(String[] args) throws java.io.IOException
	{
		assert solve(("###################\n#@#...#@....#@....#\n#.#.#.#.###.#.#####\n#...#.#.#.#.#.#...#\n#.#####.#.#.#.#.#.#\n#....S#...#S#...#S#\n###################\n\n"
			+ "#########################\n#@..#.#@....#@..#.#@....#\n#.###.#.#####.#.#.#####.#\n#.....#.#...#.#.#.#.#...#\n#####.#.#.###.###.#.#.###\n#....S#....S#....S#....S#\n#########################\n\n"
			+ "#########################\n#@..#...#@....#.#@......#\n#.#.#.#.#.#####.#.#.#####\n#.#...#.#.#.....#.#.....#\n#.#######.#.###.#.#####.#\n#...#...#.#...#.#.#...#.#\n#.#.#.###.###.#.#.###.#.#\n#.#....S#.....#S#...#..S#\n#########################\n").getBytes()) == 48384;

		final byte[] in = args.length > 0
			? java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0]))
			: System.in.readAllBytes();
		IO.println(solve(in));
	}

	static long solve(final byte[] in)
	{
		final long fast = fast(in);
		return fast >= 0 ? fast : generic(in);
	}

	// regions of rooms and doors where every way is alone in a tree, -1 for any other text
	private static long fast(final byte[] in)
	{
		final byte[] text = TEXT;
		final int n = in.length;
		if (n > LENGTH)
		{
			return -1;
		}

		System.arraycopy(in, 0, text, FRONT, n);
		for (int i = 0; i < 512; i += 32)
		{
			ByteVector.zero(BYTES).intoArray(text, FRONT + n + i);
		}

		int regions = 0;
		long bad = 0;
		for (int pos = FRONT; pos < FRONT + n; )
		{
			if (text[pos] == '\n' || text[pos] == '\r')
			{
				pos++;
				continue;
			}

			// first line of a region ends at the first byte below a space
			int wide = 0;
			long ends;
			do
			{
				ends = SPACE.compare(VectorOperators.GT, ByteVector.fromArray(BYTES, text, pos + wide)).toLong();
				wide += 32;
			}
			while (ends == 0 && wide < 128);

			wide += Long.numberOfTrailingZeros(ends) - 32;
			final int eol = text[pos + wide] == '\r' ? 2 : 1;
			final int stride = wide + eol;
			int high = 0;
			int end = pos;
			for (;;)
			{
				// a line: wall at its end, then a line end or the end of the text
				if (end + wide > FRONT + n || regions == REGIONS)
				{
					return -1;
				}

				bad |= text[end + wide - 1] ^ '#';
				high++;
				end += wide;
				if (end == FRONT + n)
				{
					break;
				}

				if (eol == 2 ? text[end] != '\r' || text[end + 1] != '\n' : text[end] != '\n')
				{
					return -1;
				}

				end += eol;
				if (end == FRONT + n || text[end] == '\n' || text[end] == '\r')
				{
					break;
				}
			}

			if (wide < 3 || wide > 127 || (wide & high & 1) == 0 || high < 3 || high > 8 * DEPTH)
			{
				return -1;
			}

			START[regions] = pos;
			WIDE[regions] = wide;
			HIGH[regions] = high;
			STRIDE[regions] = stride;
			regions++;
			pos = end;
		}

		if (regions == 0)
		{
			return -1;
		}

		long product = 1;
		for (int g = 0; g < regions; g++)
		{
			final int high = HIGH[g];
			final int rows = high >> 1;
			final int k = rows + 3 >> 2;
			if ((bad | read(START[g], WIDE[g], high, STRIDE[g], k)) != 0)
			{
				return -1;
			}

			strip(k);
			final long steps = wrong(k) ? -1 : count(k);
			if (steps < 0)
			{
				return -1;
			}

			product *= steps;
		}

		return product;
	}

	private static long read(final int start, final int wide, final int high, final int stride, final int k)
	{
		final byte[] text = TEXT;
		final long[] east = EAST;
		final long[] south = SOUTH;
		final long[] hold = HOLD;
		// last tile of a line is a wall ; the line reader saw it
		// the tiles in front of it are two masks of 64
		final int tiles = wide - 1;
		final int halves = tiles > 64 ? 2 : 1;
		final long first = tiles >= 64 ? -1L : (1L << tiles) - 1;
		final long second = tiles > 64 ? (1L << tiles - 64) - 1 : 0;
		final long doors = (1L << (wide >> 1) - 1) - 1;
		long bad = 0;
		long join = 0;
		long robotAt = 0;
		long safeAt = 0;
		int doorCount = 0;
		int robotCount = 0;
		int safeCount = 0;
		int lane = 0;
		int p = 1;
		int last = JUNK;
		for (int y = 0; y < high; y++)
		{
			final int line = start + y * stride;
			if ((y & 1) == 0)
			{
				// row of walls: a tile between two rooms is a wall or a door, the corner tiles are walls
				long s = 0;
				for (int half = 0; half < halves; half++)
				{
					final int at = line + 64 * half;
					final long mask = half == 0 ? first : second;
					ByteVector tile = ByteVector.fromArray(BYTES, text, at);
					VectorMask<Byte> wall = tile.compare(VectorOperators.EQ, WALL);
					long walls = wall.toLong();
					long any = wall.or(tile.compare(VectorOperators.EQ, PATH)).toLong();
					if (half == 0 ? tiles > 32 : tiles > 96)
					{
						tile = ByteVector.fromArray(BYTES, text, at + 32);
						wall = tile.compare(VectorOperators.EQ, WALL);
						walls |= wall.toLong() << 32;
						any |= wall.or(tile.compare(VectorOperators.EQ, PATH)).toLong() << 32;
					}

					bad |= (~any | ~walls & EVEN) & mask;
					s |= Long.compress(~walls & mask, ODD) << 32 * half;
				}

				// first and last row have no door
				bad |= s & (y - 1 | high - 2 - y) >> 31;
				south[last] = s;
				doorCount += Long.bitCount(s);
			}
			else
			{
				// row of rooms: a room is no wall, a robot or a shelter is in a room
				long x = 0;
				long h = 0;
				long safe = 0;
				for (int half = 0; half < halves; half++)
				{
					final int at = line + 64 * half;
					final long mask = half == 0 ? first : second;
					ByteVector tile = ByteVector.fromArray(BYTES, text, at);
					VectorMask<Byte> wall = tile.compare(VectorOperators.EQ, WALL);
					VectorMask<Byte> shelters = tile.compare(VectorOperators.EQ, SAFE);
					VectorMask<Byte> special = shelters.or(tile.compare(VectorOperators.EQ, ROBOT));
					long walls = wall.toLong();
					long specials = special.toLong();
					long safes = shelters.toLong();
					long any = wall.or(special).or(tile.compare(VectorOperators.EQ, PATH)).toLong();
					if (half == 0 ? tiles > 32 : tiles > 96)
					{
						tile = ByteVector.fromArray(BYTES, text, at + 32);
						wall = tile.compare(VectorOperators.EQ, WALL);
						shelters = tile.compare(VectorOperators.EQ, SAFE);
						special = shelters.or(tile.compare(VectorOperators.EQ, ROBOT));
						walls |= wall.toLong() << 32;
						specials |= special.toLong() << 32;
						safes |= shelters.toLong() << 32;
						any |= wall.or(special).or(tile.compare(VectorOperators.EQ, PATH)).toLong() << 32;
					}

					bad |= (~any | walls & ODD | specials & EVEN) & mask;
					x |= Long.compress(walls, EVEN) << 32 * half;
					h |= Long.compress(specials & mask, ODD) << 32 * half;
					safe |= Long.compress(safes & mask, ODD) << 32 * half;
				}

				// bit c of x = the wall to the west of room c
				bad |= ~x & 1;
				last = 4 * p + lane;
				final long e = ~x >>> 1 & doors;
				east[last] = e;
				hold[last] = h;
				join |= e;
				robotAt |= h ^ safe;
				safeAt |= safe;
				doorCount += Long.bitCount(e);
				robotCount += Long.bitCount(h ^ safe);
				safeCount += Long.bitCount(safe);
				if (++p > k)
				{
					p = 1;
					lane++;
				}
			}
		}

		// places with no row; then, per lane, the row above its first row
		for (; lane < 4; lane++, p = 1)
		{
			for (; p <= k; p++)
			{
				east[4 * p + lane] = 0;
				south[4 * p + lane] = 0;
				hold[4 * p + lane] = 0;
			}
		}

		south[0] = 0;
		south[1] = south[4 * k];
		south[2] = south[4 * k + 1];
		south[3] = south[4 * k + 2];
		// areas side by side: an area starts at a column of rooms with no door west in any row. each has a robot and
		// a shelter column, no more of them than areas, n - 1 doors for n rooms -> a way that's left = robot to shelter
		final long rooms = (1L << (wide >> 1)) - 1;
		int areas = 0;
		for (long from = rooms & ~(join << 1); from != 0; from &= from - 1)
		{
			final long next = from & from - 1;
			final long area = (next & -next) - (from & -from) & rooms;
			bad |= ((robotAt & area) - 1 | (safeAt & area) - 1) >>> 63;
			areas++;
		}

		return bad | robotCount ^ areas | safeCount ^ areas | doorCount ^ (wide >> 1) * (high >> 1) - areas;
	}

	// a room with one door that's no robot / shelter is on no way: it goes with its door, again and again
	// step = four rows: a dead end along the row goes in one piece east (an add) + two rooms west, then one-door rooms
	private static void strip(final int k)
	{
		final long[] east = EAST;
		final long[] south = SOUTH;
		final long[] hold = HOLD;
		final int[] order = IN;
		final long[] sums = SUMS;
		// a step reads and writes its own row + the doors of the row above -> the odd positions don't wait for each
		// other, same for the even ones: a turn = odd positions, then even positions
		final int odd = k + 1 >> 1;
		for (int j = 0; j < k; j++)
		{
			order[j] = j < odd ? 8 * j + 4 : 8 * (j - odd) + 8;
		}

		final LongVector ones = ONES;
		ones.intoArray(sums, 0);
		ones.intoArray(sums, 4);
		for (int half = 0, quiet = 0; ; half ^= k > 1 ? 1 : 0)
		{
			LongVector sum = ZERO;
			{
				for (int j = half == 0 ? 0 : odd, end = half == 0 ? odd : k; j < end; j++)
				{
					final int i = order[j];
					final LongVector n = LongVector.fromArray(LANES, south, i - 4);
					final LongVector e = LongVector.fromArray(LANES, east, i);
					final LongVector s = LongVector.fromArray(LANES, south, i);
					final LongVector h = LongVector.fromArray(LANES, hold, i);
					// corridor room of the row: no door north or south, no robot, no shelter
					final LongVector t = s.or(h);
					final LongVector v = n.or(t);
					final LongVector open = v.lanewise(VectorOperators.XOR, ones);
					final LongVector w = e.lanewise(VectorOperators.LSHL, 1);
					// door east and none west: it goes, and so do the rooms to the east of it
					final LongVector x = e.and(open);
					final LongVector seed = x.lanewise(VectorOperators.XOR, x.and(w));
					final LongVector fill = x.lanewise(VectorOperators.XOR, x.and(x.add(seed)));
					// door west and none east: it goes, and one such room to the west of it
					final LongVector y = open.and(w);
					final LongVector g = y.lanewise(VectorOperators.XOR, y.and(e));
					final LongVector west = g.or(y.and(g.lanewise(VectorOperators.LSHR, 1)));
					final LongVector e2 = e.lanewise(VectorOperators.XOR, fill.or(west.lanewise(VectorOperators.LSHR, 1)));
					// a door stays if the rooms on its two sides have another door, or a robot or a shelter
					final LongVector w2 = e2.lanewise(VectorOperators.LSHL, 1);
					final LongVector along = e2.or(w2);
					final LongVector n2 = n.and(t.or(along));
					final LongVector s2 = s.and(n.or(h).or(along));
					final LongVector e3 = e2.and(v.or(w2)).and(v.or(e2).lanewise(VectorOperators.LSHR, 1));
					n2.intoArray(south, i - 4);
					s2.intoArray(south, i);
					e3.intoArray(east, i);
					sum = sum.add(n2).add(s2.add(e3));
				}

				// row above a lane = last row of the lane before it: a door is there if both have it
				final LongVector above = LongVector.fromArray(LANES, south, 0);
				final LongVector below = LongVector.fromArray(LANES, south, 4 * k);
				above.and(below.rearrange(UP)).intoArray(south, 0);
				below.and(above.rearrange(DOWN).or(LAST)).intoArray(south, 4 * k);
			}

			// steps only take doors away -> the sum of what a half writes stays the same only if every step wrote what
			// it wrote last time. done when that holds for the odd and the even half, one after the other
			final LongVector before = LongVector.fromArray(LANES, sums, 4 * half);
			sum.intoArray(sums, 4 * half);
			if (sum.compare(VectorOperators.EQ, before).toLong() != 15)
			{
				quiet = 0;
			}
			else if (++quiet > 1 || k == 1)
			{
				return;
			}
		}
	}

	// true if a robot or a shelter has not one door, or another room has not two doors or none
	private static boolean wrong(final int k)
	{
		final long[] east = EAST;
		final long[] south = SOUTH;
		final long[] hold = HOLD;
		LongVector fault = ZERO;
		for (int i = 4; i <= 4 * k; i += 4)
		{
			final LongVector n = LongVector.fromArray(LANES, south, i - 4);
			final LongVector e = LongVector.fromArray(LANES, east, i);
			final LongVector s = LongVector.fromArray(LANES, south, i);
			final LongVector h = LongVector.fromArray(LANES, hold, i);
			final LongVector w = e.lanewise(VectorOperators.LSHL, 1);
			final LongVector a = n.lanewise(VectorOperators.XOR, e);
			final LongVector b = n.and(e);
			final LongVector c = w.lanewise(VectorOperators.XOR, s);
			final LongVector d = w.and(s);
			// door count of a room: planes of 1 and 2, and 4 is b and d
			final LongVector one = a.lanewise(VectorOperators.XOR, c);
			final LongVector two = b.lanewise(VectorOperators.XOR, d).lanewise(VectorOperators.XOR, a.and(c));
			fault = fault.or(b.and(d)).or(one.and(two)).or(h.lanewise(VectorOperators.XOR, one)).or(h.and(two));
		}

		return fault.compare(VectorOperators.EQ, ZERO).toLong() != 15;
	}

	// instructions of the ways that are left: two per room, less two per way (a robot and a shelter)
	private static long count(final int k)
	{
		final long[] east = EAST;
		final long[] south = SOUTH;
		final long[] hold = HOLD;
		int steps = 0;
		for (int i = 4; i < 4 * k + 4; i++)
		{
			final long e = east[i];
			final long h = hold[i];
			steps += 2 * Long.bitCount(south[i - 4] | e | e << 1 | south[i] | h) - Long.bitCount(h);
		}

		return steps;
	}

	// generic: for every robot the steps to its nearest shelter, tile by tile; a robot with no way counts 0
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

			final int[] queue = new int[grid.length];
			final int[] steps = new int[grid.length];
			long sum = 0;
			for (int at = 0; at < grid.length; at++)
			{
				if (grid[at] != '@')
				{
					continue;
				}

				Arrays.fill(steps, -1);
				int head = 0;
				int tail = 0;
				queue[tail++] = at;
				steps[at] = 0;
				while (head < tail)
				{
					final int t = queue[head++];
					if (grid[t] == 'S')
					{
						sum += steps[t];
						break;
					}

					for (final int d : new int[]{-w, 1, w, -1})
					{
						if (grid[t + d] != '#' && steps[t + d] < 0)
						{
							steps[t + d] = steps[t] + 1;
							queue[tail++] = t + d;
						}
					}
				}
			}

			product *= sum;
			first = last;
		}

		return product;
	}
}
