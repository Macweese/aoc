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

package DAY05.java;

import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorShuffle;
import jdk.incubator.vector.VectorSpecies;

/**
 *  Day 5: Rhythmic Factory  Part 2
 *  sum of every value reachable with any number of presses, four digits at most
 *
 *  a button maps a set of values to a set of values -> the answer is the closure of {0}: every
 *  button works on the whole bitmap of the 10,000 values at once, until nothing new shows up
 *  words of 50 (value v = bit v % 50 of word v / 50, 200 words): a word is five decades, a hundred
 *  two words, a thousand 20 words, so every button is a fixed bit move, mostly one pdep / pext
 *  (Long.expand / Long.compress)
 *  a sweep = every kernel once, in place; from the third sweep on the new values are counted, and
 *  a small rest (<= 64 values) meets the buttons one by one instead of another full sweep
 *  sum from popcounts: 50 * word + place, the places through 6 bit planes
 *
 *  NOTE: up to 64 buttons; a multi-digit operand in [A], [*A] or [A->B] goes the generic way
 */
public class Part2
{
	private static final VectorSpecies<Long> FOUR = LongVector.SPECIES_256;
	private static final int LIMIT = 10000;
	// 50 values per word: v = bit v % 50 of word v / 50, 200 words = the set
	private static final int WORDS = 200;
	private static final int PAD = 32;
	private static final int ROOM = 88;
	private static final long FULL = (1L << 50) - 1;
	// bit 0 of each of the 5 decades of a word, the even bits, low / high half of a decade
	private static final long DECADES = 0x10040100401L;
	private static final long EVEN = 0x1555555555555L;
	private static final long LOW = 0x1F * DECADES;
	private static final long HIGH = DECADES << 5;
	// values 0..7 of five and of three decades
	private static final long OCT5 = 0xFF * DECADES;
	private static final long OCT3 = 0xFF | 0xFF << 10 | 0xFF << 20;
	private static final long[] PLACE = {0xAAAAAAAAAAAAAAAAL, 0xCCCCCCCCCCCCCCCCL, 0xF0F0F0F0F0F0F0F0L, 0xFF00FF00FF00FF00L, 0xFFFF0000FFFF0000L, 0xFFFFFFFF00000000L};
	private static final VectorShuffle<Long> SWAP = VectorShuffle.fromValues(LongVector.SPECIES_256, 1, 0, 3, 2);

	// [A->B]: words of the values with digit A in the hundreds, and all other words
	private static final long[] HUNDREDS = new long[10 * (PAD + WORDS + ROOM)];
	private static final long[] OTHERS = new long[10 * (PAD + WORDS + ROOM)];

	private static final long[] SET = new long[PAD + WORDS + ROOM];
	private static final long[] COPY = new long[PAD + WORDS + ROOM];
	private static final long[] BEFORE = new long[PAD + WORDS + ROOM];
	private static final long[] LANES = new long[8];
	private static final long[] SEEN = new long[24];
	private static final int[] STACK = new int[16384];

	// buttons: [A] as a mask of digits, the other kinds as lists
	private static final int APPEND = 0;
	private static final int MULTIPLY = 1;
	private static final int DIVIDE = 2;
	private static final int REPLACE = 3;
	private static final int OCTAL = 4;
	private static final int BACKSPACE = 5;
	private static final int MAX = 64;
	private static final int[] KIND = new int[MAX];
	private static final int[] FROM = new int[MAX];
	private static final int[] TO = new int[MAX];
	private static final byte[] DIGITS = new byte[32 * MAX];

	static
	{
		for (int a = 0; a < 10; a++)
		{
			for (int w = 0; w < WORDS; w++)
			{
				// no 0 in the hundreds below 1000
				final boolean hit = w / 2 % 10 == a && (a != 0 || w >= 20);
				HUNDREDS[a * (PAD + WORDS + ROOM) + PAD + w] = hit ? FULL : 0;
				OTHERS[a * (PAD + WORDS + ROOM) + PAD + w] = hit ? 0 : FULL;
			}
		}
	}

