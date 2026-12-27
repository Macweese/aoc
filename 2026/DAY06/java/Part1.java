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

package DAY06.java;

import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.HashMap;
import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.ShortVector;
import jdk.incubator.vector.VectorMask;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorSpecies;

/**
 *  Day 6: Obscured Airfield  Part 1
 *  id of the light in the middle of the grid
 *
 *  every number becomes a 16-bit key at its text position, and a light collects the places of its
 *  numbers in one word (4 x 16 bit): its wires are its own line + the lines it shows up in, read
 *  straight from the text, no lists are built
 *  corner = a light with two wires, then down the diagonal: the two lights behind a diagonal light
 *  have one more light in common, the next one of the diagonal
 *
 *  NOTE: odd texts go the generic way, a text that is no square grid has no answer
 */
public class Part1
{
	private static final VectorSpecies<Byte> BYTES = ByteVector.SPECIES_256;
	private static final VectorSpecies<Long> WORDS = LongVector.SPECIES_256;
	private static final VarHandle INT = MethodHandles.byteArrayViewVarHandle(int[].class, ByteOrder.LITTLE_ENDIAN);
	private static final VarHandle LONG = MethodHandles.byteArrayViewVarHandle(long[].class, ByteOrder.LITTLE_ENDIAN);
	private static final VarHandle CHAR = MethodHandles.byteArrayViewVarHandle(char[].class, ByteOrder.LITTLE_ENDIAN);

	// place = 16 bit: text position p is place p + FRONT = index p + FRONT of the keys
	// = bit p + FRONT + 64 of the masks; place 0 is no number, the masks have a dash there
	private static final int FRONT = 64;
	private static final int MOST = 60_000;
	// key = 0x8000 | id / 100 << 8 | 2 (id % 100), light of a key = key >>> 1
	private static final int ROW = 0x8000 >>> 1;

	private static final byte[] KEYS = new byte[(1 << 16) + 128];
	private static final byte[] DIGITS = new byte[(1 << 13) + 64];
	private static final byte[] DASHES = new byte[(1 << 13) + 64];
	private static final byte[] ENDS = new byte[(1 << 13) + 64];
	private static final long[] PLACES = new long[1 << 15];
	private static final byte[] EDGE = new byte[512];

	static
	{
		DASHES[8] = 1;
	}

