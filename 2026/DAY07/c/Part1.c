/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 7 Part 1
 * coordinates of the SHOVEL from a list of relative location rules
 *
 * Build:	gcc -O3 -march=native -o part1 Part1.c
 * Run:		./part1 [path]		default input.txt
 *
 * Follow the instructions as the text says: a rule with one unknown name gives
 * that name, in both directions (Y from X, X from Y, an end of a middle from
 * the middle and the other end). Pass over the rules until the SHOVEL is known.
 * A middle can be a half, so the coordinates are doubles: halves are exact.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_RULES 4096
#define MAX_NAMES (3 * MAX_RULES)
#define TABLE (1 << 15)
#define NAME 16

enum kind { AT, OFFSET, BETWEEN };

struct rule
{
	enum kind kind;
	int a, b, c;
	double dx, dy;
};

static struct rule rules[MAX_RULES];
static char names[MAX_NAMES][NAME];
static int table[TABLE];
static double x[MAX_NAMES], y[MAX_NAMES];
static char known[MAX_NAMES];
static int name_count;

static int id_of(const char *name)
{
	unsigned h = 2166136261u;
	for (const char *p = name; *p; p++)
	{
		h = (h ^ (unsigned char) *p) * 16777619u;
	}
	for (unsigned i = h & (TABLE - 1);; i = (i + 1) & (TABLE - 1))
	{
		if (!table[i])
		{
			memcpy(names[name_count], name, strlen(name) + 1);
			table[i] = ++name_count;
			return name_count - 1;
		}
		if (!strcmp(names[table[i] - 1], name))
		{
			return table[i] - 1;
		}
	}
}

static void set(const int name, const double px, const double py, int *const changed)
{
	x[name] = px;
	y[name] = py;
	known[name] = 1;
	*changed = 1;
}

int main(const int argc, char **argv)
{
	FILE *f = fopen(argc > 1 ? argv[1] : "input.txt", "rb");
	if (!f)
	{
		fputs("no input\n", stderr);
		return 1;
	}
	int count = 0;
	char line[256];
	while (count < MAX_RULES && fgets(line, sizeof line, f))
	{
		char a[NAME], b[NAME], c[NAME];
		struct rule *const r = &rules[count];
		if (sscanf(line, "%15s is at %lf,%lf", a, &r->dx, &r->dy) == 3)
		{
			r->kind = AT;
			r->a = id_of(a);
		}
		else if (sscanf(line, "%15s is between %15s and %15s", a, b, c) == 3)
		{
			r->kind = BETWEEN;
			r->a = id_of(a);
			r->b = id_of(b);
			r->c = id_of(c);
		}
		else if (sscanf(line, "%15s is %lf,%lf from %15s", a, &r->dx, &r->dy, b) == 4)
		{
			r->kind = OFFSET;
			r->a = id_of(a);
			r->b = id_of(b);
		}
		else
		{
			continue;
		}
		count++;
	}
	fclose(f);

	const int shovel = id_of("SHOVEL");
	for (int changed = 1; changed && !known[shovel];)
	{
		changed = 0;
		for (int i = 0; i < count; i++)
		{
			const struct rule *const r = &rules[i];
			const int a = r->a, b = r->b, c = r->c;
			if (r->kind == AT)
			{
				if (!known[a])
				{
					set(a, r->dx, r->dy, &changed);
				}
			}
			else if (r->kind == OFFSET)
			{
				if (known[b] && !known[a])
				{
					set(a, x[b] + r->dx, y[b] + r->dy, &changed);
				}
				else if (known[a] && !known[b])
				{
					set(b, x[a] - r->dx, y[a] - r->dy, &changed);
				}
			}
			else if (known[b] && known[c] && !known[a])
			{
				set(a, (x[b] + x[c]) / 2, (y[b] + y[c]) / 2, &changed);
			}
			else if (known[a] && known[b] && !known[c])
			{
				set(c, 2 * x[a] - x[b], 2 * y[a] - y[b], &changed);
			}
			else if (known[a] && known[c] && !known[b])
			{
				set(b, 2 * x[a] - x[c], 2 * y[a] - y[c], &changed);
			}
		}
	}
	printf("Part 1: %.0f,%.0f\n", x[shovel], y[shovel]);
	return 0;
}
