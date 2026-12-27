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

package DAY11.java;

import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorSpecies;

/**
 *  Day 11: Sprawling Warehouse  Part 2
 *  number of location IDs for which the logistics software gives item 2026
 *
 *  an instruction cuts the line of the integers at its condition and moves one side: a shift
 *  (acc + X) or a turn (X - acc)
 *  back from the item the values that end at 2026 stay one range for a long time; forward, the
 *  count of the integers at every value is a step function, and an instruction with a condition
 *  adds two steps
 *  -> the program is done from both ends and the answer is the sum of the counts over the range
 *  where they meet
 *  the text is read as in part 1: bit masks, windows, form, SWAR digits, no jump that depends on
 *  a byte of it
 *
 *  NOTE: a text of another form (more spaces, empty lines, numbers of 16 digits or more) or over
 *  1 MiB goes the generic way
 */
public class Part2
{
	private static final VectorSpecies<Byte> B256 = ByteVector.SPECIES_256;
	private static final VectorSpecies<Byte> B128 = ByteVector.SPECIES_128;
	private static final VectorSpecies<Long> L256 = LongVector.SPECIES_256;
	private static final VarHandle LONG = MethodHandles.byteArrayViewVarHandle(long[].class, ByteOrder.LITTLE_ENDIAN);
	private static final int LIMIT = 1 << 20;
	private static final int FRONT = 64;
	private static final int BACK = 256;
	private static final int MOST = LIMIT / 13 + 16;
	private static final long ITEM = 2026;
	// cut of a line with no condition: every value is below it
	private static final long NONE = 1L << 61;
	private static final int BLOCK = 64;
	private static final long ZEROS = 0x3030303030303030L;

	// text with 64 bytes in front and spaces behind it: no load leaves the array
	private static final byte[] TEXT = new byte[FRONT + LIMIT + BACK];
	// bit i <=> byte i of the text is '<' or '>' / is '-' / is a letter
	private static final byte[] MARKS = new byte[(LIMIT + BACK >> 3) + 16];
	private static final byte[] MINUS = new byte[(LIMIT + BACK >> 3) + 16];
	private static final byte[] ALPHA = new byte[(LIMIT + BACK >> 3) + 16];
	// first byte of every line + one more behind the last line
	private static final long[] STARTS = new long[MOST];
	// per line: place of the '<' or '>' and the windows of two bit arrays at its start
	private static final long[] PLACE = new long[MOST];
	private static final long[] DASHES = new long[MOST];
	private static final long[] LETTERS = new long[MOST];
	// per line: where the 16 bytes of X and of Y start, their rows of KEEP, the masks of the line
	// (sign of X, sign of Y, "X - acc", no condition) and where its '<' or '>' is
	private static final long[] AT_X = new long[MOST];
	private static final long[] ROW_X = new long[MOST];
	private static final long[] AT_Y = new long[MOST];
	private static final long[] ROW_Y = new long[MOST];
	private static final long[] SIGN_X = new long[MOST];
	private static final long[] SIGN_Y = new long[MOST];
	private static final long[] TURN = new long[MOST];
	private static final long[] ALWAYS = new long[MOST];
	private static final long[] MARK = new long[MOST];
	// 32 bytes per line: digits of X and of Y as numbers 0 .. 9, zeros in front
	private static final byte[] STAGE = new byte[(MOST << 5) + 64];
	// 4 longs per line: first and last eight digits of X and of Y
	private static final long[] EIGHTS = new long[(MOST << 2) + 8];
	// per line: X, the cut (least value not below the condition: Y for '<', Y + 1 for '>', NONE for no condition),
	// all ones for "X - acc", all ones when the side from the cut up is the one that moves
	private static final long[] XS = new long[MOST];
	private static final long[] CUTS = new long[MOST];
	private static final long[] TURNS = new long[MOST];
	private static final long[] ABOVE = new long[MOST];
	// steps of the count: place and change, in no order
	private static final long[] PLACES = new long[2 * MOST + 24];
	private static final long[] CHANGES = new long[2 * MOST + 24];
	// row d keeps the last d of 16 bytes
	private static final long[] KEEP = new long[64];
	// row r is all ones in the first 4 - r of its four longs
	private static final long[] VALID = {-1, -1, -1, -1, -1, -1, -1, 0, -1, -1, 0, 0, -1, 0, 0, 0};

