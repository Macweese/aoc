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

package DAY09.java;

import java.nio.charset.StandardCharsets;
import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.IntVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.ShortVector;
import jdk.incubator.vector.VectorMask;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorShuffle;
import jdk.incubator.vector.VectorSpecies;

/**
 *  Day 9: Peaceful Parlor  Part 2
 *  print time of the board when all traces are one closed loop
 *
 *  the two rules of part 1 on the same bit planes, plus the loop rule: all traces are one closed
 *  loop, so the two ends of a path can't be linked as long as the path is not the whole loop
 *  a path is kept by its ends only: END[t] = the tile at the other end, so a link joins two paths
 *  with two loads and two stores, and "the two ends are side by side" is a compare of two numbers
 *  (tile = y << 8 | x)
 *  the paths of the first links aren't built link by link: a run of links in a row is a small
 *  number per tile (32 tiles at a time), a run between rows is one join
 *  then rounds: loop rule for all paths (16 ends per compare), the rows with a mark come to rest
 *  again, the new links are joined, until nothing is open. Every step is one of the three rules,
 *  so a board that ends as one closed loop is the only answer
 *
 *  NOTE: fast path = up to 191 x 255 tiles, the eight tile characters, rows of one length, LF or
 *  CRLF, needs AVX2 and BMI2; any other text or a board the three rules don't fix goes the generic
 *  way (-1 if a trace stays open)
 */
public class Part2
{
	private static final VectorSpecies<Byte> BYTES = ByteVector.SPECIES_256;
	private static final VectorSpecies<Long> WORDS = LongVector.SPECIES_256;
	private static final VectorSpecies<Short> NUMBERS = ShortVector.SPECIES_256;
	private static final VectorSpecies<Integer> FOURS = IntVector.SPECIES_256;
	// a board row = 256 bits in four lanes: a 1-bit shift takes its carry from the lane beside it
	private static final VectorShuffle<Long> LEFT = VectorShuffle.fromValues(LongVector.SPECIES_256, 3, 0, 1, 2);
	private static final VectorShuffle<Long> RIGHT = VectorShuffle.fromValues(LongVector.SPECIES_256, 1, 2, 3, 3);
	private static final LongVector ONE = LongVector.fromArray(LongVector.SPECIES_256, new long[]{1, 0, 0, 0}, 0);

	// last lane of a row stays 0 -> the carry of a shift needs no mask
	private static final int WIDE = 191;
	private static final int HIGH = 255;
	private static final byte[] TEXT = new byte[(WIDE + 2) * HIGH + 256];
	// a row is five planes of four words, bit x = tile x: link right on / off, link up on / off,
	// and the tiles that are no obstruction. link down = link up of the next row
	private static final int ROFF = 4;
	private static final int UON = 8;
	private static final int UOFF = 12;
	private static final int OPEN = 16;
	private static final int NEXT = 20;
	private static final long[] BOARD = new long[NEXT * (HIGH + 2)];
	private static final long[] ROW = new long[4];
	private static final long[] EDGE = new long[4];
	private static final long[] TILES = new long[64];
	private static final long[] MARKS = new long[8];
	private static final int[] ROWS = new int[HIGH + 8];
	// tile x of row y = y << 8 | x; END[t] = the tile at the other end of the path t is an end of
	private static final char[] END = new char[(HIGH + 2 << 8) + 64];
	// links the paths know: right and up, four words each per row
	private static final long[] KNOWN = new long[8 * (HIGH + 2)];
	// a list of links + a list of pairs of ends (two 16-bit tiles each), and the count of closed loops
	private static final int[] LIST = new int[1 << 17];
	private static final int[] PAIR = new int[1 << 17];
	private static int closed;
	// by 9 bits of the difference of two tiles: 1 if they can be side by side in a row or one above the other
	private static final byte[] SIDE = new byte[512];

	static
	{
		SIDE[1] = SIDE[511] = SIDE[256] = 1;
	}

	private static final ShortVector COUNT = ShortVector.fromArray(ShortVector.SPECIES_256, new short[]{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}, 0);
	private static final ShortVector SIXTEEN = ShortVector.broadcast(NUMBERS, (short) 16);
	private static final ShortVector GROUP = ShortVector.broadcast(NUMBERS, (short) 32);
	private static final ShortVector BESIDE = ShortVector.broadcast(NUMBERS, (short) -1);
	private static final ShortVector BELOW = ShortVector.broadcast(NUMBERS, (short) -256);
	// 32 bits -> 32 bytes: four bits per lane, * 0x00204081 (1 + 2^7 + 2^14 + 2^21) moves bit i to
	// bit 8 i = the four bytes of the lane
	private static final IntVector NIBBLE = IntVector.fromArray(FOURS, new int[]{0, 4, 8, 12, 16, 20, 24, 28}, 0);
	private static final IntVector FOUR = IntVector.broadcast(FOURS, 15);
	private static final IntVector SPREAD = IntVector.broadcast(FOURS, 0x00204081);
	private static final IntVector BYTE = IntVector.broadcast(FOURS, 0x01010101);
	private static final IntVector TWO = IntVector.broadcast(FOURS, 0x000F000F);
	private static final ByteVector NONE = ByteVector.zero(BYTES);
	// a byte per tile of a row with a link to the right, two rows in turn, 8 bytes in front
	private static final byte[] LINKS = new byte[1024 + 128];
	// count of the links up in one line that end at a tile: tile t is entry 256 + t
	private static final byte[] UPS = new byte[(HIGH + 3 << 8) + 64];
	// low ends of the runs between rows + first tiles of the runs of >= 4 links in a row
	private static final char[] LOW = new char[(HIGH + 2 << 8) + 64];
	private static final char[] LONG = new char[(HIGH + 2 << 8) + 64];
	// per row and group of 32 tiles: first tiles of the runs of >= 4 links
	private static final int[] FAR = new int[8 * (HIGH + 2)];
	// new links of the rows that have one: four words right + four words up per row
	private static final long[] WORD = new long[8 * (HIGH + 2)];
	// bits of a 64-bit word whose place has bit b
	private static final long[] PLACE = {0xAAAAAAAAAAAAAAAAL, 0xCCCCCCCCCCCCCCCCL, 0xF0F0F0F0F0F0F0F0L, 0xFF00FF00FF00FF00L, 0xFFFF0000FFFF0000L, 0xFFFFFFFF00000000L};

