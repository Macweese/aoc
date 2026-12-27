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

package DAY07.java;

import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.HashMap;
import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.IntVector;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorSpecies;

/**
 *  Day 7: Lava Flows  Part 1
 *  coordinates of the SHOVEL from the rules between the names
 *
 *  a line says where its first name is, so the SHOVEL only needs its own line, the lines of the
 *  names in that line, and so on: 155 of my 797 lines, nothing else of the text is read
 *  lines go into lists by a hash of their first four bytes (line starts from the LF masks, 64 B
 *  per step, the copy of the text made on the way), then the SHOVEL asks for the lines it needs:
 *  one place per name, numbers as SWAR digits
 *  when that's not enough (a name with no line of its own, a ring of names) all rules are taken
 *  together:
 *  rule = linear equation between the places of names: N = (x, y), N - M = (dx, dy), 2 N - A - B = 0
 *  every name is kept as a * top + (x, y), top = root of its tree: union-find with a linear map
 *  on every edge. a rule with one free top gives that top a place, with two it hangs one top
 *  under the other, with three it waits until other rules joined two of its tops (the rules that
 *  wait go again in passes)
 *  all numbers live in the field of 2^61 - 1: every division is exact there (a half is a whole
 *  number), 1 / k is a shift for +-1 and powers of two, and a place that is no small whole number
 *  comes out as 0,0
 *  parse: 64 B per step into masks, lines sorted by kind first so no jump depends on the kind; a
 *  name of <= 8 bytes is hashed (one multiply + shift) into a stamped table that never needs
 *  clearing
 *
 *  NOTE: long names or numbers, signed places, other line forms, empty lines or a text over
 *  128 KiB go the generic way (same rules behind a plain reader); when rules contradict, the first
 *  in the order places, steps, middles wins
 *  a target with no place while rules still wait: Gauss-Jordan over those rules, in the field
 *  the lazy way only sees the lines it reads (names <= 7 letters, numbers <= 7 digits): a line of
 *  another form somewhere else doesn't stop it, and of rules that contradict each other it takes
 *  the newest line that gives a place
 */
public class Part1
{
	private static final VectorSpecies<Byte> B256 = ByteVector.SPECIES_256;
	private static final VectorSpecies<Integer> I256 = IntVector.SPECIES_256;
	private static final VarHandle INT = MethodHandles.byteArrayViewVarHandle(int[].class, ByteOrder.LITTLE_ENDIAN);
	private static final VarHandle LONG = MethodHandles.byteArrayViewVarHandle(long[].class, ByteOrder.LITTLE_ENDIAN);
	private static final String TARGET = "SHOVEL";
	// field of 2^61 - 1: every division is exact, a half is a whole number
	private static final long P = (1L << 61) - 1;
	private static final int LIMIT = 1 << 17;
	private static final int FRONT = 64;
	private static final int BACK = 256;
	// a line is >= 12 bytes with its line feed
	private static final int MOST = LIMIT / 12 + 16;
	private static final int BITS = 12;
	private static final int SLOTS = 1 << BITS;
	// 2^64 / golden ratio: one multiply, top BITS bits = slot of a name (Fibonacci hashing)
	private static final long MIX = 0x9E3779B97F4A7C15L;
	private static final long ZEROS = 0x3030303030303030L;
	// no place / text for the generic path; no real place packs to these
	private static final long NONE = Long.MIN_VALUE;
	private static final long OTHER = Long.MIN_VALUE + 1;

	// text with 64 bytes in front and room behind it: no load leaves the array
	private static final byte[] TEXT = new byte[FRONT + LIMIT + BACK];
	// bit i <=> byte i of the text ends a name or a number (space, ',', CR, LF)
	private static final byte[] ENDS = new byte[(LIMIT + BACK >> 3) + 16];
	private static final int[] STARTS = new int[MOST];
	// line starts by kind: places, steps, middles
	private static final int[] KINDS = new int[4 * MOST];
	// names: table entry = name number with the stamp of the call above it (old stamp = empty slot, cleared only
	// when the stamps run out); SPELL = the 8 bytes of a name cut at its length, by number
	private static final int[] TABLE = new int[SLOTS];
	private static final long[] SPELL = new long[3 * MOST + 8];
	private static int stamp;
	// a name is a * top + (x, y), top = the name at the top of its tree; name 0 is the ground (a placed name hangs
	// under it with a = 0). four longs side by side: name above, a, x, y
	private static final long[] NODE = new long[4 * (3 * MOST + 8)];
	// rules: place N = (x, y), step N - M = (x, y), middle 2 N - A - B = 0
	private static final int[] RULE_N = new int[MOST];
	private static final int[] RULE_A = new int[MOST];
	private static final int[] RULE_B = new int[MOST];
	private static final long[] RULE_X = new long[MOST];
	private static final long[] RULE_Y = new long[MOST];
	// middles that wait + the three tops they had
	private static final int[] WAIT = new int[4 * MOST];
	private static final byte[] KIND = new byte[256];

	private static final long IS_AT = word(" is at \0");
	private static final int IS = (int) word(" is \0\0\0\0");
	private static final long FROM = word(" from \0\0");
	private static final long IS_BETW = word(" is betw");
	private static final int EEN = (int) word("een \0\0\0\0");
	private static final long AND = word(" and \0\0\0");
	private static final long BETWEEN = word("between ");
	private static final long GOAL = word((TARGET + "\0\0\0\0\0\0\0\0").substring(0, 8));
	private static final long HIGH = 0x8080808080808080L;
	// lazy way: lines in lists by a hash of their first four bytes (NEWEST = last line of a list, OLDER = the line
	// before a line). a name is known by its newest line: STATE 1 while its place is in work, 2 when it has one
	private static final int MANY = 1 << 11;
	private static final int[] FIRSTS = new int[MANY + 8];
	private static final int[] NEWEST = new int[1 << 11];
	private static final int[] OLDER = new int[MANY + 8];
	private static final byte[] STATE = new byte[MANY + 40];
	private static final long[] XS = new long[MANY + 8];
	private static final long[] YS = new long[MANY + 8];
	private static int budget;

	static
	{
		Arrays.fill(KIND, (byte) 3);
		KIND['a'] = 0;
		KIND['+'] = 1;
		KIND['-'] = 1;
		KIND['b'] = 2;
	}

	private static long word(final String s)
	{
		long w = 0;
		for (int i = 7; i >= 0; i--)
		{
			w = w << 8 | s.charAt(i);
		}

		return w;
	}

