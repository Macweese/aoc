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

package DAY12.java;

/**
 * Day 12, Part 1
 * fewest steps from the front wall to the back wall, 8 expansions
 */
public class Part1
{

	private static final int EXPANSIONS = 8;
	private static final long INF = Long.MAX_VALUE >> 2;
	// doors and directions: N, E, S, W
	private static final int[] DR = {-1, 0, 1, 0};
	private static final int[] DC = {0, 1, 0, -1};

	private static final String EXAMPLE = String.join("\n",
		"Room \"T\":", "", "92tt9", "2929t", "TTt2T", "ttt29", "99t9t", "",
		"##.##", "##..#", "..#..", "#...#", "##.##", "", "",
		"Room \"t\":", "", "t9tt9", "9t2tt", "t9t9t", "tt22t", "9tt29", "",
		"##.##", "##..#", "..#..", "#..##", "##.##", "", "",
		"Room \"9\":", "", "92229", "ttt9t", "t2ttt", "t9t29", "9tt9t", "",
		"##.##", "###.#", "..#..", "#.###", "##.##", "", "",
		"Room \"2\":", "", "92299", "222t2", "222t2", "9t222", "29229", "",
		"##.##", "#..##", "..#..", "##..#", "##.##");

	public static void main(String[] args) throws java.io.IOException
	{
		assert solve(EXAMPLE.getBytes(), 0) == 40;
		assert solve(EXAMPLE.getBytes(), 1) == 222;
		assert solve(EXAMPLE.getBytes(), 8) == 19472200;

		final byte[] in = args.length > 0
			? java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0]))
			: System.in.readAllBytes();
		IO.println(solve(in, EXPANSIONS));
	}

	private static long solve(byte[] in, int expansions)
	{
		final String[] lines = new String(in, java.nio.charset.StandardCharsets.ISO_8859_1).split("\r?\n");
		final int[] id = new int[256];
		java.util.Arrays.fill(id, -1);
		// per room: the grid of room names, then the grid of walls and floor
		final java.util.List<String[]> grids = new java.util.ArrayList<>();
		int n = 0;
		for (int i = 0; i < lines.length; i++)
		{
			if (!lines[i].startsWith("Room \""))
			{
				continue;
			}
			id[lines[i].charAt(6)] = grids.size() / 2;
			for (int g = 0; g < 2; g++)
			{
				do
				{
					i++;
				}
				while (lines[i].isEmpty());
				n = lines[i].length();
				grids.add(java.util.Arrays.copyOfRange(lines, i, i + n));
				i += n - 1;
			}
		}

		final int rooms = grids.size() / 2;
		final int[][] tile = new int[rooms][n * n];
		// every room has one door per wall, all at the same place
		final int doorCol = grids.get(1)[0].indexOf('.');
		int doorRow = 0;
		while (grids.get(1)[doorRow].charAt(0) != '.')
		{
			doorRow++;
		}
		final int[] port = {doorCol, doorRow * n + n - 1, (n - 1) * n + doorCol, doorRow * n};

		// steps between the doors of a room, [from * 4 + to]
		long[][] dist = new long[rooms][16];
		for (int x = 0; x < rooms; x++)
		{
			final String[] names = grids.get(2 * x);
			final String[] floor = grids.get(2 * x + 1);
			final boolean[] open = new boolean[n * n];
			int doors = 0;
			for (int k = 0; k < n * n; k++)
			{
				tile[x][k] = id[names[k / n].charAt(k % n)];
				open[k] = floor[k / n].charAt(k % n) == '.';
				final boolean wall = k / n == 0 || k / n == n - 1 || k % n == 0 || k % n == n - 1;
				doors += wall && open[k] ? 1 : 0;
			}
			if (doors != 4 || !(open[port[0]] && open[port[1]] && open[port[2]] && open[port[3]]))
			{
				throw new IllegalArgumentException("doors do not line up");
			}
			for (int a = 0; a < 4; a++)
			{
				final long[] steps = flood(open, n, port[a]);
				for (int b = 0; b < 4; b++)
				{
					dist[x][a * 4 + b] = steps[port[b]];
				}
			}
		}

		// a room one level up is a grid of rooms of the level below
		for (int level = 0; level <= expansions; level++)
		{
			final long[][] next = new long[rooms][16];
			for (int x = 0; x < rooms; x++)
			{
				checkSideDoors(tile[x], dist, n, port);
				for (int a = 0; a < 4; a++)
				{
					final long[] best = shortest(tile[x], dist, n, port[a] * 4 + a);
					for (int b = 0; b < 4; b++)
					{
						next[x][a * 4 + b] = best[port[b] * 4 + b];
					}
				}
			}
			dist = next;
		}
		return dist[id['T']][3 * 4 + 1];
	}

	// breadth first search over the floor of one room
	private static long[] flood(boolean[] open, int n, int src)
	{
		final long[] steps = new long[n * n];
		java.util.Arrays.fill(steps, INF);
		final int[] queue = new int[n * n];
		int head = 0;
		int tail = 0;
		steps[src] = 0;
		queue[tail++] = src;
		while (head < tail)
		{
			final int k = queue[head++];
			for (int d = 0; d < 4; d++)
			{
				final int r = k / n + DR[d];
				final int c = k % n + DC[d];
				if (r < 0 || r >= n || c < 0 || c >= n || !open[r * n + c] || steps[r * n + c] != INF)
				{
					continue;
				}
				steps[r * n + c] = steps[k] + 1;
				queue[tail++] = r * n + c;
			}
		}
		return steps;
	}

	// Dijkstra over (tile, door); a tile costs the door to door steps of its room, a doorway costs 1
	private static long[] shortest(int[] tile, long[][] inner, int n, int src)
	{
		final int bits = 32 - Integer.numberOfLeadingZeros(4 * n * n - 1);
		final long[] best = new long[4 * n * n];
		java.util.Arrays.fill(best, INF);
		// binary heap of (steps << bits | node)
		long[] heap = new long[64];
		int size = 0;
		best[src] = 0;
		heap[size++] = src;
		while (size > 0)
		{
			final long top = heap[0];
			final long last = heap[--size];
			int i = 0;
			while (2 * i + 1 < size)
			{
				int j = 2 * i + 1;
				if (j + 1 < size && heap[j + 1] < heap[j])
				{
					j++;
				}
				if (heap[j] >= last)
				{
					break;
				}
				heap[i] = heap[j];
				i = j;
			}
			heap[i] = last;

			final int node = (int) (top & ((1 << bits) - 1));
			final long steps = top >>> bits;
			if (steps > best[node])
			{
				continue;
			}
			final int k = node >> 2;
			final int p = node & 3;
			for (int q = 0; q < 4; q++)
			{
				final long w;
				final int to;
				if (q != p)
				{
					// to another door of the same tile
					w = inner[tile[k]][p * 4 + q];
					to = k * 4 + q;
				}
				else
				{
					// through the doorway to the neighbour
					final int r = k / n + DR[p];
					final int c = k % n + DC[p];
					if (r < 0 || r >= n || c < 0 || c >= n)
					{
						continue;
					}
					w = 1;
					to = (r * n + c) * 4 + (p ^ 2);
				}
				if (steps + w >= best[to])
				{
					continue;
				}
				best[to] = steps + w;
				if (size == heap.length)
				{
					heap = java.util.Arrays.copyOf(heap, 2 * size);
				}
				int j = size++;
				final long key = best[to] << bits | to;
				while (j > 0 && heap[(j - 1) / 2] > key)
				{
					heap[j] = heap[(j - 1) / 2];
					j = (j - 1) / 2;
				}
				heap[j] = key;
			}
		}
		return best;
	}

	// only the door in the middle of a wall may lead to another wall, the 4 x 4 table has no room for more
	private static void checkSideDoors(int[] tile, long[][] inner, int n, int[] port)
	{
		final int[] parent = new int[4 * n * n];
		for (int i = 0; i < parent.length; i++)
		{
			parent[i] = i;
		}
		for (int k = 0; k < n * n; k++)
		{
			for (int p = 0; p < 4; p++)
			{
				for (int q = p + 1; q < 4; q++)
				{
					if (inner[tile[k]][p * 4 + q] < INF)
					{
						parent[find(parent, k * 4 + p)] = find(parent, k * 4 + q);
					}
				}
				final int r = k / n + DR[p];
				final int c = k % n + DC[p];
				if (r >= 0 && r < n && c >= 0 && c < n)
				{
					parent[find(parent, k * 4 + p)] = find(parent, (r * n + c) * 4 + (p ^ 2));
				}
			}
		}
		// [root]: 1 = a door in the wall, 2 = a side door in the wall
		final int[] seen = new int[4 * n * n];
		for (int k = 0; k < n * n; k++)
		{
			for (int p = 0; p < 4; p++)
			{
				final int r = k / n + DR[p];
				final int c = k % n + DC[p];
				if (r >= 0 && r < n && c >= 0 && c < n)
				{
					continue;
				}
				final int root = find(parent, k * 4 + p);
				final int side = k == port[p] ? 0 : 2;
				if (seen[root] != 0 && (seen[root] | side) >= 2)
				{
					throw new IllegalStateException("a side door leads to another wall");
				}
				seen[root] |= 1 | side;
			}
		}
	}

	private static int find(int[] parent, int i)
	{
		while (parent[i] != i)
		{
			parent[i] = parent[parent[i]];
			i = parent[i];
		}
		return i;
	}
}
