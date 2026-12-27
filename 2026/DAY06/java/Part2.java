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
import java.util.HashMap;
import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.ShortVector;
import jdk.incubator.vector.VectorMask;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorSpecies;

/**
 *  Day 6: Obscured Airfield  Part 2
 *  coordinates of light 2026 after the grid is turned to fit the lights 1, 2, 3
 *
 *  a place is two step counts along straight lines: from a light, the next light of a line is the
 *  neighbour that shares nothing but this light with the light behind
 *  light 1 sends a line in each of its four directions and marks every light on them (axis, side,
 *  steps); a line from any other light hits this cross once per axis, and the two marks there are
 *  its place seen from light 1
 *  the steps from light 1 to light 2 (both non-zero, not equal) pick one of the 8 ways to lay the
 *  grid, light 3 is only asked when they can't
 *  keys + masks as in part 1, the wires of a light are four 16-bit keys in one long, and a step
 *  along a line is one 16-bit lane compare of all 16 key pairs
 *
 *  NOTE: the example has no light 2026 (lights 1, 2, 3 at 11,20 10,22 12,20, wanted light 7)
 *  odd texts go the generic way; a text that is no square grid has no answer
 */
public class Part2
{
	private static final VectorSpecies<Byte> BYTES = ByteVector.SPECIES_256;
	private static final VectorSpecies<Long> WORDS = LongVector.SPECIES_256;
	private static final VarHandle INT = MethodHandles.byteArrayViewVarHandle(int[].class, ByteOrder.LITTLE_ENDIAN);
	private static final VarHandle LONG = MethodHandles.byteArrayViewVarHandle(long[].class, ByteOrder.LITTLE_ENDIAN);
	private static final VarHandle CHAR = MethodHandles.byteArrayViewVarHandle(char[].class, ByteOrder.LITTLE_ENDIAN);

	// text position p = index p + FRONT of the keys = bit p + FRONT + 64 of the masks
	private static final int FRONT = 64;
	private static final int MOST = 60_000;
	// key = 0x8000 | id / 100 << 8 | 2 (id % 100), light of a key = key >>> 1
	private static final int ROW = 0x8000 >>> 1;
	private static final int NO_OWNER = 0xFF02;
	private static final int NO_LIGHT = 0xFF04;
	private static final long LOW = 0x0001_0001_0001_0001L;
	private static final long HIGH = 0x8000_8000_8000_8000L;
	private static final int NONE = Integer.MIN_VALUE;
	// places of the lights 1, 2, 3 + the light we want: my puzzle, and the example
	private static final int[] PUZZLE = {47, 30, 29, 59, 56, 35, 2026};
	private static final int[] EXAMPLE = {11, 20, 10, 22, 12, 20, 7};

	private static final byte[] KEYS = new byte[(1 << 16) + 128];
	private static final byte[] DIGITS = new byte[(1 << 13) + 64];
	private static final byte[] DASHES = new byte[(1 << 13) + 64];
	private static final byte[] ENDS = new byte[(1 << 13) + 64];
	private static final long[] WIRES = new long[1 << 15];
	private static final int[] MARKS = new int[1 << 15];
	private static final int[] SEEN = new int[1 << 15];
	private static final byte[] EDGE = new byte[512];
	private static final LongVector TURN = LongVector.fromArray(LongVector.SPECIES_256, new long[]{0, 16, 32, 48}, 0);
	private static final LongVector BACK = LongVector.fromArray(LongVector.SPECIES_256, new long[]{0, 48, 32, 16}, 0);
	private static final ByteVector NOBODY = ByteVector.broadcast(ByteVector.SPECIES_256, (byte) NO_LIGHT)
		.blend((byte) (NO_LIGHT >>> 8), VectorMask.fromLong(ByteVector.SPECIES_256, 0xAAAA_AAAAL));