	static void main(String[] args) throws java.io.IOException
	{
		assert solve("...#..\n......\nF...F.\nL..7..\n......\n...#..".getBytes()) == 662985;
		assert solve("...#..\r\n......\r\nF...F.\r\nL..7..\r\n......\r\n...#..\r\n".getBytes()) == 662985;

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

	private static long fast(final byte[] in)
	{
		final int n = in.length;
		int first = 0;
		while (first < n && first <= WIDE + 1 && in[first] != '\n')
		{
			first++;
		}

		final int eol = first > 0 && first < n && in[first - 1] == '\r' ? 2 : 1;
		final int wide = first - eol + 1;
		final int stride = wide + eol;
		final int high = (n + eol) / stride;
		if (wide < 1 || wide > WIDE || high < 1 || high > HIGH || n != high * stride && n != high * stride - eol)
		{
			return -1;
		}

		for (int y = 0, at = wide; y < high - 1; y++, at += stride)
		{
			if (in[at + eol - 1] != '\n' || in[at] != (eol == 2 ? '\r' : '\n'))
			{
				return -1;
			}
		}

		// rows whose loads end inside the text are read in place, the last ones from a copy with room behind
		final int blocks = wide + 31 >>> 5;
		final int whole = n < 32 * blocks ? 0 : Math.min(high, (n - 32 * blocks) / stride + 1);
		System.arraycopy(in, Math.min(n, whole * stride), TEXT, 0, Math.max(0, n - whole * stride));
		start(wide, high);
		if ((planes(in, 0, 0, whole, wide, stride) | planes(TEXT, -whole * stride, whole, high, wide, stride)) != 0)
		{
			return -1;
		}

		for (int g = 0; g < 3; g++)
		{
			BOARD[NEXT * high + UOFF + g] = ROW[g];
		}

		rest(high, true);
		// third rule: no link between the two ends of a path. first for all paths the two rules gave, then rounds:
		// the two rules on marked rows, new links join paths, a new path with its ends side by side loses that link
		paths(wide, high);
		for (int cut = all(wide, high); cut != 0; )
		{
			rest(high, false);
			cut = pairs(join(high));
		}

		// one closed loop with every tile that is no obstruction on it
		final long time = score(high);
		return closed == 1 ? time : -1;
	}

	// row masks, the links over the top edge, 0 in the words a board of this size doesn't use
	private static void start(final int wide, final int high)
	{
		final long[] row = ROW;
		final long[] edge = EDGE;
		final long[] board = BOARD;
		for (int g = 0; g < 3; g++)
		{
			row[g] = g < wide >>> 6 ? -1 : g == wide >>> 6 ? (1L << (wide & 63)) - 1 : 0;
			edge[g] = g == wide - 1 >>> 6 ? 1L << (wide - 1 & 63) : 0;
			board[UON + g] = 0;
			board[UOFF + g] = row[g];
		}

		for (int g = wide + 63 >>> 6; g < 3; g++)
		{
			for (int at = g; at <= NEXT * high + NEXT; at += 4)
			{
				board[at] = 0;
			}
		}
	}

	// rows from ... to of the text into the four link planes, row y starts at byte base + y * stride
	// != 0 when a byte is no tile or a link leaves the board to the left
	private static long planes(final byte[] text, final int base, final int from, final int to, final int wide, final int stride)
	{
		final long[] row = ROW;
		final long[] edge = EDGE;
		final long[] board = BOARD;
		final int groups = wide + 63 >>> 6;
		final int blocks = wide + 31 >>> 5;
		final ByteVector cBar = ByteVector.broadcast(BYTES, (byte) '|');
		final ByteVector cDash = ByteVector.broadcast(BYTES, (byte) '-');
		final ByteVector cF = ByteVector.broadcast(BYTES, (byte) 'F');
		final ByteVector c7 = ByteVector.broadcast(BYTES, (byte) '7');
		final ByteVector cL = ByteVector.broadcast(BYTES, (byte) 'L');
		final ByteVector cJ = ByteVector.broadcast(BYTES, (byte) 'J');
		final ByteVector cHash = ByteVector.broadcast(BYTES, (byte) '#');
		final ByteVector cDot = ByteVector.broadcast(BYTES, (byte) '.');
		long bad = 0;
		for (int y = from, at = base + from * stride; y < to; y++, at += stride)
		{
			// from the last word down: link right of a tile = link left of the next one
			long carry = 0;
			long carryOff = 0;
			for (int g = 2; g >= 0; g--)
			{
				if (g >= groups)
				{
					continue;
				}

				final ByteVector a = ByteVector.fromArray(BYTES, text, at + 64 * g);
				final VectorMask<Byte> bar = a.compare(VectorOperators.EQ, cBar);
				final VectorMask<Byte> dash = a.compare(VectorOperators.EQ, cDash);
				final VectorMask<Byte> f = a.compare(VectorOperators.EQ, cF);
				final VectorMask<Byte> seven = a.compare(VectorOperators.EQ, c7);
				final VectorMask<Byte> l = a.compare(VectorOperators.EQ, cL);
				final VectorMask<Byte> j = a.compare(VectorOperators.EQ, cJ);
				long up = bar.or(l).or(j).toLong();
				long down = bar.or(f).or(seven).toLong();
				long right = dash.or(f).or(l).toLong();
				long left = dash.or(seven).or(j).toLong();
				long hash = a.compare(VectorOperators.EQ, cHash).toLong();
				long dot = a.compare(VectorOperators.EQ, cDot).toLong();
				if (2 * g + 1 < blocks)
				{
					final ByteVector b = ByteVector.fromArray(BYTES, text, at + 64 * g + 32);
					final VectorMask<Byte> bar2 = b.compare(VectorOperators.EQ, cBar);
					final VectorMask<Byte> dash2 = b.compare(VectorOperators.EQ, cDash);
					final VectorMask<Byte> f2 = b.compare(VectorOperators.EQ, cF);
					final VectorMask<Byte> seven2 = b.compare(VectorOperators.EQ, c7);
					final VectorMask<Byte> l2 = b.compare(VectorOperators.EQ, cL);
					final VectorMask<Byte> j2 = b.compare(VectorOperators.EQ, cJ);
					up |= bar2.or(l2).or(j2).toLong() << 32;
					down |= bar2.or(f2).or(seven2).toLong() << 32;
					right |= dash2.or(f2).or(l2).toLong() << 32;
					left |= dash2.or(seven2).or(j2).toLong() << 32;
					hash |= b.compare(VectorOperators.EQ, cHash).toLong() << 32;
					dot |= b.compare(VectorOperators.EQ, cDot).toLong() << 32;
				}

				final long m = row[g];
				up &= m;
				down &= m;
				right &= m;
				left &= m;
				hash &= m;
				bad |= (up | down | right | left | hash | dot & m) ^ m;
				// a tile that is no damaged trace has its other links off
				final long known = m & ~dot;
				final long off = known & ~left;
				final int here = NEXT * (y & 255) + g;
				board[here] = right | left >>> 1 | carry;
				board[here + ROFF] = known & ~right | off >>> 1 | carryOff | edge[g];
				carry = left << 63;
				carryOff = off << 63;
				// link up of a tile = link down of the tile above: that row left it here
				board[here + UON] |= up;
				board[here + UOFF] |= known & ~up;
				board[here + NEXT + UON] = down;
				board[here + NEXT + UOFF] = known & ~down;
				board[here + OPEN] = m & ~hash;
			}

			bad |= carry;
		}

		return bad;
	}

	// row visit = both rules for links right / left of all its tiles at once for some turns, then once for up / down
	// 3 sweeps (2, 3, 2 turns) from the two edges in turn (a row waits for the row beside it), then only marked rows
	private static void rest(final int high, final boolean sweeps)
	{
		final long[] board = BOARD;
		final long[] marks = MARKS;
		if (sweeps)
		{
			marks[0] = marks[1] = marks[2] = marks[3] = marks[4] = 0;
		}

		// row y has mark y + 1
		final int[] rows = ROWS;
		int y = 0;
		int turns = 2;
		int count = 0;
		int item = 0;
		int way = 1;
		for (int step = sweeps ? 0 : 3 * high; ; step++)
		{
			if (step < 3 * high)
			{
				final int k = step < high ? step : step < 2 * high ? 2 * high - 1 - step : step - 2 * high;
				y = (k & 1) == 0 ? k >>> 1 : high - 1 - (k >>> 1);
				turns = step < high || step >= 2 * high ? 2 : 3;
			}
			else
			{
				// rows with a mark as a list, down and then up by turns, until no mark is left
				if (item == count)
				{
					marks[0] &= -2;
					marks[high + 1 >>> 6] &= ~(1L << high + 1);
					count = 0;
					for (int w = 0; w < 5; w++)
					{
						for (long m = marks[w]; m != 0; m &= m - 1)
						{
							rows[count++] = 64 * w + Long.numberOfTrailingZeros(m) - 1;
						}

						marks[w] = 0;
					}

					if (count == 0)
					{
						return;
					}

					item = 0;
					way = -way;
				}

				y = rows[way < 0 ? item : count - 1 - item];
				item++;
			}

			final int at = NEXT * (y & 255);
			final LongVector uon = LongVector.fromArray(WORDS, board, at + UON);
			final LongVector uoff = LongVector.fromArray(WORDS, board, at + UOFF);
			final LongVector don = LongVector.fromArray(WORDS, board, at + NEXT + UON);
			final LongVector doff = LongVector.fromArray(WORDS, board, at + NEXT + UOFF);
			// an obstruction has four links off and stays so: only a trace gets links from links that are off
			final LongVector open = LongVector.fromArray(WORDS, board, at + OPEN);
			final LongVector anyOff = uoff.or(doff).and(open);
			final LongVector bothOn = uon.and(don);
			final LongVector anyOn = uon.or(don);
			// first tile has no link to the left
			final LongVector bothOff = uoff.and(doff).and(open).or(anyOff.and(ONE));
			LongVector ron = LongVector.fromArray(WORDS, board, at);
			LongVector roff = LongVector.fromArray(WORDS, board, at + ROFF);
			// all turns but the last in a loop, the last one behind it: the planes in front of the last
			// turn are then no value the loop has to carry, and no register goes through the stack
			for (int turn = 1; turn < turns; turn++)
			{
				final LongVector lon = ron.lanewise(VectorOperators.LSHL, 1).or(ron.lanewise(VectorOperators.LSHR, 63).rearrange(LEFT));
				final LongVector loff = roff.lanewise(VectorOperators.LSHL, 1).or(roff.lanewise(VectorOperators.LSHR, 63).rearrange(LEFT));
				// link left from up, down and right: it's the link right of the tile to the left
				final LongVector on = bothOff.or(anyOff.and(roff));
				final LongVector off = bothOn.or(anyOn.and(ron));
				ron = ron.or(bothOff).or(anyOff.and(loff)).or(on.lanewise(VectorOperators.LSHR, 1).or(on.lanewise(VectorOperators.LSHL, 63).rearrange(RIGHT)));
				roff = roff.or(bothOn).or(anyOn.and(lon)).or(off.lanewise(VectorOperators.LSHR, 1).or(off.lanewise(VectorOperators.LSHL, 63).rearrange(RIGHT)));
			}

			final LongVector before = ron;
			final LongVector beforeOff = roff;
			{
				final LongVector lon = ron.lanewise(VectorOperators.LSHL, 1).or(ron.lanewise(VectorOperators.LSHR, 63).rearrange(LEFT));
				final LongVector loff = roff.lanewise(VectorOperators.LSHL, 1).or(roff.lanewise(VectorOperators.LSHR, 63).rearrange(LEFT));
				final LongVector on = bothOff.or(anyOff.and(roff));
				final LongVector off = bothOn.or(anyOn.and(ron));
				ron = ron.or(bothOff).or(anyOff.and(loff)).or(on.lanewise(VectorOperators.LSHR, 1).or(on.lanewise(VectorOperators.LSHL, 63).rearrange(RIGHT)));
				roff = roff.or(bothOn).or(anyOn.and(lon)).or(off.lanewise(VectorOperators.LSHR, 1).or(off.lanewise(VectorOperators.LSHL, 63).rearrange(RIGHT)));
			}

			ron.intoArray(board, at);
			roff.intoArray(board, at + ROFF);
			final LongVector lon = ron.lanewise(VectorOperators.LSHL, 1).or(ron.lanewise(VectorOperators.LSHR, 63).rearrange(LEFT));
			final LongVector loff = roff.lanewise(VectorOperators.LSHL, 1).or(roff.lanewise(VectorOperators.LSHR, 63).rearrange(LEFT)).or(ONE);
			// link up from down, left and right; link down from up, left and right
			final LongVector sideOff = loff.and(roff).and(open);
			final LongVector sidesOff = loff.or(roff).and(open);
			final LongVector sideOn = lon.and(ron);
			final LongVector sidesOn = lon.or(ron);
			final LongVector upOn = sideOff.or(sidesOff.and(doff)).or(uon);
			final LongVector upOff = sideOn.or(sidesOn.and(don)).or(uoff);
			final LongVector downOn = sideOff.or(sidesOff.and(uoff)).or(don);
			final LongVector downOff = sideOn.or(sidesOn.and(uon)).or(doff);
			upOn.intoArray(board, at + UON);
			upOff.intoArray(board, at + UOFF);
			downOn.intoArray(board, at + NEXT + UON);
			downOff.intoArray(board, at + NEXT + UOFF);
			if (step >= 2 * high)
			{
				// marks: this row if its last turn gave a link, the rows beside it if their link is new
				final long turned = ron.lanewise(VectorOperators.XOR, before).or(roff.lanewise(VectorOperators.XOR, beforeOff)).compare(VectorOperators.EQ, 0).toLong();
				final long up = upOn.lanewise(VectorOperators.XOR, uon).or(upOff.lanewise(VectorOperators.XOR, uoff)).compare(VectorOperators.EQ, 0).toLong();
				final long down = downOn.lanewise(VectorOperators.XOR, don).or(downOff.lanewise(VectorOperators.XOR, doff)).compare(VectorOperators.EQ, 0).toLong();
				final int mark = (y & 255) + 1;
				marks[mark >>> 6] = marks[mark >>> 6] & ~(1L << mark) | (turned + 1 >>> 4 ^ 1) << mark;
				marks[mark - 1 >>> 6] |= (up + 1 >>> 4 ^ 1) << mark - 1;
				marks[mark + 1 >>> 6] |= (down + 1 >>> 4 ^ 1) << mark + 1;
			}
		}
	}

	// a run of links between rows joins the path of its top tile and the path of its low end
	private static void run(final char[] end, final byte[] ups, final int bottom)
	{
		final int top = bottom - ((ups[256 + bottom] & 255) << 8) & 0xFFFF;
		final int a = end[top];
		final int b = end[bottom];
		end[a] = (char) b;
		end[b] = (char) a;
		if (a == bottom)
		{
			closed++;
		}
	}

	// paths of the links the two rules gave. run in a row: 32 tiles at a time, (links right) - (links left), both <= 3,
	// is the way to the other end; runs of >= 4 go to a list. run between rows = one join (low end -> the tile its link
	// count above it), taken from 8 parts of the list in turn so no join reads what the one before just wrote
	private static void paths(final int wide, final int high)
	{
		final long[] board = BOARD;
		final long[] known = KNOWN;
		final char[] end = END;
		final char[] low = LOW;
		final char[] runs = LONG;
		final byte[] links = LINKS;
		final byte[] ups = UPS;
		final int[] far = FAR;
		final int groups = wide + 31 >>> 5;
		closed = 0;
		for (int g = 0; g < groups; g++)
		{
			IntVector.broadcast(FOURS, (int) (board[g >> 1] >>> (g << 5 & 32))).lanewise(VectorOperators.LSHR, NIBBLE)
				.and(FOUR).mul(SPREAD).and(BYTE).reinterpretAsBytes().intoArray(links, 8 + 32 * g);
		}

		// runs in a row; the bytes of a row are made one row ahead so a load never waits for a store
		for (int y = 0; y < high; y++)
		{
			final int at = NEXT * y;
			final int t0 = y << 8;
			final int here = 8 + ((y & 1) << 9);
			final int next = 8 + ((~y & 1) << 9);
			ShortVector number = COUNT.add((short) t0);
			for (int g = 0; g < groups; g++)
			{
				final int x = 32 * g;
				IntVector.broadcast(FOURS, (int) (board[at + NEXT + (g >> 1)] >>> (g << 5 & 32))).lanewise(VectorOperators.LSHR, NIBBLE)
					.and(FOUR).mul(SPREAD).and(BYTE).reinterpretAsBytes().intoArray(links, next + x);
				final ByteVector r0 = ByteVector.fromArray(BYTES, links, here + x);
				final ByteVector l1 = ByteVector.fromArray(BYTES, links, here + x - 1);
				final ByteVector r1 = r0.and(ByteVector.fromArray(BYTES, links, here + x + 1));
				final ByteVector r2 = r1.and(ByteVector.fromArray(BYTES, links, here + x + 2));
				final ByteVector l2 = l1.and(ByteVector.fromArray(BYTES, links, here + x - 2));
				final ByteVector l3 = l2.and(ByteVector.fromArray(BYTES, links, here + x - 3));
				final ByteVector way = r0.add(r1).add(r2).sub(l1.add(l2).add(l3));
				((ShortVector) way.convertShape(VectorOperators.B2S, NUMBERS, 0)).add(number).intoCharArray(end, t0 + x);
				((ShortVector) way.convertShape(VectorOperators.B2S, NUMBERS, 1)).add(number.add(SIXTEEN)).intoCharArray(end, t0 + x + 16);
				number = number.add(GROUP);
				far[8 * y + g] = (int) r2.and(ByteVector.fromArray(BYTES, links, here + x + 3)).compare(VectorOperators.GT, l1).toLong();
			}
		}

		// runs between rows: one more link up than the tile above has, or none
		for (int y = 0; y < high; y++)
		{
			final int at = NEXT * y;
			final int t0 = y << 8;
			LongVector.fromArray(WORDS, board, at).intoArray(known, 8 * y);
			LongVector.fromArray(WORDS, board, at + UON).intoArray(known, 8 * y + 4);
			for (int g = 0; g < groups; g++)
			{
				final ByteVector mask = NONE.sub(IntVector.broadcast(FOURS, (int) (board[at + UON + (g >> 1)] >>> (g << 5 & 32)))
					.lanewise(VectorOperators.LSHR, NIBBLE).and(FOUR).mul(SPREAD).and(BYTE).reinterpretAsBytes());
				ByteVector.fromArray(BYTES, ups, t0 + 32 * g).sub(mask).and(mask).intoArray(ups, t0 + 256 + 32 * g);
			}
		}

		int lows = 0;
		int longs = 0;
		for (int y = 0; y < high; y++)
		{
			final int at = NEXT * y;
			final int t0 = y << 8;
			final long inside = y == 0 ? 0 : -1;
			ShortVector base = ShortVector.broadcast(NUMBERS, (short) t0);
			for (int g = 0; g < groups; g++)
			{
				// two long runs per group with no jump
				final int first = far[8 * y + g];
				final int other = first & first - 1;
				final int tile = t0 + 32 * g;
				runs[longs] = (char) (tile + Integer.numberOfTrailingZeros(first));
				runs[longs + 1] = (char) (tile + Integer.numberOfTrailingZeros(other));
				for (int more = other & other - 1, k = longs + 2; more != 0; more &= more - 1)
				{
					runs[k++] = (char) (tile + Integer.numberOfTrailingZeros(more));
				}

				longs += Integer.bitCount(first);
				// low ends as a list with no jump, 16 tiles at a time: the bits become nibbles of 15 and
				// these take the numbers of their places out of 0xFEDCBA9876543210
				final long ends = (board[at + UON + (g >> 1)] & ~board[at + NEXT + UON + (g >> 1)]) >>> (g << 5 & 32) & inside;
				final long e0 = ends & 0xFFFF;
				final long e1 = ends >>> 16 & 0xFFFF;
				final IntVector p0 = (IntVector) LongVector.broadcast(WORDS, Long.compress(0xFEDCBA9876543210L, Long.expand(e0, 0x1111111111111111L) * 15))
					.reinterpretAsBytes().convertShape(VectorOperators.ZERO_EXTEND_B2I, FOURS, 0);
				p0.or(p0.lanewise(VectorOperators.LSHL, 12)).and(TWO).reinterpretAsShorts().add(base).intoCharArray(low, lows);
				lows += Long.bitCount(e0);
				final IntVector p1 = (IntVector) LongVector.broadcast(WORDS, Long.compress(0xFEDCBA9876543210L, Long.expand(e1, 0x1111111111111111L) * 15))
					.reinterpretAsBytes().convertShape(VectorOperators.ZERO_EXTEND_B2I, FOURS, 0);
				p1.or(p1.lanewise(VectorOperators.LSHL, 12)).and(TWO).reinterpretAsShorts().add(base.add(SIXTEEN)).intoCharArray(low, lows);
				lows += Long.bitCount(e1);
				base = base.add(GROUP);
			}
		}

		for (int i = 0; i < longs; i++)
		{
			// from the first link of the run to the first link that is off
			final int t = runs[i];
			final int at = NEXT * (t >>> 8);
			int length = 0;
			for (int x = t & 255, more = 64; more == 64 && x < 192; x += 64)
			{
				more = Long.numberOfTrailingZeros(~(board[at + (x >>> 6)] >>> x | board[at + (x >>> 6) + 1] << 1 << (~x & 63)));
				length += more;
			}

			end[t] = (char) (t + length);
			end[t + length] = (char) t;
		}

		final int part = lows >>> 3;
		for (int i = 0; i < part; i++)
		{
			for (int k = 0; k < 8; k++)
			{
				run(end, ups, low[i + k * part]);
			}
		}

		for (int i = 8 * part; i < lows; i++)
		{
			run(end, ups, low[i]);
		}
	}

	// third rule for all paths: board is at rest, so a tile with an unknown link = end of a path. 16 ends per compare
	// with the tiles right and below; ends side by side -> their link goes off if unknown, its rows get a mark. 0: none
	private static int all(final int wide, final int high)
	{
		final long[] board = BOARD;
		final long[] marks = MARKS;
		final long[] row = ROW;
		final char[] end = END;
		long any = 0;
		for (int y = 0; y < high; y++)
		{
			final int at = NEXT * y;
			final int t0 = y << 8;
			ShortVector number = COUNT.add((short) t0);
			long here = 0;
			long lower = 0;
			long right = 0;
			long below = 0;
			for (int x = 0; x < wide; x += 16)
			{
				final ShortVector apart = number.sub(ShortVector.fromCharArray(NUMBERS, end, t0 + x));
				right |= apart.compare(VectorOperators.EQ, BESIDE).toLong() << x;
				below |= apart.compare(VectorOperators.EQ, BELOW).toLong() << x;
				number = number.add(SIXTEEN);
				if ((x & 48) == 48 || x + 16 >= wide)
				{
					final int w = x >>> 6;
					right &= ~(board[at + w] | board[at + ROFF + w]) & row[w];
					below &= ~(board[at + NEXT + UON + w] | board[at + NEXT + UOFF + w]) & row[w];
					board[at + ROFF + w] |= right;
					board[at + NEXT + UOFF + w] |= below;
					here |= right | below;
					lower |= below;
					right = below = 0;
				}
			}

			marks[y + 1 >>> 6] |= ((here | -here) >>> 63) << y + 1;
			marks[y + 2 >>> 6] |= ((lower | -lower) >>> 63) << y + 2;
			any |= here;
		}

		return any != 0 ? 1 : 0;
	}

	// a new link joins two paths. the two ends of the new path go to the list of pairs if they
	// can be side by side, no jump. returns the new length of that list
	private static int joined(final char[] end, final int[] pair, final byte[] side, final int link, final int pairs)
	{
		final int t = link & 0xFFFF;
		final int other = link >>> 16;
		final int a = end[t];
		final int b = end[other];
		end[a] = (char) b;
		end[b] = (char) a;
		if (a == other)
		{
			closed++;
		}

		pair[pairs] = a | b << 16;
		return pairs + side[a - b & 511];
	}

	// links the paths don't know yet: every one joins two paths, from 4 parts of the list in turn
	// returns the length of the list of pairs
	private static int join(final int high)
	{
		final long[] board = BOARD;
		final long[] known = KNOWN;
		final long[] word = WORD;
		final char[] end = END;
		final int[] list = LIST;
		final int[] pair = PAIR;
		final int[] rows = ROWS;
		final byte[] side = SIDE;
		// rows that have a new link; the list of rows is free between two calls of rest
		int count = 0;
		for (int y = 0; y < high; y++)
		{
			final int at = NEXT * y;
			final LongVector r = LongVector.fromArray(WORDS, board, at);
			final LongVector u = LongVector.fromArray(WORDS, board, at + UON);
			final LongVector right = r.lanewise(VectorOperators.XOR, LongVector.fromArray(WORDS, known, 8 * y));
			final LongVector up = u.lanewise(VectorOperators.XOR, LongVector.fromArray(WORDS, known, 8 * y + 4));
			if (right.or(up).compare(VectorOperators.EQ, 0).toLong() != 15)
			{
				r.intoArray(known, 8 * y);
				u.intoArray(known, 8 * y + 4);
				right.intoArray(word, 8 * count);
				up.intoArray(word, 8 * count + 4);
				rows[count++] = y;
			}
		}

		// their links as a list of two tiles each: two links per word with no jump
		int n = 0;
		int pairs = 0;
		for (int i = 0; i < count; i++)
		{
			for (int w = 0; w < 3; w++)
			{
				final int base = rows[i] << 8 | 64 * w;
				long bits = word[8 * i + w];
				int length = Long.bitCount(bits);
				int t = base + Long.numberOfTrailingZeros(bits);
				list[n] = t | t + 1 << 16;
				bits &= bits - 1;
				t = base + Long.numberOfTrailingZeros(bits);
				list[n + 1] = t | t + 1 << 16;
				bits &= bits - 1;
				for (int k = n + 2; bits != 0; bits &= bits - 1)
				{
					t = base + Long.numberOfTrailingZeros(bits);
					list[k++] = t | t + 1 << 16;
				}

				n += length;
				bits = word[8 * i + 4 + w];
				length = Long.bitCount(bits);
				t = base + Long.numberOfTrailingZeros(bits);
				list[n] = t | t - 256 << 16;
				bits &= bits - 1;
				t = base + Long.numberOfTrailingZeros(bits);
				list[n + 1] = t | t - 256 << 16;
				bits &= bits - 1;
				for (int k = n + 2; bits != 0; bits &= bits - 1)
				{
					t = base + Long.numberOfTrailingZeros(bits);
					list[k++] = t | t - 256 << 16;
				}

				n += length;
			}
		}

		final int part = n >>> 2;
		for (int i = 0; i < part; i++)
		{
			for (int k = 0; k < 4; k++)
			{
				pairs = joined(end, pair, side, list[i + k * part], pairs);
			}
		}

		for (int i = 4 * part; i < n; i++)
		{
			pairs = joined(end, pair, side, list[i], pairs);
		}

		return pairs;
	}

	// third rule for the new paths: a pair is still a path if the two tiles name each other, then the link between
	// them goes off if it's unknown. no jump depends on a pair; returns the count of these links
	private static int pairs(final int n)
	{
		final long[] board = BOARD;
		final long[] marks = MARKS;
		final char[] end = END;
		final int[] pair = PAIR;
		int count = 0;
		for (int i = 0; i < n; i++)
		{
			final int a = pair[i] & 0xFFFF;
			final int b = pair[i] >>> 16;
			final int low = Math.min(a, b);
			final int apart = Math.max(a, b) - low;
			// side by side in a row: link right of the first tile; one above the other: link up of the low one
			final int beside = (apart ^ 1) - 1 >>> 31;
			final int up = (apart ^ 256) - 1 >>> 31;
			final int t = low + (apart & -up);
			final int y = t >>> 8;
			final int at = NEXT * y + (t >>> 6 & 3) + 8 * up;
			final long bit = 1L << t;
			final long free = ~(board[at] | board[at + ROFF]) & bit;
			final long hit = (long) ((end[a] ^ b | end[b] ^ a) - 1 >> 31) & -(beside | up) & (free | -free) >> 63;
			board[at + ROFF] |= bit & hit;
			marks[y + 1 >>> 6] |= (hit & 1) << y + 1;
			marks[y >>> 6] |= (hit & up) << y;
			count += (int) hit & 1;
		}

		return count;
	}

	// print time, -1 when the board is not sound. base time = four bits per tile, each a short term of its links
	// base * (1 + row) = popcnt per row; base * column = the four bits added per column into 11 planes
	private static long score(final int high)
	{
		final long[] board = BOARD;
		final long[] t = TILES;
		LongVector bad = LongVector.zero(WORDS);
		LongVector a0 = bad;
		LongVector a1 = bad;
		LongVector a2 = bad;
		LongVector a3 = bad;
		LongVector a4 = bad;
		LongVector a5 = bad;
		LongVector a6 = bad;
		LongVector a7 = bad;
		LongVector a8 = bad;
		LongVector a9 = bad;
		LongVector a10 = bad;
		long rows = 0;
		for (int y = 0; y < high; y++)
		{
			final int at = NEXT * y;
			final LongVector uon = LongVector.fromArray(WORDS, board, at + UON);
			final LongVector uoff = LongVector.fromArray(WORDS, board, at + UOFF);
			final LongVector don = LongVector.fromArray(WORDS, board, at + NEXT + UON);
			final LongVector doff = LongVector.fromArray(WORDS, board, at + NEXT + UOFF);
			final LongVector ron = LongVector.fromArray(WORDS, board, at);
			final LongVector roff = LongVector.fromArray(WORDS, board, at + ROFF);
			final LongVector lon = ron.lanewise(VectorOperators.LSHL, 1).or(ron.lanewise(VectorOperators.LSHR, 63).rearrange(LEFT));
			final LongVector loff = roff.lanewise(VectorOperators.LSHL, 1).or(roff.lanewise(VectorOperators.LSHR, 63).rearrange(LEFT)).or(ONE);
			// not sound: a link on and off, a tile with three links, a trace with one link at most
			final LongVector three = uon.and(don).and(lon.or(ron)).or(uon.or(don).and(lon).and(ron));
			final LongVector one = uoff.and(doff).and(loff.or(roff)).or(uoff.or(doff).and(loff).and(roff));
			final LongVector open = LongVector.fromArray(WORDS, board, at + OPEN);
			bad = bad.or(uon.and(uoff)).or(ron.and(roff)).or(three).or(one.and(open));
			// | 2, - 3, F 5, 7 7, L 11, J 13
			final LongVector bar = uon.and(don);
			final LongVector dash = lon.and(ron);
			final LongVector f = don.and(ron);
			final LongVector seven = don.and(lon);
			final LongVector l = uon.and(ron);
			final LongVector j = uon.and(lon);
			final LongVector b3 = l.or(j);
			final LongVector b2 = f.or(seven).or(j);
			final LongVector b1 = bar.or(dash).or(seven).or(l);
			final LongVector b0 = dash.or(f).or(seven).or(b3);
			// every tile that is no obstruction has a trace
			bad = bad.or(open.and(b0.or(b1).or(b2).not()));
			b0.intoArray(t, 0);
			b1.intoArray(t, 4);
			b2.intoArray(t, 8);
			b3.intoArray(t, 12);
			long sum = 0;
			for (int k = 0; k < 4; k++)
			{
				sum += (long) (Long.bitCount(t[4 * k]) + Long.bitCount(t[4 * k + 1]) + Long.bitCount(t[4 * k + 2]) + Long.bitCount(t[4 * k + 3])) << k;
			}

			rows += sum * (y + 1);
			// a0 ... a10 += b0... b3
			LongVector c = a0.and(b0);
			LongVector x;
			a0 = a0.lanewise(VectorOperators.XOR, b0);
			x = a1.lanewise(VectorOperators.XOR, b1);
			a1 = x.lanewise(VectorOperators.XOR, c);
			c = x.and(c).or(x.lanewise(VectorOperators.XOR, b1).and(b1));
			x = a2.lanewise(VectorOperators.XOR, b2);
			a2 = x.lanewise(VectorOperators.XOR, c);
			c = x.and(c).or(x.lanewise(VectorOperators.XOR, b2).and(b2));
			x = a3.lanewise(VectorOperators.XOR, b3);
			a3 = x.lanewise(VectorOperators.XOR, c);
			c = x.and(c).or(x.lanewise(VectorOperators.XOR, b3).and(b3));
			x = a4.and(c);
			a4 = a4.lanewise(VectorOperators.XOR, c);
			c = a5.and(x);
			a5 = a5.lanewise(VectorOperators.XOR, x);
			x = a6.and(c);
			a6 = a6.lanewise(VectorOperators.XOR, c);
			c = a7.and(x);
			a7 = a7.lanewise(VectorOperators.XOR, x);
			x = a8.and(c);
			a8 = a8.lanewise(VectorOperators.XOR, c);
			c = a9.and(x);
			a9 = a9.lanewise(VectorOperators.XOR, x);
			a10 = a10.lanewise(VectorOperators.XOR, c);
		}

		if (bad.compare(VectorOperators.EQ, 0).toLong() != 15)
		{
			return -1;
		}

		a0.intoArray(t, 0);
		a1.intoArray(t, 4);
		a2.intoArray(t, 8);
		a3.intoArray(t, 12);
		a4.intoArray(t, 16);
		a5.intoArray(t, 20);
		a6.intoArray(t, 24);
		a7.intoArray(t, 28);
		a8.intoArray(t, 32);
		a9.intoArray(t, 36);
		a10.intoArray(t, 40);
		long columns = 0;
		for (int i = 0; i < 44; i++)
		{
			final long w = t[i];
			long sum = (long) (i & 3) * 64 * Long.bitCount(w);
			for (int b = 0; b < 6; b++)
			{
				sum += (long) Long.bitCount(w & PLACE[b]) << b;
			}

			columns += sum << (i >>> 2);
		}

		return rows + 1000 * columns;
	}

	// generic: one tile and one link at a time, -1 when the three rules leave a trace open
	private static long generic(final byte[] in)
	{
		final String[] lines = new String(in, StandardCharsets.ISO_8859_1).split("\n");
		int high = lines.length;
		int wide = 0;
		for (int y = 0; y < high; y++)
		{
			lines[y] = lines[y].endsWith("\r") ? lines[y].substring(0, lines[y].length() - 1) : lines[y];
			wide = Math.max(wide, lines[y].length());
		}

		while (high > 0 && lines[high - 1].isEmpty())
		{
			high--;
		}

		// link k of tile t: 0 up, 1 right, 2 down, 3 left; 1 on, 2 off, 0 unknown
		final int[] link = new int[4 * wide * high];
		final int[] stack = new int[4 * wide * high + 4];
		final int[] end = new int[wide * high];
		final boolean[] blocked = new boolean[wide * high];
		final int[] dx = {0, 1, 0, -1};
		final int[] dy = {-1, 0, 1, 0};
		final String shapes = "|-F7LJ";
		final int[] on = {5, 10, 6, 12, 3, 9};
		final int[] time = {2, 3, 5, 7, 11, 13};
		int top = 0;
		int closed = 0;
		for (int y = 0; y < high; y++)
		{
			for (int x = 0; x < wide; x++)
			{
				final char c = x < lines[y].length() ? lines[y].charAt(x) : '#';
				final int shape = shapes.indexOf(c);
				blocked[y * wide + x] = c == '#';
				for (int k = 0; k < 4; k++)
				{
					final int u = x + dx[k];
					final int v = y + dy[k];
					final boolean out = u < 0 || u >= wide || v < 0 || v >= high;
					final int state = c == '#' || out ? 2 : shape >= 0 ? (on[shape] >>> k & 1) != 0 ? 1 : 2 : 0;
					if (state != 0)
					{
						link[4 * (y * wide + x) + k] |= state;
						if (!out)
						{
							link[4 * (v * wide + u) + (k ^ 2)] |= state;
						}
					}
				}
			}
		}

		for (int i = 0; i < wide * high; i++)
		{
			stack[top++] = i;
			end[i] = i;
		}

		// paths of the links of the text: link right and link down of every tile
		for (int i = 0; i < wide * high; i++)
		{
			for (int k = 1; k < 3; k++)
			{
				if (link[4 * i + k] == 1)
				{
					final int other = i + dx[k] + dy[k] * wide;
					final int a = end[i];
					final int b = end[other];
					closed += a == other ? 1 : 0;
					end[a] = b;
					end[b] = a;
				}
			}
		}

		for (boolean more = true; more; )
		{
			while (top > 0)
			{
				final int tile = stack[--top];
				int ons = 0;
				int offs = 0;
				for (int k = 0; k < 4; k++)
				{
					ons += link[4 * tile + k] == 1 ? 1 : 0;
					offs += link[4 * tile + k] == 2 ? 1 : 0;
				}

				if (ons + offs == 4 || ons != 2 && offs != 2 || blocked[tile])
				{
					continue;
				}

				for (int k = 0; k < 4; k++)
				{
					if (link[4 * tile + k] == 0)
					{
						final int state = ons == 2 ? 2 : 1;
						final int other = tile + dx[k] + dy[k] * wide;
						link[4 * tile + k] = state;
						link[4 * other + (k ^ 2)] = state;
						stack[top++] = other;
						if (state == 1)
						{
							final int a = end[tile];
							final int b = end[other];
							closed += a == other ? 1 : 0;
							end[a] = b;
							end[b] = a;
						}
					}
				}
			}

			more = false;
			for (int i = 0; i < wide * high; i++)
			{
				for (int k = 1; k < 3; k++)
				{
					final int other = i + dx[k] + dy[k] * wide;
					if (link[4 * i + k] == 0 && end[i] == other)
					{
						link[4 * i + k] = 2;
						link[4 * other + (k ^ 2)] = 2;
						stack[top++] = i;
						stack[top++] = other;
						more = true;
					}
				}
			}
		}

		long total = 0;
		for (int i = 0; i < wide * high; i++)
		{
			final int bits = (link[4 * i] == 1 ? 1 : 0) | (link[4 * i + 1] == 1 ? 2 : 0) | (link[4 * i + 2] == 1 ? 4 : 0) | (link[4 * i + 3] == 1 ? 8 : 0);
			if (!blocked[i] && Integer.bitCount(bits) != 2)
			{
				return -1;
			}

			for (int s = 0; s < 6; s++)
			{
				total += bits == on[s] ? (long) time[s] * (1 + i / wide + 1000L * (i % wide)) : 0;
			}
		}

		return closed == 1 ? total : -1;
	}
}
