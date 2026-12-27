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

package DAY04.java;

import java.lang.invoke.MethodHandles;
import java.lang.invoke.VarHandle;
import java.nio.ByteOrder;
import java.util.Arrays;
import jdk.incubator.vector.ByteVector;
import jdk.incubator.vector.LongVector;
import jdk.incubator.vector.VectorOperators;
import jdk.incubator.vector.VectorSpecies;

/**
 *  Day 4: Perilous Pier  Part 2
 *  the whole file is one barcode, shortest instruction length
 *
 *  a wrong length p has two known symbols s[i] != s[i + p], nearly always among the first symbols
 *  so the scan is transposed: one known symbol s[i] kills lengths 256 at a time with a single
 *  read, since its partners s[i + p] are 256 symbols in a row (40 probes at i = 0 mod 8, read from
 *  per-color mismatch planes)
 *  bit planes as in part 1, line ends squeezed out with Long.compress (pext) on the way in
 *  a length that survives gets the exact test: rows of p symbols stacked, one color per class
 *  i mod p
 *
 *  NOTE: LF or CRLF, up to 1 MiB on the fast path
 */
public class Part2
{
	private static final VectorSpecies<Byte> B256 = ByteVector.SPECIES_256;
	private static final VectorSpecies<Long> L256 = LongVector.SPECIES_256;
	private static final VarHandle LONG = MethodHandles.byteArrayViewVarHandle(long[].class, ByteOrder.LITTLE_ENDIAN);
	private static final int LIMIT = 1 << 20;
	private static final int PLANE = LIMIT >> 3;
	private static final int PROBES = 40;
	// probes only come from the first bytes of the planes, padding is this big
	private static final int REACH = 128;
	private static final int PAD = REACH + 128;
	private static final int SPAN = PLANE + PAD + 64;
	private static final int REGION = PLANE << 1;

	// three bit planes of the barcode, bit i <=> symbol i, line ends squeezed out: A at 0, B at SPAN, C at 2 * SPAN
	// planes = bit 4, bit 3, bit 5 & bit 2:   b 000   g 001   LF 010   o 011   r 100   v 101   y 110   ? 111
	// CR gets the code of LF and leaves the barcode with it
	private static final byte[] PLANES = new byte[3 * SPAN];
	// mismatch plane k at k * REGION: bit i <=> symbol i is known and is not the color k
	private static final byte[] MISMATCH = new byte[8 * REGION + 64];
	private static final byte[] EDGE = new byte[64];
	private static final long[] STATE = new long[4];
	private static final int[] PROBE = new int[PROBES + 1];

	static void main(String[] args) throws java.io.IOException
	{
		assert solve("rro??\n?g\n?g???\n??r?????\n??g?\n??\nyy?v?o\n???v\nb?g??\n?y??v?or\n????r?o\n??\n?????\n?r??v?r".getBytes()) == 16;
		assert solve("rro??\r\n?g\r\n?g???\r\n??r?????\r\n??g?\r\n??\r\nyy?v?o\r\n???v\r\nb?g??\r\n?y??v?or\r\n????r?o\r\n??\r\n?????\r\n?r??v?r\r\n".getBytes()) == 16;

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
			return 0;
		}

		if (len > LIMIT)
		{
			return generic(in);
		}

		final long[] state = STATE;
		state[0] = 0;
		state[1] = 0;
		state[2] = 0;
		state[3] = 0;
		final int chunks = len / 56;
		squeeze(in, chunks, state);
		// tail of the text + LF, squeezed out again like any line end
		final byte[] edge = EDGE;
		ByteVector.broadcast(B256, (byte) '\n').intoArray(edge, 0);
		ByteVector.broadcast(B256, (byte) '\n').intoArray(edge, 32);
		System.arraycopy(in, 56 * chunks, edge, 0, len - 56 * chunks);
		squeeze(edge, 1, state);

		// '?' behind the last symbol: a read past the end never clashes
		final byte[] planes = PLANES;
		final int n = (int) state[0];
		final int at = n >>> 3;
		final long open = -1L << (n & 7);
		LONG.set(planes, at, state[1] | open);
		LONG.set(planes, at + SPAN, state[2] | open);
		LONG.set(planes, at + 2 * SPAN, state[3] | open);
		for (int i = at + 8; i < at + PAD; i += 32)
		{
			ByteVector.broadcast(B256, (byte) -1).intoArray(planes, i);
			ByteVector.broadcast(B256, (byte) -1).intoArray(planes, i + SPAN);
			ByteVector.broadcast(B256, (byte) -1).intoArray(planes, i + 2 * SPAN);
		}

