/*
 * Copyright (C) 2026 Hugo N <hugo.n@linux.com>
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * AOC 2026 Day 10 Part 1
 * product over the regions of the fewest instructions that bring every robot to a shelter
 *
 * Build:	g++ -O3 -march=native -o part1 Part1.cpp
 * Run:		./part1 [path]		default input.txt
 *
 * Every robot is alone in a closed part of its region, and that part has one
 * shelter: the robots never meet. The fewest instructions of a region are the
 * sum of the shortest ways, one breadth first search per robot.
 */
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

typedef unsigned long long u64;

/* steps from the robot at (row, column) to the nearest shelter */
static int way(const std::vector<std::string> &region, const int row, const int column)
{
	const int width = (int) region[0].size();
	std::vector<int> steps(region.size() * width, -1);
	std::vector<int> queue{row * width + column};
	steps[queue[0]] = 0;
	for (size_t head = 0; head < queue.size(); head++)
	{
		const int tile = queue[head];
		if (region[tile / width][tile % width] == 'S')
		{
			return steps[tile];
		}
		for (const int step : {-width, 1, width, -1})
		{
			const int next = tile + step;
			if (region[next / width][next % width] != '#' && steps[next] < 0)
			{
				steps[next] = steps[tile] + 1;
				queue.push_back(next);
			}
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
		if (region.empty())
		{
			continue;
		}
		/* a blank line: the region is complete */
		u64 sum = 0;
		for (size_t row = 0; row < region.size(); row++)
		{
			for (size_t column = 0; column < region[row].size(); column++)
			{
				if (region[row][column] == '@')
				{
					sum += (u64) way(region, (int) row, (int) column);
				}
			}
		}
		product *= sum;
		region.clear();
	}
	printf("Part 1: %llu\n", product);
	return 0;
}
