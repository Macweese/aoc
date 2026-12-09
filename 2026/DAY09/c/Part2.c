/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 9 Part 2
 * print time of the board when all traces are one closed loop
 *
 * Build:	gcc -O3 -march=native -o part2 Part2.c
 * Run:		./part2 [path]		default input.txt
 *
 * The two rules of Part 1 (two links on: the others are off, two links off:
 * the others are on) and one more: the traces are one loop, so a link that
 * closes a shorter loop is off. Every tile knows the other end of the path it
 * is the end of. A new link joins two paths, and when the two ends of the new
 * path are neighbours the link between them is off, as long as the path is
 * not all of the board. My input needs no guess: the rules alone fix every
 * tile.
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
/* the other end of the path that a tile is an end of */
static int other[W * W];
static int tiles, joined;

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
	if (state)
	{
		const int a = other[tile], b = other[next];
		other[a] = b;
		other[b] = a;
		joined++;
		/* the two ends of a path that is not the whole loop: no link between them */
		const int gap = b - a;
		const int across = gap == 1 ? RIGHT : gap == -1 ? LEFT : gap == W ? DOWN : gap == -W ? UP : 0;
		if (joined < tiles - 1 && across && !((on[a] | off[a]) & across))
		{
			set(a, across, 0);
		}
	}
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
	for (int tile = 0; tile < W * W; tile++)
	{
		other[tile] = tile;
		tiles += !wall[tile];
	}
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
	int open = 0;
	for (int y = 1; y <= height; y++)
	{
		for (int x = 1; x <= width; x++)
		{
			const int tile = y * W + x;
			if (!wall[tile] && (on[tile] | off[tile]) == 15)
			{
				total += (u64) base[on[tile]] * (u64) (y + 1000 * (x - 1));
			}
			else
			{
				open += !wall[tile];
			}
		}
	}
	if (open)
	{
		fprintf(stderr, "%d tiles need a guess\n", open);
		return 1;
	}
	printf("Part 2: %llu\n", total);
	return 0;
}