		return n == 0 ? 0 : scan(n);
	}

	// planes + squeeze for chunks steps of 56 bytes; state = symbols so far + the open bits of the three planes
	// new bits (<= 56) + open bits of the last byte (< 8) fit one 8 B store, nothing is read back
	private static void squeeze(final byte[] text, final int chunks, final long[] state)
	{
		final byte[] planes = PLANES;
		int to = (int) state[0] >>> 3;
		int fill = (int) state[0] & 7;
		long ra = state[1];
		long rb = state[2];
		long rc = state[3];
		for (int at = 0, end = 56 * chunks; at < end; at += 56)
		{
			final ByteVector lo = ByteVector.fromArray(B256, text, at);
			final ByteVector hi = ByteVector.fromArray(B256, text, at + 24);
			final long a = lo.and((byte) 0x10).compare(VectorOperators.EQ, (byte) 0x10).toLong()
				| hi.and((byte) 0x10).compare(VectorOperators.EQ, (byte) 0x10).toLong() << 24;
			final long b = lo.and((byte) 0x08).compare(VectorOperators.EQ, (byte) 0x08).toLong()
				| hi.and((byte) 0x08).compare(VectorOperators.EQ, (byte) 0x08).toLong() << 24;
			final long c = lo.and((byte) 0x24).compare(VectorOperators.EQ, (byte) 0x24).toLong()
				| hi.and((byte) 0x24).compare(VectorOperators.EQ, (byte) 0x24).toLong() << 24;
			// a line end is 010; the 8 bits above the 56 are 0 in the planes, they may stay
			final long drop = b & ~(a | c);
			final int base = to & PLANE - 1;
			final long ma = ra | Long.compress(a, ~drop) << fill;
			final long mb = rb | Long.compress(b, ~drop) << fill;
			final long mc = rc | Long.compress(c, ~drop) << fill;
			LONG.set(planes, base, ma);
			LONG.set(planes, base + SPAN, mb);
			LONG.set(planes, base + 2 * SPAN, mc);
			final int total = fill + 56 - Long.bitCount(drop);
			ra = ma >>> (total & 56);
			rb = mb >>> (total & 56);
			rc = mc >>> (total & 56);
			to += total >>> 3;
			fill = total & 7;
		}

		state[0] = ((long) to << 3) + fill;
		state[1] = ra;
		state[2] = rb;
		state[3] = rc;
	}

	// a probe is a known symbol i of color k: length p is dead when symbol i + p is known and not k
	// for probes at i = 0 mod 8 the verdict on 256 lengths in a row is one 32 B read of mismatch plane k
	private static long scan(final int n)
	{
		final byte[] planes = PLANES;
		final byte[] mismatch = MISMATCH;
		final int[] probe = PROBE;
		// no branch on the symbol  the store is always done, the count only moves for a known one
		int probes = 0;
		for (int t = 0; t < REACH && probes < PROBES; t++)
		{
			final int a = planes[t] & 1;
			final int b = planes[t + SPAN] & 1;
			final int c = planes[t + 2 * SPAN] & 1;
			probe[probes] = (a << 2 | b << 1 | c) * REGION + t;
			probes += 1 - (a & b & c);
		}

		int built = 0;
		for (int block = 0; ; block++)
		{
			// mismatch planes only get built as far as the scan has come
			for (final int need = (block << 5) + REACH + 32; built < need; built += 32)
			{
				final ByteVector a = ByteVector.fromArray(B256, planes, built);
				final ByteVector b = ByteVector.fromArray(B256, planes, built + SPAN);
				final ByteVector c = ByteVector.fromArray(B256, planes, built + 2 * SPAN);
				final ByteVector na = a.not();
				final ByteVector nb = b.not();
				final ByteVector nc = c.not();
				final ByteVector known = a.and(b).and(c).not();
				a.or(b).or(c).and(known).intoArray(mismatch, built);
				a.or(b).or(nc).and(known).intoArray(mismatch, REGION + built);
				a.or(nb).or(nc).and(known).intoArray(mismatch, 3 * REGION + built);
				na.or(b).or(c).and(known).intoArray(mismatch, 4 * REGION + built);
				na.or(b).or(nc).and(known).intoArray(mismatch, 5 * REGION + built);
				na.or(nb).or(c).and(known).intoArray(mismatch, 6 * REGION + built);
			}

			LongVector dead = LongVector.zero(L256);
			for (int j = 0; j < probes; j++)
			{
				dead = dead.or(ByteVector.fromArray(B256, mismatch, probe[j] + (block << 5)).reinterpretAsLongs());
			}

			if (dead.compare(VectorOperators.EQ, -1L).toLong() != 15 || block == 0)
			{
				for (int lane = 0; lane < 4; lane++)
				{
					long alive = ~dead.lane(lane);
					if ((block | lane) == 0)
					{
						alive &= -2L;
					}

					for (; alive != 0; alive &= alive - 1)
					{
						final int p = (block << 8) + (lane << 6) + Long.numberOfTrailingZeros(alive);
						if (p >= n || fits(n, p))
						{
							return Math.min(p, n);
						}
					}
				}
			}
		}
	}

	// exact test: every class i mod p holds one known color at most.
	// rows of p symbols stacked, 256 classes at a time; a class has two colors
	// when a plane has a 0 and a 1 in it ('?' is 1 in all three planes)
	private static boolean fits(final int n, final int p)
	{
		final byte[] planes = PLANES;
		for (int first = 0; first < p; first += 256)
		{
			LongVector oa = LongVector.zero(L256);
			LongVector ob = LongVector.zero(L256);
			LongVector oc = LongVector.zero(L256);
			LongVector aa = LongVector.broadcast(L256, -1L);
			LongVector ab = LongVector.broadcast(L256, -1L);
			LongVector ac = LongVector.broadcast(L256, -1L);
			for (int pos = first; pos < n; pos += p)
			{
				// 256 bits of a plane from any bit: two reads 8 bytes apart
				final int at = pos >>> 3 & PLANE - 1;
				final LongVector down = LongVector.broadcast(L256, pos & 7);
				final LongVector up = LongVector.broadcast(L256, 63 - (pos & 7));
				final LongVector a = ByteVector.fromArray(B256, planes, at).reinterpretAsLongs().lanewise(VectorOperators.LSHR, down)
					.or(ByteVector.fromArray(B256, planes, at + 8).reinterpretAsLongs().lanewise(VectorOperators.LSHL, up).lanewise(VectorOperators.LSHL, 1));
				final LongVector b = ByteVector.fromArray(B256, planes, at + SPAN).reinterpretAsLongs().lanewise(VectorOperators.LSHR, down)
					.or(ByteVector.fromArray(B256, planes, at + SPAN + 8).reinterpretAsLongs().lanewise(VectorOperators.LSHL, up).lanewise(VectorOperators.LSHL, 1));
				final LongVector c = ByteVector.fromArray(B256, planes, at + 2 * SPAN).reinterpretAsLongs().lanewise(VectorOperators.LSHR, down)
					.or(ByteVector.fromArray(B256, planes, at + 2 * SPAN + 8).reinterpretAsLongs().lanewise(VectorOperators.LSHL, up).lanewise(VectorOperators.LSHL, 1));
				final LongVector known = a.and(b).and(c).not();
				oa = oa.or(a.and(known));
				ob = ob.or(b.and(known));
				oc = oc.or(c.and(known));
				aa = aa.and(a);
				ab = ab.and(b);
				ac = ac.and(c);
			}

			final LongVector two = oa.lanewise(VectorOperators.AND_NOT, aa)
				.or(ob.lanewise(VectorOperators.AND_NOT, ab))
				.or(oc.lanewise(VectorOperators.AND_NOT, ac));
			// only the classes below p count
			for (int lane = 0; lane < 4; lane++)
			{
				final int base = first + (lane << 6);
				final long mask = base >= p ? 0 : p - base >= 64 ? -1L : (1L << p - base) - 1;
				if ((two.lane(lane) & mask) != 0)
				{
					return false;
				}
			}
		}

		return true;
	}

	// generic barcode as bytes, one color per class i mod p, any size
	private static long generic(final byte[] in)
	{
		final byte[] s = new byte[in.length];
		int n = 0;
		for (final byte ch : in)
		{
			if (ch != '\n' && ch != '\r')
			{
				s[n++] = ch;
			}
		}

		final byte[] seen = new byte[n];
		for (int p = 1; p < n; p++)
		{
			boolean ok = true;
			for (int i = 0; i + p < n && ok; i++)
			{
				ok = s[i] == '?' || s[i + p] == '?' || s[i] == s[i + p];
			}

			if (!ok)
			{
				continue;
			}

			Arrays.fill(seen, 0, p, (byte) '?');
			for (int i = 0, k = 0; i < n && ok; i++, k = k + 1 == p ? 0 : k + 1)
			{
				if (s[i] != '?')
				{
					ok = seen[k] == '?' || seen[k] == s[i];
					seen[k] = s[i];
				}
			}

			if (ok)
			{
				return p;
			}
		}

		return n;
	}
}
