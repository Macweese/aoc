/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 5 Part 1
 * sum of every value reachable with at most three button presses
 *
 * Build:	gcc -O3 -march=native -o part1 Part1.c
 * Run:		./part1 [path]		default input.txt
 *
 * Three rounds from {0}. A round presses every button on every value found so
 * far; the set stays small (9 buttons: at most 1 + 9 + 81 + 729 values), so a
 * flat array with a linear duplicate check is enough.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_BUTTONS 64
#define MAX_VALUES (1 << 16)

typedef unsigned long long u64;

enum kind { APPEND, MUL, DIV, REPLACE, OCT, BKSP };

struct button
{
	enum kind kind;
	u64 a;
	char from[8];
	char to[8];
};

static struct button buttons[MAX_BUTTONS];
static int button_count;
static u64 values[MAX_VALUES];
static int value_count;

static u64 press(const struct button *const b, const u64 v)
{
	char text[64], out[128];
	switch (b->kind)
	{
		case APPEND:
		{
			u64 shift = 10;
			for (u64 a = b->a; a >= 10; a /= 10)
			{
				shift *= 10;
			}
			return v * shift + b->a;
		}
		case MUL:
			return v * b->a;
		case DIV:
			return v / b->a;
		case BKSP:
			return v / 10;
		case OCT:
			sprintf(text, "%llo", v);
			return strtoull(text, NULL, 10);
		default:
		{
			/* every instance of from becomes to, left to right */
			const size_t n = strlen(b->from);
			size_t o = 0;
			sprintf(text, "%llu", v);
			for (const char *p = text; *p;)
			{
				if (strncmp(p, b->from, n) == 0)
				{
					o += (size_t) sprintf(out + o, "%s", b->to);
					p += n;
				}
				else
				{
					out[o++] = *p++;
				}
			}
			out[o] = 0;
			return strtoull(out, NULL, 10);
		}
	}
}

static int known(const u64 v)
{
	for (int i = 0; i < value_count; i++)
	{
		if (values[i] == v)
		{
			return 1;
		}
	}
	return 0;
}

/* [9] [*9] [/2] [1->9] [oct] [bksp] */
static void parse(char *line)
{
	for (char *p = strchr(line, '['); p && button_count < MAX_BUTTONS; p = strchr(p + 1, '['))
	{
		struct button *const b = &buttons[button_count++];
		char *const end = strchr(p, ']');
		if (!end)
		{
			button_count--;
			break;
		}
		*end = 0;
		p++;
		if (strcmp(p, "oct") == 0)
		{
			b->kind = OCT;
		}
		else if (strcmp(p, "bksp") == 0)
		{
			b->kind = BKSP;
		}
		else if (*p == '*')
		{
			b->kind = MUL;
			b->a = strtoull(p + 1, NULL, 10);
		}
		else if (*p == '/')
		{
			b->kind = DIV;
			b->a = strtoull(p + 1, NULL, 10);
		}
		else if (strstr(p, "->"))
		{
			b->kind = REPLACE;
			sscanf(p, "%7[0-9]->%7[0-9]", b->from, b->to);
		}
		else
		{
			b->kind = APPEND;
			b->a = strtoull(p, NULL, 10);
		}
		p = end;
	}
}

int main(const int argc, char **argv)
{
	static char line[1 << 16];
	FILE *f = fopen(argc > 1 ? argv[1] : "input.txt", "rb");
	if (!f || !fgets(line, sizeof line, f))
	{
		fputs("no input\n", stderr);
		return 1;
	}
	fclose(f);
	parse(line);

	values[value_count++] = 0;
	for (int round = 0, first = 0; round < 3; round++)
	{
		/* only the values of the last round are new */
		const int last = value_count;
		for (int i = first; i < last; i++)
		{
			for (int k = 0; k < button_count; k++)
			{
				const u64 v = press(&buttons[k], values[i]);
				if (!known(v) && value_count < MAX_VALUES)
				{
					values[value_count++] = v;
				}
			}
		}
		first = last;
	}

	u64 sum = 0;
	for (int i = 0; i < value_count; i++)
	{
		sum += values[i];
	}
	printf("Part 1: %llu\n", sum);
	return 0;
}
