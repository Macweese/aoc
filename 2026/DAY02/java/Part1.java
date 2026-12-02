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

package DAY02.java;

/**
 * Day 2, Part 1:
 * total distance via telescoping sum (c_last + 6 * wraps) and 8-byte SWAR
 */
public class Part1
{

	private static final java.lang.invoke.VarHandle LONG_LE =
		java.lang.invoke.MethodHandles.byteArrayViewVarHandle(
			long[].class, java.nio.ByteOrder.LITTLE_ENDIAN);

	// 4-bit packed color index keyed by (b & 0x1C):
	// b(0)->4, g(4)->3, o(12)->1, r(16)->0, v(20)->5, y(24)->2
	private static final int LUT = 0x02501034;

	static void main(String[] args) throws java.io.IOException
	{
		assert solve("obbvb".getBytes()) == 16;
		assert solve("roygbv".getBytes()) == 11;
		assert solve("vbgyor".getBytes()) == 30;
		assert solve("vvvvvv".getBytes()) == 35;
		assert solve("roygbvroygbvroygbv".getBytes()) == 23;

		final byte[] in = args.length > 0
			? java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0]))
			: System.in.readAllBytes();
		IO.println(solve(in));
	}

	private static long solve(byte[] in)
	{
		int len = in.length;
		while (len > 0 && in[len - 1] <= ' ')
		{
			len--;
		}

		long wraps = 0;
		int prev = 0;
		int i = 0;

		for (; i <= len - 8; i += 8)
		{
			final long w = (long) LONG_LE.get(in, i);
			// Fast-path guard: all 8 bytes must be ASCII lowercase [0x60..0x7F]
			if ((w & 0xE0E0E0E0E0E0E0E0L) != 0x6060606060606060L)
			{
				for (int j = i; j < i + 8; j++)
				{
					final int b = in[j];
					if ((b & 0xE0) != 0x60)
					{
						continue;
					}
					final int c = (LUT >>> (b & 0x1C)) & 7;
					wraps += (c - prev - 1) >>> 31;
					prev = c;
				}
				continue;
			}

			final long y = w >>> 1;
			final long x = w >>> 2;
			final long xz = x ^ w;
			final long c = (~(y | xz) & 0x0404040404040404L)
				| ((((y ^ w) & xz) >>> 1) & 0x0202020202020202L)
				| (x & 0x0101010101010101L);

			final long p = (c << 8) | prev;
			prev = (int) (c >>> 56);

			// Bit 7 of each byte stays 1 iff p_k >= c_k (i.e. c_k <= p_k, a wrap)
			final long diff = (p | 0x8080808080808080L) - c;
			wraps += Long.bitCount(diff & 0x8080808080808080L);
		}

		for (; i < len; i++)
		{
			final int b = in[i];
			if ((b & 0xE0) != 0x60)
			{
				continue;
			}
			final int c = (LUT >>> (b & 0x1C)) & 7;
			wraps += (c - prev - 1) >>> 31;
			prev = c;
		}

		return 6L * wraps + prev;
	}
}