	static void main(String[] args) throws java.io.IOException
	{
		final byte[] out = new byte[48];
		assert new String(out, 0, solve("A is at 10606,13707\nB is +17,-161 from A\nC is -91,+60 from D\nE is at 10379,13888\nG is +0,-0 from H\nSHOVEL is between F and C\nF is at 9960,13817\nD is between E and B".getBytes(), out)).equals("10185,13797");
		assert new String(out, 0, solve("A is at 10606,13707\nB is +17,-161 from A\nC is -91,+60 from D\nE is at 10379,13888\nG is +0,-0 from H\nSHOVEL is between F and C\nF is at 9960,13817\nD is between E and B\n".replace("\n", "\r\n").getBytes(), out)).equals("10185,13797");
		final byte[] in = args.length > 0
			? java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0]))
			: System.in.readAllBytes();
		IO.println(new String(out, 0, solve(in, out)));
	}

	static int solve(final byte[] in, final byte[] out)
	{
		final int len = in.length;
		long place = len == 0 || len > LIMIT ? OTHER : lazy(in, len);
		if (place == OTHER && len != 0 && len <= LIMIT)
		{
			place = fast(in, len);
		}

		if (place == OTHER)
		{
			place = generic(in);
		}

		return print(place, out);
	}

	private static long add(final long a, final long b)
	{
		final long s = a + b - P;
		return s + (P & s >> 63);
	}

	private static long mul(final long a, final long b)
	{
		final long high = Math.multiplyHigh(a, b);
		final long low = a * b;
		final long s = (low & P) + (low >>> 61 | high << 3) - P;
		return s + (P & s >> 63);
	}

	// 1 / a; almost every divisor is 1, -1 or a power of two: 2^k * 2^(61 - k) = 1
	private static long inverse(final long a)
	{
		if (Long.bitCount(a) == 1)
		{
			return 1L << (61 - Long.numberOfTrailingZeros(a)) % 61;
		}

		if (Long.bitCount(P - a) == 1)
		{
			return P - (1L << (61 - Long.numberOfTrailingZeros(P - a)) % 61);
		}

		long power = 1;
		long square = a;
		for (long e = P - 2; e != 0; e >>>= 1)
		{
			if ((e & 1) != 0)
			{
				power = mul(power, square);
			}

			square = mul(square, square);
		}

		return power;
	}

	// lazy way: every line gives its first name to a table, then only the lines the target asks for get read
	// OTHER when that's not enough (a name with no line of its own, a ring of names, a line of another form)
	private static long lazy(final byte[] in, final int len)
	{
		final byte[] text = TEXT;
		final int[] starts = FIRSTS;
		final int[] newest = NEWEST;
		final int[] older = OLDER;
		// line starts, four per 64 bytes with no jump (five would be lines of 12 bytes)
		// the text is copied on the way
		long bad = 0;
		int lines = 0;
		int stop = FRONT + len;
		starts[0] = 0;
		final int whole = len & -64;
		for (int i = 0; i < whole; i += 64)
		{
			final ByteVector low = ByteVector.fromArray(B256, in, i);
			final ByteVector high = ByteVector.fromArray(B256, in, i + 32);
			low.intoArray(text, FRONT + i);
			high.intoArray(text, FRONT + i + 32);
			final long feeds = low.compare(VectorOperators.EQ, (byte) '\n').toLong() | high.compare(VectorOperators.EQ, (byte) '\n').toLong() << 32;
			final int at = lines & MANY - 1;
			long f = feeds;
			starts[at + 1] = i + 1 + Long.numberOfTrailingZeros(f);
			f &= f - 1;
			starts[at + 2] = i + 1 + Long.numberOfTrailingZeros(f);
			f &= f - 1;
			starts[at + 3] = i + 1 + Long.numberOfTrailingZeros(f);
			f &= f - 1;
			starts[at + 4] = i + 1 + Long.numberOfTrailingZeros(f);
			f &= f - 1;
			if (f != 0)
			{
				starts[at + 5] = i + 1 + Long.numberOfTrailingZeros(f);
				f &= f - 1;
				starts[at + 6] = i + 1 + Long.numberOfTrailingZeros(f);
				bad |= f & f - 1;
			}

			lines += Long.bitCount(feeds);
		}

		// tail: LF behind it if it has none, letters behind that
		System.arraycopy(in, whole, text, FRONT + whole, len - whole);
		if (in[len - 1] != '\n')
		{
			text[stop++] = '\n';
		}

		for (int i = stop; i < stop + 160; i += 32)
		{
			ByteVector.broadcast(B256, (byte) 'A').intoArray(text, i);
		}

		for (int i = FRONT + whole; i < stop; i++)
		{
			if (text[i] == '\n')
			{
				starts[(lines++ & MANY - 1) + 1] = i + 1 - FRONT;
			}
		}

		if (bad != 0 || lines >= MANY)
		{
			return OTHER;
		}

		// every line into the list of its first four bytes
		for (int i = 0; i < newest.length; i += 8)
		{
			IntVector.zero(I256).intoArray(newest, i);
		}

		for (int i = 0; i < lines; i++)
		{
			final int list = (int) INT.get(text, FRONT + starts[i]) * (int) MIX >>> 21;
			older[i + 1] = newest[list];
			newest[list] = i + 1;
		}

		for (int i = 0; i <= lines; i += 32)
		{
			ByteVector.zero(B256).intoArray(STATE, i);
		}

		budget = 4 * lines + 64;
		final int id = place(GOAL, TARGET.length(), 0);
		if (id < 0)
		{
			return OTHER;
		}

		// above P / 2 = below 0; a place is a whole number of a few digits
		final long x = XS[id];
		final long y = YS[id];
		final long sx = x > P >> 1 ? x - P : x;
		final long sy = y > P >> 1 ? y - P : y;
		if (Math.abs(sx) >= 1L << 31 || Math.abs(sy) >= 1L << 31)
		{
			return NONE;
		}

		return sx << 32 | sy & 0xFFFFFFFFL;
	}

	// newest line of a name of n letters if the name has a place (XS, YS); its lines are tried newest first
	// -1: no place this way, -2: a line of another form or too much work
	private static int place(final long key, final int n, final int depth)
	{
		final byte[] text = TEXT;
		final int[] starts = FIRSTS;
		final int[] older = OLDER;
		// a line of the name starts with the name + a space; its list = hash of the name with " is " behind it
		final long want = key | 0x20L << (n << 3);
		final long mask = -1L >>> 56 - (n << 3);
		int id = NEWEST[(int) (key | (long) IS << (n << 3)) * (int) MIX >>> 21];
		while (id != 0 && ((long) LONG.get(text, FRONT + starts[id - 1]) & mask) != want)
		{
			id = older[id];
		}

		if (id == 0 || STATE[id] != 0)
		{
			return id != 0 && STATE[id] == 2 ? id : -1;
		}

		if (depth > 500 || --budget < 0)
		{
			return -2;
		}

		STATE[id] = 1;
		for (int line = id; line != 0; )
		{
			int p = FRONT + starts[line - 1] + n;
			if ((int) INT.get(text, p) != IS)
			{
				return -2;
			}

			p += 4;
			final int kind = text[p];
			if (kind == 'a')
			{
				// "at x,y"
				final long x = digits(text, p + 3);
				final int comma = p + 3 + (int) (x >>> 32);
				final long y = digits(text, comma + 1);
				final int end = comma + 1 + (int) (y >>> 32);
				if (text[p + 1] != 't' || text[p + 2] != ' ' || x >>> 32 == 0 || text[comma] != ',' || y >>> 32 == 0 || more(text, end))
				{
					return -2;
				}

				XS[id] = x & 0xFFFFFFFFL;
				YS[id] = y & 0xFFFFFFFFL;
				STATE[id] = 2;
				return id;
			}

			if (kind == 'b')
			{
				// "between A and B"
				final long first = name(text, p + 8);
				final int and = p + 8 + (int) (first >>> 56);
				final long second = name(text, and + 5);
				final int end = and + 5 + (int) (second >>> 56);
				if ((long) LONG.get(text, p) != BETWEEN || first >>> 56 == 0 || first >>> 56 == 8 || ((long) LONG.get(text, and) & 0xFFFFFFFFFFL) != AND
					|| second >>> 56 == 0 || second >>> 56 == 8 || more(text, end))
				{
					return -2;
				}

				final int a = place(first & (1L << 56) - 1, (int) (first >>> 56), depth + 1);
				final int b = a < 0 ? a : place(second & (1L << 56) - 1, (int) (second >>> 56), depth + 1);
				if (b == -2)
				{
					return -2;
				}

				if (b >= 0)
				{
					final long x = add(XS[a], XS[b]);
					final long y = add(YS[a], YS[b]);
					XS[id] = (x >>> 1) + ((x & 1) << 60);
					YS[id] = (y >>> 1) + ((y & 1) << 60);
					STATE[id] = 2;
					return id;
				}
			}
			else
			{
				// "+x,-y from A"
				final long x = digits(text, p + 1);
				final int comma = p + 1 + (int) (x >>> 32);
				final int sign = text[comma + 1];
				final long y = digits(text, comma + 2);
				final int from = comma + 2 + (int) (y >>> 32);
				final long base = name(text, from + 6);
				final int end = from + 6 + (int) (base >>> 56);
				if (kind != '+' && kind != '-' || x >>> 32 == 0 || text[comma] != ',' || sign != '+' && sign != '-' || y >>> 32 == 0
					|| ((long) LONG.get(text, from) & 0xFFFFFFFFFFFFL) != FROM || base >>> 56 == 0 || base >>> 56 == 8 || more(text, end))
				{
					return -2;
				}

				final int a = place(base & (1L << 56) - 1, (int) (base >>> 56), depth + 1);
				if (a == -2)
				{
					return -2;
				}

				if (a >= 0)
				{
					XS[id] = add(XS[a], kind == '-' ? P - (x & 0xFFFFFFFFL) : x & 0xFFFFFFFFL);
					YS[id] = add(YS[a], sign == '-' ? P - (y & 0xFFFFFFFFL) : y & 0xFFFFFFFFL);
					STATE[id] = 2;
					return id;
				}
			}

			do
			{
				line = older[line];
			}
			while (line != 0 && ((long) LONG.get(text, FRONT + starts[line - 1]) & mask) != want);
		}

		STATE[id] = 0;
		return -1;
	}

	// true if the line doesn't end at p (LF or CR LF)
	private static boolean more(final byte[] text, final int p)
	{
		return text[p] != '\n' && (text[p] != '\r' || text[p + 1] != '\n');
	}

	// capital letters at p (7 at most) | count << 56; a count of 0 or 8 is no name
	private static long name(final byte[] text, final int p)
	{
		final long w = (long) LONG.get(text, p);
		// bit 7 of a byte: above 'Z', below 'A' or not ASCII
		final long odd = (w + 0x2525252525252525L | ~((w | HIGH) - 0x4141414141414141L) | w) & HIGH;
		final int n = Long.numberOfTrailingZeros(odd) >>> 3;
		return w & ~(-1L << (n << 3)) & (1L << 56) - 1 | (long) n << 56;
	}

	// number at p (1..7 digits) | digit count << 32; count 0 = no number
	private static long digits(final byte[] text, final int p)
	{
		final long x = (long) LONG.get(text, p) ^ ZEROS;
		final int n = Long.numberOfTrailingZeros((x + 0x7676767676767676L | x) & HIGH) >>> 3;
		// digits to the top of the word, then pairs, fours, eights of them in one register
		final long d = x << (8 - n << 3);
		final long two = d * 10 + (d >>> 8) & 0x00FF00FF00FF00FFL;
		final long four = two * 100 + (two >>> 16) & 0x0000FFFF0000FFFFL;
		return (long) (n & 7) << 32 | four * 10000 + (four >>> 32) & 0xFFFFFFFFL;
	}

	// fast path: OTHER for a text it doesn't take, else the place of the target as two ints in
	// one long (NONE: no place)
	private static long fast(final byte[] in, final int len)
	{
		final byte[] text = TEXT;
		final byte[] ends = ENDS;
		final int[] starts = STARTS;
		System.arraycopy(in, 0, text, FRONT, len);
		int stop = FRONT + len;
		if (in[len - 1] != '\n')
		{
			text[stop++] = '\n';
		}

		for (int i = stop; i < stop + 160; i += 32)
		{
			ByteVector.broadcast(B256, (byte) 'A').intoArray(text, i);
		}

		// lines: 64 bytes per step -> two masks: field ends (a byte below '+', or ',') and line feeds
		// line feeds = line starts: six per 64 at most (a line is >= 12 bytes), no jump, count moves by the true number
		long bad = 0;
		int lines = 0;
		starts[0] = 0;
		for (int i = 0; i < stop - FRONT; i += 64)
		{
			final ByteVector lo = ByteVector.fromArray(B256, text, FRONT + i);
			final ByteVector hi = ByteVector.fromArray(B256, text, FRONT + i + 32);
			LONG.set(ends, i >> 3, lo.compare(VectorOperators.LT, (byte) '+').or(lo.compare(VectorOperators.EQ, (byte) ',')).toLong()
				| hi.compare(VectorOperators.LT, (byte) '+').or(hi.compare(VectorOperators.EQ, (byte) ',')).toLong() << 32);
			final long feeds = lo.compare(VectorOperators.EQ, (byte) '\n').toLong()
				| hi.compare(VectorOperators.EQ, (byte) '\n').toLong() << 32;
			long f = feeds;
			starts[lines + 1] = i + 1 + Long.numberOfTrailingZeros(f);
			f &= f - 1;
			starts[lines + 2] = i + 1 + Long.numberOfTrailingZeros(f);
			f &= f - 1;
			starts[lines + 3] = i + 1 + Long.numberOfTrailingZeros(f);
			f &= f - 1;
			starts[lines + 4] = i + 1 + Long.numberOfTrailingZeros(f);
			f &= f - 1;
			starts[lines + 5] = i + 1 + Long.numberOfTrailingZeros(f);
			f &= f - 1;
			starts[lines + 6] = i + 1 + Long.numberOfTrailingZeros(f);
			bad |= f & f - 1;
			lines += Long.bitCount(feeds);
		}

		LONG.set(ends, (stop - FRONT + 63 >> 6) << 3, 0L);
		if (bad != 0 || 3 * lines + 2 > SLOTS - (SLOTS >> 3))
		{
			return OTHER;
		}

		// kinds: the byte behind " is " is the kind of a line. three counts in one register, and
		// afterwards the lines of one kind are together -> no jump depends on the kind of a line
		final int[] kinds = KINDS;
		long counts = 0;
		for (int i = 0; i < lines; i++)
		{
			final int p = starts[i];
			final int name = Long.numberOfTrailingZeros((long) LONG.get(ends, p >>> 3) >>> (p & 7));
			final int kind = KIND[text[FRONT + p + (name & 31) + 4] & 0xFF];
			kinds[(kind & 3) * MOST + ((int) (counts >>> (kind << 4)) & 0xFFFF)] = p;
			counts += 1L << (kind << 4);
		}

		if (counts >>> 48 != 0)
		{
			return OTHER;
		}

		final int places = (int) counts & 0xFFFF;
		final int steps = (int) (counts >>> 16) & 0xFFFF;
		final int middles = (int) (counts >>> 32) & 0xFFFF;

		// names + numbers: field ends = low bits of a mask window at the line start. name = 8 bytes cut at its length,
		// multiply + shift hash, a new name takes the next number with no jump. fixed words: 4 / 8 byte compares -> bad
		final int[] table = TABLE;
		final long[] spell = SPELL;
		if (++stamp == 1 << 12)
		{
			Arrays.fill(table, 0);
			stamp = 1;
		}

		final int now = stamp << 20;
		final long[] node = NODE;
		final int[] ruleN = RULE_N;
		final int[] ruleA = RULE_A;
		final int[] ruleB = RULE_B;
		final long[] ruleX = RULE_X;
		final long[] ruleY = RULE_Y;
		node[0 << 2] = 0;
		node[(0 << 2) + 1] = 1;
		node[(0 << 2) + 2] = 0;
		node[(0 << 2) + 3] = 0;
		int names = 1;
		for (int i = 0; i < places; i++)
		{
			final int p = kinds[i];
			final int q = FRONT + p;
			final long window = (long) LONG.get(ends, p >>> 3) >>> (p & 7);
			final int n = Long.numberOfTrailingZeros(window);
			// " is at " is 7 bytes, then x, a ',' and y
			final long rest = window >>> (n & 31) + 7;
			final int comma = Long.numberOfTrailingZeros(rest);
			final int end = Long.numberOfTrailingZeros(rest & rest - 1);
			final int at = q + (n & 31) + 7;
			// numbers: 8 bytes ending at the last digit, ^ '0', front bytes masked, + 0x76 carries a byte > 9 to bit 7
			// (9 + 0x76 = 0x7F) -> bad. pairs, fours, eights: * 10 + (>>> 8), * 100 + (>>> 16), * 10000 + (>>> 32)
			final long dx = ((long) LONG.get(text, at + comma - 8) ^ ZEROS) & -1L << (8 - comma << 3);
			final long dy = ((long) LONG.get(text, at + end - 8) ^ ZEROS) & -1L << (9 - end + comma << 3);
			bad |= ((long) LONG.get(text, q + (n & 31)) ^ IS_AT) << 8
				| (dx + 0x7676767676767676L | dx | dy + 0x7676767676767676L | dy) & 0x8080808080808080L
				| (n - 1 | 8 - n | comma - 1 | 8 - comma | end - comma - 2 | 9 - end + comma) >> 31
				| text[at + comma] ^ ','
				| text[at + end] & 0xE0;
			final long x2 = dx * 10 + (dx >>> 8) & 0x00FF00FF00FF00FFL;
			final long x4 = x2 * 100 + (x2 >>> 16) & 0x0000FFFF0000FFFFL;
			final long y2 = dy * 10 + (dy >>> 8) & 0x00FF00FF00FF00FFL;
			final long y4 = y2 * 100 + (y2 >>> 16) & 0x0000FFFF0000FFFFL;
			ruleX[i] = x4 * 10000 + (x4 >>> 32) & 0xFFFFFFFFL;
			ruleY[i] = y4 * 10000 + (y4 >>> 32) & 0xFFFFFFFFL;
			{
				final long key = (long) LONG.get(text, q) & -1L >>> (64 - (n << 3) & 63);
				int slot = (int) (key * MIX >>> 64 - BITS);
				// one jump for "another name is here": a new name and a known name leave the same way
				while ((table[slot] ^ now) >>> 20 == 0 & spell[table[slot] & 0xFFFFF] != key)
				{
					slot = slot + 1 & SLOTS - 1;
				}

				// a new name takes the next number: the stores happen in both cases
				final int entry = table[slot];
				final int fresh = -((entry ^ now) >>> 20) >>> 31;
				final int id = entry & 0xFFFFF ^ (entry & 0xFFFFF ^ names) & -fresh;
				table[slot] = now | id;
				spell[id] = key;
				node[names << 2] = names;
				node[(names << 2) + 1] = 1;
				node[(names << 2) + 2] = 0;
				node[(names << 2) + 3] = 0;
				names += fresh;
				ruleN[i] = id;
			}
		}

		for (int i = 0; i < steps; i++)
		{
			final int p = kinds[MOST + i];
			final int q = FRONT + p;
			final long window = (long) LONG.get(ends, p >>> 3) >>> (p & 7);
			final int n = Long.numberOfTrailingZeros(window);
			// " is " is 4 bytes, then a sign, dx, a ',', a sign, dy, " from " and the other name
			final long rest = window >>> (n & 31) + 4;
			final int comma = Long.numberOfTrailingZeros(rest);
			final long behind = rest & rest - 1;
			final int from = Long.numberOfTrailingZeros(behind);
			final long last = behind & behind - 1;
			final int end = Long.numberOfTrailingZeros(last & last - 1);
			final int at = q + (n & 31) + 4;
			final int signX = text[at];
			final int signY = text[at + comma + 1];
			final long dx = ((long) LONG.get(text, at + comma - 8) ^ ZEROS) & -1L << (9 - comma << 3);
			final long dy = ((long) LONG.get(text, at + from - 8) ^ ZEROS) & -1L << (10 - from + comma << 3);
			final int other = end - from - 6;
			bad |= (long) ((int) INT.get(text, q + (n & 31)) ^ IS)
				| ((long) LONG.get(text, at + from) ^ FROM) << 16
				| (dx + 0x7676767676767676L | dx | dy + 0x7676767676767676L | dy) & 0x8080808080808080L
				| (n - 1 | 8 - n | comma - 2 | 9 - comma | from - comma - 3 | 10 - from + comma | other - 1 | 8 - other) >> 31
				| text[at + comma] ^ ','
				| (signX ^ '+') & ~6 | (signY ^ '+') & ~6
				| text[at + end] & 0xE0;
			final long x2 = dx * 10 + (dx >>> 8) & 0x00FF00FF00FF00FFL;
			final long x4 = x2 * 100 + (x2 >>> 16) & 0x0000FFFF0000FFFFL;
			final long y2 = dy * 10 + (dy >>> 8) & 0x00FF00FF00FF00FFL;
			final long y4 = y2 * 100 + (y2 >>> 16) & 0x0000FFFF0000FFFFL;
			// '+' is 2B, '-' is 2D: bit 2 is the sign, and -v is P - v
			final long x = x4 * 10000 + (x4 >>> 32) & 0xFFFFFFFFL;
			final long y = y4 * 10000 + (y4 >>> 32) & 0xFFFFFFFFL;
			ruleX[places + i] = add(x ^ P & -(signX >> 2 & 1), 0);
			ruleY[places + i] = add(y ^ P & -(signY >> 2 & 1), 0);
			{
				final long key = (long) LONG.get(text, q) & -1L >>> (64 - (n << 3) & 63);
				int slot = (int) (key * MIX >>> 64 - BITS);
				while ((table[slot] ^ now) >>> 20 == 0 & spell[table[slot] & 0xFFFFF] != key)
				{
					slot = slot + 1 & SLOTS - 1;
				}

				final int entry = table[slot];
				final int fresh = -((entry ^ now) >>> 20) >>> 31;
				final int id = entry & 0xFFFFF ^ (entry & 0xFFFFF ^ names) & -fresh;
				table[slot] = now | id;
				spell[id] = key;
				node[names << 2] = names;
				node[(names << 2) + 1] = 1;
				node[(names << 2) + 2] = 0;
				node[(names << 2) + 3] = 0;
				names += fresh;
				ruleN[places + i] = id;
			}

			{
				final long key = (long) LONG.get(text, at + from + 6) & -1L >>> (64 - (other << 3) & 63);
				int slot = (int) (key * MIX >>> 64 - BITS);
				while ((table[slot] ^ now) >>> 20 == 0 & spell[table[slot] & 0xFFFFF] != key)
				{
					slot = slot + 1 & SLOTS - 1;
				}

				final int entry = table[slot];
				final int fresh = -((entry ^ now) >>> 20) >>> 31;
				final int id = entry & 0xFFFFF ^ (entry & 0xFFFFF ^ names) & -fresh;
				table[slot] = now | id;
				spell[id] = key;
				node[names << 2] = names;
				node[(names << 2) + 1] = 1;
				node[(names << 2) + 2] = 0;
				node[(names << 2) + 3] = 0;
				names += fresh;
				ruleA[places + i] = id;
			}
		}

		final int base = places + steps;
		for (int i = 0; i < middles; i++)
		{
			final int p = kinds[2 * MOST + i];
			final int q = FRONT + p;
			final long window = (long) LONG.get(ends, p >>> 3) >>> (p & 7);
			final int n = Long.numberOfTrailingZeros(window);
			// " is between " is 12 bytes, then a name, " and " and a name
			final long rest = window >>> (n & 31) + 12;
			final int first = Long.numberOfTrailingZeros(rest);
			final long behind = rest & rest - 1;
			final int end = Long.numberOfTrailingZeros(behind & behind - 1);
			final int at = q + (n & 31) + 12;
			final int second = end - first - 5;
			bad |= (long) LONG.get(text, q + (n & 31)) ^ IS_BETW
				| (long) ((int) INT.get(text, q + (n & 31) + 8) ^ EEN)
				| ((long) LONG.get(text, at + first) ^ AND) << 24
				| (n - 1 | 8 - n | first - 1 | 8 - first | second - 1 | 8 - second) >> 31
				| text[at + end] & 0xE0;
			{
				final long key = (long) LONG.get(text, q) & -1L >>> (64 - (n << 3) & 63);
				int slot = (int) (key * MIX >>> 64 - BITS);
				while ((table[slot] ^ now) >>> 20 == 0 & spell[table[slot] & 0xFFFFF] != key)
				{
					slot = slot + 1 & SLOTS - 1;
				}

				final int entry = table[slot];
				final int fresh = -((entry ^ now) >>> 20) >>> 31;
				final int id = entry & 0xFFFFF ^ (entry & 0xFFFFF ^ names) & -fresh;
				table[slot] = now | id;
				spell[id] = key;
				node[names << 2] = names;
				node[(names << 2) + 1] = 1;
				node[(names << 2) + 2] = 0;
				node[(names << 2) + 3] = 0;
				names += fresh;
				ruleN[base + i] = id;
			}

			{
				final long key = (long) LONG.get(text, at) & -1L >>> (64 - (first << 3) & 63);
				int slot = (int) (key * MIX >>> 64 - BITS);
				while ((table[slot] ^ now) >>> 20 == 0 & spell[table[slot] & 0xFFFFF] != key)
				{
					slot = slot + 1 & SLOTS - 1;
				}

				final int entry = table[slot];
				final int fresh = -((entry ^ now) >>> 20) >>> 31;
				final int id = entry & 0xFFFFF ^ (entry & 0xFFFFF ^ names) & -fresh;
				table[slot] = now | id;
				spell[id] = key;
				node[names << 2] = names;
				node[(names << 2) + 1] = 1;
				node[(names << 2) + 2] = 0;
				node[(names << 2) + 3] = 0;
				names += fresh;
				ruleA[base + i] = id;
			}

			{
				final long key = (long) LONG.get(text, at + first + 5) & -1L >>> (64 - (second << 3) & 63);
				int slot = (int) (key * MIX >>> 64 - BITS);
				while ((table[slot] ^ now) >>> 20 == 0 & spell[table[slot] & 0xFFFFF] != key)
				{
					slot = slot + 1 & SLOTS - 1;
				}

				final int entry = table[slot];
				final int fresh = -((entry ^ now) >>> 20) >>> 31;
				final int id = entry & 0xFFFFF ^ (entry & 0xFFFFF ^ names) & -fresh;
				table[slot] = now | id;
				spell[id] = key;
				node[names << 2] = names;
				node[(names << 2) + 1] = 1;
				node[(names << 2) + 2] = 0;
				node[(names << 2) + 3] = 0;
				names += fresh;
				ruleB[base + i] = id;
			}
		}

		if (bad != 0)
		{
			return OTHER;
		}

		// target: a name that's not in the text has no place
		long key = 0;
		for (int i = TARGET.length() - 1; i >= 0; i--)
		{
			key = key << 8 | TARGET.charAt(i);
		}

		int slot = (int) (key * MIX >>> 64 - BITS);
		while ((table[slot] ^ now) >>> 20 == 0 && spell[table[slot] & 0xFFFFF] != key)
		{
			slot = slot + 1 & SLOTS - 1;
		}

		if ((table[slot] ^ now) >>> 20 != 0)
		{
			return NONE;
		}

		return rules(places, steps, middles, table[slot] & 0xFFFFF, node, ruleN, ruleA, ruleB, ruleX, ruleY, WAIT);
	}

	// a rule is read with the forms of its names: k1 * top1 + k2 * top2 + k3 * top3 = right side
	private static long rules(final int places, final int steps, final int middles, final int target, final long[] node, final int[] ruleN, final int[] ruleA, final int[] ruleB,
		final long[] ruleX, final long[] ruleY, final int[] wait)
	{
		for (int i = 0; i < places; i++)
		{
			final int n = ruleN[i];
			int r1 = (int) node[n << 2];
			long a1 = node[(n << 2) + 1];
			long x1 = node[(n << 2) + 2];
			long y1 = node[(n << 2) + 3];
			if ((int) node[r1 << 2] != r1)
			{
				// name isn't right under its top: go up, then put it there
				do
				{
					x1 = add(x1, mul(a1, node[(r1 << 2) + 2]));
					y1 = add(y1, mul(a1, node[(r1 << 2) + 3]));
					a1 = mul(a1, node[(r1 << 2) + 1]);
					r1 = (int) node[r1 << 2];
				}
				while ((int) node[r1 << 2] != r1);

				node[n << 2] = r1;
				node[(n << 2) + 1] = a1;
				node[(n << 2) + 2] = x1;
				node[(n << 2) + 3] = y1;
			}

			if (a1 != 0)
			{
				final long inv = inverse(a1);
				node[r1 << 2] = 0;
				node[(r1 << 2) + 1] = 0;
				node[(r1 << 2) + 2] = mul(add(ruleX[i], P - x1), inv);
				node[(r1 << 2) + 3] = mul(add(ruleY[i], P - y1), inv);
			}
		}

		for (int i = places; i < places + steps; i++)
		{
			final int n = ruleN[i];
			final int m = ruleA[i];
			int r1 = (int) node[n << 2];
			long a1 = node[(n << 2) + 1];
			long x1 = node[(n << 2) + 2];
			long y1 = node[(n << 2) + 3];
			if ((int) node[r1 << 2] != r1)
			{
				do
				{
					x1 = add(x1, mul(a1, node[(r1 << 2) + 2]));
					y1 = add(y1, mul(a1, node[(r1 << 2) + 3]));
					a1 = mul(a1, node[(r1 << 2) + 1]);
					r1 = (int) node[r1 << 2];
				}
				while ((int) node[r1 << 2] != r1);

				node[n << 2] = r1;
				node[(n << 2) + 1] = a1;
				node[(n << 2) + 2] = x1;
				node[(n << 2) + 3] = y1;
			}

			int r2 = (int) node[m << 2];
			long a2 = node[(m << 2) + 1];
			long x2 = node[(m << 2) + 2];
			long y2 = node[(m << 2) + 3];
			if ((int) node[r2 << 2] != r2)
			{
				do
				{
					x2 = add(x2, mul(a2, node[(r2 << 2) + 2]));
					y2 = add(y2, mul(a2, node[(r2 << 2) + 3]));
					a2 = mul(a2, node[(r2 << 2) + 1]);
					r2 = (int) node[r2 << 2];
				}
				while ((int) node[r2 << 2] != r2);

				node[m << 2] = r2;
				node[(m << 2) + 1] = a2;
				node[(m << 2) + 2] = x2;
				node[(m << 2) + 3] = y2;
			}

			// a1 * top1 - a2 * top2 = step - (x1, y1) + (x2, y2)
			final long rx = add(add(ruleX[i], P - x1), x2);
			final long ry = add(add(ruleY[i], P - y1), y2);
			long k1 = a1;
			long k2 = add(P - a2, 0);
			if (r1 == r2)
			{
				k1 = add(k1, k2);
				k2 = 0;
			}

			if (k1 == 0)
			{
				// the only top left is the second one
				k1 = k2;
				k2 = 0;
				r1 = r2;
			}

			if (k1 != 0)
			{
				final long inv = inverse(k1);
				node[r1 << 2] = k2 != 0 ? r2 : 0;
				node[(r1 << 2) + 1] = mul(add(P - k2, 0), inv);
				node[(r1 << 2) + 2] = mul(rx, inv);
				node[(r1 << 2) + 3] = mul(ry, inv);
			}
		}

		final int base = places + steps;
		int waiting = 0;
		for (int i = base; i < base + middles; i++)
		{
			waiting += middle(i, waiting, node, ruleN, ruleA, ruleB, wait);
		}

		// rules that wait go again in passes
		// a rule is unchanged while its three tops are still
		// tops: only a rule with a new top runs again
		for (;;)
		{
			{
				int r0 = (int) node[target << 2];
				long a0 = node[(target << 2) + 1];
				long x0 = node[(target << 2) + 2];
				long y0 = node[(target << 2) + 3];
				if ((int) node[r0 << 2] != r0)
				{
					do
					{
						x0 = add(x0, mul(a0, node[(r0 << 2) + 2]));
						y0 = add(y0, mul(a0, node[(r0 << 2) + 3]));
						a0 = mul(a0, node[(r0 << 2) + 1]);
						r0 = (int) node[r0 << 2];
					}
					while ((int) node[r0 << 2] != r0);

					node[target << 2] = r0;
					node[(target << 2) + 1] = a0;
					node[(target << 2) + 2] = x0;
					node[(target << 2) + 3] = y0;
				}

				if (r0 == 0 || waiting == 0)
				{
					break;
				}
			}

			int left = 0;
			boolean moved = false;
			for (int w = 0; w < waiting; w++)
			{
				final int rule = wait[w << 2];
				final int t1 = wait[(w << 2) + 1];
				final int t2 = wait[(w << 2) + 2];
				final int t3 = wait[(w << 2) + 3];
				if ((int) node[t1 << 2] == t1 & (int) node[t2 << 2] == t2 & (int) node[t3 << 2] == t3)
				{
					wait[left << 2] = rule;
					wait[(left << 2) + 1] = t1;
					wait[(left << 2) + 2] = t2;
					wait[(left << 2) + 3] = t3;
					left++;
				}
				else
				{
					final int again = middle(rule, left, node, ruleN, ruleA, ruleB, wait);
					left += again;
					moved = true;
				}
			}

			waiting = left;
			if (!moved)
			{
				break;
			}
		}

		int top = (int) node[target << 2];
		long a = node[(target << 2) + 1];
		long x = node[(target << 2) + 2];
		long y = node[(target << 2) + 3];
		while (top != 0 && (int) node[top << 2] != top)
		{
			x = add(x, mul(a, node[(top << 2) + 2]));
			y = add(y, mul(a, node[(top << 2) + 3]));
			a = mul(a, node[(top << 2) + 1]);
			top = (int) node[top << 2];
		}

		if (top != 0)
		{
			// target has no place and rules still wait: they're a small system between the tops that are left,
			// elimination gives the top of the target a place when all of them together fix it
			if (waiting == 0 || !eliminate(top, waiting, node, ruleN, ruleA, ruleB, wait))
			{
				return NONE;
			}

			x = add(x, mul(a, node[(top << 2) + 2]));
			y = add(y, mul(a, node[(top << 2) + 3]));
		}

		// above P / 2 = below 0; a place is a whole number of a few digits
		final long sx = x > P >> 1 ? x - P : x;
		final long sy = y > P >> 1 ? y - P : y;
		if (Math.abs(sx) >= 1L << 31 || Math.abs(sy) >= 1L << 31)
		{
			return NONE;
		}

		return sx << 32 | sy & 0xFFFFFFFFL;
	}

	// one middle 2 N - A - B = 0: 1 when it waits (its three tops go to wait[4 * at ..])
	private static int middle(final int i, final int at, final long[] node,
		final int[] ruleN, final int[] ruleA, final int[] ruleB, final int[] wait)
	{
		final int n = ruleN[i];
		final int m = ruleA[i];
		final int o = ruleB[i];
		{
			int r1 = (int) node[n << 2];
			long a1 = node[(n << 2) + 1];
			long x1 = node[(n << 2) + 2];
			long y1 = node[(n << 2) + 3];
			if ((int) node[r1 << 2] != r1)
			{
				// name isn't right under its top: go up, then put it there
				do
				{
					x1 = add(x1, mul(a1, node[(r1 << 2) + 2]));
					y1 = add(y1, mul(a1, node[(r1 << 2) + 3]));
					a1 = mul(a1, node[(r1 << 2) + 1]);
					r1 = (int) node[r1 << 2];
				}
				while ((int) node[r1 << 2] != r1);

				node[n << 2] = r1;
				node[(n << 2) + 1] = a1;
				node[(n << 2) + 2] = x1;
				node[(n << 2) + 3] = y1;
			}

			int r2 = (int) node[m << 2];
			long a2 = node[(m << 2) + 1];
			long x2 = node[(m << 2) + 2];
			long y2 = node[(m << 2) + 3];
			if ((int) node[r2 << 2] != r2)
			{
				do
				{
					x2 = add(x2, mul(a2, node[(r2 << 2) + 2]));
					y2 = add(y2, mul(a2, node[(r2 << 2) + 3]));
					a2 = mul(a2, node[(r2 << 2) + 1]);
					r2 = (int) node[r2 << 2];
				}
				while ((int) node[r2 << 2] != r2);

				node[m << 2] = r2;
				node[(m << 2) + 1] = a2;
				node[(m << 2) + 2] = x2;
				node[(m << 2) + 3] = y2;
			}

			int r3 = (int) node[o << 2];
			long a3 = node[(o << 2) + 1];
			long x3 = node[(o << 2) + 2];
			long y3 = node[(o << 2) + 3];
			if ((int) node[r3 << 2] != r3)
			{
				do
				{
					x3 = add(x3, mul(a3, node[(r3 << 2) + 2]));
					y3 = add(y3, mul(a3, node[(r3 << 2) + 3]));
					a3 = mul(a3, node[(r3 << 2) + 1]);
					r3 = (int) node[r3 << 2];
				}
				while ((int) node[r3 << 2] != r3);

				node[o << 2] = r3;
				node[(o << 2) + 1] = a3;
				node[(o << 2) + 2] = x3;
				node[(o << 2) + 3] = y3;
			}

			// 2 a1 * top1 - a2 * top2 - a3 * top3 = (x2, y2) + (x3, y3) - 2 (x1, y1)
			final long rx = add(add(x2, x3), P - add(x1, x1));
			final long ry = add(add(y2, y3), P - add(y1, y1));
			long k1 = add(a1, a1);
			long k2 = add(P - a2, 0);
			long k3 = add(P - a3, 0);
			// equal tops are one top
			if (r2 == r1)
			{
				k1 = add(k1, k2);
				k2 = 0;
			}

			if (r3 == r1)
			{
				k1 = add(k1, k3);
				k3 = 0;
			}
			else if (r3 == r2)
			{
				k2 = add(k2, k3);
				k3 = 0;
			}

			if (k2 == 0)
			{
				k2 = k3;
				r2 = r3;
				k3 = 0;
			}

			if (k1 == 0)
			{
				k1 = k2;
				r1 = r2;
				k2 = k3;
				r2 = r3;
				k3 = 0;
			}

			if (k3 != 0)
			{
				wait[at << 2] = i;
				wait[(at << 2) + 1] = r1;
				wait[(at << 2) + 2] = r2;
				wait[(at << 2) + 3] = r3;
				return 1;
			}

			if (k1 != 0)
			{
				final long inv = inverse(k1);
				node[r1 << 2] = k2 != 0 ? r2 : 0;
				node[(r1 << 2) + 1] = mul(add(P - k2, 0), inv);
				node[(r1 << 2) + 2] = mul(rx, inv);
				node[(r1 << 2) + 3] = mul(ry, inv);
			}

			return 0;
		}
	}

	// Gauss-Jordan in the field over the rules that wait. true when the top goal gets a place
	// (it is then put under the ground)
	private static boolean eliminate(final int goal, final int waiting, final long[] node, final int[] ruleN, final int[] ruleA, final int[] ruleB, final int[] wait)
	{
		final HashMap<Integer, Integer> column = new HashMap<>();
		final long[][] rows = new long[waiting][];
		final int[][] names = new int[waiting][3];
		final long[][] factors = new long[waiting][3];
		for (int w = 0; w < waiting; w++)
		{
			final int rule = wait[w << 2];
			final int[] of = {ruleN[rule], ruleA[rule], ruleB[rule]};
			final long[] weight = {2, P - 1, P - 1};
			long rx = 0;
			long ry = 0;
			for (int k = 0; k < 3; k++)
			{
				int top = of[k];
				long a = 1;
				long x = 0;
				long y = 0;
				while (top != 0 && (int) node[top << 2] != top)
				{
					x = add(x, mul(a, node[(top << 2) + 2]));
					y = add(y, mul(a, node[(top << 2) + 3]));
					a = mul(a, node[(top << 2) + 1]);
					top = (int) node[top << 2];
				}

				if (top == 0)
				{
					a = 0;
				}

				names[w][k] = top;
				factors[w][k] = mul(weight[k], a);
				rx = add(rx, P - mul(weight[k], x));
				ry = add(ry, P - mul(weight[k], y));
				if (a != 0)
				{
					column.putIfAbsent(top, column.size());
				}
			}

			rows[w] = new long[]{add(rx, 0), add(ry, 0)};
		}

		if (!column.containsKey(goal))
		{
			return false;
		}

		final int columns = column.size();
		final long[][] m = new long[waiting][columns + 2];
		for (int w = 0; w < waiting; w++)
		{
			for (int k = 0; k < 3; k++)
			{
				if (factors[w][k] != 0)
				{
					final int c = column.get(names[w][k]);
					m[w][c] = add(m[w][c], factors[w][k]);
				}
			}

			m[w][columns] = rows[w][0];
			m[w][columns + 1] = rows[w][1];
		}

		final int[] pivotOf = new int[columns];
		Arrays.fill(pivotOf, -1);
		int rank = 0;
		for (int c = 0; c < columns && rank < waiting; c++)
		{
			int pivot = rank;
			while (pivot < waiting && m[pivot][c] == 0)
			{
				pivot++;
			}

			if (pivot == waiting)
			{
				continue;
			}

			final long[] swap = m[pivot];
			m[pivot] = m[rank];
			m[rank] = swap;
			final long inv = inverse(m[rank][c]);
			for (int k = c; k < columns + 2; k++)
			{
				m[rank][k] = mul(m[rank][k], inv);
			}

			for (int r = 0; r < waiting; r++)
			{
				final long f = m[r][c];
				if (r != rank && f != 0)
				{
					for (int k = c; k < columns + 2; k++)
					{
						m[r][k] = add(m[r][k], P - mul(f, m[rank][k]));
					}
				}
			}

			pivotOf[c] = rank++;
		}

		// goal has a place when its row has no other free top
		final int g = column.get(goal);
		if (pivotOf[g] < 0)
		{
			return false;
		}

		final long[] row = m[pivotOf[g]];
		for (int c = 0; c < columns; c++)
		{
			if (c != g && row[c] != 0)
			{
				return false;
			}
		}

		node[goal << 2] = 0;
		node[(goal << 2) + 1] = 0;
		node[(goal << 2) + 2] = add(row[columns], 0);
		node[(goal << 2) + 3] = add(row[columns + 1], 0);
		return true;
	}

	private static int print(final long place, final byte[] out)
	{
		if (place == NONE)
		{
			out[0] = '0';
			out[1] = ',';
			out[2] = '0';
			return 3;
		}

		int at = number((int) (place >> 32), out, 0);
		out[at++] = ',';
		return number((int) place, out, at);
	}

	private static int number(final int value, final byte[] out, int at)
	{
		long v = value;
		if (v < 0)
		{
			out[at++] = '-';
			v = -v;
		}

		int digits = 1;
		for (long t = v; t >= 10; t /= 10)
		{
			digits++;
		}

		for (int i = at + digits - 1; i >= at; i--)
		{
			out[i] = (byte) ('0' + v % 10);
			v /= 10;
		}

		return at + digits;
	}

	// generic: names of any length, any count of spaces, lines of another form are skipped
	private static long generic(final byte[] in)
	{
		final String[] all = new String(in, StandardCharsets.ISO_8859_1).split("\n");
		final HashMap<String, Integer> names = new HashMap<>();
		final int[][] rule = new int[3][all.length * 3];
		final long[][] right = new long[3][all.length * 2];
		final int[] count = new int[3];
		for (final String raw : all)
		{
			final String[] t = raw.strip().split("[ ,]+");
			try
			{
				if (t.length == 5 && t[1].equals("is") && t[2].equals("at"))
				{
					final int k = count[0]++;
					right[0][2 * k] = Math.floorMod(Long.parseLong(t[3]), P);
					right[0][2 * k + 1] = Math.floorMod(Long.parseLong(t[4]), P);
					rule[0][3 * k] = names.computeIfAbsent(t[0], s -> names.size() + 1);
				}
				else if (t.length == 6 && t[1].equals("is") && t[4].equals("from"))
				{
					final int k = count[1]++;
					right[1][2 * k] = Math.floorMod(Long.parseLong(t[2]), P);
					right[1][2 * k + 1] = Math.floorMod(Long.parseLong(t[3]), P);
					rule[1][3 * k] = names.computeIfAbsent(t[0], s -> names.size() + 1);
					rule[1][3 * k + 1] = names.computeIfAbsent(t[5], s -> names.size() + 1);
				}
				else if (t.length == 6 && t[1].equals("is") && t[2].equals("between") && t[4].equals("and"))
				{
					final int k = count[2]++;
					rule[2][3 * k] = names.computeIfAbsent(t[0], s -> names.size() + 1);
					rule[2][3 * k + 1] = names.computeIfAbsent(t[3], s -> names.size() + 1);
					rule[2][3 * k + 2] = names.computeIfAbsent(t[5], s -> names.size() + 1);
				}
			}
			catch (final NumberFormatException e)
			{
			}
		}

		final Integer target = names.get(TARGET);
		if (target == null)
		{
			return NONE;
		}

		final int rules = count[0] + count[1] + count[2];
		final long[] node = new long[4 * (names.size() + 1)];
		for (int i = 0; i <= names.size(); i++)
		{
			node[i << 2] = i;
			node[(i << 2) + 1] = 1;
		}

		final int[] ruleN = new int[rules];
		final int[] ruleA = new int[rules];
		final int[] ruleB = new int[rules];
		final long[] ruleX = new long[rules];
		final long[] ruleY = new long[rules];
		int at = 0;
		for (int kind = 0; kind < 3; kind++)
		{
			for (int k = 0; k < count[kind]; k++, at++)
			{
				ruleN[at] = rule[kind][3 * k];
				ruleA[at] = rule[kind][3 * k + 1];
				ruleB[at] = rule[kind][3 * k + 2];
				ruleX[at] = right[kind][2 * k];
				ruleY[at] = right[kind][2 * k + 1];
			}
		}

		return rules(count[0], count[1], count[2], target, node, ruleN, ruleA, ruleB, ruleX, ruleY, new int[4 * count[2] + 4]);
	}
}
