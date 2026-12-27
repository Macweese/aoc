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

package DAY04.java;

import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.IntVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorSpecies;

/**
 *  Day 4: Perilous Pier  Part 1
 *  shortest instruction length per barcode, summed
 *
 *  a length p fails when two known symbols p, 2p, 3p.. apart differ
 *  text as three bit planes (bit 4, bit 3, bit 5 & bit 2 = perfect hash of the symbols), so
 *  "symbols i and i + d are known, different, same line" is one mask per distance d = 1..7,
 *  224 symbols at a time
 *  "any clash in this line" is one add (the carry runs to the line end), the failed lengths are
 *  counted in unary at the line end -> one popcnt sums the answers, no line is cut out of the text
 *
 *  NOTE: LF or CRLF; a line over 8 symbols or a text over 1 MiB goes the generic way
 */
public class Part1
{
	private static final VectorSpecies<Byte> B256 = ByteVector.SPECIES_256;
	private static final VectorSpecies<Integer> I256 = IntVector.SPECIES_256;
	private static final VectorSpecies<Long> L256 = LongVector.SPECIES_256;
	private static final int LIMIT = 1 << 20;
	private static final long LOW56 = 0x00FFFFFFFFFFFFFFL;
	private static final long OWN = 0xFFFFFFFFFFFFFF00L;

	// bit planes as 64-bit words starting every 56 bits: word n = bytes 56n - 8 ...56n + 55, kept as two ints (the
	// movemasks of its 32 B halves); the byte in front of the text reads as LF, CR gets the code of LF
	// planes = bit 4, bit 3, bit 5 & bit 2:   b 000   g 001   LF 010   o 011   r 100   v 101   y 110   ? 111
	private static final int[] WORD_A = new int[LIMIT / 28 + 128];
	private static final int[] WORD_B = new int[LIMIT / 28 + 128];
	private static final int[] WORD_C = new int[LIMIT / 28 + 128];
	private static final long[] UNARY = new long[LIMIT / 56 + 64];
	private static final byte[] EDGE = new byte[64 + 448];

