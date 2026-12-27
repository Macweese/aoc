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
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.VectorMask;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorShuffle;
import jdk.incubator.vector.VectorSpecies;

/**
 *  Day 9: Peaceful Parlor  Part 1
 *  print time of the board when the two rules have fixed every trace
 *
 *  a tile has four possible links (up, right, down, left), a trace uses two of them, and a link is
 *  on, off or unknown
 *  two rules give the rest: two links on -> the other two are off, a trace with two links off ->
 *  the other two are on
 *  a link is one bit in an "on" plane and one in an "off" plane, and a row of the board is one
 *  256-bit vector, so both rules run for all tiles of a row at once with and, or and a 1-bit
 *  shift: no tile is looked at alone
 *  every row gets a fixed number of turns in three sweeps (2, 3, 2), then only the rows with a
 *  mark (last turn gave a link) are redone until nothing moves; no jump in a visit depends on the
 *  board
 *  print time from the same planes: the base time is four bits per tile, rows by popcnt, columns
 *  through a bit-plane adder
 *
 *  NOTE: fast path = up to 191 x 255 tiles, the eight tile characters, rows of one length, LF or
 *  CRLF, needs AVX2
 *  a board that fails the gate (a link on and off, a tile with three links, ..) goes the generic
 *  way: one tile and one link at a time with a stack
 */
public class Part1
{
	private static final VectorSpecies<Byte> BYTES = ByteVector.SPECIES_256;
	private static final VectorSpecies<Long> WORDS = LongVector.SPECIES_256;
	// a board row = 256 bits in four lanes: a 1-bit shift takes its carry from the lane beside it
	private static final VectorShuffle<Long> UP = VectorShuffle.fromValues(LongVector.SPECIES_256, 3, 0, 1, 2);
	private static final VectorShuffle<Long> DOWN = VectorShuffle.fromValues(LongVector.SPECIES_256, 1, 2, 3, 3);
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
	// bits of a 64-bit word whose place has bit b
	private static final long[] PLACE = {0xAAAAAAAAAAAAAAAAL, 0xCCCCCCCCCCCCCCCCL, 0xF0F0F0F0F0F0F0F0L, 0xFF00FF00FF00FF00L, 0xFFFF0000FFFF0000L, 0xFFFFFFFF00000000L};

