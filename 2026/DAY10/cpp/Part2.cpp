/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 10 Part 2
 * the same product when one instruction moves all robots of a region
 *
 * Build:	g++ -O3 -march=native -o part2 Part2.cpp
 * Run:		./part2 [path]		default input.txt
 *
 * A state is the tile of every robot, and a plain search over the states is
 * too large (12 robots with 17 tiles each). Two robots alone are small: for
 * every pair of robots a search backwards from their two shelters gives the
 * exact number of instructions from every pair of tiles. All robots need at
 * least what any two of them need, so the largest pair value of a state is a
 * lower bound of what is left. The search over the full states goes level by
 * level and drops a state when its level plus its bound is more than a limit;
 * the limit goes up by one until the shelters are reached. With no state over
 * the limit the region has no schedule. A region of two robots is its own pair
 * table.
 */
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <unordered_set>
#include <vector>

typedef unsigned long long u64;

/* the closed part of a region that one robot can reach */
struct Area
{
	/* by tile and instruction: the tile after it, and the tiles before it */
	std::vector<std::array<int, 4>> next;
	std::vector<std::array<std::vector<int>, 4>> before;
	int start = 0, goal = 0;
};

static Area area(const std::vector<std::string> &region, const int row, const int column)
{
	const int width = (int) region[0].size();
	const int steps[4] = {-width, 1, width, -1};
	std::vector<int> id(region.size() * width, -1);
	std::vector<int> tiles{row * width + column};
	id[tiles[0]] = 0;
	for (size_t head = 0; head < tiles.size(); head++)
	{
		for (const int step : steps)
		{
			const int next = tiles[head] + step;
			if (region[next / width][next % width] != '#' && id[next] < 0)
			{
				id[next] = (int) tiles.size();
				tiles.push_back(next);
			}
		}
	}
	Area a;
	a.next.resize(tiles.size());
	a.before.resize(tiles.size());
	for (size_t tile = 0; tile < tiles.size(); tile++)
	{
		if (region[tiles[tile] / width][tiles[tile] % width] == 'S')
		{
			a.goal = (int) tile;
		}
		for (int d = 0; d < 4; d++)
		{
			const int next = tiles[tile] + steps[d];
			/* a robot that can not move stays */
			a.next[tile][d] = id[next] < 0 ? (int) tile : id[next];
			a.before[a.next[tile][d]][d].push_back((int) tile);
		}
	}
	return a;
}

/* fewest instructions from every pair of tiles of two areas to the two shelters, -1 for none */
static std::vector<int> pair_table(const Area &a, const Area &b)
{
	const int width = (int) b.next.size();
	std::vector<int> left(a.next.size() * width, -1);
	std::vector<int> queue{a.goal * width + b.goal};
	left[queue[0]] = 0;
	for (size_t head = 0; head < queue.size(); head++)
	{
		const int state = queue[head];
		for (int d = 0; d < 4; d++)
		{
			for (const int x : a.before[state / width][d])
			{
				for (const int y : b.before[state % width][d])
				{
					if (left[x * width + y] < 0)
					{
						left[x * width + y] = left[state] + 1;
						queue.push_back(x * width + y);
					}
				}
			}
		}
	}
	return left;
}

static u64 fewest(const std::vector<std::string> &region)
{
	std::vector<Area> areas;
	for (size_t row = 0; row < region.size(); row++)
	{
		for (size_t column = 0; column < region[row].size(); column++)
		{
			if (region[row][column] == '@')
			{
				areas.push_back(area(region, (int) row, (int) column));
			}
		}
	}
	const int robots = (int) areas.size();
	if (robots == 0)
	{
		return 0;
	}
	if (robots == 1)
	{
		areas.push_back(areas[0]);
	}
	std::vector<std::vector<int>> tables;
	std::vector<std::array<int, 2>> pairs;
	for (int i = 0; i < (int) areas.size(); i++)
	{
		for (int j = i + 1; j < (int) areas.size(); j++)
		{
			tables.push_back(pair_table(areas[i], areas[j]));
			pairs.push_back({i, j});
		}
	}
	if (robots <= 2)
	{
		return (u64) tables[0][areas[0].start * (int) areas[1].next.size() + areas[1].start];
	}
	/* a state: the tiles of all robots, bits for each */
	int bits = 1;
	for (const Area &a : areas)
	{
		while ((1u << bits) < a.next.size())
		{
			bits++;
		}
	}
	if (robots * bits > 64)
	{
		fprintf(stderr, "region too large\n");
		return 0;
	}
	const u64 mask = (1ULL << bits) - 1;
	const auto bound = [&](const u64 state)
	{
		int most = 0;
		for (size_t p = 0; p < pairs.size(); p++)
		{
			const int x = (int) (state >> (pairs[p][0] * bits) & mask);
			const int y = (int) (state >> (pairs[p][1] * bits) & mask);
			const int left = tables[p][x * (int) areas[pairs[p][1]].next.size() + y];
			most = std::max(most, left < 0 ? 1 << 30 : left);
		}
		return most;
	};
	u64 start = 0, goal = 0;
	for (int i = 0; i < robots; i++)
	{
		start |= (u64) areas[i].start << (i * bits);
		goal |= (u64) areas[i].goal << (i * bits);
	}
	if (start == goal)
	{
		return 0;
	}
	for (int limit = bound(start); limit < 1 << 30; limit++)
	{
		std::unordered_set<u64> seen{start};
		std::vector<u64> level{start}, after;
		/* with no state over the limit, a higher limit finds no more */
		bool cut = false;
		for (int depth = 1; depth <= limit && !level.empty(); depth++)
		{
			after.clear();
			for (const u64 state : level)
			{
				for (int d = 0; d < 4; d++)
				{
					u64 moved = 0;
					for (int i = 0; i < robots; i++)
					{
						moved |= (u64) areas[i].next[state >> (i * bits) & mask][d] << (i * bits);
					}
					if (moved == goal)
					{
						return (u64) depth;
					}
					const int left = bound(moved);
					if (left >= 1 << 30)
					{
						/* two of the robots have no schedule from here */
						continue;
					}
					if (depth + left > limit)
					{
						cut = true;
					}
					else if (seen.insert(moved).second)
					{
						after.push_back(moved);
					}
				}
			}
			level.swap(after);
		}
		if (!cut)
		{
			break;
		}
	}
	return 0;
}

int main(const int argc, char **argv)
{
	std::ifstream file(argc > 1 ? argv[1] : "input.txt", std::ios::binary);
	if (!file)
	{
		fprintf(stderr, "no input\n");
		return 1;
	}
	std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	text += "\n\n";
	u64 product = 1;
	std::vector<std::string> region;
	std::string line;
	for (const char c : text)
	{
		if (c == '\r')
		{
			continue;
		}
		if (c != '\n')
		{
			line += c;
			continue;
		}
		if (!line.empty())
		{
			region.push_back(line);
			line.clear();
			continue;
		}
		if (!region.empty())
		{
			/* a blank line: the region is complete */
			product *= fewest(region);
			region.clear();
		}
	}
	printf("Part 2: %llu\n", product);
	return 0;
}
