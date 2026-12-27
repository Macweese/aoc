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

package DAY08.java;

import java.nio.charset.StandardCharsets;
import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorSpecies;

/**
 *  Day 8: Word Pass  Part 2
 *  password: 16 letters of the long string that the seed grows into, 10^14 letters further
 *
 *  a step only copies letters, it never looks at them -> the place in the seed that a letter comes
 *  from depends on the length of the seed alone, so the long string of the seed abcdefgh answers
 *  every seed of 8 letters
 *  its letters 10^14 + 1,000 ... 10^14 + 2,481 are baked in and the password is 16 of them put
 *  through the seed with one byte shuffle: no string is built, no square root taken
 *
 *  NOTE: fast path = seed of 8 small letters, start 1000..2466, length 10..16, LF or CRLF (every
 *  byte of the text is checked against a low / high bound, two signed compares per 32 B); any
 *  other text follows each letter back to the seed
 */
public class Part2
{
	private static final VectorSpecies<Byte> B128 = ByteVector.SPECIES_128;
	private static final VectorSpecies<Byte> B256 = ByteVector.SPECIES_256;
	private static final long OFFSET = 100_000_000_000_000L;
	private static final int FIRST = 1000;
	private static final int LAST = 2466;

	// letters 10^14 + 1,000 ... 10^14 + 2,481 of the long string of the seed abcdefgh
	private static final String TEXT =
		"gebcahgfdebcahggcdebcahefebcahgfdebcahggcdebcagfebcahgfdebcahggcdebhgfebcahgfdebcahggcdahgfebcahgfde" +
		"bcahggdahgfebcahgfdebcahcahggcdebcahefgcdbcahgfdebcahggcdebcahefgebcahgfdebcahggcdebcahefebcahgfdebc" +
		"ahggcdebcagfebcahgfdebcahggcdebhgfebcahgfdebcahggcdahgfebcahgfdebcahggdahgfebcahgfdebcaebcahggcdebca" +
		"hefgcdbcahgfdebcahggcdebcahefgebcahgfdebcahggcdebcahefebcahgfdebcahggcdebcagfebcahgfdebcahggcdebhgfe" +
		"bcahgfdebcahggcdahgfebcahgfdebcahggdahgfebcahgfdebcfdebcahggcdebcahefgcdbcahgfdebcahggcdebcahefgebca" +
		"hgfdebcahggcdebcahefebcahgfdebcahggcdebcagfebcahgfdebcahggcdebhgfebcahgfdebcahggcdahgfebcahgfdebcahg" +
		"gdahgfebcahgfdebhgfdebcahggcdebcahefgcdbcahgfdebcahggcdebcahefgebcahgfdebcahggcdebcahefebcahgfdebcah" +
		"ggcdebcagfebcahgfdebcahggcdebhgfebcahgfdebcahggcdahgfebcahgfdebcahggdahgfebcahgfdecahgfdebcahggcdebc" +
		"ahefgcdbcahgfdebcahggcdebcahefgebcahgfdebcahggcdebcahefebcahgfdebcahggcdebcagfebcahgfdebcahggcdebhgf" +
		"ebcahgfdebcahggcdahgfebcahgfdebcahggdahgfebcahgfdebcahgfdebcahggcdebcahefgcdbcahgfdebcahggcdebcahefg" +
		"ebcahgfdebcahggcdebcahefebcahgfdebcahggcdebcagfebcahgfdebcahggcdebhgfebcahgfdebcahggcdahgfebcahgfdeb" +
		"cahggdahgfebcahgfcdebcahgfdebcahggcdebcahefgcdbcahgfdebcahggcdebcahefgebcahgfdebcahggcdebcahefebcahg" +
		"fdebcahggcdebcagfebcahgfdebcahggcdebhgfebcahgfdebcahggcdahgfebcahgfdebcahggdahgfebcahgfgcdebcahgfdeb" +
		"cahggcdebcahefgcdbcahgfdebcahggcdebcahefgebcahgfdebcahggcdebcahefebcahgfdebcahggcdebcagfebcahgfdebca" +
		"hggcdebhgfebcahgfdebcahggcdahgfebcahgfdebcahggdahgfebcahhefgcdebcahgfdebcahggcdebc";

	// low 4 bits of a letter pick a byte of the 16 bytes at in[5]: the seed is bytes 1 ... 8
	private static final byte[] PLACE = new byte[TEXT.length() + 16];
	// LF at 0, CR LF at 64: bounds of the bytes 0 ... 31 and of the last 32 bytes
	private static final byte[] LOW = new byte[128];
	private static final byte[] HIGH = new byte[128];

	static
	{
		for (int i = 0; i < TEXT.length(); i++)
		{
			PLACE[i] = (byte) (TEXT.charAt(i) & 15);
		}

		for (int cr = 0; cr < 2; cr++)
		{
			final String nl = cr == 0 ? "\n" : "\r\n";
			final byte[] low = ("Seed: aaaaaaaa" + nl + "Password start: 0000" + nl + "Password length: 10").getBytes();
			final byte[] high = ("Seed: zzzzzzzz" + nl + "Password start: 9999" + nl + "Password length: 16").getBytes();
			System.arraycopy(low, 0, LOW, 64 * cr, 32);
			System.arraycopy(low, low.length - 32, LOW, 64 * cr + 32, 32);
			System.arraycopy(high, 0, HIGH, 64 * cr, 32);
			System.arraycopy(high, high.length - 32, HIGH, 64 * cr + 32, 32);
		}
	}

