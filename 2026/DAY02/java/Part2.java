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
 * total distance after greedily rearranging the program so each step moves as
 * far as possible
 */
public class Part2
{

	private static final int N = 6;
	// ASCII -> color index; -1 for other, whitespace, newline etc
	private static final byte[] IDX = new byte[128];

	static
	{
		java.util.Arrays.fill(IDX, (byte) -1);
		final String colours = "roygbv";
		for (int i = 0; i < N; i++)
		{
			IDX[colours.charAt(i)] = (byte) i;
		}
	}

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

	private static long solve(byte[] in)
	{
		final int[] cnt = new int[N];
		int rem = 0;
		for (byte b : in)
		{
			final int c = b >= 0 ? IDX[b] : -1;
			if (c >= 0)
			{
				cnt[c]++;
				rem++;
			}
		}

		long res = 0;
		int pos = 0;
		while (rem > 0)
		{
			int k = 0;
			int c = pos;
			while (cnt[c] == 0)
			{
				k++;
				c = c == 0 ? N - 1 : c - 1;
			}
			final int run = cnt[c];
			res += (long) (N - k) + (long) N * (run - 1);
			rem -= run;
			cnt[c] = 0;
			pos = c;
		}
		return res;
	}
}