/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 11 Part 2
 * number of location IDs for which the logistics software gives item 2026
 *
 * Build:	gcc -O3 -march=native -o part2 Part2.c
 * Run:		./part2 [path]		default input.txt
 *
 * To go back from 2026 gives too many ranges of IDs. Forward is small: count,
 * for every value of the accumulator, how many of all the integers are at
 * that value. At the start the count is 1 everywhere. An instruction cuts the
 * line of values at its condition, moves one side (a shift or a mirror) and
 * adds it on top of the other side, so the count stays a step function with a
 * few steps. The answer is the count at 2026 after the last instruction.
 *
 * The step function is a base (the count far below) and a sorted list of
 * steps: the count at a value is the base plus the changes of all steps at or
 * below it.
 */
#include <stdio.h>
#include <stdlib.h>

#define ITEM 2026
#define MAX 8192

typedef long long i64;

typedef struct
{
	i64 at, change;
} Step;

static Step steps[MAX], low[MAX], high[MAX];

static int order(const void *const a, const void *const b)
{
	const i64 x = ((const Step *) a)->at, y = ((const Step *) b)->at;
	return (x > y) - (x < y);
}

int main(const int argc, char **argv)
{
	FILE *const file = fopen(argc > 1 ? argv[1] : "input.txt", "r");
	if (file == NULL)
	{
		fprintf(stderr, "no input\n");
		return 1;
	}
	i64 base = 1;
	int size = 0;
	char line[128];
	while (size + 2 < MAX && fgets(line, sizeof(line), file))
	{
		i64 x, y = 0;
		char sign = 0;
		int add = 1;
		if (sscanf(line, "acc = acc + %lld if acc %c %lld", &x, &sign, &y) < 1)
		{
			add = 0;
			if (sscanf(line, "acc = %lld - acc if acc %c %lld", &x, &sign, &y) < 1)
			{
				continue;
			}
		}
		/* the values below the cut and the values from the cut up; with no condition all are below */
		i64 low_base = base, high_base = 0;
		int lows = 0, highs = 0, i = 0;
		if (sign == 0)
		{
			for (; i < size; i++)
			{
				low[lows++] = steps[i];
			}
		}
		else
		{
			const i64 cut = sign == '<' ? y : y + 1;
			i64 count = base;
			for (; i < size && steps[i].at < cut; i++)
			{
				count += steps[i].change;
				low[lows++] = steps[i];
			}
			low[lows++] = (Step) {cut, -count};
			if (i < size && steps[i].at == cut)
			{
				count += steps[i++].change;
			}
			high[highs++] = (Step) {cut, count};
			for (; i < size; i++)
			{
				high[highs++] = steps[i];
			}
		}
		/* the side where the condition holds moves */
		Step *const side = sign == '>' ? high : low;
		const int sides = sign == '>' ? highs : lows;
		i64 *const side_base = sign == '>' ? &high_base : &low_base;
		for (i = 0; i < sides; i++)
		{
			if (add)
			{
				side[i].at += x;
			}
			else
			{
				/* a mirror: what was far above is now far below, a step up is a step down */
				*side_base += side[i].change;
				side[i] = (Step) {x - side[i].at + 1, -side[i].change};
			}
		}
		/* the two sides on top of each other */
		for (i = 0; i < highs; i++)
		{
			low[lows++] = high[i];
		}
		qsort(low, (size_t) lows, sizeof(Step), order);
		base = low_base + high_base;
		size = 0;
		for (i = 0; i < lows; i++)
		{
			if (size && steps[size - 1].at == low[i].at)
			{
				steps[size - 1].change += low[i].change;
			}
			else
			{
				size -= size && steps[size - 1].change == 0;
				steps[size++] = low[i];
			}
		}
	}
	fclose(file);
	i64 count = base;
	for (int i = 0; i < size && steps[i].at <= ITEM; i++)
	{
		count += steps[i].change;
	}
	printf("Part 2: %lld\n", count);
	return 0;
}
