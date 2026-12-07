/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 7 Part 1
 * coordinates of the SHOVEL from the rules between the names
 *
 * Build:	gcc -O3 -march=native -fno-plt -o part1 Part1.c
 *				AVX2+BMI2+FMA / scalar chosen at compile time (-DBENCH for timing)
 * Run:		./part1 path		argument that opens as a file is a PATH
 *			./part1 "<raw>"		any other argument is DATA
 *			./part1				input.txt, ../input.txt, ../../input.txt, 2026/DAY07/input.txt
 *
 * Intuition
 * A rule is a linear equation between the places of names: N = (x, y), N - M = (dx, dy) and
 * 2 N - A - B = 0. One rule at a time fixes 344 of the 891 names, and the
 * SHOVEL is one of them, but the order of that chain is not known before the text is read.
 * Every name is kept as a * top + (x, y), with top the name at the top of its tree: a
 * union-find with a linear map on every edge. A rule is read with the forms of its names. With
 * one free top left it gives that top a place, with two it puts one top under the other, with
 * three it waits until other rules have joined two of its tops. The answer is the form of the
 * target when its top is the ground. There is no matrix and no row that grows.
 *
 * Input structure (specific to my input)
 *   22,114 B, 797 lines: 127 places ("is at"), 334 steps ("is dx,dy from"), 336 middles
 *   891 names of 1 to 6 letters, a name is in 1, 2 or 3 rules (52, 766 and 73 names)
 *   numbers: 20446 at most for a place, 420 for a step, a step has a sign on both numbers
 *   one rule at a time fixes 344 names (the SHOVEL is one, the X is not), all rules together 626
 *   792 times a top moves, and every division is by 1, -1 or a power of two
 *   my checkout has the text with CR LF (22,910 B): both forms take the fast path
 *
 *  1.	Lines. 64 bytes per step give two masks: the ends of names and numbers (space, ',',
 *		LF) and the line feeds. The starts of the lines are the bits of the second (tzcnt,
 *		blsr, 4 writes with no condition). The byte behind " is " is the kind of a line: a
 *		table of 256 bytes gives its list, the four counts are in one register. After this the
 *		lines of one kind are together and no jump depends on the kind of a line.
 *
 *  2.	Fields. The ends of a line are the low bits of a 64 bit window of the mask: the comma
 *		is the third or the fourth bit, the last name ends at the sixth (blsr, tzcnt, no
 *		search). The fixed words " is ", " is at ", "between ", " and " and " from " are 4 and
 *		8 byte compares, and every difference is or-ed into one word that is tested one time.
 *		CR in front of LF is taken from the last field of its line, line by line.
 *
 *  3.	Names. A name of 8 letters or less is 8 bytes cut at its length (bzhi). One multiply
 *		and one shift send the 891 names of my input to 891 different places of 2^15: the
 *		multiplier comes from a search (700,416 tries). No probe: the key at the place is
 *		compared, and a different key restarts in the generic path. A name is known by the
 *		number of its first place in the text.
 *
 *  4.	Numbers. The two numbers of a line are 16 bytes in one register: the 8 bytes in front
 *		of each end, with the bytes in front of the number set to 0. vpmaddubsw, vpmaddwd,
 *		vpackusdw and vpmaddwd make {0, x, y, 0}, one vcvtdq2pd makes doubles. The two signs
 *		of a step are a xor with one of four constants.
 *
 *  5.	Form. {a, x, y, 0} is one ymm register. Two steps up the tree are one vfmadd and no
 *		jump: a top is one step above itself with the form {1, 0, 0, 0}. A name that is deeper
 *		is rare: a loop, and the name goes under its top.
 *
 *  6.	Rule. ka * ra + kb * rb + kc * rc = right, with the tops ra, rb, rc in one 64 bit
 *		word. pext gives the set of the tops that are not the ground. Three tables of 8 bytes
 *		give the top that moves, the top or the ground above it and the two factors. A rule
 *		that does nothing writes to the ground with a division by 1: no jump, and no name
 *		reads the form of the ground with a factor that is not 0. One vdivpd divides the
 *		right side and the factor.
 *
 *  7.	Exact. All values are sums of powers of two with few bits. The flags of MXCSR are
 *		cleared at the start: a sum, a product or a division that does not fit a double sets
 *		a flag, and no flag at the end is the proof that every value is exact. With a flag
 *		the text goes to the generic path.
 *
 *  8.	Memory order. A rule reads tops that the rule in front of it can change, so the rules
 *		are one chain through memory, and a store with an address that is not known stops the
 *		loads behind it. The address of the store of a rule comes from its tops alone: the
 *		factors and the division come behind and are not in the chain. Names and numbers are
 *		a pass of their own with no such store.
 *
 *  9.	Rules that wait. 197 of the 336 middles have three free tops when they come. They go
 *		again in passes. A rule is the same as it was when its three tops are still tops:
 *		three loads say so, and only a rule with a new top runs again. The
 *		SHOVEL has its place after two passes, and the passes stop there.
 *
 * 10.	Measured and rejected:
 *		elimination with sparse rows in the field of 2^61 - 1 for all rules (the generic path
 *		as the only engine, in an earlier form of this file): 118,220 tsc for Part 2
 *		1 / k from the bits of the exponent, the set of tops from compares of the factors and
 *		the choice of the tops with masks: 126,280 tsc; vdivpd, pext and the tables: 97,350
 *		names counted in the order of their first places (the address of three stores comes
 *		from the count): 38,900 tsc for steps and middles in pass 3, against 32,920
 *		every waiting rule in full in every pass: 20,400 tsc for the passes, against 12,770
 *		all tables in one block for one base register: 85,430 against 85,210 tsc, the same
 *		the top that moves from tzcnt on the word of the tops in place of masks: 89,460
 *		against 85,590 tsc
 *
 * 11.	Process floor: static aligned .bss storage, single short-terminated read(), write() out.
 *		The table of the names is cleared in every call: solve() is re-entrant for BENCH
 *
 * Measured on i7-7700K @ 4.20 GHz, Kaby Lake, GCC 16, steady state, i/o excluded:
 *   clear of the name table    :  3,100 tsc  (stages are lfence fenced, they overlap otherwise)
 *   masks and line starts      :  5,900 tsc
 *   lines by kind              :  6,290 tsc
 *   names and numbers          : 37,700 tsc  (places 4,790, steps 18,770, middles 14,130)
 *   rules                      : 23,500 tsc  (places and steps 9,470, middles 14,020)
 *   rules that wait            :  7,050 tsc
 *   solve(input.txt)           : 79,600 tsc  ;; 19.2 us  (CR LF: 79,210 tsc ;; 19.3 us)
 *   generic path               :             ;; 83.1 us, 4.3x
 *
 * NOTE: a name of more than 8 bytes, a number of more than 8 digits, a place with a sign, a
 *       line of another form, an empty line, two names with one hash, a value that is not
 *       exact, or a target with no place while rules wait restart in the generic path: sparse
 *       elimination in the field of 2^61 - 1 (a half is a whole number there), with the rules
 *       in the order places, steps, middles and lines of other forms skipped. A target with no
 *       place, or a place that is no whole number, prints 0,0. So does a text for which the
 *       generic path needs a row of more than 15 other names, or of more than 32 names while
 *       it is made (my input needs 7 and 10). When rules contradict each other the two paths
 *       can keep different ones
 */
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef BENCH
#if defined(_WIN32)
#include <malloc.h>
#else
#include <alloca.h>
#endif
#include <stdio.h>
#include <time.h>
#endif
#if defined(__AVX2__) || defined(__BMI__)
#include <immintrin.h>
#include <x86intrin.h>
#endif