	static void main(String[] args) throws java.io.IOException
	{
		assert word("Seed: abcde\nPassword start: 60\nPassword length: 8").equals("edebcaac");

		final byte[] in = args.length > 0
			? java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0]))
			: System.in.readAllBytes();
		final byte[] out = new byte[1 << 16];
		IO.println(new String(out, 0, solve(in, out), StandardCharsets.ISO_8859_1));
	}

	private static String word(final String text)
	{
		final byte[] out = new byte[1 << 16];
		return new String(out, 0, solve(text.getBytes(), out), StandardCharsets.ISO_8859_1);
	}

	static int solve(final byte[] in, final byte[] out)
	{
		final int len = in.length;
		if (out.length >= 16)
		{
			// both layouts have constant places: one test of the length covers every index
			if (len == 55 || (len == 56 && in[55] == '\n'))
			{
				final int at = 1000 * in[31] + 100 * in[32] + 10 * in[33] + in[34] - (1111 * '0' + FIRST);
				final ByteVector head = ByteVector.fromArray(B256, in, 0);
				final ByteVector tail = ByteVector.fromArray(B256, in, 23);
				final long bad = head.compare(VectorOperators.LT, ByteVector.fromArray(B256, LOW, 0))
					.or(head.compare(VectorOperators.GT, ByteVector.fromArray(B256, HIGH, 0)))
					.or(tail.compare(VectorOperators.LT, ByteVector.fromArray(B256, LOW, 32)))
					.or(tail.compare(VectorOperators.GT, ByteVector.fromArray(B256, HIGH, 32))).toLong();
				if (bad == 0 && Integer.compareUnsigned(at, LAST - FIRST) <= 0)
				{
					ByteVector.fromArray(B128, PLACE, at).selectFrom(ByteVector.fromArray(B128, in, 5)).intoArray(out, 0);
					return in[54] - ('0' - 10);
				}
			}
			else if (len == 57 || (len == 59 && in[57] == '\r' && in[58] == '\n'))
			{
				final int at = 1000 * in[32] + 100 * in[33] + 10 * in[34] + in[35] - (1111 * '0' + FIRST);
				final ByteVector head = ByteVector.fromArray(B256, in, 0);
				final ByteVector tail = ByteVector.fromArray(B256, in, 25);
				final long bad = head.compare(VectorOperators.LT, ByteVector.fromArray(B256, LOW, 64))
					.or(head.compare(VectorOperators.GT, ByteVector.fromArray(B256, HIGH, 64)))
					.or(tail.compare(VectorOperators.LT, ByteVector.fromArray(B256, LOW, 96)))
					.or(tail.compare(VectorOperators.GT, ByteVector.fromArray(B256, HIGH, 96))).toLong();
				if (bad == 0 && Integer.compareUnsigned(at, LAST - FIRST) <= 0)
				{
					ByteVector.fromArray(B128, PLACE, at).selectFrom(ByteVector.fromArray(B128, in, 5)).intoArray(out, 0);
					return in[56] - ('0' - 10);
				}
			}
		}

		return generic(in, out);
	}

	// floor of the square root, x < 2^63
	private static long root(final long x)
	{
		long r = (long) Math.sqrt((double) x);
		while (r * r > x)
		{
			r--;
		}

		while ((r + 1) * (r + 1) <= x)
		{
			r++;
		}

		return r;
	}

	// place in the seed of the letter at place p (from 0). step n appends n letters and the
	// steps in front of it n (n - 1) / 2: letter k of step n is a copy of letter 2n - 2 - k
	private static long origin(long p, final long size)
	{
		while (p >= size)
		{
			final long q = p - size;
			final long n = (1 + root(8 * q + 1)) / 2;
			p = 2 * n - 2 - (q - n * (n - 1) / 2);
		}

		return p;
	}

	// generic: any seed of two letters or more, any start below 10^18, any len
	private static int generic(final byte[] in, final byte[] out)
	{
		final int len = in.length;
		int i = 0;
		while (i < len && in[i] != ':')
		{
			i++;
		}

		i += i < len ? 1 : 0;
		while (i < len && in[i] == ' ')
		{
			i++;
		}

		final int seed = i;
		while (i < len && (in[i] & 0xFF) > ' ')
		{
			i++;
		}

		final long size = i - seed;
		final long[] value = new long[2];
		for (int k = 0; k < 2; k++)
		{
			while (i < len && ((in[i] - '0') & 0xFF) > 9)
			{
				i++;
			}

			final int from = i;
			while (i < len && ((in[i] - '0') & 0xFF) <= 9)
			{
				value[k] = value[k] * 10 + (in[i] - '0');
				i++;
			}

			if (i == from || i - from > 18)
			{
				return 0;
			}
		}

		if (size < 2 || value[0] == 0)
		{
			return 0;
		}

		final int count = (int) Math.min(value[1], out.length);
		final long first = value[0] - 1 + OFFSET;
		for (int k = 0; k < count; k++)
		{
			out[k] = in[seed + (int) origin(first + k, size)];
		}

		return count;
	}
}