	static
	{
		for (int d = 0; d <= 16; d++)
		{
			for (int i = 16 - d; i < 16; i++)
			{
				KEEP[(d << 1) + (i >> 3)] |= 0xFFL << ((i & 7) << 3);
			}
		}
	}

	static void main(String[] args) throws java.io.IOException
	{
		final String example = """
			acc = acc + 48 if acc < 460
			acc = 1538 - acc
			acc = 2109 - acc if acc > 1055
			acc = acc + 513
			acc = acc + -8 if acc > 1554
			acc = 3937 - acc
			acc = 4773 - acc if acc > 2385
			acc = acc + 1 if acc > 2380
			acc = 4765 - acc if acc < 2382
			acc = acc + -1 if acc < 2384
			acc = 4769 - acc if acc < 2385
			acc = acc + -359
			""";
		assert solve(example.getBytes()) == 40;
		assert solve(example.strip().replace("\n", "\r\n").getBytes()) == 40;

		final byte[] in = args.length > 0
			? java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0]))
			: System.in.readAllBytes();
		IO.println(solve(in));
	}

	static long solve(final byte[] in)
	{
		final int len = in.length;
		if (len == 0)
		{
			return 1;
		}

		if (len > LIMIT)
		{
			return generic(in);
		}

		final int lines = lines(in, len);
		if (lines < 0)
		{
			return generic(in);
		}

		// BLOCK lines at a time: what one stage leaves for the next stays in L1
		final int cr = STARTS[1] > 1 && TEXT[FRONT + (int) STARTS[1] - 2] == '\r' ? 1 : 0;
		boolean bad = false;
		for (int from = 0; from < lines; from += BLOCK)
		{
			final int count = Math.min(BLOCK, lines - from);
			windows(from, count);
			bad |= form(from, count, cr) | numbers(count, cr);
			kinds(from, count);
		}

		return bad ? generic(in) : count(lines, XS, CUTS, TURNS, ABOVE, PLACES, CHANGES);
	}

	// 64 bytes per step -> 4 masks: line feeds, '<' / '>' (3C, 3E: one compare), '-', letters. feeds become line starts
	// (line >= 13 bytes: five per 64 at most, no jump). per line: place of its condition + >= 57 bit windows. -1: bad
	private static int lines(final byte[] in, final int len)
	{
		final byte[] text = TEXT;
		final byte[] marks = MARKS;
		final byte[] minus = MINUS;
		final byte[] alpha = ALPHA;
		final long[] starts = STARTS;
		System.arraycopy(in, 0, text, FRONT, len);
		// a last line with no line end gets one, with the CR of the other lines
		int stop = FRONT + len;
		if (in[len - 1] != '\n')
		{
			final long head = ByteVector.fromArray(B256, text, FRONT).compare(VectorOperators.EQ, (byte) '\n').toLong()
				| ByteVector.fromArray(B256, text, FRONT + 32).compare(VectorOperators.EQ, (byte) '\n').toLong() << 32;
			final int first = Long.numberOfTrailingZeros(head);
			if (first > 0 && first < 64 && text[FRONT + first - 1] == '\r')
			{
				text[stop++] = '\r';
			}

			text[stop++] = '\n';
		}

		for (int i = stop; i < stop + 160; i += 32)
		{
			ByteVector.broadcast(B256, (byte) ' ').intoArray(text, i);
		}

		long bad = 0;
		int lines = 0;
		starts[0] = 0;
		for (int i = 0; i < stop - FRONT; i += 64)
		{
			final ByteVector lo = ByteVector.fromArray(B256, text, FRONT + i);
			final ByteVector hi = ByteVector.fromArray(B256, text, FRONT + i + 32);
			LONG.set(marks, i >> 3, lo.or((byte) 2).compare(VectorOperators.EQ, (byte) '>').toLong()
				| hi.or((byte) 2).compare(VectorOperators.EQ, (byte) '>').toLong() << 32);
			LONG.set(minus, i >> 3, lo.compare(VectorOperators.EQ, (byte) '-').toLong()
				| hi.compare(VectorOperators.EQ, (byte) '-').toLong() << 32);
			LONG.set(alpha, i >> 3, lo.compare(VectorOperators.GT, (byte) 0x3F).toLong()
				| hi.compare(VectorOperators.GT, (byte) 0x3F).toLong() << 32);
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
			bad |= f & f - 1;
			lines += Long.bitCount(feeds);
		}

		final int rest = (stop - FRONT + 63 >> 6) << 3;
		LONG.set(marks, rest, 0L);
		LONG.set(minus, rest, 0L);
		LONG.set(alpha, rest, 0L);
		return bad != 0 ? -1 : lines;
	}

	private static void windows(final int from, final int count)
	{
		final byte[] marks = MARKS;
		final byte[] minus = MINUS;
		final byte[] alpha = ALPHA;
		final long[] starts = STARTS;
		final long[] place = PLACE;
		final long[] dashes = DASHES;
		final long[] letters = LETTERS;
		for (int i = 0; i < count; i++)
		{
			final int p = (int) starts[from + i];
			place[i] = Long.numberOfTrailingZeros((long) LONG.get(marks, p >>> 3) >>> (p & 7));
			dashes[i] = (long) LONG.get(minus, p >>> 3) >>> (p & 7);
			letters[i] = (long) LONG.get(alpha, p >>> 3) >>> (p & 7);
		}
	}

	// form: four lines per register, from the masks only. byte 6 = a letter in "acc = acc + X", the start of X in
	// "acc = X - acc" (X 6 bytes earlier, " - acc" behind it); X ends 8 bytes before the '<' / '>' or at the line end
	// gate = places of the letters + every '-' that's no sign + the digit count, or-ed, tested once. true = text fails
	private static boolean form(final int from, final int lines, final int cr)
	{
		final long[] starts = STARTS;
		LongVector bad = LongVector.zero(L256);
		for (int i = 0; i < lines; i += 4)
		{
			final LongVector start = LongVector.fromArray(L256, starts, from + i);
			final LongVector end = LongVector.fromArray(L256, starts, from + i + 1).sub(start).sub(1 + cr);
			final LongVector mark = LongVector.fromArray(L256, PLACE, i);
			final LongVector dash = LongVector.fromArray(L256, DASHES, i);
			final LongVector letter = LongVector.fromArray(L256, LETTERS, i);
			final var has = mark.compare(VectorOperators.LT, end);
			final var turn = letter.and(0x40).compare(VectorOperators.EQ, 0);
			final LongVector six = LongVector.zero(L256).blend(6, turn);
			final LongVector endX = end.blend(mark.sub(8), has).sub(six);
			final LongVector startX = six.neg().add(12);
			final LongVector minusX = dash.lanewise(VectorOperators.LSHR, startX).and(1);
			final LongVector countX = endX.sub(startX).sub(minusX);
			final LongVector minusY = LongVector.zero(L256).blend(dash.lanewise(VectorOperators.LSHR, mark.add(2)).and(1), has);
			final LongVector countY = LongVector.zero(L256).blend(end.sub(mark).sub(2).sub(minusY), has);
			start.add(endX).add(FRONT - 16).intoArray(AT_X, i);
			countX.and(31).lanewise(VectorOperators.LSHL, 1).intoArray(ROW_X, i);
			start.add(end).add(FRONT - 16).intoArray(AT_Y, i);
			countY.and(31).lanewise(VectorOperators.LSHL, 1).intoArray(ROW_Y, i);
			minusX.neg().intoArray(SIGN_X, i);
			minusY.neg().intoArray(SIGN_Y, i);
			LongVector.zero(L256).blend(-1, turn).intoArray(TURN, i);
			LongVector.broadcast(L256, -1).blend(0, has).intoArray(ALWAYS, i);
			start.add(mark).add(FRONT).intoArray(MARK, i);

			// "acc = acc + " has letters at 0 1 2 6 7 8 and no '-', "acc = " at 0 1 2
			final LongVector head = letter.and(0xFFF).lanewise(VectorOperators.XOR, 0x1C7).or(dash.and(0xFFF))
				.blend(letter.and(0x7F).lanewise(VectorOperators.XOR, 0x07).or(dash.and(0x3F)), turn);
			// " - acc" has letters at 3 4 5 and a '-' at 1
			final LongVector tail = LongVector.zero(L256).blend(
				letter.lanewise(VectorOperators.LSHR, endX).and(0x3F).lanewise(VectorOperators.XOR, 0x38)
					.or(dash.lanewise(VectorOperators.LSHR, endX).and(0x3F).lanewise(VectorOperators.XOR, 0x02)), turn);
			// " if acc <" has letters at 1 2 4 5 6 and no '-'
			final LongVector cond = LongVector.zero(L256).blend(
				letter.lanewise(VectorOperators.LSHR, mark.sub(8)).and(0x1FF).lanewise(VectorOperators.XOR, 0x76)
					.or(dash.lanewise(VectorOperators.LSHR, mark.sub(8)).and(0x1FF)), has);
			// 1 ...  15 digits, a line of 13... 55 bytes: the sign bit of the or is 0
			final LongVector counts = countX.sub(1).or(countX.neg().add(15)).or(end.sub(13)).or(end.neg().add(55))
				.or(LongVector.zero(L256).blend(countY.sub(1).or(countY.neg().add(15)), has));
			bad = bad.or(head.or(tail).or(cond).or(counts.lanewise(VectorOperators.LSHR, 63))
				.and(LongVector.fromArray(L256, VALID, Math.max(i + 4 - lines, 0) << 2)));
		}

		return bad.compare(VectorOperators.EQ, 0).toLong() != 15;
	}

	// numbers: number = 16 bytes ending at its last digit (a table row keeps the last n), X and Y side by side in 32
	// bytes: pairs, fours, eights of digits in 4 halves at once. non-digit = above 9, or-ed, tested once. true = fails
	private static boolean numbers(final int lines, final int crs)
	{
		final byte[] text = TEXT;
		final byte[] stage = STAGE;
		final long[] eights = EIGHTS;
		final int cr = -crs;
		int ends = 0;
		for (int i = 0; i < lines; i++)
		{
			final int atY = (int) AT_Y[i];
			ByteVector.fromArray(B128, text, (int) AT_X[i]).reinterpretAsLongs().lanewise(VectorOperators.XOR, ZEROS)
				.and(LongVector.fromArray(LongVector.SPECIES_128, KEEP, (int) ROW_X[i])).reinterpretAsBytes().intoArray(stage, i << 5);
			ByteVector.fromArray(B128, text, atY).reinterpretAsLongs().lanewise(VectorOperators.XOR, ZEROS)
				.and(LongVector.fromArray(LongVector.SPECIES_128, KEEP, (int) ROW_Y[i])).reinterpretAsBytes().intoArray(stage, (i << 5) + 16);
			// with CR LF the byte behind the line is a CR
			ends |= (text[atY + 16] ^ '\r') & cr;
		}

		LongVector digits = LongVector.zero(L256);
		for (int i = 0; i < lines; i++)
		{
			final LongVector d = ByteVector.fromArray(B256, stage, i << 5).reinterpretAsLongs();
			final LongVector two = d.reinterpretAsShorts().mul((short) 10).reinterpretAsLongs()
				.add(d.lanewise(VectorOperators.LSHR, 8)).and(0x00FF00FF00FF00FFL);
			final LongVector four = two.reinterpretAsShorts().mul((short) 100).reinterpretAsLongs()
				.add(two.lanewise(VectorOperators.LSHR, 16)).and(0x0000FFFF0000FFFFL);
			four.reinterpretAsInts().mul(10000).reinterpretAsLongs()
				.add(four.lanewise(VectorOperators.LSHR, 32)).and(0x00000000FFFFFFFFL).intoArray(eights, i << 2);
			digits = digits.or(d.add(0x7676767676767676L).or(d));
		}

		return ends != 0 || digits.and(0x8080808080808080L).compare(VectorOperators.EQ, 0).toLong() != 15;
	}

	private static void kinds(final int from, final int count)
	{
		final byte[] text = TEXT;
		final long[] eights = EIGHTS;
		for (int i = 0; i < count; i++)
		{
			final long minusX = SIGN_X[i];
			final long minusY = SIGN_Y[i];
			final long always = ALWAYS[i];
			final long y = (eights[(i << 2) + 2] * 100000000L + eights[(i << 2) + 3] ^ minusY) - minusY;
			// '<' is 3C and '>' is 3E
			final long more = text[(int) MARK[i]] >> 1 & 1;
			XS[from + i] = (eights[i << 2] * 100000000L + eights[(i << 2) + 1] ^ minusX) - minusX;
			CUTS[from + i] = y + more & ~always | NONE & always;
			TURNS[from + i] = TURN[i];
			ABOVE[from + i] = -more & ~always;
		}
	}

	// back from the item: values that end at 2026 stay one range while the parts below and above the cut touch (or one
	// is empty), forward does the rest. values are far below 2^61: sign of a difference = compare
	private static long count(final int lines, final long[] xs, final long[] cuts, final long[] turns, final long[] above,
		final long[] places, final long[] changes)
	{
		// way back: the values an instruction moves into [low, high] are [low - X, high - X] or [X - high, X - low];
		// below the cut one side counts, from the cut up the other. no jump but the two that end the loop
		long low = ITEM;
		long high = ITEM;
		int meet = 0;
		for (int i = lines - 1; i >= 0; i--)
		{
			final long x = xs[i];
			final long cut = cuts[i];
			final long turn = turns[i];
			final long up = above[i];
			final long shiftLow = low - x;
			final long shiftHigh = high - x;
			final long movedLow = shiftLow ^ (shiftLow ^ x - high) & turn;
			final long movedHigh = shiftHigh ^ (shiftHigh ^ x - low) & turn;
			// below the cut: the moved values, or the range itself when the upper side moves
			final long underLow = movedLow ^ (movedLow ^ low) & up;
			final long underTop = movedHigh ^ (movedHigh ^ high) & up;
			final long underHigh = underTop ^ (underTop ^ cut - 1) & cut - 1 - underTop >> 63;
			final long overBase = low ^ (low ^ movedLow) & up;
			final long overLow = overBase ^ (overBase ^ cut) & overBase - cut >> 63;
			final long overHigh = high ^ (high ^ movedHigh) & up;
			final long noUnder = underHigh - underLow >> 63;
			final long noOver = overHigh - overLow >> 63;
			if ((noUnder | noOver) == 0 && underHigh + 1 != overLow)
			{
				meet = i + 1;
				break;
			}

			if ((noUnder & noOver) != 0)
			{
				return 0;
			}

			low = underLow ^ (underLow ^ overLow) & noUnder;
			high = overHigh ^ (overHigh ^ underHigh) & noOver;
		}

		// forward through the first meet instructions: count at v = far (count far below) + changes of all steps <= v
		// step (p, d) on the moving side -> p + X, or X - p + 1 with -d for a turn; both (p ^ flip) - flip + lag. side
		// from the cut up = p ^ up below (cut ^ up) - up -> one loop for both. cut adds 2 steps, change = count below
		long far = 1;
		int steps = 0;
		LongVector.zero(L256).intoArray(changes, 0);
		for (int i = 0; i < meet; i++)
		{
			final long x = xs[i];
			final long cut = cuts[i];
			final long flip = turns[i];
			final long up = above[i];
			final long lag = x - flip;
			final long cond = cut - NONE >> 63;
			final LongVector upV = LongVector.broadcast(L256, up);
			final LongVector cutV = LongVector.broadcast(L256, (cut ^ up) - up);
			final LongVector flipV = LongVector.broadcast(L256, flip);
			final LongVector lagV = LongVector.broadcast(L256, lag);
			LongVector sideV = LongVector.zero(L256);
			LongVector allV = LongVector.zero(L256);
			for (int k = 0; k < steps; k += 4)
			{
				final LongVector p = LongVector.fromArray(L256, places, k);
				final LongVector d = LongVector.fromArray(L256, changes, k);
				final var side = p.lanewise(VectorOperators.XOR, upV).compare(VectorOperators.LT, cutV);
				sideV = sideV.add(LongVector.zero(L256).blend(d, side));
				allV = allV.add(d);
				p.blend(p.lanewise(VectorOperators.XOR, flipV).sub(flipV).add(lagV), side).intoArray(places, k);
				d.blend(d.lanewise(VectorOperators.XOR, flipV).sub(flipV), side).intoArray(changes, k);
			}

			final long moving = sideV.reduceLanes(VectorOperators.ADD);
			final long all = allV.reduceLanes(VectorOperators.ADD);
			// count just below the cut, and far above
			final long below = far + (moving ^ up) - up + (all & up);
			final long top = far + all;
			// end of the moving side at its new place, and the cut itself
			final long moved = (below ^ flip) - flip;
			places[steps] = (cut ^ flip) - flip + lag;
			changes[steps] = (moved ^ ~up) - ~up & cond;
			places[steps + 1] = cut;
			changes[steps + 1] = (below ^ up) - up & cond;
			steps += 2 & (int) cond;
			LongVector.zero(L256).intoArray(changes, steps);
			// a turn brings the count far above down: all of it with no condition, nothing for the
			// side below the cut, and on top of the old one for the side above it
			far ^= (far ^ (top & ~cond | far + top & up & cond)) & flip;
		}

		long sum = far * (high - low + 1);
		for (int k = 0; k < steps; k++)
		{
			final long place = places[k];
			final long from = place ^ (place ^ low) & place - low >> 63;
			final long length = high - from + 1;
			sum += changes[k] * (length & ~(length >> 63));
		}

		return sum;
	}

	// generic: empty lines, any count of spaces, numbers of any length that fit 64 bits
	private static long generic(final byte[] in)
	{
		final String[] all = new String(in, StandardCharsets.ISO_8859_1).split("\n");
		final long[] xs = new long[all.length];
		final long[] cuts = new long[all.length];
		final long[] turns = new long[all.length];
		final long[] above = new long[all.length];
		int lines = 0;
		for (final String raw : all)
		{
			final String line = raw.strip();
			if (line.isEmpty())
			{
				continue;
			}

			final String[] t = line.split(" +");
			final boolean turn = !t[2].equals("acc");
			xs[lines] = Long.parseLong(turn ? t[2] : t[4]);
			turns[lines] = turn ? -1 : 0;
			cuts[lines] = NONE;
			if (t.length > 5)
			{
				final boolean more = t[7].equals(">");
				cuts[lines] = Long.parseLong(t[8]) + (more ? 1 : 0);
				above[lines] = more ? -1 : 0;
			}

			lines++;
		}

		return count(lines, xs, cuts, turns, above, new long[2 * lines + 24], new long[2 * lines + 24]);
	}
}