#ifndef O_BINARY
#define O_BINARY 0
#endif

#define BUFFER_SIZE (1 << 18)
#define FRONT 64
#define TAIL 1024
#define MAX_RULES 8192
#define MAX_NAMES (3 * MAX_RULES)
#define MAX_TERMS 15
#define MAX_WORK 32

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int64_t i64;
typedef unsigned __int128 u128;

static char g_storage[FRONT + BUFFER_SIZE + TAIL] __attribute__((aligned(64)));
#define g_buf (g_storage + FRONT)

#define TARGET "SHOVEL"
static const char g_target[16] = TARGET;

/* all arithmetic is in the field of 2^61 - 1: a half is a whole number there, and a row never
 * grows. The coordinates are far below the prime, so the last value is the true one */
#define PRIME ((1ULL << 61) - 1)

static inline u64 mul(const u64 a, const u64 b)
{
	const u128 t = (u128) a * b;
	const u64 s = ((u64) t & PRIME) + (u64) (t >> 61);
	return s >= PRIME ? s - PRIME : s;
}

static inline u64 sub(const u64 a, const u64 b)
{
	return a >= b ? a - b : a + PRIME - b;
}

static inline u64 neg(const u64 a)
{
	return a ? PRIME - a : 0;
}

static inline int power_of_two(const u64 a)
{
	return !(a & (a - 1));
}

/* 1 / c. The coefficients of the rules are 1, -1 and 2: most of the time c is 1, -1 or a power
 * of two, and 2^k * 2^(61 - k) = 2^61 = 1 */
static u64 inverse(const u64 c)
{
	if (c == 1 || c == PRIME - 1)
	{
		return c;
	}
	if (power_of_two(c))
	{
		return 1ULL << (61 - __builtin_ctzll(c));
	}
	if (power_of_two(PRIME - c))
	{
		return PRIME - (1ULL << (61 - __builtin_ctzll(PRIME - c)));
	}
	u64 result = 1;
	u64 base = c;
	for (u64 e = PRIME - 2; e; e >>= 1)
	{
		result = e & 1 ? mul(result, base) : result;
		base = mul(base, base);
	}
	return result;
}

/* a row is one name written with other names: name + sum of coef * other = (x, y).
 * A name with a known place has a row with no other names */
struct row
{
	u64 x, y;
	u32 first;
	u32 count;
};

/* a rule at work: sum of coef * name = (x, y) */
struct work
{
	u64 x, y;
	u64 coef[MAX_WORK];
	u32 name[MAX_WORK];
	u32 count;
	u32 lost;
};

static struct row g_row[MAX_RULES + 2];
/* the other names of all rows, one behind the other: most rows have none or one */
static u64 g_coef[MAX_TERMS * MAX_RULES / 2 + 64];
static u16 g_other[MAX_TERMS * MAX_RULES / 2 + 64];
static u32 g_terms;
/* the row of a name, 0 when it has none. Names count from 1 */
static u16 g_pivot[MAX_NAMES + 8];
static u32 g_rows;
static u32 g_lost;

static inline u64 place(const int x, const int y)
{
	return (u64) (u32) x << 32 | (u32) y;
}

static inline void add(struct work *const w, const u32 name, const u64 c)
{
	for (u32 i = 0; i < w->count; i++)
	{
		if (w->name[i] == name)
		{
			const u64 sum = w->coef[i] + c;
			w->coef[i] = sum >= PRIME ? sum - PRIME : sum;
			if (!w->coef[i])
			{
				w->count--;
				w->name[i] = w->name[w->count];
				w->coef[i] = w->coef[w->count];
			}
			return;
		}
	}
	if (w->count == MAX_WORK)
	{
		w->lost = 1;
		return;
	}
	w->name[w->count] = name;
	w->coef[w->count] = c;
	w->count++;
}

/* every name that has a row is replaced with its row, until no such name is left. A row only
 * holds names that had no row when it was made: this ends */
static void reduce(struct work *const w)
{
	for (u32 i = 0; i < w->count;)
	{
		const u32 at = g_pivot[w->name[i]];
		if (!at)
		{
			i++;
			continue;
		}
		const struct row *const r = &g_row[at];
		const u64 c = w->coef[i];
		w->count--;
		w->name[i] = w->name[w->count];
		w->coef[i] = w->coef[w->count];
		w->x = sub(w->x, mul(c, r->x));
		w->y = sub(w->y, mul(c, r->y));
		const u64 minus = neg(c);
		for (u32 k = r->first; k < r->first + r->count; k++)
		{
			add(w, g_other[k], mul(minus, g_coef[k]));
		}
		i = 0;
	}
}

/* what is left of the rule becomes the row of one of its names: one with 1 or -1 when there
 * is one, then one with a power of two */
