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

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashSet;
import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.VectorOperators;

/**
 *  Day 5: Rhythmic Factory  Part 1
 *  sum of every value reachable with at most three button presses
 *
 *  three presses of one-digit buttons never leave 0..999 -> the reachable set is a bitmap and a
 *  press of a button is a fixed handful of bit moves on the whole set: three rounds, no value is
 *  ever pulled out and pressed
 *  words of 50 (value v = bit v % 50 of word v / 50), so a word is five decades and pdep / pext
 *  (Long.expand / Long.compress) move the bits of a button in one instruction
 *  the sum is 50 * word + place, from popcounts only
 *
 *  NOTE: multi-digit operands, more than 16 buttons of a kind or a text over 64 B go the generic
 *  way (one value and one press at a time, ArithmeticException when a value doesn't fit 64 bits)
 */
public class Part1
{
	// 50 values per word: v = bit v % 50 of word v / 50; three presses stay below 1000 -> 20 words
	private static final int WORDS = 20;
	// bit 0 of each of the 5 decades of a word, the even bits, low / high half of a decade
	private static final long DECADES = 0x10040100401L;
	private static final long EVEN = 0x1555555555555L;
	private static final long LOW = 0x1F * DECADES;
	private static final long HIGH = DECADES << 5;
	// values 0..7 of five and of three decades
	private static final long OCT5 = 0xFF * DECADES;
	private static final long OCT3 = 0xFF | 0xFF << 10 | 0xFF << 20;
	private static final long[] PLACE = {0xAAAAAAAAAAAAAAAAL, 0xCCCCCCCCCCCCCCCCL, 0xF0F0F0F0F0F0F0F0L, 0xFF00FF00FF00FF00L, 0xFFFF0000FFFF0000L, 0xFFFFFFFF00000000L};
	// [*A]: the products of a word's 50 values land in A words; per A and word j: first value + places
	private static final int[] FIRST = new int[160];
	private static final long[] PRODUCTS = new long[160];
	private static final long[] SET = new long[WORDS + 12];
	private static final byte[] TEXT = new byte[64 + 16];
	// buttons: [*A] and [/A] as lists of A, [A->B] as a list of 16 A + B
	private static final int MAX = 16;
	private static final int[] FACTORS = new int[MAX];
	private static final int[] DIVISORS = new int[MAX];
	private static final int[] PAIRS = new int[MAX];

	static
	{
		for (int a = 2; a < 10; a++)
		{
			for (int j = 0; j < a; j++)
			{
				final int low = (50 * j + a - 1) / a;
				final int high = (50 * j + 49) / a;
				FIRST[16 * a + j] = low;
				for (int v = low; v <= high; v++)
				{
					PRODUCTS[16 * a + j] |= 1L << a * v - 50 * j;
				}
			}
		}
	}

