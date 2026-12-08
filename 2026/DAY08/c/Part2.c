/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 8 Part 2
 * password: the same letters, 100000000000000 letters further into the string
 *
 * Build:	gcc -O3 -march=native -o part2 Part2.c -lm
 * Run:		./part2 [path]		default input.txt
 *
 * The string is too long to build, but every letter is a copy of an earlier
 * one. Step n appends n letters and the steps before it n (n - 1) / 2, so a
 * square root gives the step of a position, and letter k of that step (from
 * 0) is a copy of position 2n - 2 - k. A position falls to about twice its
 * square root each time: a few copies back it is a letter of the seed.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#define OFFSET 100000000000000ULL

typedef unsigned long long u64;

/* the letter at position p (from 0) of the endless string */
static char letter(const char *const seed, const u64 size, u64 p)
{
	while (p >= size)
	{
		const u64 q = p - size;
		u64 n = (u64) ((1.0 + sqrt(1.0 + 8.0 * (double) q)) / 2.0);
		/* the square root is a double: make sure of the step */
		while (n * (n - 1) / 2 > q)
		{
			n--;
		}
		while (n * (n + 1) / 2 <= q)
		{
			n++;
		}
		p = 2 * n - 2 - (q - n * (n - 1) / 2);
	}
	return seed[p];
}

int main(const int argc, char **argv)
{
	FILE *const file = fopen(argc > 1 ? argv[1] : "input.txt", "r");
	char seed[256];
	u64 start, length;
	if (file == NULL
			|| fscanf(file, " Seed: %255s Password start: %llu Password length: %llu", seed, &start, &length) != 3
			|| strlen(seed) < 2 || start == 0)
	{
		fprintf(stderr, "no input\n");
		return 1;
	}
	fclose(file);
	const u64 size = strlen(seed);
	printf("Part 2: ");
	for (u64 i = 0; i < length; i++)
	{
		putchar(letter(seed, size, OFFSET + start - 1 + i));
	}
	putchar('\n');
	return 0;
}