static void settle(struct work *const w)
{
	reduce(w);
	g_lost |= w->lost;
	if (!w->count || w->lost || g_rows == MAX_RULES)
	{
		return;
	}
	u32 best = 0;
	u32 rank = 3;
	for (u32 i = 0; i < w->count; i++)
	{
		const u64 c = w->coef[i];
		const u32 r = c == 1 || c == PRIME - 1 ? 0 : power_of_two(c) || power_of_two(PRIME - c) ? 1 : 2;
		if (r < rank)
		{
			rank = r;
			best = i;
		}
	}
	if (w->count - 1 > MAX_TERMS || g_terms + w->count > MAX_TERMS * MAX_RULES / 2)
	{
		g_lost = 1;
		return;
	}
	const u64 scale = inverse(w->coef[best]);
	struct row *const r = &g_row[++g_rows];
	r->x = mul(w->x, scale);
	r->y = mul(w->y, scale);
	r->first = g_terms;
	r->count = w->count - 1;
	for (u32 i = 0; i < w->count; i++)
	{
		if (i != best)
		{
			g_other[g_terms] = (u16) w->name[i];
			g_coef[g_terms] = mul(w->coef[i], scale);
			g_terms++;
		}
	}
	g_pivot[w->name[best]] = (u16) g_rows;
}

/* "N is at x,y" */
static inline void fix(const u32 name, const u64 x, const u64 y)
{
	if (!g_pivot[name] && g_rows < MAX_RULES)
	{
		struct row *const r = &g_row[++g_rows];
		r->x = x;
		r->y = y;
		r->first = 0;
		r->count = 0;
		g_pivot[name] = (u16) g_rows;
		return;
	}
	struct work w;
	w.x = x;
	w.y = y;
	w.count = 1;
	w.lost = 0;
	w.name[0] = name;
	w.coef[0] = 1;
	settle(&w);
}

/* "A is dx,dy from B": A - B = (dx, dy) */
static inline void offset(const u32 a, const u32 b, const u64 dx, const u64 dy)
{
	if (a == b)
	{
		return;
	}
	if (!g_pivot[a] && !g_pivot[b] && g_rows < MAX_RULES && g_terms < MAX_TERMS * MAX_RULES / 2)
	{
		struct row *const r = &g_row[++g_rows];
		r->x = dx;
		r->y = dy;
		r->first = g_terms;
		r->count = 1;
		g_other[g_terms] = (u16) b;
		g_coef[g_terms] = PRIME - 1;
		g_terms++;
		g_pivot[a] = (u16) g_rows;
		return;
	}
	struct work w;
	w.x = dx;
	w.y = dy;
	w.count = 2;
	w.lost = 0;
	w.name[0] = a;
	w.coef[0] = 1;
	w.name[1] = b;
	w.coef[1] = PRIME - 1;
	settle(&w);
}

/* "A is between B and C": 2 A - B - C = 0 */
static inline void between(const u32 a, const u32 b, const u32 c)
{
	struct work w;
	w.x = 0;
	w.y = 0;
	w.count = 1;
	w.lost = 0;
	w.name[0] = a;
	w.coef[0] = 2;
	add(&w, b, PRIME - 1);
	add(&w, c, PRIME - 1);
	settle(&w);
}

/* the place of a name: the name alone, with every row put in. 0 when names with no row are
 * left or the place is no whole number */
static u64 where(const u32 name)
{
	struct work w;
	w.x = 0;
	w.y = 0;
	w.count = 1;
	w.lost = 0;
	w.name[0] = name;
	w.coef[0] = 1;
	reduce(&w);
	if (w.count || w.lost || g_lost)
	{
		return 0;
	}
	const u64 x = neg(w.x), y = neg(w.y);
	const i64 sx = x > PRIME / 2 ? (i64) x - (i64) PRIME : (i64) x;
	const i64 sy = y > PRIME / 2 ? (i64) y - (i64) PRIME : (i64) y;
	if (sx != (int) sx || sy != (int) sy)
	{
		return 0;
	}
	return place((int) sx, (int) sy);
}

/* generic path: names and numbers of any length, lines in any form (a line that is no rule is
 * skipped). The names go through an open table, the rules of one kind are kept together */
#define GENERIC_SLOTS (1 << 16)
static u16 g_any_slot[GENERIC_SLOTS];
static u32 g_any_at[MAX_NAMES + 1], g_any_length[MAX_NAMES + 1];
static u32 g_any_names;
static u32 g_at_name[MAX_RULES];
static u64 g_at_x[MAX_RULES], g_at_y[MAX_RULES];
static u32 g_off_a[MAX_RULES], g_off_b[MAX_RULES];
static u64 g_off_x[MAX_RULES], g_off_y[MAX_RULES];
static u32 g_mid[MAX_RULES][3];
static u32 g_names_last;

/* the rules by kind: first the places, then the steps from a name, then the middles. A place
 * makes a name a constant, and most of the other rules then lose a name at once */
static void eliminate(const u32 ats, const u32 offs, const u32 mids, const u32 names)
{
	memset(g_pivot, 0, sizeof(u16) * ((names > g_names_last ? names : g_names_last) + 1));
	g_names_last = names;
	g_rows = 0;
	g_terms = 0;
	g_lost = 0;
	for (u32 i = 0; i < ats; i++)
	{
		fix(g_at_name[i], g_at_x[i], g_at_y[i]);
	}
	for (u32 i = 0; i < offs; i++)
	{
		offset(g_off_a[i], g_off_b[i], g_off_x[i], g_off_y[i]);
	}
	for (u32 i = 0; i < mids; i++)
	{
		between(g_mid[i][0], g_mid[i][1], g_mid[i][2]);
	}
}

static u32 any_name(const char *const buf, const size_t from, const size_t to, const int insert)
{
	u32 h = 2166136261u;
	for (size_t i = from; i < to; i++)
	{
		h = (h ^ (u8) buf[i]) * 16777619u;
	}
	for (u32 i = h & (GENERIC_SLOTS - 1);; i = (i + 1) & (GENERIC_SLOTS - 1))
	{
		const u32 id = g_any_slot[i];
		if (!id)
		{
			if (!insert || g_any_names == MAX_NAMES)
			{
				return 0;
			}
			g_any_at[++g_any_names] = (u32) from;
			g_any_length[g_any_names] = (u32) (to - from);
			g_any_slot[i] = (u16) g_any_names;
			return g_any_names;
		}
		if (g_any_length[id] == to - from && !memcmp(buf + g_any_at[id], buf + from, to - from))
		{
			return id;
		}
	}
}

static int word(const char *const buf, const size_t at, const size_t to, const char *const text)
{
	const size_t n = strlen(text);
	return at + n <= to && !memcmp(buf + at, text, n);
}

