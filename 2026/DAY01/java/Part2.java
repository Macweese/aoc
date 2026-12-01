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

// Day 1: Dusty Shed Part 2)
// product of the three least frequent container IDs

private static final VarHandle LONGS = MethodHandles.byteArrayViewVarHandle(long[].class, ByteOrder.LITTLE_ENDIAN);
private static final long DIGITS = 0x000F0F0F000F0F0FL; // digit nibbles of two records
private static final long MAGIC = 0x19028040L; // 100 * 2^22 + 10 * 2^14 + 2^6
private static final long ONES = 0x0101010101010101L;
private static final long LOW7 = 0x7F7F7F7F7F7F7F7FL;
private static final long HIGH = 0x8080808080808080L;

void main() throws IOException
{
	final FastIO io = new FastIO("input.txt");
	final byte[] bytes = io.readFileBytes();

	IO.println("Result: " + run(bytes));
}

static long run(final byte[] b)
{
	final int n = b.length;
	final byte[] cnt = new byte[1024];
	int i = 0;

	// O(1) gate: first record is 3 non-separator bytes + LF ('0'....'9' have bits 4, 5
	// set, LF and CR do not), n = 0 or 3 (mod 4), last terminator in place
	if (n >= 4 && (b[0] & b[1] & b[2] & 0x30) == 0x30 && b[3] == '\n' && ((n + 1) & 2) == 0 && b[(n - 4) | 3] == '\n')
	{
		for (final int lim = n - 8; i <= lim; i += 8)
		{
			final long p = ((long) LONGS.get(b, i) & DIGITS) * MAGIC;
			cnt[(int) p >>> 22]++;
			cnt[(int) (p >>> 54)]++;
		}
		// tail: at most two records, the last maybe without LF
		for (; i + 3 <= n; i += 4)
		{
			cnt[((b[i] & 0xF) | (b[i + 1] & 0xF) << 8 | (b[i + 2] & 0xF) << 16) * (int) MAGIC >>> 22]++;
		}
	}
	else
	{
		// generic: any width <= 3 digits, any separator (README example, CRLF)
		int v = -1;
		for (; i < n; i++)
		{
			final int d = b[i] - '0';
			if ((d & 0xFF) < 10)
			{
				v = (v < 0 ? 0 : v * 10) + d;
			}
			else if (v >= 0)
			{
				cnt[v ^ (v & 1) << 9]++;
				v = -1;
			}
		}
		if (v >= 0)
		{
			cnt[v ^ (v & 1) << 9]++;
		}
	}

	int c1 = 128;
	int c2 = 128;
	int c3 = 128;
	int k1 = 0;
	int k2 = 0;
	int k3 = 0;
	long t = 0L; // (128 - c3) * ONES

	for (int j = 0; j < 1024; j += 64)
	{
		if (((below(word(cnt, j), t) | below(word(cnt, j + 8), t) | below(word(cnt, j + 16), t) | below(word(cnt, j + 24), t)
			| below(word(cnt, j + 32), t) | below(word(cnt, j + 40), t) | below(word(cnt, j + 48), t) | below(word(cnt, j + 56), t))
			& HIGH) == 0)
		{
			continue;
		}
		for (int q = j; q < j + 64; q += 8)
		{
			for (long m = below(word(cnt, q), t) & HIGH; m != 0; m &= m - 1)
			{
				final int k = q + (Long.numberOfTrailingZeros(m) >>> 3);
				final int c = cnt[k];
				if (c < c3)
				{
					if (c < c1)
					{
						c3 = c2;
						k3 = k2;
						c2 = c1;
						k2 = k1;
						c1 = c;
						k1 = k;
					}
					else if (c < c2)
					{
						c3 = c2;
						k3 = k2;
						c2 = c;
						k2 = k;
					}
					else
					{
						c3 = c;
						k3 = k;
					}
					t = (128 - c3) * ONES;
				}
			}
		}
	}

	// iota is an involution: slot -> ID with the same map
	return (long) (k1 ^ (k1 & 1) << 9) * (k2 ^ (k2 & 1) << 9) * (k3 ^ (k3 & 1) << 9);
}

private static long word(final byte[] a, final int j)
{
	return (long) LONGS.get(a, j);
}

// bit 7 of byte lane set  <=>  1 <= x < c3   (t = (128 - c3) * ONES)
private static long below(final long w, final long t)
{
	return (w + LOW7) & ~(w + t);
}
