/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 8 Part 1
 * password: letters of the long string that the seed grows into
 *
 * Build:	gcc -O3 -march=native -o part1 Part1.c
 * Run:		./part1 [path]		default input.txt
 *
 * The string only grows at its end and a step only reads letters that are
 * already there, so it is built in place: step n appends the n letters that
 * start at letter n, the last one first. The steps stop when the last letter
 * of the password is there.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(const int argc, char **argv)
{
	FILE *const file = fopen(argc > 1 ? argv[1] : "input.txt", "r");
	char seed[256];
	unsigned long long start, length;
	if (file == NULL
			|| fscanf(file, " Seed: %255s Password start: %llu Password length: %llu", seed, &start, &length) != 3
			|| strlen(seed) < 2 || start == 0)
	{
		fprintf(stderr, "no input\n");
		return 1;
	}
	fclose(file);
	const size_t end = (size_t) (start - 1 + length);
	size_t size = strlen(seed);
	char *const text = malloc((end > size ? end : size) + 1);
	memcpy(text, seed, size);
	for (size_t n = 1; size < end; n++)
	{
		/* the letters n .. 2n - 1 (counted from 1), backwards */
		for (size_t i = 0; i < n && size < end; i++)
		{
			text[size++] = text[2 * n - 2 - i];
		}
	}
	printf("Part 1: %.*s\n", (int) length, text + start - 1);
	free(text);
	return 0;
}