/* a number with or without a sign, in the field. *at moves behind it, 0 when there is none */
static int number_at(const char *const buf, size_t *const at, const size_t to, u64 *const value)
{
	size_t i = *at;
	const int minus = i < to && buf[i] == '-';
	i += i < to && (buf[i] == '-' || buf[i] == '+');
	const size_t first = i;
	u64 v = 0;
	for (; i < to && buf[i] >= '0' && buf[i] <= '9'; i++)
	{
		v = (v * 10 + (u64) (buf[i] - '0')) % PRIME;
	}
	*value = minus ? neg(v) : v;
	*at = i;
	return i > first;
}

static size_t name_end(const char *const buf, size_t at, const size_t to)
{
	while (at < to && buf[at] != ' ')
	{
		at++;
	}
	return at;
}

static u64 solve_generic(const char *const buf, const size_t len)
{
	memset(g_any_slot, 0, sizeof(g_any_slot));
	g_any_names = 0;
	u32 ats = 0, offs = 0, mids = 0;
	for (size_t start = 0; start < len;)
	{
		size_t to = start;
		while (to < len && buf[to] != '\n')
		{
			to++;
		}
		const size_t next = to + 1;
		to -= to > start && buf[to - 1] == '\r';
		const size_t a_end = name_end(buf, start, to);
		size_t at = a_end + 4;
		if (a_end > start && word(buf, a_end, to, " is "))
		{
			u64 x, y;
			if (word(buf, at, to, "at "))
			{
				at += 3;
				if (ats < MAX_RULES && number_at(buf, &at, to, &x) && word(buf, at, to, ",") && (at++, 1) &&
					number_at(buf, &at, to, &y) && at == to)
				{
					g_at_name[ats] = any_name(buf, start, a_end, 1);
					g_at_x[ats] = x;
					g_at_y[ats] = y;
					ats += g_at_name[ats] != 0;
				}
			}
			else if (word(buf, at, to, "between "))
			{
				const size_t b_end = name_end(buf, at + 8, to);
				if (mids < MAX_RULES && b_end > at + 8 && word(buf, b_end, to, " and ") && to > b_end + 5 &&
					name_end(buf, b_end + 5, to) == to)
				{
					g_mid[mids][0] = any_name(buf, start, a_end, 1);
					g_mid[mids][1] = any_name(buf, at + 8, b_end, 1);
					g_mid[mids][2] = any_name(buf, b_end + 5, to, 1);
					mids += g_mid[mids][0] && g_mid[mids][1] && g_mid[mids][2];
				}
			}
			else if (offs < MAX_RULES && number_at(buf, &at, to, &x) && word(buf, at, to, ",") && (at++, 1) &&
					 number_at(buf, &at, to, &y) && word(buf, at, to, " from ") && to > at + 6 &&
					 name_end(buf, at + 6, to) == to)
			{
				g_off_a[offs] = any_name(buf, start, a_end, 1);
				g_off_b[offs] = any_name(buf, at + 6, to, 1);
				g_off_x[offs] = x;
				g_off_y[offs] = y;
				offs += g_off_a[offs] && g_off_b[offs];
			}
		}
		start = next;
	}

	eliminate(ats, offs, mids, g_any_names);
	/* the target is looked for in the text itself: it has no place when no rule has it */
	for (u32 id = 1; id <= g_any_names; id++)
	{
		if (g_any_length[id] == sizeof(TARGET) - 1 && !memcmp(buf + g_any_at[id], g_target, sizeof(TARGET) - 1))
		{
			return where(id);
		}
	}
	return 0;
}

#if defined(__AVX2__) && defined(__BMI2__) && defined(__FMA__)
/* a name of 7 letters or less is the 8 bytes at its start, cut at its length. This multiplier
 * sends the 891 names of my input to 891 different places of 2^15: no probe, no compare loop.
 * Two names in one place restart in the generic path */
#define MULT 0xE4FBB9FCFC764B87ULL
#define HASH(key) ((u32) (((key) * MULT) >> 49))
#define MASK_WORDS ((BUFFER_SIZE + TAIL) / 64 + 16)
#define MAX_NODES (3 * MAX_RULES + 8)

static u16 g_slot[1 << 15];
static u64 g_key[MAX_NODES];
/* one bit per byte: a space, a ',' or a line feed (the end of a name or of a number) */
static u64 g_sep[MASK_WORDS] __attribute__((aligned(64)));
static u32 g_start[MAX_RULES + 16];
/* the lines by the first byte behind " is ": no rule, 'a', a sign, 'b' */
static u32 g_list[4][MAX_RULES + 16];
static const u8 g_kind[256] = {['a'] = 1, ['+'] = 2, ['-'] = 2, ['b'] = 3};
/* the names of a rule in 16 bits each, and its two numbers as {0, x, y, 0} */
static u64 g_rule[MAX_RULES + 16];
static double g_step[MAX_RULES + 16][4] __attribute__((aligned(64)));
static u32 g_todo[MAX_RULES + 16];
/* the tops of a rule that waits: it waits as long as all three are tops */
static u64 g_tops[MAX_RULES + 16];

/* a name is a * top + (x, y), with top the name at the top of its tree: {a, x, y, 0}.
 * A top is itself: {1, 0, 0, 0}. Name 0 is the ground: a name with a known place is under it
 * with a = 0. All values are sums of powers of two, and a double holds them with no error */
static double g_form[MAX_NODES][4] __attribute__((aligned(64)));
static u16 g_up[MAX_NODES];
/* the rule at work: the factors {0, ka, kb, kc, 1} of the ground, of its three tops, of no top */
static double g_k[8] __attribute__((aligned(32)));
/* by the set of tops with a factor: the top that goes under another one, that other one, and
 * the factor of the first */
static const u8 g_move[8] = {0, 1, 2, 1, 3, 1, 2, 0};
static const u8 g_under[8] = {0, 0, 0, 2, 0, 3, 3, 0};
static const u8 g_take[8] = {4, 1, 2, 1, 3, 1, 2, 4};
static const double g_same[2] = {0.0, 1.0};
static const double g_signs[4][4] __attribute__((aligned(32))) = {
			{0.0, 0.0, 0.0, 0.0}, {0.0, -0.0, 0.0, 0.0}, {0.0, 0.0, -0.0, 0.0}, {0.0, -0.0, -0.0, 0.0}
		};
/* the last n bytes of 8 */
static const u64 g_keep[16] = {
			0, 0xFF00000000000000ULL, 0xFFFF000000000000ULL, 0xFFFFFF0000000000ULL, 0xFFFFFFFF00000000ULL,
			0xFFFFFFFFFF000000ULL, 0xFFFFFFFFFFFF0000ULL, 0xFFFFFFFFFFFFFF00ULL, 0xFFFFFFFFFFFFFFFFULL
		};

