/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 11 Part 1
 * location that the logistics software gives for item 2026
 *
 * Build:	gcc -O3 -march=native -o part1 Part1.c
 * Run:		./part1 [path]		default input.txt
 *
 * The program has no jumps: every line is read once and applied to the
 * accumulator when its condition holds.
 */
#include <stdio.h>

#define ITEM 2026

typedef long long i64;

int main(const int argc, char **argv)
{
	FILE *const file = fopen(argc > 1 ? argv[1] : "input.txt", "r");
	if (file == NULL)
	{
		fprintf(stderr, "no input\n");
		return 1;
	}
	i64 acc = ITEM;
	char line[128];
	while (fgets(line, sizeof(line), file))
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
		if (sign == 0 || (sign == '<' ? acc < y : acc > y))
		{
			acc = add ? acc + x : x - acc;
		}
	}
	fclose(file);
	printf("Part 1: %lld\n", acc);
	return 0;
}
