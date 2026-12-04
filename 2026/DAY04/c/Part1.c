/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 4 Part 1
 * shortest instruction length per barcode, summed
 *
 * Build:	gcc -O3 -march=native -o part1 Part1.c
 * Run:		./part1 [path]		default input.txt
 *
 * A length p works when no two known colours sit p, 2p, 3p, ... apart and differ,
 * so every position class (i mod p) keeps at most one colour. Try p = 1, 2, ...
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LINE 4096

/* 1 when every class i mod p holds at most one known colour */
static int fits(const char *s, const int n, const int p)
{
	for (int r = 0; r < p; r++)
	{
		char seen = '?';
		for (int i = r; i < n; i += p)
		{
			if (s[i] == '?')
			{
				continue;
			}
			if (seen != '?' && seen != s[i])
			{
				return 0;
			}
			seen = s[i];
		}
	}
	return 1;
}

static int shortest(const char *s, const int n)
{
	for (int p = 1; p < n; p++)
	{
		if (fits(s, n, p))
		{
			return p;
		}
	}
	return n;
}

int main(const int argc, char **argv)
{
	FILE *f = fopen(argc > 1 ? argv[1] : "input.txt", "rb");
	if (!f)
	{
		fputs("no input\n", stderr);
		return 1;
	}
	static char line[MAX_LINE];
	long long sum = 0;
	while (fgets(line, sizeof(line), f))
	{
		const int n = (int) strcspn(line, "\r\n");
		if (n > 0)
		{
			sum += shortest(line, n);
		}
	}
	fclose(f);
	printf("Part 1: %lld\n", sum);
	return 0;
}