	static void main(String[] args) throws java.io.IOException
	{
		assert solve("rgbrgbrgbr\n?rv\no??v???y\n??bg?v??\n??b?????\n???".getBytes()) == 16;
		assert solve("?rv\r\no??v???y\r\n??bg?v??\r\n??b?????\r\n???\r\n".getBytes()) == 13;

		final byte[] in = args.length > 0
			? java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0]))
			: System.in.readAllBytes();
		IO.println(solve(in));
	}

	static long solve(final byte[] in)
	{
		final int len = in.length;
		if (len == 0)
		{
			return 0;
		}

		if (len > LIMIT)
		{
			return generic(in);
		}

		final int[] wa = WORD_A;
		final int[] wb = WORD_B;
		final int[] wc = WORD_C;
		// LF behind the text ends the last line, its bit has to be in a word
		final int words = (len / 224 + 1) << 2;
		final int inner = len >= 112 ? (len - 56) / 56 : 1;
		final byte[] edge = EDGE;

		// first word: 8 LF then the text
		ByteVector.broadcast(B256, (byte) '\n').intoArray(edge, 0);
		ByteVector.broadcast(B256, (byte) '\n').intoArray(edge, 32);
		System.arraycopy(in, 0, edge, 8, Math.min(len, 56));
		planes(edge, 0, 0, 1, wa, wb, wc);
		planes(in, 48, 1, inner, wa, wb, wc);
		// last words: end of the text then LF
		final int from = 56 * inner - 8;
		for (int i = 0; i < 480; i += 32)
		{
			ByteVector.broadcast(B256, (byte) '\n').intoArray(edge, i);
		}

		if (from < len)
		{
			System.arraycopy(in, from, edge, 0, len - from);
		}

		planes(edge, 0, inner, words, wa, wb, wc);

		final long[] unary = UNARY;
		if (lines(wa, wb, wc, unary, words))
		{
			return generic(in);
		}

		long sum = 0;
		for (int n = 0; n < words; n++)
		{
			sum += Long.bitCount(unary[n]);
		}

		return sum;
	}

	private static void planes(final byte[] text, int at, final int first, final int last, final int[] wa, final int[] wb, final int[] wc)
	{
		for (int n = first << 1; n < last << 1; n += 2, at += 56)
		{
			final ByteVector lo = ByteVector.fromArray(B256, text, at);
			final ByteVector hi = ByteVector.fromArray(B256, text, at + 32);
			wa[n] = (int) lo.and((byte) 0x10).compare(VectorOperators.EQ, (byte) 0x10).toLong();
			wa[n + 1] = (int) hi.and((byte) 0x10).compare(VectorOperators.EQ, (byte) 0x10).toLong();
			wb[n] = (int) lo.and((byte) 0x08).compare(VectorOperators.EQ, (byte) 0x08).toLong();
			wb[n + 1] = (int) hi.and((byte) 0x08).compare(VectorOperators.EQ, (byte) 0x08).toLong();
			wc[n] = (int) lo.and((byte) 0x24).compare(VectorOperators.EQ, (byte) 0x24).toLong();
			wc[n + 1] = (int) hi.and((byte) 0x24).compare(VectorOperators.EQ, (byte) 0x24).toLong();
		}
	}

	// a line belongs to the word with its line end in bits 8..63: <= 8 symbols so it's whole in that word
	// true if some line is longer
	private static boolean lines(final int[] wa, final int[] wb, final int[] wc, final long[] unary, final int words)
	{
		LongVector bad = LongVector.zero(L256);
		for (int k = 0; k < words; k += 4)
		{
			final LongVector a = IntVector.fromArray(I256, wa, k << 1).reinterpretAsLongs();
			final LongVector b = IntVector.fromArray(I256, wb, k << 1).reinterpretAsLongs();
			final LongVector c = IntVector.fromArray(I256, wc, k << 1).reinterpretAsLongs();
			final LongVector unknown = a.and(b).and(c);
			final LongVector end = b.lanewise(VectorOperators.AND_NOT, a).lanewise(VectorOperators.AND_NOT, c);
			final LongVector inside = end.not();

			// clash d: bit i <=> symbols i and i + d are known, different and in one line
			// length p fails when two symbols p, 2p, 3p.. apart clash
			LongVector near = end.or(end.lanewise(VectorOperators.LSHR, 1));
			final LongVector c1 = a.lanewise(VectorOperators.XOR, a.lanewise(VectorOperators.LSHR, 1))
				.or(b.lanewise(VectorOperators.XOR, b.lanewise(VectorOperators.LSHR, 1)))
				.or(c.lanewise(VectorOperators.XOR, c.lanewise(VectorOperators.LSHR, 1)))
				.lanewise(VectorOperators.AND_NOT, unknown.or(unknown.lanewise(VectorOperators.LSHR, 1)).or(near));
			near = near.or(end.lanewise(VectorOperators.LSHR, 2));
			final LongVector c2 = a.lanewise(VectorOperators.XOR, a.lanewise(VectorOperators.LSHR, 2))
				.or(b.lanewise(VectorOperators.XOR, b.lanewise(VectorOperators.LSHR, 2)))
				.or(c.lanewise(VectorOperators.XOR, c.lanewise(VectorOperators.LSHR, 2)))
				.lanewise(VectorOperators.AND_NOT, unknown.or(unknown.lanewise(VectorOperators.LSHR, 2)).or(near));
			near = near.or(end.lanewise(VectorOperators.LSHR, 3));
			final LongVector c3 = a.lanewise(VectorOperators.XOR, a.lanewise(VectorOperators.LSHR, 3))
				.or(b.lanewise(VectorOperators.XOR, b.lanewise(VectorOperators.LSHR, 3)))
				.or(c.lanewise(VectorOperators.XOR, c.lanewise(VectorOperators.LSHR, 3)))
				.lanewise(VectorOperators.AND_NOT, unknown.or(unknown.lanewise(VectorOperators.LSHR, 3)).or(near));
			near = near.or(end.lanewise(VectorOperators.LSHR, 4));
			final LongVector c4 = a.lanewise(VectorOperators.XOR, a.lanewise(VectorOperators.LSHR, 4))
				.or(b.lanewise(VectorOperators.XOR, b.lanewise(VectorOperators.LSHR, 4)))
				.or(c.lanewise(VectorOperators.XOR, c.lanewise(VectorOperators.LSHR, 4)))
				.lanewise(VectorOperators.AND_NOT, unknown.or(unknown.lanewise(VectorOperators.LSHR, 4)).or(near));
			near = near.or(end.lanewise(VectorOperators.LSHR, 5));
			final LongVector c5 = a.lanewise(VectorOperators.XOR, a.lanewise(VectorOperators.LSHR, 5))
				.or(b.lanewise(VectorOperators.XOR, b.lanewise(VectorOperators.LSHR, 5)))
				.or(c.lanewise(VectorOperators.XOR, c.lanewise(VectorOperators.LSHR, 5)))
				.lanewise(VectorOperators.AND_NOT, unknown.or(unknown.lanewise(VectorOperators.LSHR, 5)).or(near));
			near = near.or(end.lanewise(VectorOperators.LSHR, 6));
			final LongVector c6 = a.lanewise(VectorOperators.XOR, a.lanewise(VectorOperators.LSHR, 6))
				.or(b.lanewise(VectorOperators.XOR, b.lanewise(VectorOperators.LSHR, 6)))
				.or(c.lanewise(VectorOperators.XOR, c.lanewise(VectorOperators.LSHR, 6)))
				.lanewise(VectorOperators.AND_NOT, unknown.or(unknown.lanewise(VectorOperators.LSHR, 6)).or(near));
			near = near.or(end.lanewise(VectorOperators.LSHR, 7));
			final LongVector c7 = a.lanewise(VectorOperators.XOR, a.lanewise(VectorOperators.LSHR, 7))
				.or(b.lanewise(VectorOperators.XOR, b.lanewise(VectorOperators.LSHR, 7)))
				.or(c.lanewise(VectorOperators.XOR, c.lanewise(VectorOperators.LSHR, 7)))
				.lanewise(VectorOperators.AND_NOT, unknown.or(unknown.lanewise(VectorOperators.LSHR, 7)).or(near));
			// 9 symbols with no line end below bit 56 = a line longer than 8
			near = near.or(end.lanewise(VectorOperators.LSHR, 8));
			bad = bad.or(LongVector.broadcast(L256, LOW56).lanewise(VectorOperators.AND_NOT, near));

			final LongVector e3 = c3.or(c6);
			final LongVector e2 = c2.or(c4).or(c6);
			final LongVector e1 = c1.or(c5).or(c7).or(e2).or(c3);

			// OR of the clashes of a line, at its line end: inside a line inside is a run of ones,
			// the lowest clash starts a carry and the carry stops at the line end
			final LongVector g0 = end.and(inside.lanewise(VectorOperators.LSHL, 1)).and(OWN);
			final LongVector g1 = g0.and(e1.add(inside));
			final LongVector g2 = g1.and(e2.add(inside));
			final LongVector g3 = g2.and(e3.add(inside));
			final LongVector g4 = g3.and(c4.add(inside));
			final LongVector g5 = g4.and(c5.add(inside));
			final LongVector g6 = g5.and(c6.add(inside));
			final LongVector g7 = g6.and(c7.add(inside));

			// g0..g7 count in unary at the line end: a line of n symbols has n + 1 places and a count <= n,
			// so shifted down by p the eight masks never meet
			g0.or(g1.lanewise(VectorOperators.LSHR, 1)).or(g2.lanewise(VectorOperators.LSHR, 2))
				.or(g3.lanewise(VectorOperators.LSHR, 3)).or(g4.lanewise(VectorOperators.LSHR, 4))
				.or(g5.lanewise(VectorOperators.LSHR, 5)).or(g6.lanewise(VectorOperators.LSHR, 6))
				.or(g7.lanewise(VectorOperators.LSHR, 7)).intoArray(unary, k);
		}

		return bad.compare(VectorOperators.EQ, 0).toLong() != 15;
	}

	// generic: one color per class i mod p, any line length
	private static long generic(final byte[] in)
	{
		long sum = 0;
		int i = 0;
		while (i < in.length)
		{
			final int s = i;
			int n = 0;
			while (i + n < in.length && in[s + n] != '\n' && in[s + n] != '\r')
			{
				n++;
			}

			i += n + 1;
			if (n == 0)
			{
				continue;
			}

			int p = 1;
			for (; p < n; p++)
			{
				boolean ok = true;
				for (int r = 0; r < p && ok; r++)
				{
					byte seen = '?';
					for (int k = r; k < n; k += p)
					{
						final byte ch = in[s + k];
						if (ch == '?')
						{
							continue;
						}

						if (seen != '?' && seen != ch)
						{
							ok = false;
							break;
						}

						seen = ch;
					}
				}

				if (ok)
				{
					break;
				}
			}

			sum += p;
		}

		return sum;
	}
}
