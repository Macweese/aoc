/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 6 Part 1
 * id of the light in the middle of a tangled square grid
 *
 * Build:	gcc -O3 -march=native -o part1 Part1.c
 * Run:		./part1 [path]		default input.txt
 *
 * A light with two wires is a corner. From the corner (0, 0) the distance to
 * (x, y) is x + y, from the corner (n - 1, 0) it is (n - 1 - x) + y. Two
 * breadth first searches from two corners of one side give both numbers, and
 * the middle is the only light that is n - 1 away from both.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ID (1 << 16)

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

	for (int i = 0; i < MAX_ID; i++)
	{
		if (degree[i] && dist_a[i] == n - 1 && dist_b[i] == n - 1)
		{
			printf("Part 1: %d\n", i);
			return 0;
		}
	}
	fputs("no middle\n", stderr);
	return 1;
}