	static void main(String[] args) throws java.io.IOException
	{
		final byte[] out = new byte[32];
		final String example = "7-8\n6-9,8\n1-4,6\n5-7,6,2\n9-2,4\n3-1\n8-3";
		assert new String(out, 0, solve(example.getBytes(), out)).equals("12,22");
		assert new String(out, 0, solve(example.replace("\n", "\r\n").getBytes(), out)).equals("12,22");

		final byte[] in = args.length > 0
			? java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0]))
			: System.in.readAllBytes();
		IO.println(new String(out, 0, solve(in, out)));
	}

	// answer goes to out, returns its length (0: no answer)
	static int solve(final byte[] in, final byte[] out)
	{
		final int fast = in.length >= 64 && in.length <= MOST ? fast(in, out) : -1;
		return fast >= 0 ? fast : generic(in, out);
	}

	private static int key(final int id)
	{
		return 0x8000 | id / 100 << 8 | 2 * (id % 100);
	}

	private static int fast(final byte[] in, final byte[] out)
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

		// behind the text: a line of numbers that are no light, the last step of the loop ends there
		// in front of the text: the place of a first light that is no light
		final int end = FRONT + n + (in[n - 1] > '/' ? 1 : 0);
		final int line = end + 1;
		LONG.set(ends, (line >>> 3) + 8, (long) LONG.get(ends, (line >>> 3) + 8) | 0x5555_5555_5555_5555L << (line & 7));
		dashes[(line >>> 3) + 8] |= (byte) (1 << (line & 7));
		CHAR.set(KEYS, line, (char) NO_OWNER);
		NOBODY.intoArray(KEYS, line + 2);
		NOBODY.intoArray(KEYS, line + 34);
		CHAR.set(KEYS, FRONT - 1, (char) NO_OWNER);

		// table is clear at the start: every call wipes its own rows at the end while they're in cache
		if (!wire(end))
		{
			clear(127);
			return -1;
		}

		final long[] wires = WIRES;
		final int[] setup = wires[key(PUZZLE[6]) >>> 1] != 0 ? PUZZLE : EXAMPLE;
		final int length = locate(out, key(1), key(2), key(3), key(setup[6]), setup);
		clear(seen >>> 8);
		return length;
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
		final byte[] digits = DIGITS;
		final byte[] dashes = DASHES;
		final byte[] ends = ENDS;
		LongVector bad = LongVector.zero(WORDS);
		for (int at = 16; at < 16 + 8 * words; at += 32)
		{
			final LongVector g = ByteVector.fromArray(BYTES, digits, at).reinterpretAsLongs();
			final LongVector h = ByteVector.fromArray(BYTES, digits, at + 4).reinterpretAsLongs();
			final LongVector before = ByteVector.fromArray(BYTES, digits, at - 8).reinterpretAsLongs();
			final LongVector dash = ByteVector.fromArray(BYTES, dashes, at).reinterpretAsLongs();
			final LongVector end = g.lanewise(VectorOperators.LSHL, 1).or(before.lanewise(VectorOperators.LSHR, 63)).and(g.not());
			end.reinterpretAsBytes().intoArray(ends, at);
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
		final long[] wires = WIRES;
		final LongVector zero = LongVector.zero(WORDS);
		for (int at = ROW, stop = ROW + (rows + 1 << 7); at < stop; at += 16)
		{
			zero.intoArray(wires, at);
			zero.intoArray(wires, at + 4);
			zero.intoArray(wires, at + 8);
			zero.intoArray(wires, at + 12);
		}
	}

	// link key -> word of its line's first light, that light's key -> the link's word; 5 links per window of the masks
	// first light = highest dash below the link; dash below the window -> bit 0 set, key = 2 bytes of the link before
	private static boolean wire(final int end)
	{
		final byte[] keys = KEYS;
		final byte[] ends = ENDS;
		final byte[] dashes = DASHES;
		final long[] wires = WIRES;
		final long tail = ((long) LONG.get(ends, (end >>> 3) + 1) & ~(long) LONG.get(dashes, (end >>> 3) + 1)) << (~end & 7);
		final int last = end - Long.numberOfLeadingZeros(tail);
		int pos = FRONT - 1;
		int far = tail == 0 ? 64 : 0;
		while (pos < last)
		{
			final int base = pos & 0xFFFF;
			final int at = (base >>> 3) + 8;
			final long dash = (long) LONG.get(dashes, at) >>> (base & 7) | 1;
			long link = (long) LONG.get(ends, at) >>> (base & 7) & ~dash;
			int x = 0;
			long a = 0;
			for (int k = 0; k < 5; k++)
			{
				// bit 63 of the shifted window is the link, the zeros below it lead to the dash
				final int t = Long.numberOfTrailingZeros(link);
				x = base + t;
				a = (char) CHAR.get(keys, x - Long.numberOfLeadingZeros(dash << ~t));
				link &= link - 1;
				final long b = (char) CHAR.get(keys, x);
				final int light = (int) (b >>> 1);
				final int first = (int) (a >>> 1);
				wires[light] = (wires[light] << 16) + a;
				wires[first] = (wires[first] << 16) + b;
			}

			far |= x - base;
			pos = x;
			CHAR.set(keys, pos, (char) a);
		}

		return far < 64;
	}

	private static int some(final int value)
	{
		return (value | -value) >>> 31;
	}

	// bit 15 of every 16-bit field of x that is 0
	private static long zeros(final long x)
	{
		return ~((x & ~HIGH) + ~HIGH | x) & HIGH;
	}

	// w with 0 in the fields that hold the key
	private static long without(final long w, final int key)
	{
		return w & ~((zeros(w ^ key * LOW) >>> 15) * 0xFFFF);
	}

	// != 0 when a key of a is a key of b
	private static long meets(final long a, final long b)
	{
		// 0xFFFF is no key
		final long full = b | (zeros(b) >>> 15) * 0xFFFF;
		long hit = 0;
		for (int k = 0; k < 64; k += 16)
		{
			final long x = a ^ Long.rotateLeft(full, k);
			hit |= x - LOW & ~x;
		}

		return hit & HIGH;
	}

	// next light of the line prev -> cur: the light at cur that shares nothing but cur with prev. the four turns
	// of the word of prev sit in the four 64-bit lanes: one 16-bit lane compare does all 16 pairs of keys
	private static int ahead(final int prev, final int cur)
	{
		final long[] wires = WIRES;
		final long here = wires[cur >>> 1];
		final long behind = without(wires[prev >>> 1], cur);
		// 0xFFFF is no key
		final LongVector full = LongVector.broadcast(WORDS, behind | (zeros(behind) >>> 15) * 0xFFFF);
		final ShortVector turns = full.lanewise(VectorOperators.LSHL, TURN).or(full.lanewise(VectorOperators.LSHR, BACK)).reinterpretAsShorts();
		int next = 0;
		for (int k = 0; k < 64; k += 16)
		{
			final int light = (int) (here >>> k) & 0xFFFF;
			final long hit = LongVector.broadcast(WORDS, wires[light >>> 1]).reinterpretAsShorts().compare(VectorOperators.EQ, turns).toLong();
			next |= light & -(some(light ^ prev) & 1 - (int) ((hit | -hit) >>> 63));
		}

		return next;
	}

	// two lights at the wires of a light are on one line when they have no other light in common
	private static boolean opposite(final long[] wires, final int self, final int a, final int b)
	{
		return a != 0 && b != 0 && meets(without(wires[a >>> 1], self), wires[b >>> 1]) == 0;
	}

	// lines of a light as two pairs of keys, a pair = one line in its two directions; low 32 bit
	// = the line of the first wire
	private static long lines(final long[] wires, final int self)
	{
		final long w = wires[self >>> 1];
		final int a = (int) w & 0xFFFF;
		final int b = (int) (w >>> 16) & 0xFFFF;
		final int c = (int) (w >>> 32) & 0xFFFF;
		final int d = (int) (w >>> 48);
		if (opposite(wires, self, a, b))
		{
			return pair(a, b, c, d);
		}

		if (opposite(wires, self, a, c))
		{
			return pair(a, c, b, d);
		}

		if (opposite(wires, self, a, d))
		{
			return pair(a, d, b, c);
		}

		// a has no light on its other side: the rest is one line, or one light
		return b != 0 && c != 0 && !opposite(wires, self, b, c) ? pair(a, c, b, d) : pair(a, 0, b, c);
	}

	private static long pair(final int a, final int b, final int c, final int d)
	{
		return (long) d << 48 | (long) c << 32 | (long) b << 16 | a;
	}

	// place of the wanted light: light 1 marks its four lines (axis, side, steps), the lines of the
	// other lights run into that cross, the places of lights 2 and 3 say which of the 8 ways is right
	private static int locate(final byte[] out, final int one, final int two, final int three, final int wanted, final int[] setup)
	{
		final long[] wires = WIRES;
		final int[] marks = MARKS;
		final int[] seen = SEEN;
		wires[0] = 0;
		if (wires[one >>> 1] == 0 || wires[two >>> 1] == 0 || wires[wanted >>> 1] == 0)
		{
			return 0;
		}

		int count = 0;
		int length = 0;
		final long cross = lines(wires, one);
		for (int k = 0; k < 4; k++)
		{
			int prev = one;
			int cur = (int) (cross >>> 16 * k) & 0xFFFF;
			for (int s = 1; cur != 0 && count < seen.length; s++)
			{
				// bit 0: a mark, bit 1: axis, bit 2: side
				marks[cur >>> 1] = s << 3 | (k & 1) << 2 | k & 2 | 1;
				seen[count++] = cur >>> 1;
				final int next = ahead(prev, cur);
				prev = cur;
				cur = next;
			}
		}

		marks[one >>> 1] = 1;
		seen[count++] = one >>> 1;

		final long second = steps(wires, marks, two);
		final long place = steps(wires, marks, wanted);
		if (count < seen.length && second != NONE && place != NONE)
		{
			final int dx = setup[2] - setup[0];
			final int dy = setup[3] - setup[1];
			int ways = 0;
			for (int way = 0; way < 8; way++)
			{
				ways |= turned(way, second) == pack(dx, dy) ? 1 << way : 0;
			}

			if (Integer.bitCount(ways) > 1)
			{
				// light 2 is on an axis or a diagonal of light 1: light 3 has to say more
				final long third = wires[three >>> 1] == 0 ? NONE : steps(wires, marks, three);
				for (int way = 0; way < 8 && third != NONE; way++)
				{
					ways &= turned(way, third) == pack(setup[4] - setup[0], setup[5] - setup[1]) ? -1 : ~(1 << way);
				}
			}

			if (ways != 0)
			{
				final long at = turned(Integer.numberOfTrailingZeros(ways), place);
				length = number(out, number(out, 0, setup[0] + (int) (at >> 32)) + 1, setup[1] + (int) at);
				out[length - 1 - digits(setup[1] + (int) at)] = ',';
			}
		}

		while (count > 0)
		{
			marks[seen[--count]] = 0;
		}

		return length;
	}

	private static long pack(final int x, final int y)
	{
		return (long) x << 32 | y & 0xFFFF_FFFFL;
	}

	// steps (u, v) laid in one of 8 ways: bit 0 swaps them, bits 1 and 2 turn them around
	private static long turned(final int way, final long steps)
	{
		final int u = (int) (steps >> 32);
		final int v = (int) steps;
		final int x = (way & 1) != 0 ? v : u;
		final int y = (way & 1) != 0 ? u : v;
		return pack((way & 2) != 0 ? -x : x, (way & 4) != 0 ? -y : y);
	}

	private static int digits(final int value)
	{
		return Integer.toString(value).length();
	}

	private static int number(final byte[] out, final int at, final int value)
	{
		final byte[] text = Integer.toString(value).getBytes();
		System.arraycopy(text, 0, out, at, text.length);
		return at + text.length;
	}

	// steps of a light from light 1 along the two axes, or NONE
	private static long steps(final long[] wires, final int[] marks, final int self)
	{
		final int own = marks[self >>> 1];
		if (own != 0)
		{
			final int s = (own & 4) != 0 ? -(own >>> 3) : own >>> 3;
			return (own & 2) != 0 ? pack(0, s) : pack(s, 0);
		}

		final long both = lines(wires, self);
		int u = NONE;
		int v = NONE;
		for (int k = 0; k < 64; k += 32)
		{
			// both directions of one line by turns: one of them meets the cross
			int a = (int) (both >>> k) & 0xFFFF;
			int b = (int) (both >>> k + 16) & 0xFFFF;
			int p = self;
			int q = self;
			int mark = 0;
			for (int turn = 0; (a | b) != 0 && mark == 0 && turn < 1 << 15; turn++)
			{
				if (a != 0 && (mark = marks[a >>> 1]) == 0)
				{
					final int next = ahead(p, a);
					p = a;
					a = next;
				}

				if (b != 0 && mark == 0 && (mark = marks[b >>> 1]) == 0)
				{
					final int next = ahead(q, b);
					q = b;
					b = next;
				}
			}

			if (mark == 0)
			{
				return NONE;
			}

			final int s = (mark & 4) != 0 ? -(mark >>> 3) : mark >>> 3;
			u = (mark & 2) != 0 ? u : s;
			v = (mark & 2) != 0 ? s : v;
		}

		return u == NONE || v == NONE ? NONE : pack(u, v);
	}

	// generic: numbers of any size, a number with '-' behind it is the first light of the numbers that follow
	private static int generic(final byte[] in, final byte[] out)
	{
		final HashMap<Long, Integer> lights = new HashMap<>();
		final long[] wires = WIRES;
		final int[] count = new int[1 << 14];
		int owner = -1;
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
				if (lights.size() == count.length)
				{
					clear(127);
					return 0;
				}

				lights.put(id, light = lights.size());
			}

			if (i < n && in[i] == '-')
			{
				owner = light;
			}
			else if (owner >= 0)
			{
				if (count[owner]++ == 4 || count[light]++ == 4)
				{
					clear(lights.size() >>> 7);
					return 0;
				}

				wires[ROW + owner] = wires[ROW + owner] << 16 | ROW + light << 1;
				wires[ROW + light] = wires[ROW + light] << 16 | ROW + owner << 1;
			}
		}

		final int[] setup = lights.containsKey((long) PUZZLE[6]) ? PUZZLE : EXAMPLE;
		final Integer one = lights.get(1L);
		final Integer two = lights.get(2L);
		final Integer three = lights.get(3L);
		final Integer wanted = lights.get((long) setup[6]);
		final int length = one == null || two == null || wanted == null ? 0
			: locate(out, ROW + one << 1, ROW + two << 1, three == null ? 0 : ROW + three << 1, ROW + wanted << 1, setup);
		clear(lights.size() >>> 7);
		return length;
	}
}
