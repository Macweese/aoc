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
 * Day 2, Part 2:
 * closed-form telescoping distance 6*N - max((6 - c) % 6) with SWAR short-circuit
 */
public class Part2
{

	private static final java.lang.invoke.VarHandle LONG_LE =
		java.lang.invoke.MethodHandles.byteArrayViewVarHandle(
			long[].class, java.nio.ByteOrder.LITTLE_ENDIAN);

	// 4-bit packed penalty ((6 - c) % 6) keyed by (b & 0x1C):
	// b(0)->2, g(4)->3, o(12)->5, r(16)->0, v(20)->1, y(24)->4
	private static final int PENALTY_LUT = 0x04105032;

	static void main(String[] args) throws java.io.IOException
	{
		assert solve("rybryb".getBytes()) == 32;
		assert solve("vrvbvg".getBytes()) == 33;
		assert solve("groovyyoyo".getBytes()) == 55;
		assert solve("roygbvroygbvroygbv".getBytes()) == 103;

		final byte[] in = args.length > 0
			? java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0]))
			: System.in.readAllBytes();
		IO.println(solve(in));
	}

	private static boolean hasByte(long w, long pattern)
	{
		final long x = w ^ pattern;
		return ((x - 0x0101010101010101L) & ~x & 0x8080808080808080L) != 0;
	}

	private static long solve(byte[] in)
	{
		int len = in.length;
		while (len > 0 && in[len - 1] <= ' ')
		{
			len--;
		}

		int maxPen = 0;
		int i = 0;

		for (; i <= len - 8; i += 8)
		{
			final long w = (long) LONG_LE.get(in, i);
			if (hasByte(w, 0x6F6F6F6F6F6F6F6FL)) // 'o' (max penalty = 5)
			{
				return 6L * len - 5;
			}

			if (maxPen < 4 && hasByte(w, 0x7979797979797979L)) maxPen = 4; // 'y'
			if (maxPen < 3 && hasByte(w, 0x6767676767676767L)) maxPen = 3; // 'g'
			if (maxPen < 2 && hasByte(w, 0x6262626262626262L)) maxPen = 2; // 'b'
			if (maxPen < 1 && hasByte(w, 0x7676767676767676L)) maxPen = 1; // 'v'
		}

		for (; i < len; i++)
		{
			final int b = in[i];
			if (b == 'o')
			{
				return 6L * len - 5;
			}
			final int p = (PENALTY_LUT >>> (b & 0x1C)) & 7;
			if (p > maxPen)
			{
				maxPen = p;
			}
		}

		return 6L * len - maxPen;
	}
}