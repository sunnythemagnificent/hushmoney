// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// Sums with nothing of the game in them, so tests/logic_test.cpp can check them without it.
#pragma once
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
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

	// Whether a line said to an innkeeper is the game's own question about work or rumours. a_plugin is where its topic
	// comes from: other mods' lines ("is there any work for a hunter") are theirs to answer.
	inline bool AsksForWork(std::string_view a_plugin, std::string a_said)
	{
		const auto lower = [](std::string& s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		};
		std::string plugin{ a_plugin };
		lower(plugin);
		lower(a_said);
		if (plugin != "skyrim.esm" && plugin != "update.esm" && plugin != "dawnguard.esm" && plugin != "hearthfires.esm" &&
			plugin != "dragonborn.esm") {
			return false;
		}
		return a_said.find("work") != std::string::npos || a_said.find("rumor") != std::string::npos ||
		       a_said.find("rumour") != std::string::npos;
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