static inline u64 rd64(const void *const p)
{
	u64 v;
	memcpy(&v, p, 8);
	return v;
}

static inline u32 rd32(const void *const p)
{
	u32 v;
	memcpy(&v, p, 4);
	return v;
}

/* the ends from byte at on: bit 0 is the byte at */
static inline u64 ends_from(const size_t at)
{
	return rd64((const u8 *) g_sep + (at >> 3)) >> (at & 7);
}

/* the name in the length bytes at p. Every place of a name in the text has a number, mine,
 * and a name is known by the number of its first place: the table holds that number. Every
 * store here has an address that is known at once (the place, or the hash): a store with an
 * address that comes late, from a count of the names, stops the loads behind it */
static inline __attribute__((always_inline)) u32 name_of(const char *const p, const u64 length, const u32 mine,
														 u64 *const bad)
{
	const u64 key = _bzhi_u64(rd64(p), (u32) (8 * length));
	const u32 h = HASH(key);
	const u32 seen = g_slot[h];
	const u32 first = seen ? seen : mine;
	g_slot[h] = (u16) first;
	g_key[mine] = key;
	*bad |= g_key[first] ^ key;
	return first;
}

/* two numbers of 8 digits or less, each in the length bytes in front of its end: {0, x, y, 0}.
 * The 16 digits are in one register, three multiplies make the two values */
static inline __attribute__((always_inline)) __m256d two_numbers(const char *const x_end, const u64 x_length,
																 const char *const y_end, const u64 y_length,
																 __m128i *const wrong)
{
	const __m128i raw = _mm_unpacklo_epi64(_mm_loadl_epi64((const __m128i *) (x_end - 8)),
										   _mm_loadl_epi64((const __m128i *) (y_end - 8)));
	const __m128i keep = _mm_unpacklo_epi64(_mm_loadl_epi64((const __m128i *) &g_keep[x_length & 15]),
											_mm_loadl_epi64((const __m128i *) &g_keep[y_length & 15]));
	const __m128i digit = _mm_and_si128(_mm_sub_epi8(raw, _mm_set1_epi8('0')), keep);
	*wrong = _mm_or_si128(*wrong, _mm_subs_epu8(digit, _mm_set1_epi8(9)));
	const __m128i pairs = _mm_maddubs_epi16(digit, _mm_set1_epi16(0x010A));
	const __m128i fours = _mm_madd_epi16(pairs, _mm_set1_epi32(0x00010064));
	const __m128i words = _mm_packus_epi32(fours, _mm_setzero_si128());
	const __m128i both = _mm_madd_epi16(words, _mm_set1_epi32(0x00012710));
	return _mm256_cvtepi32_pd(_mm_slli_si128(both, 4));
}

/* the form of a name with the top of its tree. Two steps up have no jump: a top is one step
 * above itself with the form {1, 0, 0, 0}. A name that is deeper goes under its top */
static inline __attribute__((always_inline)) __m256d climb(const u32 n, u32 *const top)
{
	const u32 p = g_up[n];
	u32 g = g_up[p];
	__m256d f = _mm256_fmadd_pd(_mm256_broadcast_sd(g_form[n]), _mm256_load_pd(g_form[p]),
								_mm256_blend_pd(_mm256_load_pd(g_form[n]), _mm256_setzero_pd(), 1));
	if (__builtin_expect(g_up[g] != g, 0))
	{
		do
		{
			f = _mm256_fmadd_pd(_mm256_broadcastsd_pd(_mm256_castpd256_pd128(f)), _mm256_load_pd(g_form[g]),
								_mm256_blend_pd(f, _mm256_setzero_pd(), 1));
			g = g_up[g];
		} while (g_up[g] != g);
		g_up[n] = (u16) g;
		_mm256_store_pd(g_form[n], f);
	}
	*top = g;
	return f;
}

/* the rule ka * ra + kb * rb + kc * rc = right. tops holds 0, ra, rb, rc in 16 bits each, set
 * has a bit for every top with a factor. With one or two bits a top goes under the other
 * top, or under the ground; with three bits the rule waits. There is no jump and no choice
 * in code: three small tables give the two tops and the two factors. A rule that does nothing
 * writes to the ground, with a division by 1: no name reads the form of the ground with a
 * factor that is not 0. The address of the store comes from the tops alone */
static inline __attribute__((always_inline)) void join(const u32 set, const u32 r1, const u64 tops,
													   const __m256d k, const __m256d right)
{
	const u32 r2 = (u16) (tops >> (16 * g_under[set]));
	_mm256_store_pd(g_k, k);
	const __m128d minus = _mm_sub_sd(_mm_setzero_pd(), _mm_load_sd(&g_k[g_under[set]]));
	const __m256d top = _mm256_blend_pd(right, _mm256_castpd128_pd256(minus), 1);
	_mm256_store_pd(g_form[r1], _mm256_div_pd(top, _mm256_broadcast_sd(&g_k[g_take[set]])));
	g_up[r1] = (u16) r2;
}

/* a name is a top when its first rule comes. The numbers of the places of a rule are made
 * ready: one of them is the number of a name that the rule has first */
static inline void ready(const u32 id)
{
	g_up[id] = (u16) id;
	_mm256_store_pd(g_form[id], _mm256_set_pd(0.0, 0.0, 0.0, 1.0));
}

/* the bits of the tops that are not the ground */
static inline u32 free_tops(const u64 tops)
{
	return (u32) _pext_u64(tops + 0x7FFF7FFF7FFF0000ULL, 0x8000800080000000ULL);
}

