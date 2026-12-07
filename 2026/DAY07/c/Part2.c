/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 7 Part 2
 * coordinates of the X, a name that only all rules together give
 *
 * Build:	gcc -O3 -march=native -o part2 Part2.c
 * Run:		./part2 [path]		default input.txt
 *
 * No rule gives the X when the others are followed one at a time: some names
 * are only fixed by two or more rules together. Every rule is a linear
 * equation (N = p, Y - X = d, 2 Z - X - Y = 0) and x and y have the same left
 * sides. Take the rules one at a time: replace every name that has a row with
 * that row, then the rule becomes the row of one of its names. At the end the
 * same replacement on the X alone leaves a constant. Exact fractions.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_RULES 4096
#define MAX_NAMES (3 * MAX_RULES)
#define MAX_TERMS 64
#define TABLE (1 << 15)
#define NAME 16

typedef long long i64;
typedef __int128 i128;

struct frac
{
	i64 n, d;
};

/* row[0] is the name of the row, with coefficient 1: sum of coef * name = (x, y) */
struct row
{
	int count;
	int name[MAX_TERMS];
	struct frac coef[MAX_TERMS];
	struct frac x, y;
};

static char names[MAX_NAMES][NAME];
static int table[TABLE];
static int row_of[MAX_NAMES];
static struct row rows[MAX_RULES];
static int name_count, row_count;

static i128 gcd(i128 a, i128 b)
{
	a = a < 0 ? -a : a;
	b = b < 0 ? -b : b;
	while (b)
	{
		const i128 t = a % b;
		a = b;
		b = t;
	}
	return a;
}

static struct frac make(i128 n, i128 d)
{
	const i128 g = gcd(n, d);
	if (g > 1)
	{
		n /= g;
		d /= g;
	}
	if (d < 0)
	{
		n = -n;
		d = -d;
	}
	return (struct frac) {(i64) n, (i64) d};
}

static struct frac mul(const struct frac a, const struct frac b)
{
	return make((i128) a.n * b.n, (i128) a.d * b.d);
}

static struct frac sub(const struct frac a, const struct frac b)
{
	return make((i128) a.n * b.d - (i128) b.n * a.d, (i128) a.d * b.d);
}

static struct frac inv(const struct frac a)
{
	return make(a.d, a.n);
}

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
			row_of[name_count] = -1;
			table[i] = ++name_count;
			return name_count - 1;
		}
		if (!strcmp(names[table[i] - 1], name))
		{
			return table[i] - 1;
		}
	}
}

/* w += c * name */
static void add(struct row *const w, const int name, const struct frac c)
{
	for (int i = 0; i < w->count; i++)
	{
		if (w->name[i] == name)
		{
			w->coef[i] = sub(w->coef[i], sub((struct frac) {0, 1}, c));
			if (!w->coef[i].n)
			{
				w->count--;
				w->name[i] = w->name[w->count];
				w->coef[i] = w->coef[w->count];
			}
			return;
		}
	}
	if (w->count < MAX_TERMS)
	{
		w->name[w->count] = name;
		w->coef[w->count] = c;
		w->count++;
	}
}

/* replace every name that has a row until no such name is left */
static void reduce(struct row *const w)
{
	for (int i = 0; i < w->count;)
	{
		const int at = row_of[w->name[i]];
		if (at < 0)
		{
			i++;
			continue;
		}
		const struct row *const r = &rows[at];
		const struct frac c = w->coef[i];
		w->count--;
		w->name[i] = w->name[w->count];
		w->coef[i] = w->coef[w->count];
		for (int k = 1; k < r->count; k++)
		{
			add(w, r->name[k], sub((struct frac) {0, 1}, mul(c, r->coef[k])));
		}
		w->x = sub(w->x, mul(c, r->x));
		w->y = sub(w->y, mul(c, r->y));
		i = 0;
	}
}

static void rule(struct row *const w)
{
	reduce(w);
	if (!w->count || row_count == MAX_RULES)
	{
		return;
	}
	const struct frac scale = inv(w->coef[0]);
	for (int i = 0; i < w->count; i++)
	{
		w->coef[i] = mul(w->coef[i], scale);
	}
	w->x = mul(w->x, scale);
	w->y = mul(w->y, scale);
	row_of[w->name[0]] = row_count;
	rows[row_count++] = *w;
}

int main(const int argc, char **argv)
{
	FILE *f = fopen(argc > 1 ? argv[1] : "input.txt", "rb");
	if (!f)
	{
		fputs("no input\n", stderr);
		return 1;
	}
	static struct row w;
	const struct frac zero = {0, 1}, one = {1, 1}, two = {2, 1}, minus = {-1, 1};
	char line[256];
	while (fgets(line, sizeof line, f))
	{
		char a[NAME], b[NAME], c[NAME];
		long dx, dy;
		w.x = zero;
		w.y = zero;
		if (sscanf(line, "%15s is at %ld,%ld", a, &dx, &dy) == 3)
		{
			w.count = 1;
			w.name[0] = id_of(a);
			w.coef[0] = one;
			w.x = (struct frac) {dx, 1};
			w.y = (struct frac) {dy, 1};
		}
		else if (sscanf(line, "%15s is between %15s and %15s", a, b, c) == 3)
		{
			w.count = 0;
			add(&w, id_of(a), two);
			add(&w, id_of(b), minus);
			add(&w, id_of(c), minus);
		}
		else if (sscanf(line, "%15s is %ld,%ld from %15s", a, &dx, &dy, b) == 4)
		{
			w.count = 0;
			add(&w, id_of(a), one);
			add(&w, id_of(b), minus);
			w.x = (struct frac) {dx, 1};
			w.y = (struct frac) {dy, 1};
		}
		else
		{
			continue;
		}
		rule(&w);
	}
	fclose(f);

	/* the X alone: what is left is its place */
	w.count = 1;
	w.name[0] = id_of("X");
	w.coef[0] = one;
	w.x = zero;
	w.y = zero;
	reduce(&w);
	if (w.count || w.x.d != 1 || w.y.d != 1)
	{
		fputs("the X is not fixed to whole coordinates\n", stderr);
		return 1;
	}
	printf("Part 2: %lld,%lld\n", -w.x.n, -w.y.n);
	return 0;
}
