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

package DAY03.java;

import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorSpecies;

/**
 *  Day 3: Foggy Forest  Part 2
 *  squares of any orientation with trees at all four corners
 *
 *  square = edge A -> B = A + (dy, dx) with dx >= 1, dy >= 0, the other two corners are
 *  C = A + (dx, -dy) and D = B + (dx, -dy)
 *  for a tree A and one dy the candidates B, C, D over dx = 1, 2, .. are three bit runs
 *  (row A + dy, column A - dy, a diagonal) -> one AND gives the squares for 56 dx, 4 dy per register
 *  boards are stored again at every byte phase, so a run from any bit is one 32 B load + shift
 *  by 0..7
 *  no popcnt in the loop: hits go into a carry-save counter, a column that overflows gets
 *  recounted dy by dy
 *
 *  NOTE: any board size, LF or CRLF; outside 129..160 columns or above 160 rows it's the generic
 *  4-loop path
 */
public class Part2
{
	private static final VectorSpecies<Byte> B256 = ByteVector.SPECIES_256;
	private static final VectorSpecies<Long> L256 = LongVector.SPECIES_256;
	private static final long LOW56 = 0x00FFFFFFFFFFFFFFL;
	// 184 longs per table line = 23 cache lines, so table lines don't share L1 sets
	private static final int LINE = 184;
	private static final int SIDE = 160;
	private static final int PHASES = SIDE / 8 + 2;
	private static final int DIAG_PHASES = 2 * PHASES;

	// one bit per tree as words: rows (bit = column), columns from the right (bit = row),
	// diagonals per parity (bit = column + half the diagonal number)
	private static final long[] ROW_WORDS = new long[4 * LINE + 8];
	private static final long[] COL_WORDS = new long[4 * LINE + 8];
	private static final long[] DIAG_WORDS = new long[2 * 7 * LINE + 8];
	// same bits as 64-bit windows starting at every byte: [byte][line]
	private static final long[] ROW_BYTES = new long[PHASES * LINE + 8];
	private static final long[] COL_BYTES = new long[PHASES * LINE + 8];
	private static final long[] DIAG_BYTES = new long[2 * DIAG_PHASES * LINE + 8];

