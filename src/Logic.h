// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// Sums with nothing of the game in them, so tests/logic_test.cpp can check them without it.
#pragma once
#include <algorithm>
#include <vector>

namespace Logic
{
	// The rank to use for someone made to fight you: the highest level no more than 2 above yours, or the lowest there
	// is when all are higher. Levels of 0 or less are unknown and ignored; 0 back means there's nothing to go by.
	inline int PickRank(const std::vector<int>& a_levels, int a_playerLevel)
	{
		int best = 0, lowest = 0;
		for (const int level : a_levels) {
			if (level > 0) {
				best = level <= a_playerLevel + 2 ? (std::max)(best, level) : best;
				lowest = lowest ? (std::min)(lowest, level) : level;
			}
		}
		return best ? best : lowest;
	}

	// the bounty that goes on when a case is pinned on you
	inline int WantedGold(int a_held, int a_convictions, bool a_assaultOrGrave, bool a_thaneNotMurder, bool a_solitude)
	{
		int gold = a_held;
		gold += gold * (std::min)(a_convictions, 4) / 4;  // repeat offences cost more
		if (a_assaultOrGrave) {
			gold += gold / 2;
		}
		if (a_thaneNotMurder) {
			gold /= 2;
		}
		if (a_solitude) {
			gold += gold / 4;
		}
		return gold;
	}
}
