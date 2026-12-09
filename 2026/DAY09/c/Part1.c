/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 9 Part 1
 * print time of the board with every trace that the rules give
 *
 * Build:	gcc -O3 -march=native -o part1 Part1.c
 * Run:		./part1 [path]		default input.txt
 *
 * A tile has four possible links and a trace uses two of them. A link is on,
 * off or not known: a known trace sets all four, an obstruction and the edge
 * of the board set theirs to off. Then two rules run until nothing changes: a
 * tile with two links on has the others off, a tile with two links off has
 * the others on. A tile with four known links is a known trace.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX 256
#define W (MAX + 2)

typedef unsigned char u8;
typedef unsigned long long u64;

enum { UP = 1, RIGHT = 2, DOWN = 4, LEFT = 8 };

/* by direction: the step to the next tile, the same link seen from there */
static const int step[9] = {0, -W, 1, 0, W, 0, 0, 0, -1};
static const u8 back[9] = {0, DOWN, LEFT, 0, UP, 0, 0, 0, RIGHT};
/* by the two directions of a trace: its base print time (| - F 7 L J) */
static const int base[16] = {[UP | DOWN] = 2, [LEFT | RIGHT] = 3, [DOWN | RIGHT] = 5, [DOWN | LEFT] = 7,
							 [UP | RIGHT] = 11, [UP | LEFT] = 13};

static char text[MAX + 4];
/* a border of obstructions is around the board */
static u8 wall[W * W];
/* the directions of a tile with a link, and with no link */
static u8 on[W * W], off[W * W];
/* a link is set one time on and one time off at most, and each time for two tiles */
static int stack[8 * W * W], top;

/* the link of a tile in one direction is there (state 1) or not (state 0) */
static void set(const int tile, const int dir, const int state)
{
	u8 *const links = state ? on : off;
	const int next = tile + step[dir];
	if (links[tile] & dir)
	{
		return;
	}
	links[tile] |= (u8) dir;
	links[next] |= back[dir];
	stack[top++] = tile;
	stack[top++] = next;
}

/* two links: no other one. Two directions with no link: the other two have one */
static void settle(const int tile)
{
	if (wall[tile])
	{
		return;
	}
	const int with = __builtin_popcount(on[tile]), without = __builtin_popcount(off[tile]);
	if (with + without == 4 || (with != 2 && without != 2))
	{
		return;
	}
	for (int dir = UP; dir <= LEFT; dir <<= 1)
	{
		if (!((on[tile] | off[tile]) & dir))
		{
			set(tile, dir, without == 2);
		}
	}
}

int main(const int argc, char **argv)
{
	FILE *const file = fopen(argc > 1 ? argv[1] : "input.txt", "r");
	if (file == NULL)
	{
		fprintf(stderr, "no input\n");
		return 1;
	}
	memset(wall, 1, sizeof(wall));
	int height = 0, width = 0;
	static char board[MAX][MAX];
	while (height < MAX && fgets(text, sizeof(text), file))
	{
		const int length = (int) strcspn(text, "\r\n");
		if (length == 0)
		{
			continue;
		}
		width = length < MAX ? length : MAX;
		memcpy(board[height], text, (size_t) width);
		for (int x = 0; x < width; x++)
		{
			wall[(height + 1) * W + x + 1] = text[x] == '#';
		}
		height++;
	}
	fclose(file);
	for (int y = 1; y <= height; y++)
	{
		for (int x = 1; x <= width; x++)
		{
			const int tile = y * W + x;
			int shape = 0;
			switch (board[y - 1][x - 1])
			{
				case '|': shape = UP | DOWN; break;
				case '-': shape = LEFT | RIGHT; break;
				case 'F': shape = DOWN | RIGHT; break;
				case '7': shape = DOWN | LEFT; break;
				case 'L': shape = UP | RIGHT; break;
				case 'J': shape = UP | LEFT; break;
				default: break;
			}
			for (int dir = UP; dir <= LEFT; dir <<= 1)
			{
				if (wall[tile])
				{
					continue;
				}
				if (wall[tile + step[dir]])
				{
					off[tile] |= (u8) dir;
				}
				else if (shape)
				{
					set(tile, dir, (shape & dir) != 0);
				}
			}
		}
	}
	for (int y = 1; y <= height; y++)
	{
		for (int x = 1; x <= width; x++)
		{
			stack[top++] = y * W + x;
			while (top)
			{
				settle(stack[--top]);
			}
		}
	}
	u64 total = 0;
	for (int y = 1; y <= height; y++)
	{
		for (int x = 1; x <= width; x++)
		{
			const int tile = y * W + x;
			if (!wall[tile] && (on[tile] | off[tile]) == 15)
			{
				total += (u64) base[on[tile]] * (u64) (y + 1000 * (x - 1));
			}
		}
	}
	printf("Part 1: %llu\n", total);
	return 0;
}
