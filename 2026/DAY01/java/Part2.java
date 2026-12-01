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
//
// Input structure (measured on input.txt)
//   N = 1994 records, every one exactly "ddd\n" (final LF absent): stride s = 4 B
//   IDs in [101, 999], U = 500 distinct
//   count-of-counts {c : #IDs} = {1:2, 2:1, 3:170, 4:159, 5:165, 6:2, 7:1}
//   -> the answer IDs are planted outliers above a 3..5 bulk; max count 7
//
// 1. Two records per multiplication
//   One little-endian 64-bit load holds two records A = (d0,d1,d2,LF) and
//   B = (e0,e1,e2,LF). x = w & 0x000F0F0F000F0F0F keeps the digit nibbles at
//   bits 0,8,16 (A) and 32,40,48 (B). Let
//       M = 100*2^22 + 10*2^14 + 2^6 = 0x19028040
//   so the product term d_i*2^(8i) * m_j lands on bit 8i + s_j. Exactly three
//   terms land on bit 22 and sum to v_A = 100d0 + 10d1 + d2 < 2^10.
//     below 22 : 9*2^6 + 99*2^14 < 2^21           -> no carry into the window
//     above 22 : (100d1 + 10d2)*2^30 = (d2 & 1)*2^31  (mod 2^32), as 100 = 0 and
//                10 = 2 (mod 4)
//   B's window [54, 64) sees v_B plus the same parity term; everything below
//   bit 54 sums to < 2^53 + 2^48 + 2^40 + 2^32 + 2^22 < 2^54 (no carry in).
//   Hence, with  iota(v) = v ^ ((v & 1) << 9):
//       ((int) p) >>> 22 = iota(v_A)        p >>> 54 = iota(v_B)
//   iota is an involution on [0, 1024): a bijection [0, 1000) -> [0, 1024) that
//   is its own inverse. The counter table is therefore dense (1 KiB) and only the
//   three winners are ever decoded. Verified exhaustively over all 10^6 (v_A, v_B).
//   Cost: 1 load, 1 and, 1 imul, 2 shifts per TWO records; no digit loop, no
//   branches, no hashing, no probing.
//
// 2. Histogram
//   byte[1024] counters, one indexed load-increment-store per record. Parsing is
//   free: the loop runs at the RMW floor of the core, measured with a pure
//   c[ix[r]]++ loop over precomputed indices (i7-7700K: ~2.1 cycles/record, the
//   two load ports carry the record load, the RMW load AND the store-address uop;
//   indexed stores cannot use port 7).
//   Measured and rejected (no gain at the RMW floor, trusting measurement over
//   uop counting): mask-free variant (raw ASCII + LF fold into a constant slot
//   offset, lane A at iota+722, lane B at iota+726), int[] counters (memory-
//   destination add unlaminates with indexed addressing: +20 %), two lane tables
//   (+40 %), 4-records/iteration manual unroll (=).
//
// 3. Selection, SWAR over 8 counters per word
//   Bottom-3 over occupied slots needs a two-sided test 1 <= x < c3. For bytes
//   0 <= x <= 127 and 1 <= c3 <= 128 (no inter-byte carry in either sum):
//       x >= 1   <=>  bit 7 of x + 127
//       x >= c3  <=>  bit 7 of x + (128 - c3)
//   so  m = (w + 0x7F..7F) & ~(w + t) & 0x80..80,  t = (128 - c3) * 0x0101..01,
//   is add, add, andn, and per 8 counters. c3 = 128 acts as +infinity (t = 0).
//   A probe ORs the masks of 8 words (64 counters) and tests once; the
//   threshold only falls, so after warm-up only the groups holding the 1, 1, 2
//   hit. Fold width F = 8 measured best on both JITs (F = 1: 188 ns,
//   F = 8: 133 ns, F = 16: 166 ns; branch-free packed-key insertion: 117 ns on
//   Graal but 196 ns on C2).
//
// Contract (all hold for input.txt): IDs < 1024, every count <= 127, and the
// fast path needs every record to be exactly 3 digits + LF. An O(1) gate
// (first record, last terminator, n mod 4) routes the README example (2 digits)
// and CRLF files to the generic scanner; it is a sanity check, not a
// validator: a mixed-width file that aligns at both ends is out of contract.
// Full in-loop validation (OR-accumulate w ^ 0x0A0000000A000000, test once)
// was measured at +12 % (Graal) / +14 % (C2) and rejected.
// Strict '<' keeps the first of tied counts, like the original; this input has
// no tie at the bottom-3 boundary (1, 1, 2 | 3).
//
// Measured: i7-7700K @ 4.43 GHz, steady state, run(byte[]) per call, I/O excluded
//                                   original     this      perf speed-up
//   C2    (Temurin 25.0.1)          12.85 us     1.15 us   11.2x
//   Graal (GraalVM CE 25.0.1)       16.26 us     1.10 us   14.8x
//   The histogram (~0.90 us, at the core's RMW floor) dominates; bottom-3
//   selection costs ~0.13 us, most of it the warm-up while c3 falls from +inf.
//   (original measured with its tables re-allocated per call: it keeps them in
//   static fields, so repeated main() calls, e.g. under JMH, accumulate counts;
//   run() here owns its 1 KiB table and is re-entrant)
//
// TC: O(N) , O(1) SC (1 KiB table); selection O(1024 / 8) words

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
