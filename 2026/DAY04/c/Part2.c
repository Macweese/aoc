/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 4 Part 2
 * the whole file is one barcode, shortest instruction length
 *
 * Build:	gcc -O3 -march=native -o part2 Part2.c
 * Run:		./part2 [path]		default input.txt
 *
 * Same test as part 1 on the joined lines. A wrong length p almost always fails
 * in the first few symbols (s[i] against s[i + p]), so that cheap scan goes first
 * and the full class check only runs on the survivors.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_INPUT (1 << 20)

static char s[MAX_INPUT];
static char seen[MAX_INPUT];

/* cheap necessary test: neighbours p apart never clash */
static int no_clash(const int n, const int p)
{
	for (int i = 0; i + p < n; i++)
	{
		if (s[i] != '?' && s[i + p] != '?' && s[i] != s[i + p])
		{
			return 0;
		}
	}
	return 1;
}

/* exact test: one colour per class i mod p ('?' between two colours hides a clash) */
static int fits(const int n, const int p)
{
	memset(seen, '?', (size_t) p);
	for (int i = 0, r = 0; i < n; i++)
	{
		if (s[i] != '?')
		{
			if (seen[r] != '?' && seen[r] != s[i])
			{
				return 0;
			}
			seen[r] = s[i];
		}
		if (++r == p)
		{
			r = 0;
		}
	}
	return 1;
}

int main(const int argc, char **argv)
{
	FILE *f = fopen(argc > 1 ? argv[1] : "input.txt", "rb");
	if (!f)
	{
		fputs("no input\n", stderr);
		return 1;
	}
	int n = 0;
	for (int c; (c = fgetc(f)) != EOF && n < MAX_INPUT;)
	{
		if (c != '\n' && c != '\r')
		{
			s[n++] = (char) c;
		}
	}
	fclose(f);

	int p = 1;
	while (p < n && !(no_clash(n, p) && fits(n, p)))
	{
		p++;
	}
	printf("Part 2: %d\n", p);
	return 0;
}