	static void main(String[] args) throws java.io.IOException
	{
		assert solve("[9] [*9] [/2] [1->9] [oct] [bksp]".getBytes()) == 4268;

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

	private static long decades(final long x)
	{
		return Long.compress(((x | x >>> 5) & LOW) + LOW, HIGH);
	}

	// one-digit buttons only; -1 -> generic (multi-digit operand, > MAX buttons of a kind, text over 64 B)
	private static long fast(final byte[] in)
	{
		final int[] factors = FACTORS;
		final int[] divisors = DIVISORS;
		final int[] pairs = PAIRS;
		final byte[] text = TEXT;
		final int n = in.length;
		if (n > 64)
		{
			return -1;
		}

		// one compare over the 64 bytes = where the buttons are
		System.arraycopy(in, 0, text, 0, n);
		for (int i = n; i < n + 6; i++)
		{
			text[i] = 0;
		}

		long open = ByteVector.fromArray(ByteVector.SPECIES_256, text, 0).compare(VectorOperators.EQ, (byte) '[').toLong()
			| ByteVector.fromArray(ByteVector.SPECIES_256, text, 32).compare(VectorOperators.EQ, (byte) '[').toLong() << 32;
		open &= n == 64 ? -1 : (1L << n) - 1;
		long digits = 0;
		int factorCount = 0;
		int divisorCount = 0;
		int pairCount = 0;
		boolean octal = false;
		boolean backspace = false;
		for (; open != 0; open &= open - 1)
		{
			final int i = Long.numberOfTrailingZeros(open);
			final int sign = text[i + 1];
			if (sign == 'b' || sign == 'o')
			{
				backspace |= sign == 'b';
				octal |= sign == 'o';
				continue;
			}

			final int p = i + (sign == '*' || sign == '/' ? 2 : 1);
			final int a = text[p] - '0' & 0xFF;
			final int next = text[p + 1];
			if (a > 9)
			{
				continue;
			}

			if ((next - '0' & 0xFF) < 10)
			{
				return -1;
			}

			if (sign == '*')
			{
				// *0 only gives 0, which is in the set anyway
				if (a > 1)
				{
					if (factorCount == MAX)
					{
						return -1;
					}

					factors[factorCount++] = a;
				}
			}
			else if (sign == '/')
			{
				if (a > 1)
				{
					if (divisorCount == MAX)
					{
						return -1;
					}

					divisors[divisorCount++] = a;
				}
			}
			else if (next == '-' && text[p + 2] == '>')
			{
				final int b = text[p + 3] - '0' & 0xFF;
				if (b > 9 || b == a)
				{
					continue;
				}

				if ((text[p + 4] - '0' & 0xFF) < 10 || pairCount == MAX)
				{
					return -1;
				}

				pairs[pairCount++] = 16 * a + b;
			}
			else
			{
				digits |= 1L << a;
			}
		}

		// one press: a digit, or the digit 0 turns into
		long one = 1 | digits;
		for (int k = 0; k < pairCount; k++)
		{
			one |= pairs[k] < 16 ? 1L << pairs[k] : 0;
		}

		// two presses: 0..99 in two words
		long low = one | Long.expand(one, DECADES) * digits;
		long high = Long.expand(one >>> 5, DECADES) * digits;
		for (int k = 0; k < factorCount; k++)
		{
			final int a = factors[k];
			low |= Long.expand(one, PRODUCTS[16 * a]);
			high |= Long.expand(one >>> FIRST[16 * a + 1], PRODUCTS[16 * a + 1]);
		}

		for (int k = 0; k < divisorCount; k++)
		{
			final int a = divisors[k];
			if (a == 2)
			{
				low |= Long.compress(one | one >>> 1, EVEN);
			}
			else
			{
				for (long x = one; x != 0; x &= x - 1)
				{
					low |= 1L << Long.numberOfTrailingZeros(x) / a;
				}
			}
		}

		if (octal)
		{
			// oct: 8 -> 10, 9 -> 11
			low |= (one >>> 8) << 10;
		}

		for (int k = 0; k < pairCount; k++)
		{
			final int a = pairs[k] >>> 4;
			final int b = pairs[k] & 15;
			low |= one & ~(1L << a) | (one >>> a & 1) << b;
		}

		// three presses: the two words -> 20 words
		final long[] set = SET;
		final LongVector zero = LongVector.zero(LongVector.SPECIES_256);
		for (int w = 0; w < WORDS + 12; w += 4)
		{
			zero.intoArray(set, w);
		}

		for (int k = 0; k < 10; k++)
		{
			set[k] = Long.expand(low >>> 5 * k, DECADES) * digits;
			set[10 + k] = Long.expand(high >>> 5 * k, DECADES) * digits;
		}

		set[0] |= low;
		set[1] |= high;
		for (int k = 0; k < factorCount; k++)
		{
			final int a = factors[k];
			for (int j = 0; j < a; j++)
			{
				set[j] |= Long.expand(low >>> FIRST[16 * a + j], PRODUCTS[16 * a + j]);
				set[a + j] |= Long.expand(high >>> FIRST[16 * a + j], PRODUCTS[16 * a + j]);
			}
		}

		for (int k = 0; k < divisorCount; k++)
		{
			final int a = divisors[k];
			if (a == 2)
			{
				set[0] |= Long.compress(low | low >>> 1, EVEN) | Long.compress(high | high >>> 1, EVEN) << 25;
			}
			else
			{
				for (long x = low; x != 0; x &= x - 1)
				{
					set[0] |= 1L << Long.numberOfTrailingZeros(x) / a;
				}

				for (long x = high; x != 0; x &= x - 1)
				{
					set[0] |= 1L << (50 + Long.numberOfTrailingZeros(x)) / a;
				}
			}
		}

		if (backspace)
		{
			set[0] |= decades(low) | decades(high) << 5;
		}

		if (octal)
		{
			// oct, two rows of 64 values: 0..63 -> 0..77, 64..99 -> 100..143
			final long row = low | high << 50;
			final long next = high >>> 14;
			set[0] |= Long.expand(row, OCT5);
			set[1] |= Long.expand(row >>> 40, OCT3);
			set[2] |= Long.expand(next, OCT5);
		}

		for (int k = 0; k < pairCount; k++)
		{
			// ones = a shift inside the word, tens = a decade moves; a leading 0 is no digit
			final int a = pairs[k] >>> 4;
			final int b = pairs[k] & 15;
			final int up = Math.max(b - a, 0);
			final int down = Math.max(a - b, 0);
			final long ones = DECADES << a;
			long x = low & ~ones | (low & ones) << up >>> down;
			long y = high & ~ones | (high & ones) << up >>> down;
			if (a != 0)
			{
				final long tens = a < 5 ? x >>> 10 * a & 0x3FF : y >>> 10 * (a - 5) & 0x3FF;
				x &= a < 5 ? ~(0x3FFL << 10 * a) : -1;
				y &= a < 5 ? -1 : ~(0x3FFL << 10 * (a - 5));
				x |= b < 5 ? tens << 10 * b : 0;
				y |= b < 5 ? 0 : tens << 10 * (b - 5);
			}

			set[0] |= x;
			set[1] |= y;
		}

		// sum: value = 50 * its word + its place. words: popcnt per word, added from the last word down (word w counts
		// w times); places: the 20 words added into a 5-bit count per place, two words at a time
		long running = 0;
		long words = 0;
		long p1 = 0;
		long p2 = 0;
		long p4 = 0;
		long p8 = 0;
		long p16 = 0;
		for (int w = WORDS - 2; w >= 0; w -= 2)
		{
			final long a = set[w];
			final long b = set[w + 1];
			running += Long.bitCount(b);
			words += 2 * running + Long.bitCount(a);
			running += Long.bitCount(a);
			final long x = p1 ^ a;
			long carry = p1 & a | x & b;
			long next = p2 & carry;
			p1 = x ^ b;
			p2 ^= carry;
			carry = p4 & next;
			p4 ^= next;
			next = p8 & carry;
			p8 ^= carry;
			p16 ^= next;
		}

		// words = sum of (w + 1) * count of word w
		long places = 0;
		for (int b = 0; b < 6; b++)
		{
			final long mask = PLACE[b];
			places += (long) (Long.bitCount(p1 & mask) + 2 * Long.bitCount(p2 & mask) + 4 * Long.bitCount(p4 & mask) + 8 * Long.bitCount(p8 & mask) + 16 * Long.bitCount(p16 & mask)) << b;
		}

		return 50 * (words - running) + places;
	}

	// generic: one value and one press at a time, 64-bit values
	private static long generic(final byte[] in)
	{
		final String text = new String(in, StandardCharsets.ISO_8859_1);
		final ArrayList<String> buttons = new ArrayList<>();
		for (int i = text.indexOf('['); i >= 0; i = text.indexOf('[', i + 1))
		{
			int j = i + 1;
			while (j < text.length() && text.charAt(j) != ']' && text.charAt(j) != '[' && text.charAt(j) != ' ')
			{
				j++;
			}

			buttons.add(text.substring(i + 1, j));
		}

		HashSet<Long> now = new HashSet<>();
		final HashSet<Long> all = new HashSet<>();
		now.add(0L);
		all.add(0L);
		for (int round = 0; round < 3; round++)
		{
			final HashSet<Long> next = new HashSet<>();
			for (final long v : now)
			{
				for (final String button : buttons)
				{
					final long r = press(button, v);
					if (r >= 0)
					{
						next.add(r);
					}
				}
			}

			all.addAll(next);
			now = next;
		}

		long sum = 0;
		for (final long v : all)
		{
			sum = Math.addExact(sum, v);
		}

		return sum;
	}

	private static long press(final String button, final long v)
	{
		if (button.startsWith("b"))
		{
			return v / 10;
		}

		if (button.startsWith("o"))
		{
			return Long.parseLong(Long.toOctalString(v));
		}

		final boolean times = button.startsWith("*");
		final boolean by = button.startsWith("/");
		int from = times || by ? 1 : 0;
		int end = from;
		while (end < button.length() && end - from < 8 && Character.isDigit(button.charAt(end)))
		{
			end++;
		}

		if (end == from)
		{
			return -1;
		}

		final String digits = button.substring(from, end);
		final long a = Long.parseLong(digits);
		if (times)
		{
			return Math.multiplyExact(v, a);
		}

		if (by)
		{
			return a == 0 ? -1 : v / a;
		}

		if (button.startsWith("->", end))
		{
			int last = end + 2;
			while (last < button.length() && last - end - 2 < 8 && Character.isDigit(button.charAt(last)))
			{
				last++;
			}

			final String to = button.substring(end + 2, last);
			return to.isEmpty() || to.equals(digits) ? -1 : Long.parseLong(Long.toString(v).replace(digits, to));
		}

		long scale = 1;
		for (int i = 0; i < digits.length(); i++)
		{
			scale *= 10;
		}

		return Math.addExact(Math.multiplyExact(v, scale), a);
	}
}
