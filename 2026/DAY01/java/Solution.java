/*
 * 	Copyright (C) 2026  Macweese <https://www.github.com/Macweese>
 *
 * 	This program is free software: you can redistribute it and/or modify
 * 	it under the terms of the GNU General Public License as published by
 * 	the Free Software Foundation, either version 3 of the License, or
 * 	(at your option) any later version.
 *
 * 	This program is distributed in the hope that it will be useful,
 * 	but WITHOUT ANY WARRANTY; without even the implied warranty of
 * 	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * 	GNU General Public License for more details.
 *
 * 	You should have received a copy of the GNU General Public License
 * 	along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 */

package DAY01.java;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Map;
import java.util.stream.Collectors;

public class Solution
{
	public static void main() throws IOException
	{
		Map<Integer, Long> counts = Files.lines(Path.of("2026/DAY01/input.txt"))
			.filter(line -> !line.isBlank())
			.map(Integer::parseInt)
			.collect(Collectors.groupingBy(id -> id, Collectors.counting()));

		long part1 = counts.entrySet().stream()
			.sorted(Map.Entry.<Integer, Long>comparingByValue().reversed())
			.limit(3)
			.mapToLong(Map.Entry::getKey)
			.reduce(1L, (a, b) -> a * b);

		long part2 = counts.entrySet().stream()
			.sorted(Map.Entry.comparingByValue())
			.limit(3)
			.mapToLong(Map.Entry::getKey)
			.reduce(1L, (a, b) -> a * b);

		IO.println("Part 1: " + part1);
		IO.println("Part 2: " + part2);
	}
}