	static void main(String[] args) throws java.io.IOException
	{
		assert solve("...#..\n......\nF...F.\nL..7..\n......\n...#..".getBytes()) == 290521;
		assert solve("F-7\n|#|\nL-J\n".getBytes()) == 50104;
		assert solve("..........\r\n.|.F..|...\r\n..|....-..\r\n...L.F-..J\r\nL...#...-.\r\n.....-...|\r\n..7#L..|..\r\n|.........\r\n..||..-.-.\r\n..........\r\n".getBytes()) == 1853455;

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

		rest(high);
		return score(high);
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
	private static void rest(final int high)
	{
		final long[] board = BOARD;
		final long[] marks = MARKS;
		marks[0] = marks[1] = marks[2] = marks[3] = marks[4] = 0;
		// row y has mark y + 1
		final int[] rows = ROWS;
		int y = 0;
		int turns = 2;
		int count = 0;
		int item = 0;
		int way = 1;
		for (int step = 0; ; step++)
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
				final LongVector lon = ron.lanewise(VectorOperators.LSHL, 1).or(ron.lanewise(VectorOperators.LSHR, 63).rearrange(UP));
				final LongVector loff = roff.lanewise(VectorOperators.LSHL, 1).or(roff.lanewise(VectorOperators.LSHR, 63).rearrange(UP));
				// link left from up, down and right: it's the link right of the tile to the left
				final LongVector on = bothOff.or(anyOff.and(roff));
				final LongVector off = bothOn.or(anyOn.and(ron));
				ron = ron.or(bothOff).or(anyOff.and(loff)).or(on.lanewise(VectorOperators.LSHR, 1).or(on.lanewise(VectorOperators.LSHL, 63).rearrange(DOWN)));
				roff = roff.or(bothOn).or(anyOn.and(lon)).or(off.lanewise(VectorOperators.LSHR, 1).or(off.lanewise(VectorOperators.LSHL, 63).rearrange(DOWN)));
			}

			final LongVector before = ron;
			final LongVector beforeOff = roff;
			{
				final LongVector lon = ron.lanewise(VectorOperators.LSHL, 1).or(ron.lanewise(VectorOperators.LSHR, 63).rearrange(UP));
				final LongVector loff = roff.lanewise(VectorOperators.LSHL, 1).or(roff.lanewise(VectorOperators.LSHR, 63).rearrange(UP));
				final LongVector on = bothOff.or(anyOff.and(roff));
				final LongVector off = bothOn.or(anyOn.and(ron));
				ron = ron.or(bothOff).or(anyOff.and(loff)).or(on.lanewise(VectorOperators.LSHR, 1).or(on.lanewise(VectorOperators.LSHL, 63).rearrange(DOWN)));
				roff = roff.or(bothOn).or(anyOn.and(lon)).or(off.lanewise(VectorOperators.LSHR, 1).or(off.lanewise(VectorOperators.LSHL, 63).rearrange(DOWN)));
			}

			ron.intoArray(board, at);
			roff.intoArray(board, at + ROFF);
			final LongVector lon = ron.lanewise(VectorOperators.LSHL, 1).or(ron.lanewise(VectorOperators.LSHR, 63).rearrange(UP));
			final LongVector loff = roff.lanewise(VectorOperators.LSHL, 1).or(roff.lanewise(VectorOperators.LSHR, 63).rearrange(UP)).or(ONE);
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
			final LongVector lon = ron.lanewise(VectorOperators.LSHL, 1).or(ron.lanewise(VectorOperators.LSHR, 63).rearrange(UP));
			final LongVector loff = roff.lanewise(VectorOperators.LSHL, 1).or(roff.lanewise(VectorOperators.LSHR, 63).rearrange(UP)).or(ONE);
			// not sound: a link on and off, a tile with three links, a trace with one link at most
			final LongVector three = uon.and(don).and(lon.or(ron)).or(uon.or(don).and(lon).and(ron));
			final LongVector one = uoff.and(doff).and(loff.or(roff)).or(uoff.or(doff).and(loff).and(roff));
			bad = bad.or(uon.and(uoff)).or(ron.and(roff)).or(three).or(one.and(LongVector.fromArray(WORDS, board, at + OPEN)));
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
			// a0 ... a10 += b0 .. . b3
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

	// generic: one tile and one link at a time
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
		final int[] dx = {0, 1, 0, -1};
		final int[] dy = {-1, 0, 1, 0};
		final String shapes = "|-F7LJ";
		final int[] on = {5, 10, 6, 12, 3, 9};
		final int[] time = {2, 3, 5, 7, 11, 13};
		int top = 0;
		for (int y = 0; y < high; y++)
		{
			for (int x = 0; x < wide; x++)
			{
				final char c = x < lines[y].length() ? lines[y].charAt(x) : '#';
				final int shape = shapes.indexOf(c);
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
		}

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

			if (ons + offs == 4 || ons != 2 && offs != 2)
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
				}
			}
		}

		long total = 0;
		for (int i = 0; i < wide * high; i++)
		{
			final int bits = (link[4 * i] == 1 ? 1 : 0) | (link[4 * i + 1] == 1 ? 2 : 0) | (link[4 * i + 2] == 1 ? 4 : 0) | (link[4 * i + 3] == 1 ? 8 : 0);
			for (int s = 0; s < 6; s++)
			{
				total += bits == on[s] ? (long) time[s] * (1 + i / wide + 1000L * (i % wide)) : 0;
			}
		}

		return total;
	}
}