/* "A is between B and C": 2 A = B + C. The result is 1 when the rule has to wait */
static inline __attribute__((always_inline)) u32 middle(const u64 rule, u64 *const waits)
{
	u32 ra, rb, rc;
	const __m256d fa = climb((u16) rule, &ra), fb = climb((u16) (rule >> 16), &rb);
	const __m256d fc = climb((u16) (rule >> 32), &rc);
	const u64 tops = (u64) ra << 16 | (u64) rb << 32 | (u64) rc << 48;
	const __m256d right = _mm256_sub_pd(_mm256_add_pd(fb, fc), _mm256_add_pd(fa, fa));
	const __m128d low = _mm_unpacklo_pd(_mm_setzero_pd(), _mm256_castpd256_pd128(fa));
	const __m128d high = _mm_unpacklo_pd(_mm256_castpd256_pd128(fb), _mm256_castpd256_pd128(fc));
	__m256d k = _mm256_mul_pd(_mm256_set_m128d(high, low), _mm256_set_pd(-1.0, -1.0, 2.0, 0.0));
	/* a top with a factor is a top that is not the ground. The top that moves is the first of
	 * them, and none when all three are free */
	u32 set = free_tops(tops);
	u32 r1 = (ra | ((rb | (rc & (0u - (u32) (rb == 0)))) & (0u - (u32) (ra == 0)))) & (0u - (u32) (set != 7));
	if (__builtin_expect(((ra == rb) | (ra == rc) | (rb == rc)) & (0xE8U >> set), 0))
	{
		/* two names with one top that is not the ground: they are one term, and it can go to 0 */
		const double a0 = _mm256_cvtsd_f64(fa), b0 = _mm256_cvtsd_f64(fb), c0 = _mm256_cvtsd_f64(fc);
		const double ab = g_same[rb == ra], ac = g_same[rc == ra], bc = g_same[rc == rb];
		const double alone = g_same[(rc != ra) & (rc != rb)];
		const double ka = 2.0 * a0 - ab * b0 - ac * c0;
		const double kb = (ab - 1.0) * (b0 + bc * c0);
		const double kc = -alone * c0;
		k = _mm256_set_pd(kc, kb, ka, 0.0);
		set = (u32) _mm256_movemask_pd(_mm256_cmp_pd(k, _mm256_setzero_pd(), _CMP_NEQ_OQ)) >> 1;
		r1 = (u16) (tops >> (16 * g_move[set]));
	}
	join(set, r1, tops, k, right);
	*waits = tops;
	return set == 7;
}