	static void main(String[] args) throws java.io.IOException
	{
		assert solve("7-8\n6-9,8\n1-4,6\n5-7,6,2\n9-2,4\n3-1\n8-3".getBytes()) == 6;
		assert solve("7-8\n0-9,8\n1-4,0\n5-7,0,2\n9-2,4\n3-1\n8-3".getBytes()) == 0;

		final byte[] in = args.length > 0
			? java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0]))
			: System.in.readAllBytes();
		IO.println(solve(in));
	}

	static long solve(final byte[] in)
	{
		final long fast = in.length >= 64 && in.length <= MOST ? fast(in) : -1;
		return fast >= 0 ? fast : generic(in);
	}

	private static long fast(final byte[] in)
	{
		final int n = in.length;
		final int whole = n & -64;
		final int tail = 3 + (-((whole >>> 6) + 3) & 3);
		final int words = (whole >>> 6) + tail;
		final byte[] edge = EDGE;
		final byte[] dashes = DASHES;
		final byte[] ends = ENDS;
		final ByteVector feed = ByteVector.broadcast(BYTES, (byte) '\n');

		// first 64 bytes with four bytes in front, the middle, the last bytes with a line end behind
		feed.intoArray(edge, 0);
		System.arraycopy(in, 0, edge, 4, 64);
		int seen = keys(edge, 4, 68, -4);
		seen = larger(seen, keys(in, 64, whole, 0));
		for (int i = 0; i < 4 + 64 * tail; i += 32)
		{
			feed.intoArray(edge, i);
		}

		System.arraycopy(in, whole - 4, edge, 0, n - whole + 4);
		seen = larger(seen, keys(edge, 4, 4 + 64 * tail, whole - 4));
		LONG.set(DIGITS, 16 + 8 * words, 0L);
		if ((seen & 0xFF) > 9 || !ends(words))
		{
			return -1;
		}

		// first number of the text has to be the first light of a line
		int lines = 0;
		int at = 16;
		for (int i = 16; i < 16 + 8 * words; i += 8)
		{
			lines += Long.bitCount((long) LONG.get(dashes, i));
		}

		while (at < 8 + 8 * words && (long) LONG.get(ends, at) == 0)
		{
			at += 8;
		}

		final long first = (long) LONG.get(ends, at);
		if ((first & -first & (long) LONG.get(dashes, at)) == 0)
		{
			return -1;
		}

		// a dash behind the text: the last line ends there
		final int end = FRONT + n + (in[n - 1] > '/' ? 1 : 0);
		dashes[(end + 1 >>> 3) + 8] |= (byte) (1 << (end + 1 & 7));

		// table is clear at the start: every call wipes its own rows at the end while they're in cache
		final int numbers = spread(end);
		if (numbers < 0)
		{
			clear(127);
			return -1;
		}

		final int rows = seen >>> 8;
		final int wires = numbers - lines;
		final int side = (int) ((1 + Math.sqrt(1 + 2.0 * wires)) / 2);
		final int corner = 2 * side * (side - 1) != wires || (side & 1) == 0 ? 0 : corner(rows);
		final long id = corner == 0 ? 0 : middle(corner, side - 1 >>> 1);
		clear(rows);
		return id;
	}

	private static int larger(final int a, final int b)
	{
		return Math.max(a & 0xFF00, b & 0xFF00) | Math.max(a & 0xFF, b & 0xFF);
	}

	// keys + two masks for text positions from + shift ... to + shift (low byte of a key at the last digit of its
	// number, high byte at the byte behind it); returns largest high byte << 8 | largest byte - '0'
	private static int keys(final byte[] src, final int from, final int to, final int shift)
	{
		final byte[] keys = KEYS;
		final byte[] digits = DIGITS;
		final byte[] dashes = DASHES;
		final ByteVector flag = ByteVector.broadcast(BYTES, (byte) 0x80);
		final ByteVector none = ByteVector.zero(BYTES);
		final ByteVector zero = ByteVector.broadcast(BYTES, (byte) '0');
		final ByteVector slash = ByteVector.broadcast(BYTES, (byte) '/');
		final ByteVector minus = ByteVector.broadcast(BYTES, (byte) '-');
		final ByteVector bias = ByteVector.broadcast(BYTES, (byte) 0x50);
		final ShortVector ten = ShortVector.broadcast(ShortVector.SPECIES_256, (short) 10);
		final ShortVector twenty = ShortVector.broadcast(ShortVector.SPECIES_256, (short) 20);
		ByteVector top = flag;
		ByteVector wide = none;

		for (int i = from; i < to; i += 32)
		{
			final ByteVector e = ByteVector.fromArray(BYTES, src, i);
			final ByteVector d = ByteVector.fromArray(BYTES, src, i - 1);
			final ByteVector c = ByteVector.fromArray(BYTES, src, i - 2);
			final ByteVector b = ByteVector.fromArray(BYTES, src, i - 3);
			final ByteVector a = ByteVector.fromArray(BYTES, src, i - 4);
			final VectorMask<Byte> digit = e.compare(VectorOperators.GT, slash);
			final ByteVector ones = e.sub(zero);
			wide = wide.max(ones);
			// 16-bit lane multiply = byte multiply here: 20 * 9 < 256
			final ByteVector low = d.sub(zero).max(none).reinterpretAsShorts().mul(twenty).reinterpretAsBytes().add(ones).add(ones);
			final ByteVector hundreds = a.sub(zero).max(none).reinterpretAsShorts().mul(ten).reinterpretAsBytes().add(b.add(bias));
			// three digits in front -> the number has hundreds
			final ByteVector high = flag.blend(hundreds, b.min(c).min(d).compare(VectorOperators.GT, slash));
			top = top.max(high);
			high.blend(low, digit).intoArray(keys, i + shift + FRONT + 1);
			final int at = (i + shift + FRONT >>> 3) + 8;
			INT.set(digits, at, (int) digit.toLong());
			INT.set(dashes, at, (int) e.compare(VectorOperators.EQ, minus).toLong());
		}

		return (top.reduceLanes(VectorOperators.MAX) & 0x7F) << 8 | wide.reduceLanes(VectorOperators.MAX);
	}

	// mask of number ends: a non-digit behind a digit. gates: a dash has a digit in front, a number
	// has four digits at most. two rows of windows, the second half a word further
	private static boolean ends(final int words)
	{
		LongVector bad = LongVector.zero(WORDS);

		for (int at = 16; at < 16 + 8 * words; at += 32)
		{
			final LongVector g = ByteVector.fromArray(BYTES, DIGITS, at).reinterpretAsLongs();
			final LongVector h = ByteVector.fromArray(BYTES, DIGITS, at + 4).reinterpretAsLongs();
			final LongVector before = ByteVector.fromArray(BYTES, DIGITS, at - 8).reinterpretAsLongs();
			final LongVector dash = ByteVector.fromArray(BYTES, DASHES, at).reinterpretAsLongs();
			final LongVector end = g.lanewise(VectorOperators.LSHL, 1).or(before.lanewise(VectorOperators.LSHR, 63)).and(g.not());
			end.reinterpretAsBytes().intoArray(ENDS, at);
			final LongVector g2 = g.and(g.lanewise(VectorOperators.LSHR, 1));
			final LongVector h2 = h.and(h.lanewise(VectorOperators.LSHR, 1));
			bad = bad.or(dash.and(end.not()))
				.or(g2.and(g2.lanewise(VectorOperators.LSHR, 2)).and(g.lanewise(VectorOperators.LSHR, 4)))
				.or(h2.and(h2.lanewise(VectorOperators.LSHR, 2)).and(h.lanewise(VectorOperators.LSHR, 4)));
		}

		return bad.reduceLanes(VectorOperators.OR) == 0;
	}

	private static void clear(final int rows)
	{
		final long[] places = PLACES;
		final LongVector zero = LongVector.zero(WORDS);
		for (int at = ROW, stop = ROW + (rows + 1 << 7); at < stop; at += 16)
		{
			zero.intoArray(places, at);
			zero.intoArray(places, at + 4);
			zero.intoArray(places, at + 8);
			zero.intoArray(places, at + 12);
		}
	}

	// every number puts its place into the word of its light, 10 numbers per window of the mask. next window starts
	// at the tenth: a 24 cycle chain -> two cursors (start + middle of the text) run two chains at once. count or -1
	private static int spread(final int end)
	{
		final byte[] keys = KEYS;
		final byte[] ends = ENDS;
		final long[] places = PLACES;
		final int half = FRONT + end >>> 1;
		final int middle = half + Long.numberOfTrailingZeros(window(ends, half)) + 1;
		int a = FRONT;
		int b = middle;
		int steps = 0;
		int far = 0;
		while (a + 57 <= middle && b + 57 <= end)
		{
			final int p = a & 0xFFFF;
			final int q = b & 0xFFFF;
			long m = (long) LONG.get(ends, (p >>> 3) + 8) >>> (p & 7);
			long o = (long) LONG.get(ends, (q >>> 3) + 8) >>> (q & 7);
			int x = 0;
			int y = 0;
			for (int k = 0; k < 10; k++)
			{
				x = p + Long.numberOfTrailingZeros(m);
				m &= m - 1;
				final int light = (char) CHAR.get(keys, x) >>> 1;
				places[light] = (places[light] << 16) + x;
				y = q + Long.numberOfTrailingZeros(o);
				o &= o - 1;
				final int other = (char) CHAR.get(keys, y) >>> 1;
				places[other] = (places[other] << 16) + y;
			}

			far |= x - p | y - q;
			a = x + 1;
			b = y + 1;
			steps++;
		}

		return far >= 64 ? -1 : 20 * steps + rest(a, middle) + rest(b, end);
	}

	// leftovers from pos up to limit, one by one
	private static int rest(int pos, final int limit)
	{
		final byte[] keys = KEYS;
		final long[] places = PLACES;
		int count = 0;
		for (; pos < limit; pos += 56)
		{
			long m = window(ENDS, pos) & (1L << Math.min(limit - pos, 56)) - 1;
			for (; m != 0; m &= m - 1, count++)
			{
				final int x = pos + Long.numberOfTrailingZeros(m);
				final int light = (char) CHAR.get(keys, x) >>> 1;
				places[light] = (places[light] << 16) + x;
			}
		}

		return count;
	}

	private static long window(final byte[] bits, final int x)
	{
		return (long) LONG.get(bits, (x >>> 3) + 8) >>> (x & 7);
	}

	private static int some(final int value)
	{
		return (value | -value) >>> 31;
	}

	// wires of one number: a first light has the links of its line, a link has one, no number has none
	private static int wires(final int x)
	{
		final long dash = window(DASHES, x);
		final int first = (int) dash & 1;
		final int links = Long.bitCount(window(ENDS, x) >>> 1 & (1L << Long.numberOfTrailingZeros(dash >>> 1)) - 1);
		return (links & -first) + (some(x) & 1 - first);
	}

	// a light with two wires (one or two numbers in the text)
	private static int corner(final int rows)
	{
		final long[] places = PLACES;
		for (int row = 0; row <= rows; row++)
		{
			for (int at = ROW + (row << 7), stop = at + 100; at < stop; at += 4)
			{
				final LongVector w = LongVector.fromArray(WORDS, places, at);
				long two = w.lanewise(VectorOperators.LSHR, 32).compare(VectorOperators.EQ, 0).toLong() & ~w.compare(VectorOperators.EQ, 0).toLong();
				for (; two != 0; two &= two - 1)
				{
					final int light = at + Long.numberOfTrailingZeros(two);
					if (wires((int) places[light] & 0xFFFF) + wires((int) (places[light] >>> 16)) == 2)
					{
						return light;
					}
				}
			}
		}

		return 0;
	}

	// keys of the lights at the wires of a light, w = the places of its numbers
	// no jump: link / own line / no number is picked by arithmetic
	private static long near(final long w)
	{
		final byte[] keys = KEYS;
		final byte[] dashes = DASHES;
		long lights = 0;
		int own = 0;
		for (int k = 0; k < 64; k += 16)
		{
			// highest dash at or below x is behind the first light of the line
			final int x = (int) (w >>> k) & 0xFFFF;
			final int back = Long.numberOfLeadingZeros((long) LONG.get(dashes, (x >>> 3) + 1) << (~x & 7));
			final int link = some(back);
			lights = lights << (link << 4) | (char) CHAR.get(keys, x - back) & -link;
			own |= x & link - 1;
		}

		// own line: the number ends up to the next dash are its links
		long m = window(ENDS, own + 1) & (1L << Long.numberOfTrailingZeros(window(dashes, own + 1))) - 1;
		for (int k = 0; k < 4; k++)
		{
			final int link = (int) ((m | -m) >>> 63);
			lights = lights << (link << 4) | (char) CHAR.get(keys, own + 1 + Long.numberOfTrailingZeros(m)) & -link;
			m &= m - 1;
		}

		return lights;
	}

	// keys of w that are neither p nor q
	private static long without(final long w, final int p, final int q)
	{
		long rest = 0;
		for (int k = 0; k < 64; k += 16)
		{
			final int key = (int) (w >>> k) & 0xFFFF;
			final int keep = some(key) & some(key ^ p) & some(key ^ q);
			rest = rest << (keep << 4) | key & -keep;
		}

		return rest;
	}

	// the key in both a and b that isn't cur, or 0
	private static int common(final long a, final long b, final int cur)
	{
		final int b0 = (int) b & 0xFFFF;
		final int b1 = (int) (b >>> 16) & 0xFFFF;
		final int b2 = (int) (b >>> 32) & 0xFFFF;
		final int b3 = (int) (b >>> 48);
		int both = 0;
		for (int k = 0; k < 64; k += 16)
		{
			final int key = (int) (a >>> k) & 0xFFFF;
			final int other = some(key ^ b0) & some(key ^ b1) & some(key ^ b2) & some(key ^ b3);
			both |= key & -(some(key) & some(key ^ cur) & 1 - other);
		}

		return both;
	}

	// from a corner down the diagonal: the two lights behind a diagonal light have one more light
	// in common, the next one of the diagonal
	private static long middle(final int corner, final int steps)
	{
		final long[] places = PLACES;
		int cur = corner << 1;
		int p = 0;
		int q = 0;
		for (int k = 0; k < steps; k++)
		{
			final long ahead = without(near(places[cur >>> 1]), p, q);
			p = (int) ahead & 0xFFFF;
			q = (int) (ahead >>> 16);
			if (q == 0 || q > 0xFFFF)
			{
				return 0;
			}

			final int next = common(near(places[p >>> 1]), near(places[q >>> 1]), cur);
			if (next == 0)
			{
				return 0;
			}

			cur = next;
		}

		return (cur >>> 8 & 127) * 100 + (cur >>> 1 & 127);
	}

	// generic: numbers of any size, a number with '-' behind it is the first light of the numbers that follow
	private static long generic(final byte[] in)
	{
		final HashMap<Long, Integer> lights = new HashMap<>();
		final ArrayList<Long> ids = new ArrayList<>();
		final ArrayList<int[]> near = new ArrayList<>();
		int owner = -1;
		int wires = 0;
		for (int i = 0, n = in.length; i < n; i++)
		{
			if (in[i] < '0' || in[i] > '9')
			{
				continue;
			}

			long id = 0;
			for (; i < n && in[i] >= '0' && in[i] <= '9'; i++)
			{
				id = id * 10 + in[i] - '0';
			}

			Integer light = lights.get(id);
			if (light == null)
			{
				lights.put(id, light = ids.size());
				ids.add(id);
				near.add(new int[5]);
			}

			if (i < n && in[i] == '-')
			{
				owner = light;
			}
			else if (owner >= 0)
			{
				final int[] a = near.get(owner);
				final int[] b = near.get(light);
				if (a[4] == 4 || b[4] == 4)
				{
					return 0;
				}

				a[a[4]++] = light;
				b[b[4]++] = owner;
				wires++;
			}
		}

		final int count = ids.size();
		final int side = (int) Math.round(Math.sqrt(count));
		if (side * side != count || 2 * side * (side - 1) != wires || (side & 1) == 0)
		{
			return 0;
		}

		int cur = 0;
		int p = -1;
		int q = -1;
		while (cur < count && near.get(cur)[4] != 2)
		{
			cur++;
		}

		if (cur == count)
		{
			return count == 1 ? ids.get(0) : 0;
		}

		for (int k = 0; k < side - 1 >>> 1; k++)
		{
			// the two lights ahead, then the one they have in common
			final int[] here = near.get(cur);
			int r = -1;
			int s = -1;
			int next = -1;
			for (int j = 0; j < here[4]; j++)
			{
				if (here[j] != p && here[j] != q)
				{
					s = r;
					r = here[j];
				}
			}

			if (s < 0)
			{
				return 0;
			}

			final int[] a = near.get(r);
			final int[] b = near.get(s);
			for (int i = 0; i < a[4]; i++)
			{
				for (int j = 0; j < b[4]; j++)
				{
					next = a[i] == b[j] && a[i] != cur ? a[i] : next;
				}
			}

			if (next < 0)
			{
				return 0;
			}

			p = r;
			q = s;
			cur = next;
		}

		return ids.get(cur);
	}
}