	static void main(String[] args) throws java.io.IOException
	{
		assert solve("#...#\n.....\n.....\n.....\n#...#".getBytes()) == 1;
		assert solve(".#...\n....#\n.....\n#....\n...#.".getBytes()) == 1;
		assert solve("..#..\n.....\n#...#\n.....\n..#..".getBytes()) == 1;
		assert solve("#..#..#\n.......\n.......\n#..#..#\n.......\n.......\n#..#..#".getBytes()) == 6;
		assert solve("#.###\n.##.#\n##.##\n.#.#.\n.##.#\n".getBytes()) == 5;
		assert solve("#######\r\n#######\r\n#######\r\n#######\r\n#######\r\n#######\r\n#######\r\n".getBytes()) == 196;

		final byte[] in = args.length > 0
			? java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0]))
			: System.in.readAllBytes();
		IO.println(solve(in));
	}

	static long solve(final byte[] in)
	{
		int len = in.length;
		while (len > 0 && in[len - 1] <= ' ')
		{
			len--;
		}

		int nl = 0;
		while (nl < len && in[nl] != '\n')
		{
			nl++;
		}

		if (nl == 0 || nl == len)
		{
			return 0;
		}

		final int stride = nl + 1;
		final int w = nl - (in[nl - 1] == '\r' ? 1 : 0);
		final int h = (len + stride - w) / stride;
		if (w < 129 || w > SIDE || h < 2 || h > SIDE || len != h * stride - (stride - w))
		{
			return generic(in, w, h, stride);
		}

		return count(in, w, h, stride);
	}

	// bit k of the three words = B, C, D are trees for dx = k + 1 (B: row A + dy, C: column A - dy,
	// D: a diagonal going up by two with dy); tables indexed by dy -> 4 dy per vector
	private static long count(final byte[] in, final int w, final int h, final int stride)
	{
		final long[] rowWords = ROW_WORDS;
		final long[] colWords = COL_WORDS;
		final long[] diagWords = DIAG_WORDS;
		final long[] rowBytes = ROW_BYTES;
		final long[] colBytes = COL_BYTES;
		final long[] diagBytes = DIAG_BYTES;
		final LongVector zero = LongVector.zero(L256);
		for (int i = 0; i < 4 * LINE; i += 4)
		{
			zero.intoArray(colWords, i);
			zero.intoArray(rowWords, i);
		}

		for (int i = 0; i < 2 * 7 * LINE; i += 4)
		{
			zero.intoArray(diagWords, i);
		}

		final int cut = 160 - w;
		for (int r = 0, p = 0; r < h; r++, p += stride)
		{
			final long w0 = ByteVector.fromArray(B256, in, p).compare(VectorOperators.EQ, (byte) '#').toLong()
				| ByteVector.fromArray(B256, in, p + 32).compare(VectorOperators.EQ, (byte) '#').toLong() << 32;
			final long w1 = ByteVector.fromArray(B256, in, p + 64).compare(VectorOperators.EQ, (byte) '#').toLong()
				| ByteVector.fromArray(B256, in, p + 96).compare(VectorOperators.EQ, (byte) '#').toLong() << 32;
			final long w2 = ByteVector.fromArray(B256, in, p + w - 32).compare(VectorOperators.EQ, (byte) '#').toLong() >>> cut;
			rowWords[r] = w0;
			rowWords[LINE + r] = w1;
			rowWords[2 * LINE + r] = w2;
			final long bit = 1L << r;
			final int word = (r >> 6) * LINE + w - 1;
			for (long b = w0; b != 0; b &= b - 1)
			{
				final int c = Long.numberOfTrailingZeros(b);
				colWords[word - c] |= bit;
				final int k = r - c + w - 1;
				final int pos = c + (k >> 1);
				diagWords[((k & 1) * 7 + (pos >> 6)) * LINE + (k >> 1)] |= 1L << pos;
			}

			for (long b = w1; b != 0; b &= b - 1)
			{
				final int c = 64 + Long.numberOfTrailingZeros(b);
				colWords[word - c] |= bit;
				final int k = r - c + w - 1;
				final int pos = c + (k >> 1);
				diagWords[((k & 1) * 7 + (pos >> 6)) * LINE + (k >> 1)] |= 1L << pos;
			}

			for (long b = w2; b != 0; b &= b - 1)
			{
				final int c = 128 + Long.numberOfTrailingZeros(b);
				colWords[word - c] |= bit;
				final int k = r - c + w - 1;
				final int pos = c + (k >> 1);
				diagWords[((k & 1) * 7 + (pos >> 6)) * LINE + (k >> 1)] |= 1L << pos;
			}
		}

		final int rows = h + 8;
		final int cols = w + 8;
		final int halves = (h + w) / 2 + 8;
		for (int at = 0, n = (Math.max(h, w) + 7) >> 3; at < n; at++)
		{
			final int from = (at >> 3) * LINE;
			final int to = at * LINE;
			final LongVector down = LongVector.broadcast(L256, (at & 7) << 3);
			// vector shift by 64 = shift by 0 -> two shifts to get the word out for byte 0
			final LongVector up = LongVector.broadcast(L256, 63 - ((at & 7) << 3));
			for (int i = 0; i < rows; i += 4)
			{
				LongVector.fromArray(L256, rowWords, from + i).lanewise(VectorOperators.LSHR, down)
					.or(LongVector.fromArray(L256, rowWords, from + LINE + i).lanewise(VectorOperators.LSHL, up).lanewise(VectorOperators.LSHL, 1))
					.intoArray(rowBytes, to + i);
			}

			for (int i = 0; i < cols; i += 4)
			{
				LongVector.fromArray(L256, colWords, from + i).lanewise(VectorOperators.LSHR, down)
					.or(LongVector.fromArray(L256, colWords, from + LINE + i).lanewise(VectorOperators.LSHL, up).lanewise(VectorOperators.LSHL, 1))
					.intoArray(colBytes, to + i);
			}
		}

		for (int parity = 0; parity < 2; parity++)
		{
			for (int at = 0, n = ((h + w) / 2 + (w + 1) / 2 + 8) >> 3; at < n; at++)
			{
				final int from = (parity * 7 + (at >> 3)) * LINE;
				final int to = (parity * DIAG_PHASES + at) * LINE;
				final LongVector down = LongVector.broadcast(L256, (at & 7) << 3);
				final LongVector up = LongVector.broadcast(L256, 63 - ((at & 7) << 3));
				for (int i = 0; i < halves; i += 4)
				{
					LongVector.fromArray(L256, diagWords, from + i).lanewise(VectorOperators.LSHR, down)
						.or(LongVector.fromArray(L256, diagWords, from + LINE + i).lanewise(VectorOperators.LSHL, up).lanewise(VectorOperators.LSHL, 1))
						.intoArray(diagBytes, to + i);
				}
			}
		}

		long squares = 0;
		for (int c = 0; c < w - 1; c++)
		{
			final long n = column(c, w, h);
			squares += n >= 0 ? n : exact(c, w, h);
		}

		return squares;
	}

	// squares with corner A in column c, -1 if a counter is full
	// hits are rare: bit by bit into planes (ones, twos, carries out); bits above 56 = next strip, cut when counted
	private static long column(final int c, final int w, final int h)
	{
		final long[] rowBytes = ROW_BYTES;
		final long[] colBytes = COL_BYTES;
		final long[] diagBytes = DIAG_BYTES;
		final long[] colWords = COL_WORDS;
		final int strips = Math.min(3, (w - 2 - c) / 56 + 1);
		final int col = w - 1 - c;
		final LongVector sr = LongVector.broadcast(L256, (c + 1) & 7);
		LongVector ones = LongVector.zero(L256);
		LongVector twos = ones;
		LongVector full = ones;
		// strip by strip, trees top down: inner trip count only shrinks inside a strip -> exit branch predicts
		for (int q = 0; q < strips; q++)
		{
			final int rowLine = ((c + 1 + 56 * q) >> 3) * LINE;
			// a tree below this row has no room for a square of this strip
			final int last = h - 2 - 56 * q;
			for (int word = 0; word < 3 && word << 6 <= last; word++)
			{
				for (long b = colWords[word * LINE + col]; b != 0; b &= b - 1)
				{
					final int r = (word << 6) + Long.numberOfTrailingZeros(b);
					if (r > last)
					{
						break;
					}

					final int k = r - c + w - 1;
					final int half = k >> 1;
					final int most = Math.min(c, last - r);
					final int down = r + 1 + 56 * q;
					final int along = c + 1 + half + 56 * q;
					final int ir = rowLine + r;
					final LongVector sc = LongVector.broadcast(L256, down & 7);
					final LongVector sd = LongVector.broadcast(L256, along & 7);
					// one index per table so a load address is the index and nothing else
					for (int i = ir, j = (down >> 3) * LINE + col, d = ((k & 1) * DIAG_PHASES + (along >> 3)) * LINE + half, end = ir + most;
						i <= end; i += 8, j += 8, d += 8)
					{
						final LongVector a = LongVector.fromArray(L256, rowBytes, i).lanewise(VectorOperators.LSHR, sr)
							.and(LongVector.fromArray(L256, colBytes, j).lanewise(VectorOperators.LSHR, sc))
							.and(LongVector.fromArray(L256, diagBytes, d).lanewise(VectorOperators.LSHR, sd));
						final LongVector e = LongVector.fromArray(L256, rowBytes, i + 4).lanewise(VectorOperators.LSHR, sr)
							.and(LongVector.fromArray(L256, colBytes, j + 4).lanewise(VectorOperators.LSHR, sc))
							.and(LongVector.fromArray(L256, diagBytes, d + 4).lanewise(VectorOperators.LSHR, sd));
						final LongVector u = ones.lanewise(VectorOperators.XOR, a);
						final LongVector carry = ones.and(a).or(u.and(e));
						ones = u.lanewise(VectorOperators.XOR, e);
						full = full.or(twos.and(carry));
						twos = twos.lanewise(VectorOperators.XOR, carry);
					}
				}
			}
		}

		if ((full.lane(0) | full.lane(1) | full.lane(2) | full.lane(3)) << 8 != 0)
		{
			return -1;
		}

		return Long.bitCount(ones.lane(0) & LOW56) + Long.bitCount(ones.lane(1) & LOW56)
			+ Long.bitCount(ones.lane(2) & LOW56) + Long.bitCount(ones.lane(3) & LOW56)
			+ 2 * (Long.bitCount(twos.lane(0) & LOW56) + Long.bitCount(twos.lane(1) & LOW56)
			+ Long.bitCount(twos.lane(2) & LOW56) + Long.bitCount(twos.lane(3) & LOW56));
	}

	// same column with a popcnt per word, for when the counter overflows
	private static long exact(final int c, final int w, final int h)
	{
		final long[] rowBytes = ROW_BYTES;
		final long[] colBytes = COL_BYTES;
		final long[] diagBytes = DIAG_BYTES;
		final long[] colWords = COL_WORDS;
		final int strips = Math.min(3, (w - 2 - c) / 56 + 1);
		final int col = w - 1 - c;
		long squares = 0;
		for (int word = 0; word < 3; word++)
		{
			for (long b = colWords[word * LINE + col]; b != 0; b &= b - 1)
			{
				final int r = (word << 6) + Long.numberOfTrailingZeros(b);
				final int k = r - c + w - 1;
				final int half = k >> 1;
				for (int q = 0; q < strips; q++)
				{
					final int most = Math.min(c, h - 2 - r - 56 * q);
					final int down = r + 1 + 56 * q;
					final int along = c + 1 + half + 56 * q;
					final int ir = ((c + 1 + 56 * q) >> 3) * LINE + r;
					final int ic = (down >> 3) * LINE + col;
					final int id = ((k & 1) * DIAG_PHASES + (along >> 3)) * LINE + half;
					for (int dy = 0; dy <= most; dy++)
					{
						squares += Long.bitCount((rowBytes[ir + dy] >>> ((c + 1) & 7)) & (colBytes[ic + dy] >>> (down & 7))
							& (diagBytes[id + dy] >>> (along & 7)) & LOW56);
					}
				}
			}
		}

		return squares;
	}

	// any board: every pair of trees that can be the edge A -> B + two byte probes
	private static long generic(final byte[] in, final int w, final int h, final int stride)
	{
		long squares = 0;
		for (int r = 0; r < h; r++)
		{
			for (int c = 0; c < w; c++)
			{
				if (!tree(in, r * stride + c))
				{
					continue;
				}

				for (int dy = 0; dy <= c && r + dy < h; dy++)
				{
					for (int dx = 1; c + dx < w && r + dx + dy < h; dx++)
					{
						if (tree(in, (r + dy) * stride + c + dx) && tree(in, (r + dx) * stride + c - dy)
							&& tree(in, (r + dx + dy) * stride + c + dx - dy))
						{
							squares++;
						}
					}
				}
			}
		}

		return squares;
	}

	private static boolean tree(final byte[] in, final int at)
	{
		return at < in.length && in[at] == '#';
	}
}