static u64 solve(char *const buf, const size_t len)
{
	if (!len)
	{
		return 0;
	}
	memset(g_slot, 0, sizeof(g_slot));
	g_k[4] = 1.0;
	g_up[0] = 0;
	_mm256_store_pd(g_form[0], _mm256_set_pd(0.0, 0.0, 0.0, 1.0));
	/* a sum or a product that does not fit a double sets a flag. No flag at the end is the
	 * proof that every value is exact */
	_mm_setcsr(_mm_getcsr() & ~0x3FU);

	/* the last line gets its end. No byte of the text is written */
	size_t end = len;
	if (buf[len - 1] != '\n')
	{
		buf[end++] = '\n';
	}
	const size_t total = (end + 63) & ~(size_t) 63;
	memset(buf + end, 0, total + 64 - end);

	/* pass 1: the ends of names and numbers as a mask, and the start of every line */
	u32 lines = 1;
	g_start[0] = 0;
	{
		const __m256i space = _mm256_set1_epi8(' ');
		const __m256i comma = _mm256_set1_epi8(',');
		const __m256i line_feed = _mm256_set1_epi8('\n');
		for (size_t i = 0; i < total + 64; i += 64)
		{
			const __m256i a = _mm256_load_si256((const __m256i *) (buf + i));
			const __m256i b = _mm256_load_si256((const __m256i *) (buf + i + 32));
			const __m256i na = _mm256_cmpeq_epi8(a, line_feed), nb = _mm256_cmpeq_epi8(b, line_feed);
			const __m256i sa = _mm256_or_si256(_mm256_or_si256(_mm256_cmpeq_epi8(a, space),
															   _mm256_cmpeq_epi8(a, comma)), na);
			const __m256i sb = _mm256_or_si256(_mm256_or_si256(_mm256_cmpeq_epi8(b, space),
															   _mm256_cmpeq_epi8(b, comma)), nb);
			g_sep[i / 64] = (u32) _mm256_movemask_epi8(sa) | (u64) (u32) _mm256_movemask_epi8(sb) << 32;
			u64 feeds = (u32) _mm256_movemask_epi8(na) | (u64) (u32) _mm256_movemask_epi8(nb) << 32;
			/* 4 starts are written for every 64 bytes: more than 4 lines in 64 bytes are rare */
			const u32 count = (u32) _mm_popcnt_u64(feeds);
			if (lines + count > MAX_RULES)
			{
				return solve_generic(buf, len);
			}
			for (int k = 0; k < 4; k++)
			{
				g_start[lines + k] = (u32) (i + 1 + _tzcnt_u64(feeds));
				feeds = _blsr_u64(feeds);
			}
			for (u32 k = 4; k < count; k++)
			{
				g_start[lines + k] = (u32) (i + 1 + _tzcnt_u64(feeds));
				feeds = _blsr_u64(feeds);
			}
			lines += count;
		}
	}
	/* the start behind the last line feed is no line */
	lines--;

	/* pass 2: the lines of one kind together, with the length of the first name. No jump
	 * depends on the kind of a line after this. The four counts are in one register */
	u64 counts = 0;
	for (u32 i = 0; i < lines; i++)
	{
		const u32 start = g_start[i];
		const u64 length = _tzcnt_u64(ends_from(start));
		const u32 kind = 16 * g_kind[(u8) buf[start + length + 4]];
		g_list[kind >> 4][(u16) (counts >> kind)] = start | (u32) length << 24;
		counts += 1ULL << kind;
	}
	const u32 n0 = (u16) (counts >> 16), n1 = (u16) (counts >> 32), n2 = (u32) (counts >> 48);
	u64 bad = (u16) counts;

	/* pass 3: the names and the numbers of every line, a kind at a time: first the places,
	 * then the steps from a name, then the middles. The positions in a line come from its
	 * ends with no search. No line waits for another line here
	 * "N is at 123,456" */
	__m128i wrong = _mm_setzero_si128();
	for (u32 i = 0; i < n0; i++)
	{
		const u32 start = g_list[1][i] & 0xFFFFFF;
		const u64 length = g_list[1][i] >> 24;
		const u64 w3 = _blsr_u64(_blsr_u64(_blsr_u64(ends_from(start))));
		const u32 comma = start + (u32) _tzcnt_u64(w3);
		const u32 feed = start + (u32) _tzcnt_u64(_blsr_u64(w3));
		const u32 last = feed - ((u8) buf[feed - 1] == '\r');
		const char *const p = buf + start + length;
		const u64 x_length = (u64) comma - (start + length + 7), y_length = (u64) last - comma - 1;
		bad |= (rd64(p) & 0x00FFFFFFFFFFFFFFULL) ^ 0x0020746120736920ULL;
		bad |= (u64) ((u8) buf[comma] ^ ',') | (u64) ((u8) buf[feed] ^ '\n');
		bad |= (u64) (((x_length - 1) | (y_length - 1) | (length - 1)) > 7);
		const __m256d spot = two_numbers(buf + comma, x_length, buf + last, y_length, &wrong);
		_mm256_store_pd(g_step[i], spot);
		g_rule[i] = name_of(buf + start, length, i + 1, &bad);
	}

	/* "N is -12,+345 from M": N - M = (-12, 345) */
	for (u32 i = 0; i < n1; i++)
	{
		const u32 start = g_list[2][i] & 0xFFFFFF;
		const u64 length = g_list[2][i] >> 24;
		const u64 w2 = _blsr_u64(_blsr_u64(ends_from(start)));
		const u64 w3 = _blsr_u64(w2);
		const u32 comma = start + (u32) _tzcnt_u64(w2);
		const u32 space = start + (u32) _tzcnt_u64(w3);
		const u32 feed = start + (u32) _tzcnt_u64(_blsr_u64(_blsr_u64(w3)));
		const u32 last = feed - ((u8) buf[feed - 1] == '\r');
		const char *const p = buf + start + length;
		const u32 sx = (u32) (u8) p[4] - '+', sy = (u32) (u8) buf[comma + 1] - '+';
		const u64 x_length = (u64) comma - (start + length + 5), y_length = (u64) space - comma - 2;
		bad |= (u64) (rd32(p) ^ 0x20736920U) | (u64) ((sx | sy) & ~2U);
		bad |= (u64) ((u8) buf[comma] ^ ',') | (u64) ((u8) buf[feed] ^ '\n');
		bad |= (rd64(buf + space) & 0x0000FFFFFFFFFFFFULL) ^ 0x0000206D6F726620ULL;
		const u64 b_length = (u64) last - space - 6;
		bad |= (u64) (((x_length - 1) | (y_length - 1) | (length - 1) | (b_length - 1)) > 7);
		const __m256d step = _mm256_xor_pd(two_numbers(buf + comma, x_length, buf + space, y_length, &wrong),
										   _mm256_load_pd(g_signs[(sx >> 1 | sy) & 3]));
		const u32 a = name_of(buf + start, length, n0 + 2 * i + 1, &bad);
		const u32 b = name_of(buf + space + 6, b_length, n0 + 2 * i + 2, &bad);
		_mm256_store_pd(g_step[n0 + i], step);
		g_rule[n0 + i] = a | (u64) b << 16;
	}

	/* "N is between A and B" */
	for (u32 i = 0; i < n2; i++)
	{
		const u32 start = g_list[3][i] & 0xFFFFFF;
		const u64 length = g_list[3][i] >> 24;
		const u64 w3 = _blsr_u64(_blsr_u64(_blsr_u64(ends_from(start))));
		const u32 and = start + (u32) _tzcnt_u64(w3);
		const u32 feed = start + (u32) _tzcnt_u64(_blsr_u64(_blsr_u64(w3)));
		const u32 last = feed - ((u8) buf[feed - 1] == '\r');
		const char *const p = buf + start + length;
		bad |= (u64) (rd32(p) ^ 0x20736920U) | (rd64(p + 4) ^ 0x206E656577746562ULL);
		bad |= ((rd64(buf + and) & 0x000000FFFFFFFFFFULL) ^ 0x00000020646E6120ULL) | (u64) ((u8) buf[feed] ^ '\n');
		const u32 mine = n0 + 2 * n1 + 3 * i;
		const u64 b_length = (u64) and - (start + length + 12), c_length = (u64) last - and - 5;
		bad |= (u64) (((length - 1) | (b_length - 1) | (c_length - 1)) > 7);
		const u32 a = name_of(buf + start, length, mine + 1, &bad);
		const u32 b = name_of(p + 12, b_length, mine + 2, &bad);
		const u32 c = name_of(buf + and + 5, c_length, mine + 3, &bad);
		g_rule[n0 + n1 + i] = a | (u64) b << 16 | (u64) c << 32;
	}
	bad |= (u64) !_mm_testz_si128(wrong, wrong);
	if (bad)
	{
		return solve_generic(buf, len);
	}

	/* pass 4: the rules. Every rule reads the tops that the rule in front of it can change:
	 * this is one long chain, and it is as short as two loads and a choice for each rule */
	for (u32 i = 0; i < n0; i++)
	{
		const u64 rule = g_rule[i];
		ready(i + 1);
		u32 top;
		const __m256d f = climb((u16) rule, &top);
		const __m256d k = _mm256_zextpd128_pd256(_mm_unpacklo_pd(_mm_setzero_pd(), _mm256_castpd256_pd128(f)));
		join(top != 0, top, (u64) top << 16, k, _mm256_sub_pd(_mm256_load_pd(g_step[i]), f));
	}
	for (u32 i = n0; i < n0 + n1; i++)
	{
		const u64 rule = g_rule[i];
		ready(2 * i - n0 + 1);
		ready(2 * i - n0 + 2);
		u32 ra, rb;
		const __m256d fa = climb((u16) rule, &ra), fb = climb((u16) (rule >> 16), &rb);
		const __m128d low = _mm_unpacklo_pd(_mm_setzero_pd(), _mm256_castpd256_pd128(fa));
		const __m128d high = _mm_move_sd(_mm_setzero_pd(), _mm256_castpd256_pd128(fb));
		__m256d k = _mm256_mul_pd(_mm256_set_m128d(high, low), _mm256_set_pd(0.0, -1.0, 1.0, 0.0));
		const u64 tops = (u64) ra << 16 | (u64) rb << 32;
		u32 set = (u32) (ra != 0) | (u32) (rb != 0) << 1;
		u32 r1 = ra | (rb & (0u - (u32) (ra == 0)));
		if (__builtin_expect((ra == rb) & set, 0))
		{
			/* two names under one top: one term, or none */
			k = _mm256_set_pd(0.0, 0.0, _mm256_cvtsd_f64(fa) - _mm256_cvtsd_f64(fb), 0.0);
			set = (u32) _mm256_movemask_pd(_mm256_cmp_pd(k, _mm256_setzero_pd(), _CMP_NEQ_OQ)) >> 1;
			r1 = (u16) (tops >> (16 * g_move[set]));
		}
		join(set, r1, tops, k, _mm256_sub_pd(_mm256_add_pd(_mm256_load_pd(g_step[i]), fb), fa));
	}
	const u64 *const rules = g_rule + n0 + n1;
	u32 todo = 0;
	for (u32 i = 0; i < n2; i++)
	{
		ready(n0 + 2 * n1 + 3 * i + 1);
		ready(n0 + 2 * n1 + 3 * i + 2);
		ready(n0 + 2 * n1 + 3 * i + 3);
		g_todo[todo] = i;
		todo += middle(rules[i], &g_tops[i]);
	}

	const u64 key = _bzhi_u64(rd64(g_target), (u32) (8 * (sizeof(TARGET) - 1)));
	const u32 seen = g_slot[HASH(key)];
	if (!seen || g_key[seen] != key)
	{
		return _mm_getcsr() & 0x3D ? solve_generic(buf, len) : 0;
	}
	const u32 target = seen;
	/* the rules that had three free tops go again, until the target has its place or a pass
	 * changes nothing. A rule is the same as it was when its three tops are tops */
	u32 top;
	__m256d f = climb(target, &top);
	while (top && todo)
	{
		u32 kept = 0;
		for (u32 i = 0; i < todo; i++)
		{
			const u32 at = g_todo[i];
			const u64 tops = g_tops[at];
			const u32 ra = (u16) (tops >> 16), rb = (u16) (tops >> 32), rc = (u32) (tops >> 48);
			g_todo[kept] = at;
			if ((g_up[ra] == ra) & (g_up[rb] == rb) & (g_up[rc] == rc))
			{
				kept++;
				continue;
			}
			kept += middle(rules[at], &g_tops[at]);
		}
		f = climb(target, &top);
		if (kept == todo)
		{
			break;
		}
		todo = kept;
	}
	if (bad || (_mm_getcsr() & 0x3D) || (top && todo))
	{
		return solve_generic(buf, len);
	}
	if (top)
	{
		return 0;
	}
	double out[4];
	_mm256_storeu_pd(out, f);
	const i64 x = (i64) out[1], y = (i64) out[2];
	if ((double) x != out[1] || (double) y != out[2] || x != (int) x || y != (int) y)
	{
		return 0;
	}
	return place((int) x, (int) y);
}
#else
static u64 solve(char *const buf, const size_t len)
{
	return solve_generic(buf, len);
}
#endif