	static void main(String[] args) throws java.io.IOException
	{
		assert solve("[9] [*9] [/2] [1->9] [oct] [bksp]".getBytes()) == 35332647;

		final byte[] in = args.length > 0
			? java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0]))
			: System.in.readAllBytes();
		IO.println(solve(in));
	}

	static long solve(final byte[] in)
	{
		final long fast = fast(in);
		return fast >= 0 ? fast : generic(in);
	}

	private static int parse(final byte[] in)
	{
		final int n = in.length;
		int count = 0;
		for (int i = 0; i < n; i++)
		{
			if (in[i] != '[')
			{
				continue;
			}

			if (count == MAX)
			{
				return -1;
			}

			int p = i + 1;
			final int sign = p < n ? in[p] : 0;
			if (sign == 'b' || sign == 'o')
			{
				KIND[count++] = sign == 'b' ? BACKSPACE : OCTAL;
				continue;
			}

			p += sign == '*' || sign == '/' ? 1 : 0;
			int value = 0;
			int digits = 0;
			for (; p < n && digits < 8 && (in[p] - '0' & 0xFF) < 10; p++)
			{
				DIGITS[32 * count + digits++] = (byte) (in[p] - '0');
				value = 10 * value + in[p] - '0';
			}

			if (digits == 0 || sign == '/' && value == 0)
			{
				continue;
			}

			FROM[count] = value;
			DIGITS[32 * count + 30] = (byte) digits;
			if (sign == '*' || sign == '/')
			{
				KIND[count++] = sign == '*' ? MULTIPLY : DIVIDE;
			}
			else if (p + 1 < n && in[p] == '-' && in[p + 1] == '>')
			{
				int to = 0;
				int length = 0;
				for (p += 2; p < n && length < 8 && (in[p] - '0' & 0xFF) < 10; p++)
				{
					DIGITS[32 * count + 16 + length++] = (byte) (in[p] - '0');
					to = 10 * to + in[p] - '0';
				}

				if (length == 0 || length == digits && to == value)
				{
					continue;
				}

				TO[count] = to;
				DIGITS[32 * count + 31] = (byte) length;
				KIND[count++] = REPLACE;
			}
			else
			{
				KIND[count++] = APPEND;
			}
		}

		return count;
	}

	// one press of button k; a result over four digits leaves the value as it is
	private static int press(final int k, final int v)
	{
		long r = 0;
		switch (KIND[k])
		{
			case APPEND ->
			{
				r = v;
				for (int i = 0; i < DIGITS[32 * k + 30]; i++)
				{
					r *= 10;
				}

				r += FROM[k];
			}
			case MULTIPLY -> r = (long) v * FROM[k];
			case DIVIDE -> r = v / FROM[k];
			case BACKSPACE -> r = v / 10;
			case OCTAL ->
			{
				for (int x = v, unit = 1; x != 0; x >>>= 3, unit *= 10)
				{
					r += (x & 7) * unit;
				}
			}
			default ->
			{
				// every FROM digit becomes TO, from the left
				final int from = DIGITS[32 * k + 30];
				final int to = DIGITS[32 * k + 31];
				int n = 0;
				int x = v;
				int digits = 0;
				do
				{
					digits = digits << 4 | x % 10;
					x /= 10;
					n++;
				}
				while (x != 0);

				// digit i from the left = nibble i from the right
				for (int i = 0; i < n && r < LIMIT; )
				{
					boolean hit = i + from <= n;
					for (int j = 0; hit && j < from; j++)
					{
						hit = (digits >>> 4 * (i + j) & 15) == DIGITS[32 * k + j];
					}

					if (hit)
					{
						for (int j = 0; j < to && r < LIMIT; j++)
						{
							r = 10 * r + DIGITS[32 * k + 16 + j];
						}

						i += from;
					}
					else
					{
						r = 10 * r + (digits >>> 4 * i & 15);
						i++;
					}
				}
			}
		}

		return r < LIMIT ? (int) r : v;
	}

	// generic: one value and one press at a time
	private static long generic(final byte[] in)
	{
		int buttons = 0;
		for (final byte b : in)
		{
			buttons += b == '[' ? 1 : 0;
		}

		if (buttons > MAX)
		{
			throw new IllegalArgumentException("more than " + MAX + " buttons");
		}

		final int count = parse(in);
		final boolean[] seen = new boolean[LIMIT];
		final int[] stack = new int[LIMIT];
		int top = 1;
		long sum = 0;
		seen[0] = true;
		while (top > 0)
		{
			final int v = stack[--top];
			sum += v;
			for (int k = 0; k < count; k++)
			{
				final int r = press(k, v);
				if (!seen[r])
				{
					seen[r] = true;
					stack[top++] = r;
				}
			}
		}

		return sum;
	}

	// a sweep = every button once, in place: a button sees what the ones before it added
	// -1 for a multi-digit operand
	private static long fast(final byte[] in)
	{
		final int count = parse(in);
		if (count < 0)
		{
			return -1;
		}

		long digits = 0;
		for (int k = 0; k < count; k++)
		{
			final int kind = KIND[k];
			if (kind == APPEND && DIGITS[32 * k + 30] != 1 || kind == MULTIPLY && FROM[k] > 9 || kind == REPLACE && (DIGITS[32 * k + 30] != 1 || DIGITS[32 * k + 31] != 1))
			{
				return -1;
			}

			digits |= kind == APPEND ? 1L << FROM[k] : 0;
		}

		final long[] set = SET;
		final long[] before = BEFORE;
		final LongVector zero = LongVector.zero(FOUR);
		for (int w = 0; w < PAD + WORDS + ROOM; w += 4)
		{
			zero.intoArray(set, w);
		}

		set[PAD] = 1;
		zero.intoArray(SEEN, 0);
		zero.intoArray(SEEN, 4);
		zero.intoArray(SEEN, 8);
		zero.intoArray(SEEN, 12);
		zero.intoArray(SEEN, 16);
		sweep(count, digits);
		for (int round = 2; ; round++)
		{
			// sweep 2 still finds too much to go value by value
			for (int w = PAD; round > 2 && w < PAD + WORDS; w += 4)
			{
				LongVector.fromArray(FOUR, set, w).intoArray(before, w);
			}

			sweep(count, digits);
			if (round == 2)
			{
				continue;
			}

			// what the last sweep found: if it's a few values they meet the buttons one by one
			int gain = 0;
			for (int w = PAD; w < PAD + WORDS && gain <= 64; w += 4)
			{
				gain += Long.bitCount(set[w] ^ before[w]) + Long.bitCount(set[w + 1] ^ before[w + 1]) + Long.bitCount(set[w + 2] ^ before[w + 2]) + Long.bitCount(set[w + 3] ^ before[w + 3]);
			}

			if (gain <= 64)
			{
				late(count);
				break;
			}
		}

		return sum();
	}

	// value = 50 * its word + its place. words: popcnt per word, added from the last word down (word w counts w
	// times); places: words added into a 6-bit count per place (6 planes), four words at a time
	private static long sum()
	{
		final long[] set = SET;
		long running = 0;
		long words = 0;
		for (int w = WORDS - 1; w > 0; w--)
		{
			running += Long.bitCount(set[PAD + w]);
			words += running;
		}

		LongVector p1 = LongVector.zero(FOUR);
		LongVector p2 = p1;
		LongVector p4 = p1;
		LongVector p8 = p1;
		LongVector p16 = p1;
		LongVector p32 = p1;
		for (int w = PAD; w < PAD + WORDS; w += 8)
		{
			final LongVector a = LongVector.fromArray(FOUR, set, w);
			final LongVector b = LongVector.fromArray(FOUR, set, w + 4);
			// p1 + a + b: sum bit + carry, the carry ripples up the planes
			final LongVector x = p1.lanewise(VectorOperators.XOR, a);
			LongVector carry = p1.and(a).or(x.and(b));
			p1 = x.lanewise(VectorOperators.XOR, b);
			LongVector next = p2.and(carry);
			p2 = p2.lanewise(VectorOperators.XOR, carry);
			carry = p4.and(next);
			p4 = p4.lanewise(VectorOperators.XOR, next);
			next = p8.and(carry);
			p8 = p8.lanewise(VectorOperators.XOR, carry);
			carry = p16.and(next);
			p16 = p16.lanewise(VectorOperators.XOR, next);
			p32 = p32.lanewise(VectorOperators.XOR, carry);
		}

		final long[] planes = BEFORE;
		p1.intoArray(planes, 0);
		p2.intoArray(planes, 4);
		p4.intoArray(planes, 8);
		p8.intoArray(planes, 12);
		p16.intoArray(planes, 16);
		p32.intoArray(planes, 20);
		long places = 0;
		for (int i = 0; i < 24; i++)
		{
			final long x = planes[i];
			long sum = 0;
			for (int b = 0; b < 6; b++)
			{
				sum += (long) Long.bitCount(x & PLACE[b]) << b;
			}

			places += sum << (i >>> 2);
		}

		return 50 * words + places;
	}

	private static void sweep(final int count, final long digits)
	{
		if (digits != 0)
		{
			append(digits);
		}

		for (int k = 0; k < count; k++)
		{
			if (KIND[k] == DIVIDE && FROM[k] == 2)
			{
				halve();
			}
			else if (KIND[k] == DIVIDE && FROM[k] > 2)
			{
				divide(FROM[k]);
			}
		}

		for (int k = 0; k < count; k++)
		{
			if (KIND[k] == MULTIPLY && FROM[k] > 1)
			{
				multiply(FROM[k]);
			}
		}

		for (int k = 0; k < count; k++)
		{
			if (KIND[k] == BACKSPACE)
			{
				backspace();
				break;
			}
		}

		for (int k = 0; k < count; k++)
		{
			if (KIND[k] == OCTAL)
			{
				octal();
				break;
			}
		}

		for (int k = 0; k < count; k++)
		{
			if (KIND[k] == REPLACE)
			{
				replace(FROM[k], TO[k]);
			}
		}
	}

	// r into the set, and behind the list if it's new (no jump); returns the new list length
	private static int add(final int r, final int end)
	{
		final long[] set = SET;
		final int[] list = STACK;
		// r / 50 for r < 10000 without a divide: 5243 = ceil(2^18 / 50), exact on that range
		final int q = r * 5243 >>> 18 & 255;
		final int w = PAD + q;
		final long old = set[w];
		final long bit = 1L << r - 50 * q;
		set[w] = old | bit;
		list[end & 16383] = r;
		return end + (int) ((old & bit) - 1 >>> 63);
	}

	// the new values of the last sweep and what they lead to: every button takes the whole list in
	// a loop of its own, a new result goes behind the list for the next turn
	private static void late(final int count)
	{
		final long[] set = SET;
		final long[] before = BEFORE;
		final int[] list = STACK;
		int from = 0;
		int to = 0;
		for (int w = 0; w < WORDS; w++)
		{
			for (long x = set[PAD + w] ^ before[PAD + w]; x != 0; x &= x - 1)
			{
				list[to++] = 50 * w + Long.numberOfTrailingZeros(x);
			}
		}

		while (from < to)
		{
			int end = to;
			for (int k = 0; k < count; k++)
			{
				final int a = FROM[k];
				final int b = TO[k];
				switch (KIND[k])
				{
					case APPEND ->
					{
						for (int i = from; i < to; i++)
						{
							final int v = list[i];
							final int r = 10 * v + a;
							end = add(r + (v - r & LIMIT - 1 - r >> 31), end);
						}
					}
					case MULTIPLY ->
					{
						for (int i = from; i < to; i++)
						{
							final int v = list[i];
							final int r = v * a;
							end = add(r + (v - r & LIMIT - 1 - r >> 31), end);
						}
					}
					case DIVIDE ->
					{
						for (int i = from; i < to; i++)
						{
							end = add(list[i] / a, end);
						}
					}
					case BACKSPACE ->
					{
						for (int i = from; i < to; i++)
						{
							end = add(list[i] / 10, end);
						}
					}
					case OCTAL ->
					{
						for (int i = from; i < to; i++)
						{
							final int v = list[i];
							final int r = (v & 7) + 10 * (v >>> 3 & 7) + 100 * (v >>> 6 & 7) + 1000 * (v >>> 9);
							end = add(r + (v - r & 4095 - v >> 31), end);
						}
					}
					default ->
					{
						// leading 0 is no digit: tens of a value below 100, hundreds of a value below 1000
						final int tens = a == 0 ? 99 : -1;
						final int hundreds = a == 0 ? 999 : -1;
						final int thousands = a == 0 ? 0 : 1000;
						for (int i = from; i < to; i++)
						{
							final int v = list[i];
							final int q1 = v / 10;
							final int q2 = q1 / 10;
							final int q3 = q2 / 10;
							final int ones = (v - 10 * q1 ^ a) - 1 >>> 31;
							final int e1 = (q1 - 10 * q2 ^ a) - 1 >>> 31 & tens - v >>> 31;
							final int e2 = (q2 - 10 * q3 ^ a) - 1 >>> 31 & hundreds - v >>> 31;
							final int e3 = (q3 ^ a) - 1 >>> 31;
							end = add(v + (b - a) * (ones + 10 * e1 + 100 * e2 + thousands * e3), end);
						}
					}
				}
			}

			from = to;
			to = end;
		}
	}

	// [A] for all digits of the mask: q -> 10 q + d, five values q per word of 50
	private static void append(final long digits)
	{
		final long[] set = SET;
		final long[] seen = SEEN;
		// pdep and imul share a port: one or two digits are done with shifts
		final int one = Long.numberOfTrailingZeros(digits);
		final int two = Long.numberOfTrailingZeros(digits & digits - 1);
		final boolean shifts = Long.bitCount(digits) <= 2;
		final int other = two < 64 ? two : one;
		int turns = 0;
		for (int from = 0; from < 20; from++)
		{
			// a word this button already saw unchanged gives nothing new
			final long x = set[PAD + from];
			if (x == seen[from])
			{
				continue;
			}

			seen[from] = x;
			if (shifts)
			{
				for (int k = 0; k < 10; k++)
				{
					final long tens = Long.expand(x >>> 5 * k, DECADES);
					set[PAD + 10 * from + k] |= tens << one | tens << other;
				}
			}
			else
			{
				for (int k = 0; k < 10; k++)
				{
					set[PAD + 10 * from + k] |= Long.expand(x >>> 5 * k, DECADES) * digits;
				}
			}

			// first word is its own first target: once more for what it got
			from -= from == 0 && turns++ < 3 ? 1 : 0;
		}
	}

	// [*A], A = 2..9: the products of a word's 50 values are bits A places apart in A words of the set. a loop per A
	// so places and shifts are constants (pdep, or, store per word); a product over the limit lands behind the set
	private static void multiply(final int a)
	{
		final long[] set = SET;
		switch (a)
		{
			case 2 ->
			{
				long first = set[PAD];
				for (int turn = 0; turn < 5; turn++)
				{
					first |= Long.expand(first, 0x1555555555555L);
				}

				set[PAD] = first;
				for (int from = PAD, to = PAD; from < PAD + 100; from++, to += 2)
				{
					final long x = set[from];
					set[to] |= Long.expand(x, 0x1555555555555L);
					set[to + 1] |= Long.expand(x >>> 25, 0x1555555555555L);
				}
			}
			case 3 ->
			{
				long first = set[PAD];
				for (int turn = 0; turn < 5; turn++)
				{
					first |= Long.expand(first, 0x1249249249249L);
				}

				set[PAD] = first;
				for (int from = PAD, to = PAD; from < PAD + 67; from++, to += 3)
				{
					final long x = set[from];
					set[to] |= Long.expand(x, 0x1249249249249L);
					set[to + 1] |= Long.expand(x >>> 17, 0x2492492492492L);
					set[to + 2] |= Long.expand(x >>> 34, 0x924924924924L);
				}
			}
			case 4 ->
			{
				long first = set[PAD];
				for (int turn = 0; turn < 2; turn++)
				{
					first |= Long.expand(first, 0x1111111111111L);
				}

				set[PAD] = first;
				for (int from = PAD, to = PAD; from < PAD + 50; from++, to += 4)
				{
					final long x = set[from];
					set[to] |= Long.expand(x, 0x1111111111111L);
					set[to + 1] |= Long.expand(x >>> 13, 0x444444444444L);
					set[to + 2] |= Long.expand(x >>> 25, 0x1111111111111L);
					set[to + 3] |= Long.expand(x >>> 38, 0x444444444444L);
				}
			}
			case 5 ->
			{
				long first = set[PAD];
				for (int turn = 0; turn < 2; turn++)
				{
					first |= Long.expand(first, 0x210842108421L);
				}

				set[PAD] = first;
				for (int from = PAD, to = PAD; from < PAD + 40; from++, to += 5)
				{
					final long x = set[from];
					set[to] |= Long.expand(x, 0x210842108421L);
					set[to + 1] |= Long.expand(x >>> 10, 0x210842108421L);
					set[to + 2] |= Long.expand(x >>> 20, 0x210842108421L);
					set[to + 3] |= Long.expand(x >>> 30, 0x210842108421L);
					set[to + 4] |= Long.expand(x >>> 40, 0x210842108421L);
				}
			}
			case 6 ->
			{
				long first = set[PAD];
				for (int turn = 0; turn < 2; turn++)
				{
					first |= Long.expand(first, 0x1041041041041L);
				}

				set[PAD] = first;
				for (int from = PAD, to = PAD; from < PAD + 34; from++, to += 6)
				{
					final long x = set[from];
					set[to] |= Long.expand(x, 0x1041041041041L);
					set[to + 1] |= Long.expand(x >>> 9, 0x410410410410L);
					set[to + 2] |= Long.expand(x >>> 17, 0x104104104104L);
					set[to + 3] |= Long.expand(x >>> 25, 0x1041041041041L);
					set[to + 4] |= Long.expand(x >>> 34, 0x410410410410L);
					set[to + 5] |= Long.expand(x >>> 42, 0x104104104104L);
				}
			}
			case 7 ->
			{
				long first = set[PAD];
				for (int turn = 0; turn < 2; turn++)
				{
					first |= Long.expand(first, 0x2040810204081L);
				}

				set[PAD] = first;
				for (int from = PAD, to = PAD; from < PAD + 29; from++, to += 7)
				{
					final long x = set[from];
					set[to] |= Long.expand(x, 0x2040810204081L);
					set[to + 1] |= Long.expand(x >>> 8, 0x1020408102040L);
					set[to + 2] |= Long.expand(x >>> 15, 0x810204081020L);
					set[to + 3] |= Long.expand(x >>> 22, 0x408102040810L);
					set[to + 4] |= Long.expand(x >>> 29, 0x204081020408L);
					set[to + 5] |= Long.expand(x >>> 36, 0x102040810204L);
					set[to + 6] |= Long.expand(x >>> 43, 0x81020408102L);
				}
			}
			case 8 ->
			{
				long first = set[PAD];
				for (int turn = 0; turn < 2; turn++)
				{
					first |= Long.expand(first, 0x1010101010101L);
				}

				set[PAD] = first;
				for (int from = PAD, to = PAD; from < PAD + 25; from++, to += 8)
				{
					final long x = set[from];
					set[to] |= Long.expand(x, 0x1010101010101L);
					set[to + 1] |= Long.expand(x >>> 7, 0x404040404040L);
					set[to + 2] |= Long.expand(x >>> 13, 0x101010101010L);
					set[to + 3] |= Long.expand(x >>> 19, 0x40404040404L);
					set[to + 4] |= Long.expand(x >>> 25, 0x1010101010101L);
					set[to + 5] |= Long.expand(x >>> 32, 0x404040404040L);
					set[to + 6] |= Long.expand(x >>> 38, 0x101010101010L);
					set[to + 7] |= Long.expand(x >>> 44, 0x40404040404L);
				}
			}
			case 9 ->
			{
				long first = set[PAD];
				for (int turn = 0; turn < 2; turn++)
				{
					first |= Long.expand(first, 0x201008040201L);
				}

				set[PAD] = first;
				for (int from = PAD, to = PAD; from < PAD + 23; from++, to += 9)
				{
					final long x = set[from];
					set[to] |= Long.expand(x, 0x201008040201L);
					set[to + 1] |= Long.expand(x >>> 6, 0x2010080402010L);
					set[to + 2] |= Long.expand(x >>> 12, 0x100804020100L);
					set[to + 3] |= Long.expand(x >>> 17, 0x1008040201008L);
					set[to + 4] |= Long.expand(x >>> 23, 0x80402010080L);
					set[to + 5] |= Long.expand(x >>> 28, 0x804020100804L);
					set[to + 6] |= Long.expand(x >>> 34, 0x40201008040L);
					set[to + 7] |= Long.expand(x >>> 39, 0x402010080402L);
					set[to + 8] |= Long.expand(x >>> 45, 0x20100804020L);
				}
			}
			default ->
			{
			}
		}
	}

	// [/2]: a pair of values is one flag; from the top so a word is done when it gets read
	private static void halve()
	{
		final long[] set = SET;
		for (int to = PAD + WORDS / 2 - 1, from = PAD + WORDS - 2; to > PAD; to--, from -= 2)
		{
			final long a = set[from];
			final long b = set[from + 1];
			set[to] |= Long.compress(a | a >>> 1, EVEN) | Long.compress(b | b >>> 1, EVEN) << 25;
		}

		final long b = set[PAD + 1];
		long x = set[PAD] | Long.compress(b | b >>> 1, EVEN) << 25;
		// first word takes its halves, quarters, ..
		for (int i = 0; i < 6; i++)
		{
			x |= Long.compress(x | x >>> 1, EVEN);
		}

		set[PAD] = x;
	}

	// [/A] for any other A: bit by bit, from the top
	private static void divide(final int a)
	{
		final long[] set = SET;
		for (int w = WORDS - 1; w >= 0; w--)
		{
			for (long x = set[PAD + w]; x != 0; )
			{
				final int bit = 63 - Long.numberOfLeadingZeros(x);
				final int r = (50 * w + bit) / a;
				x ^= 1L << bit;
				set[PAD + r / 50] |= 1L << r % 50;
				x |= r / 50 == w ? 1L << r % 50 & (1L << bit) - 1 : 0;
			}
		}
	}

	private static long decades(final long x)
	{
		return Long.compress(((x | x >>> 5) & LOW) + LOW, HIGH);
	}

	// [bksp]: ten words -> 50 flags, from the top
	private static void backspace()
	{
		final long[] set = SET;
		for (int to = WORDS / 10 - 1; to >= 0; to--)
		{
			long flags = 0;
			for (int k = to == 0 ? 1 : 0; k < 10; k++)
			{
				flags |= decades(set[PAD + 10 * to + k]) << 5 * k;
			}

			set[PAD + to] |= flags;
		}

		set[PAD] |= decades(set[PAD]);
	}

	// [oct]: only 0..4095 have an image. a row of 64 values shares the first octal digits, its image starts at a
	// multiple of 100: the 64 rows are written out, row m at value 64 m, its image at 100 * the digits of m
	private static void octal()
	{
		final long[] set = SET;
		long x;
		// images of the first row land in the first two rows (8 -> 10 -> 12 -> 14 ..): until it settles
		for (long before = -1; before != set[PAD]; )
		{
			before = set[PAD];
			x = before | set[PAD + 1] << 50;
			set[PAD] |= Long.expand(x, OCT5);
			set[PAD + 1] |= Long.expand(x >>> 40, OCT3);
		}

		x = set[PAD + 1] >>> 14 | set[PAD + 2] << 36;
		set[PAD + 2] |= Long.expand(x, OCT5);
		set[PAD + 3] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 2] >>> 28 | set[PAD + 3] << 22;
		set[PAD + 4] |= Long.expand(x, OCT5);
		set[PAD + 5] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 3] >>> 42 | set[PAD + 4] << 8 | set[PAD + 5] << 58;
		set[PAD + 6] |= Long.expand(x, OCT5);
		set[PAD + 7] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 5] >>> 6 | set[PAD + 6] << 44;
		set[PAD + 8] |= Long.expand(x, OCT5);
		set[PAD + 9] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 6] >>> 20 | set[PAD + 7] << 30;
		set[PAD + 10] |= Long.expand(x, OCT5);
		set[PAD + 11] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 7] >>> 34 | set[PAD + 8] << 16;
		set[PAD + 12] |= Long.expand(x, OCT5);
		set[PAD + 13] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 8] >>> 48 | set[PAD + 9] << 2 | set[PAD + 10] << 52;
		set[PAD + 14] |= Long.expand(x, OCT5);
		set[PAD + 15] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 10] >>> 12 | set[PAD + 11] << 38;
		set[PAD + 20] |= Long.expand(x, OCT5);
		set[PAD + 21] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 11] >>> 26 | set[PAD + 12] << 24;
		set[PAD + 22] |= Long.expand(x, OCT5);
		set[PAD + 23] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 12] >>> 40 | set[PAD + 13] << 10 | set[PAD + 14] << 60;
		set[PAD + 24] |= Long.expand(x, OCT5);
		set[PAD + 25] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 14] >>> 4 | set[PAD + 15] << 46;
		set[PAD + 26] |= Long.expand(x, OCT5);
		set[PAD + 27] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 15] >>> 18 | set[PAD + 16] << 32;
		set[PAD + 28] |= Long.expand(x, OCT5);
		set[PAD + 29] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 16] >>> 32 | set[PAD + 17] << 18;
		set[PAD + 30] |= Long.expand(x, OCT5);
		set[PAD + 31] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 17] >>> 46 | set[PAD + 18] << 4 | set[PAD + 19] << 54;
		set[PAD + 32] |= Long.expand(x, OCT5);
		set[PAD + 33] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 19] >>> 10 | set[PAD + 20] << 40;
		set[PAD + 34] |= Long.expand(x, OCT5);
		set[PAD + 35] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 20] >>> 24 | set[PAD + 21] << 26;
		set[PAD + 40] |= Long.expand(x, OCT5);
		set[PAD + 41] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 21] >>> 38 | set[PAD + 22] << 12 | set[PAD + 23] << 62;
		set[PAD + 42] |= Long.expand(x, OCT5);
		set[PAD + 43] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 23] >>> 2 | set[PAD + 24] << 48;
		set[PAD + 44] |= Long.expand(x, OCT5);
		set[PAD + 45] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 24] >>> 16 | set[PAD + 25] << 34;
		set[PAD + 46] |= Long.expand(x, OCT5);
		set[PAD + 47] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 25] >>> 30 | set[PAD + 26] << 20;
		set[PAD + 48] |= Long.expand(x, OCT5);
		set[PAD + 49] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 26] >>> 44 | set[PAD + 27] << 6 | set[PAD + 28] << 56;
		set[PAD + 50] |= Long.expand(x, OCT5);
		set[PAD + 51] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 28] >>> 8 | set[PAD + 29] << 42;
		set[PAD + 52] |= Long.expand(x, OCT5);
		set[PAD + 53] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 29] >>> 22 | set[PAD + 30] << 28;
		set[PAD + 54] |= Long.expand(x, OCT5);
		set[PAD + 55] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 30] >>> 36 | set[PAD + 31] << 14;
		set[PAD + 60] |= Long.expand(x, OCT5);
		set[PAD + 61] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 32] | set[PAD + 33] << 50;
		set[PAD + 62] |= Long.expand(x, OCT5);
		set[PAD + 63] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 33] >>> 14 | set[PAD + 34] << 36;
		set[PAD + 64] |= Long.expand(x, OCT5);
		set[PAD + 65] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 34] >>> 28 | set[PAD + 35] << 22;
		set[PAD + 66] |= Long.expand(x, OCT5);
		set[PAD + 67] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 35] >>> 42 | set[PAD + 36] << 8 | set[PAD + 37] << 58;
		set[PAD + 68] |= Long.expand(x, OCT5);
		set[PAD + 69] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 37] >>> 6 | set[PAD + 38] << 44;
		set[PAD + 70] |= Long.expand(x, OCT5);
		set[PAD + 71] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 38] >>> 20 | set[PAD + 39] << 30;
		set[PAD + 72] |= Long.expand(x, OCT5);
		set[PAD + 73] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 39] >>> 34 | set[PAD + 40] << 16;
		set[PAD + 74] |= Long.expand(x, OCT5);
		set[PAD + 75] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 40] >>> 48 | set[PAD + 41] << 2 | set[PAD + 42] << 52;
		set[PAD + 80] |= Long.expand(x, OCT5);
		set[PAD + 81] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 42] >>> 12 | set[PAD + 43] << 38;
		set[PAD + 82] |= Long.expand(x, OCT5);
		set[PAD + 83] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 43] >>> 26 | set[PAD + 44] << 24;
		set[PAD + 84] |= Long.expand(x, OCT5);
		set[PAD + 85] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 44] >>> 40 | set[PAD + 45] << 10 | set[PAD + 46] << 60;
		set[PAD + 86] |= Long.expand(x, OCT5);
		set[PAD + 87] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 46] >>> 4 | set[PAD + 47] << 46;
		set[PAD + 88] |= Long.expand(x, OCT5);
		set[PAD + 89] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 47] >>> 18 | set[PAD + 48] << 32;
		set[PAD + 90] |= Long.expand(x, OCT5);
		set[PAD + 91] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 48] >>> 32 | set[PAD + 49] << 18;
		set[PAD + 92] |= Long.expand(x, OCT5);
		set[PAD + 93] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 49] >>> 46 | set[PAD + 50] << 4 | set[PAD + 51] << 54;
		set[PAD + 94] |= Long.expand(x, OCT5);
		set[PAD + 95] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 51] >>> 10 | set[PAD + 52] << 40;
		set[PAD + 100] |= Long.expand(x, OCT5);
		set[PAD + 101] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 52] >>> 24 | set[PAD + 53] << 26;
		set[PAD + 102] |= Long.expand(x, OCT5);
		set[PAD + 103] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 53] >>> 38 | set[PAD + 54] << 12 | set[PAD + 55] << 62;
		set[PAD + 104] |= Long.expand(x, OCT5);
		set[PAD + 105] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 55] >>> 2 | set[PAD + 56] << 48;
		set[PAD + 106] |= Long.expand(x, OCT5);
		set[PAD + 107] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 56] >>> 16 | set[PAD + 57] << 34;
		set[PAD + 108] |= Long.expand(x, OCT5);
		set[PAD + 109] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 57] >>> 30 | set[PAD + 58] << 20;
		set[PAD + 110] |= Long.expand(x, OCT5);
		set[PAD + 111] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 58] >>> 44 | set[PAD + 59] << 6 | set[PAD + 60] << 56;
		set[PAD + 112] |= Long.expand(x, OCT5);
		set[PAD + 113] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 60] >>> 8 | set[PAD + 61] << 42;
		set[PAD + 114] |= Long.expand(x, OCT5);
		set[PAD + 115] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 61] >>> 22 | set[PAD + 62] << 28;
		set[PAD + 120] |= Long.expand(x, OCT5);
		set[PAD + 121] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 62] >>> 36 | set[PAD + 63] << 14;
		set[PAD + 122] |= Long.expand(x, OCT5);
		set[PAD + 123] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 64] | set[PAD + 65] << 50;
		set[PAD + 124] |= Long.expand(x, OCT5);
		set[PAD + 125] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 65] >>> 14 | set[PAD + 66] << 36;
		set[PAD + 126] |= Long.expand(x, OCT5);
		set[PAD + 127] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 66] >>> 28 | set[PAD + 67] << 22;
		set[PAD + 128] |= Long.expand(x, OCT5);
		set[PAD + 129] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 67] >>> 42 | set[PAD + 68] << 8 | set[PAD + 69] << 58;
		set[PAD + 130] |= Long.expand(x, OCT5);
		set[PAD + 131] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 69] >>> 6 | set[PAD + 70] << 44;
		set[PAD + 132] |= Long.expand(x, OCT5);
		set[PAD + 133] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 70] >>> 20 | set[PAD + 71] << 30;
		set[PAD + 134] |= Long.expand(x, OCT5);
		set[PAD + 135] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 71] >>> 34 | set[PAD + 72] << 16;
		set[PAD + 140] |= Long.expand(x, OCT5);
		set[PAD + 141] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 72] >>> 48 | set[PAD + 73] << 2 | set[PAD + 74] << 52;
		set[PAD + 142] |= Long.expand(x, OCT5);
		set[PAD + 143] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 74] >>> 12 | set[PAD + 75] << 38;
		set[PAD + 144] |= Long.expand(x, OCT5);
		set[PAD + 145] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 75] >>> 26 | set[PAD + 76] << 24;
		set[PAD + 146] |= Long.expand(x, OCT5);
		set[PAD + 147] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 76] >>> 40 | set[PAD + 77] << 10 | set[PAD + 78] << 60;
		set[PAD + 148] |= Long.expand(x, OCT5);
		set[PAD + 149] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 78] >>> 4 | set[PAD + 79] << 46;
		set[PAD + 150] |= Long.expand(x, OCT5);
		set[PAD + 151] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 79] >>> 18 | set[PAD + 80] << 32;
		set[PAD + 152] |= Long.expand(x, OCT5);
		set[PAD + 153] |= Long.expand(x >>> 40, OCT3);
		x = set[PAD + 80] >>> 32 | set[PAD + 81] << 18;
		set[PAD + 154] |= Long.expand(x, OCT5);
		set[PAD + 155] |= Long.expand(x >>> 40, OCT3);
	}

	// [A->B], one digit each, leading 0 is no digit. in a copy, place by place, so no half replaced value gets in
	// ones: shift in the word, tens: shift in a hundred (2 words), thousands: 20 words, hundreds: 2 + join into the set
	private static void replace(final int a, final int b)
	{
		final long[] set = SET;
		final long[] copy = COPY;
		final long[] lanes = LANES;
		final long[] hundreds = HUNDREDS;
		final long[] others = OTHERS;
		final long one = DECADES << a;
		final long low = a < 5 ? 0x3FFL << 10 * a : 0;
		final long high = a < 5 ? 0 : 0x3FFL << 10 * (a - 5);
		final LongVector ones = LongVector.broadcast(FOUR, one);
		final LongVector noOnes = LongVector.broadcast(FOUR, ~one);
		lanes[0] = lanes[2] = low;
		lanes[1] = lanes[3] = high;
		lanes[4] = lanes[6] = ~low;
		lanes[5] = lanes[7] = ~high;
		final LongVector tens = LongVector.fromArray(FOUR, lanes, 0);
		final LongVector noTens = LongVector.fromArray(FOUR, lanes, 4);
		// shift counts as vectors: a shift by a count in a register takes the port of the permute
		final int a5 = a < 5 ? a : a - 5;
		final int b5 = b < 5 ? b : b - 5;
		final LongVector up = LongVector.broadcast(FOUR, Math.max(b - a, 0));
		final LongVector down = LongVector.broadcast(FOUR, Math.max(a - b, 0));
		final LongVector up10 = LongVector.broadcast(FOUR, 10 * Math.max(b5 - a5, 0));
		final LongVector down10 = LongVector.broadcast(FOUR, 10 * Math.max(a5 - b5, 0));
		final boolean cross = a < 5 != b < 5;
		for (int w = PAD; w < PAD + WORDS; w += 4)
		{
			LongVector x = LongVector.fromArray(FOUR, set, w);
			x = x.and(noOnes).or(x.and(ones).lanewise(VectorOperators.LSHL, up).lanewise(VectorOperators.LSHR, down));
			LongVector moved = x.and(tens).lanewise(VectorOperators.LSHL, up10).lanewise(VectorOperators.LSHR, down10);
			if (cross)
			{
				moved = moved.rearrange(SWAP);
			}

			x.and(noTens).or(moved).intoArray(copy, w);
		}

		if (a == 0)
		{
			final long x0 = set[PAD];
			final long x1 = set[PAD + 1];
			copy[PAD] = x0 & ~one | (x0 & one) << b;
			copy[PAD + 1] = x1 & ~one | (x1 & one) << b;
		}
		else
		{
			for (int w = 0; w < 20; w += 4)
			{
				final LongVector x = LongVector.fromArray(FOUR, copy, PAD + 20 * a + w);
				x.or(LongVector.fromArray(FOUR, copy, PAD + 20 * b + w)).intoArray(copy, PAD + 20 * b + w);
				LongVector.zero(FOUR).intoArray(copy, PAD + 20 * a + w);
			}
		}

		final int shift = 2 * (b - a);
		final int table = a * (PAD + WORDS + ROOM);
		for (int w = PAD; w < PAD + WORDS; w += 4)
		{
			final LongVector stay = LongVector.fromArray(FOUR, copy, w).and(LongVector.fromArray(FOUR, others, table + w));
			final LongVector come = LongVector.fromArray(FOUR, copy, w - shift).and(LongVector.fromArray(FOUR, hundreds, table + w - shift));
			stay.or(come).or(LongVector.fromArray(FOUR, set, w)).intoArray(set, w);
		}
	}
}
