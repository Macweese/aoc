/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 6 Part 2
 * coordinates of light 2026 after the grid is turned to fit the lights 1, 2, 3
 *
 * Build:	gcc -O3 -march=native -o part2 Part2.c
 * Run:		./part2 [path]		default input.txt
 *
 * Two breadth first searches from two corners of one side: the distances are
 * a = x + y and b = (n - 1 - x) + y, so x = (a - b + n - 1) / 2 and
 * y = (a + b - n + 1) / 2. That is the grid in one of its eight orientations.
 * Try all eight (swap, mirror x, mirror y) with light 1 moved onto its place
 * and keep the one that puts the lights 2 and 3 on theirs.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ID (1 << 16)

/* the three known lights and the one we look for */
struct setup
{
	int x1, y1, x2, y2, x3, y3;
	int wanted;
};

static const struct setup puzzle = {47, 30, 29, 59, 56, 35, 2026};
static const struct setup example = {11, 20, 10, 22, 12, 20, 7};

static int wires[MAX_ID][4];
static int degree[MAX_ID];
static int dist_a[MAX_ID], dist_b[MAX_ID];
static int queue[MAX_ID];

static void connect(const int a, const int b)
{
	if (degree[a] < 4 && degree[b] < 4)
	{
		wires[a][degree[a]++] = b;
		wires[b][degree[b]++] = a;
	}
}

static void bfs(const int start, int *const dist)
{
	memset(dist, -1, sizeof(int) * MAX_ID);
	int head = 0, tail = 0;
	dist[start] = 0;
	queue[tail++] = start;
	while (head < tail)
	{
		const int u = queue[head++];
		for (int k = 0; k < degree[u]; k++)
		{
			const int v = wires[u][k];
			if (dist[v] < 0)
			{
				dist[v] = dist[u] + 1;
				queue[tail++] = v;
			}
		}
	}
}

int main(const int argc, char **argv)
{
	FILE *f = fopen(argc > 1 ? argv[1] : "input.txt", "rb");
	if (!f)
	{
		fputs("no input\n", stderr);
		return 1;
	}

	/* 5-7,6,2 */
	char line[256];
	while (fgets(line, sizeof line, f))
	{
		char *p = line;
		const long a = strtol(p, &p, 10);
		if (*p != '-' || a < 0 || a >= MAX_ID)
		{
			continue;
		}
		while (*p == '-' || *p == ',')
		{
			const long b = strtol(p + 1, &p, 10);
			if (b >= 0 && b < MAX_ID)
			{
				connect((int) a, (int) b);
			}
		}
	}
	fclose(f);

	int lights = 0, corner = -1;
	for (int i = 0; i < MAX_ID; i++)
	{
		lights += degree[i] > 0;
		if (degree[i] == 2 && corner < 0)
		{
			corner = i;
		}
	}
	int n = 1;
	while (n * n < lights)
	{
		n++;
	}
	if (corner < 0)
	{
		fputs("no corner\n", stderr);
		return 1;
	}

	/* the second corner is at the other end of a side: n - 1 away */
	bfs(corner, dist_a);
	int second = -1;
	for (int i = 0; i < MAX_ID; i++)
	{
		if (degree[i] == 2 && dist_a[i] == n - 1)
		{
			second = i;
			break;
		}
	}
	if (second < 0)
	{
		fputs("no second corner\n", stderr);
		return 1;
	}
	bfs(second, dist_b);

	/* the example has no light 2026 and its own three places */
	const struct setup *const s = degree[puzzle.wanted] ? &puzzle : &example;
	const int id[4] = {1, 2, 3, s->wanted};
	int x[4], y[4];
	for (int k = 0; k < 4; k++)
	{
		if (!degree[id[k]])
		{
			fprintf(stderr, "no light %d\n", id[k]);
			return 1;
		}
		x[k] = (dist_a[id[k]] - dist_b[id[k]] + n - 1) / 2;
		y[k] = (dist_a[id[k]] + dist_b[id[k]] - n + 1) / 2;
	}

	for (int turn = 0; turn < 8; turn++)
	{
		int tx[4], ty[4];
		for (int k = 0; k < 4; k++)
		{
			const int px = turn & 1 ? y[k] : x[k];
			const int py = turn & 1 ? x[k] : y[k];
			tx[k] = turn & 2 ? -px : px;
			ty[k] = turn & 4 ? -py : py;
		}
		const int dx = s->x1 - tx[0];
		const int dy = s->y1 - ty[0];
		if (tx[1] + dx == s->x2 && ty[1] + dy == s->y2 && tx[2] + dx == s->x3 && ty[2] + dy == s->y3)
		{
			printf("Part 2: %d,%d\n", tx[3] + dx, ty[3] + dy);
			return 0;
		}
	}
	fputs("no orientation fits\n", stderr);
	return 1;
}
