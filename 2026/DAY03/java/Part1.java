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
 *  Day 3: Foggy Forest  Part 1
 *  axis-aligned squares with trees at all four corners
 *
 *  a square = its upper left corner A + its lower right corner, which is on the diagonal through A
 *  rows go bottom up and every diagonal keeps one word of bits: the columns of the trees that the
 *  rows below left on it. for a tree A that word & the row of A = every square with three trees
 *  (A, upper right in the row of A, lower right on the diagonal), the 4th corner is one byte of
 *  the text
 *
 *  NOTE: any board size, LF or CRLF
 */
public class Part1
{
	private static final VectorSpecies<Byte> B256 = ByteVector.SPECIES_256;
	private static final VectorSpecies<Long> L256 = LongVector.SPECIES_256;
	private static final int MASK = 1023;
	// trees below the current row by diagonal, 1 bit per column, 64 columns per array
	// index & MASK keeps every access in bounds without a test
	private static final long[] D0 = new long[MASK + 1];
	private static final long[] D1 = new long[MASK + 1];
	private static final long[] D2 = new long[MASK + 1];

	static void main(String[] args) throws java.io.IOException
	{
		assert solve("#...#\n.....\n.....\n.....\n#...#".getBytes()) == 1;
		assert solve("#.###\n.##.#\n##.##\n.#.#.\n.##.#".getBytes()) == 1;
		assert solve("#..#\n.##.\n.##.\n#..#".getBytes()) == 2;
		assert solve("#.#.#\n.....\n#.#.#\n.....\n#.#.#\n".getBytes()) == 5;
		assert solve("#####\r\n#####\r\n#####\r\n#####\r\n#####\r\n".getBytes()) == 30;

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
		if (w < 129 || w > 160 || h < 2 || h > 512 || len != h * stride - (stride - w))
		{
			return generic(in, w, h, stride);
		}

		// two rows tell if the board is dense, the sweep only pays for few trees
		if (Long.bitCount(trees(in, 0)) + Long.bitCount(trees(in, 32)) > 20)
		{
			return generic(in, w, h, stride);
		}

		return sweep(in, w, h, stride);
	}

	private static long trees(final byte[] in, final int at)
	{
		return ByteVector.fromArray(B256, in, at).compare(VectorOperators.EQ, (byte) '#').toLong();
	}

	private static long sweep(final byte[] in, final int w, final int h, final int stride)
	{
		final long[] d0 = D0;
		final long[] d1 = D1;
		final long[] d2 = D2;
		// Arrays.fill is a store per word on Graal
		final LongVector zero = LongVector.zero(L256);
		for (int i = 0; i < h + 64; i += 4)
		{
			zero.intoArray(d0, i);
		}

		for (int i = 0; i < h + 128; i += 4)
		{
			zero.intoArray(d1, i);
		}

		for (int i = 0; i < h + 160; i += 4)
		{
			zero.intoArray(d2, i);
		}

		final int cut = 160 - w;
		long squares = 0;
		for (int r = h - 1, p = r * stride; r >= 0; r--, p -= stride)
		{
			// by hand: Graal doesn't always inline a helper with vector code
			final long w0 = ByteVector.fromArray(B256, in, p).compare(VectorOperators.EQ, (byte) '#').toLong()
				| ByteVector.fromArray(B256, in, p + 32).compare(VectorOperators.EQ, (byte) '#').toLong() << 32;
			final long w1 = ByteVector.fromArray(B256, in, p + 64).compare(VectorOperators.EQ, (byte) '#').toLong()
				| ByteVector.fromArray(B256, in, p + 96).compare(VectorOperators.EQ, (byte) '#').toLong() << 32;
			// last vector ends at the row end -> no read past the text
			final long w2 = ByteVector.fromArray(B256, in, p + w - 32).compare(VectorOperators.EQ, (byte) '#').toLong() >>> cut;
			final int base = h - 1 - r;
			final int step = 1 - stride;

			for (long b = w0; b != 0; b &= b - 1)
			{
				final int c1 = Long.numberOfTrailingZeros(b);
				final int k = (base + c1) & MASK;
				final long old = d0[k];
				long x0 = old & w0;
				long x1 = d1[k] & w1;
				long x2 = d2[k] & w2;
				d0[k] = old | (b & -b);
				if ((x0 | x1 | x2) != 0)
				{
					final int q = p + c1 * step;
					for (; x0 != 0; x0 &= x0 - 1)
					{
						squares += in[q + Long.numberOfTrailingZeros(x0) * stride] & 1;
					}

					for (; x1 != 0; x1 &= x1 - 1)
					{
						squares += in[q + (64 + Long.numberOfTrailingZeros(x1)) * stride] & 1;
					}

					for (; x2 != 0; x2 &= x2 - 1)
					{
						squares += in[q + (128 + Long.numberOfTrailingZeros(x2)) * stride] & 1;
					}
				}
			}

			for (long b = w1; b != 0; b &= b - 1)
			{
				final int s = Long.numberOfTrailingZeros(b);
				final int k = (base + 64 + s) & MASK;
				final long old = d1[k];
				long x1 = old & w1;
				long x2 = d2[k] & w2;
				d1[k] = old | (b & -b);
				if ((x1 | x2) != 0)
				{
					final int q = p + (64 + s) * step;
					for (; x1 != 0; x1 &= x1 - 1)
					{
						squares += in[q + (64 + Long.numberOfTrailingZeros(x1)) * stride] & 1;
					}

					for (; x2 != 0; x2 &= x2 - 1)
					{
						squares += in[q + (128 + Long.numberOfTrailingZeros(x2)) * stride] & 1;
					}
				}
			}

			for (long b = w2; b != 0; b &= b - 1)
			{
				final int s = Long.numberOfTrailingZeros(b);
				final int k = (base + 128 + s) & MASK;
				final long old = d2[k];
				d2[k] = old | (b & -b);
				final int q = p + (128 + s) * step;
				for (long x2 = old & w2; x2 != 0; x2 &= x2 - 1)
				{
					squares += in[q + (128 + Long.numberOfTrailingZeros(x2)) * stride] & 1;
				}
			}
		}

		return squares;
	}

	// any board: rows d apart, a column with a tree in both is a side, two such columns d apart = a square
	private static long generic(final byte[] in, final int w, final int h, final int stride)
	{
		final int words = (w + 63) >> 6;
		final long[] g = new long[h * (words + 1)];
		for (int r = 0; r < h; r++)
		{
			for (int c = 0; c < w; c++)
			{
				final int at = r * stride + c;
				if (at < in.length && in[at] == '#')
				{
					g[r * (words + 1) + (c >> 6)] |= 1L << c;
				}
			}
		}

		long squares = 0;
		final int most = Math.min(h, w) - 1;
		for (int r = 0; r < h - 1; r++)
		{
			final int lim = Math.min(h - 1 - r, most);
			for (int d = 1; d <= lim; d++)
			{
				final int a = r * (words + 1);
				final int b = (r + d) * (words + 1);
				final int q = d >> 6;
				final int s = d & 63;
				for (int k = 0; k + q < words; k++)
				{
					final long lo = g[a + k] & g[b + k];
					final long x = g[a + k + q] & g[b + k + q];
					final long y = g[a + k + q + 1] & g[b + k + q + 1];
					squares += Long.bitCount(lo & (s == 0 ? x : x >>> s | y << (64 - s)));
				}
			}
		}

		return squares;
	}
}