static long read_file(const char *path)
{
	const int fd = open(path, O_RDONLY | O_BINARY);
	if (fd < 0)
	{
		return -1;
	}
	long got = 0;
	for (;;)
	{
		const ssize_t n = read(fd, g_buf + got, (size_t) (BUFFER_SIZE - got));
		if (n <= 0)
		{
			break;
		}
		got += (long) n;
		if (got >= BUFFER_SIZE)
		{
			break;
		}
	}
	close(fd);
	return got;
}

static long get_input(const int argc, char **argv)
{
	if (argc > 1)
	{
		const long length = read_file(argv[1]);
		if (length >= 0)
		{
			return length;
		}
		size_t raw_length = strlen(argv[1]);
		if (raw_length > BUFFER_SIZE)
		{
			raw_length = BUFFER_SIZE;
		}
		memcpy(g_buf, argv[1], raw_length);
		return (long) raw_length;
	}
	static const char *const fallback[4] = {
				"input.txt", "../input.txt", "../../input.txt", "2026/DAY07/input.txt"
			};
	for (int i = 0; i < 4; i++)
	{
		const long length = read_file(fallback[i]);
		if (length >= 0)
		{
			return length;
		}
	}
	return -1;
}

static char *number(char *cursor, const int value)
{
	u32 v = value < 0 ? 0u - (u32) value : (u32) value;
	do
	{
		*--cursor = (char) ('0' + v % 10);
		v /= 10;
	} while (v);
	if (value < 0)
	{
		*--cursor = '-';
	}
	return cursor;
}

static void print(const u64 value)
{
	char out[48];
	char *cursor = out + sizeof(out);
	*--cursor = '\n';
	cursor = number(cursor, (int) (u32) value);
	*--cursor = ',';
	cursor = number(cursor, (int) (u32) (value >> 32));
	cursor -= 8;
	memcpy(cursor, "Part 1: ", 8);
	const ssize_t written =
			write(1, cursor, (size_t) (out + sizeof(out) - cursor));
	(void) written;
}

#ifdef BENCH
__attribute__((noinline)) static double bench_batch(const size_t len, const int reps, u64 *checksum)
{
	struct timespec t0, t1;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	u64 s = 0;
	for (int r = 0; r < reps; r++)
	{
		s += solve(g_buf, len);
	}
	clock_gettime(CLOCK_MONOTONIC, &t1);
	*checksum += s;
	return ((t1.tv_sec - t0.tv_sec) * 1e9 + (t1.tv_nsec - t0.tv_nsec)) / reps;
}
#endif

int main(const int argc, char **argv)
{
	const long length = get_input(argc, argv);
	if (length < 0)
	{
		const ssize_t written = write(2, "no input\n", 9);
		(void) written;
		return 1;
	}
	g_buf[length] = 0;
#ifdef BENCH
	{
		u64 checksum = 0;
		double best_ns = 1e30;
		for (int off = 0; off < 4096; off += 256)
		{
			volatile char *pad = (volatile char *) alloca((size_t) off + 16);
			pad[0] = 0;
			for (int round = 0; round < 4; round++)
			{
				const double ns = bench_batch((size_t) length, 2000, &checksum);
				if (ns < best_ns)
				{
					best_ns = ns;
				}
			}
		}
#if defined(__AVX2__)
	u64 best_tsc = ~0ULL;
	for (int i = 0; i < 4000; i++)
	{
		_mm_lfence();
		const u64 c0 = __rdtsc();
		_mm_lfence();
		checksum += solve(g_buf, (size_t) length);
		_mm_lfence();
		const u64 c1 = __rdtsc();
		_mm_lfence();
		if (c1 - c0 < best_tsc)
		{
			best_tsc = c1 - c0;
		}
	}
	fprintf(stderr, "%.1f ns/solve  best %llu tsc  (chk %llu)\n",
			best_ns, (unsigned long long) best_tsc,
			(unsigned long long) checksum);
#else
	fprintf(stderr, "%.1f ns/solve (%llu)\n", best_ns,
			(unsigned long long) checksum);
#endif
  }
#endif
	print(solve(g_buf, (size_t) length));
	return 0;
}
