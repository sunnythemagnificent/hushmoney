// g++ -std=c++17 -I src tests/logic_test.cpp -o logic_test && ./logic_test
#include "Logic.h"

#include <cstdio>

static int failures = 0;
#define CHECK(a, b)                                                                  \
	do {                                                                             \
		const int got = (a);                                                         \
		if (got != (b)) {                                                            \
			std::printf("FAIL line %d: %s gave %d, wanted %d\n", __LINE__, #a, got, (b)); \
			++failures;                                                              \
		}                                                                            \
	} while (0)

int main()
{
	const std::vector<int> bandits{ 1, 5, 9, 14, 19, 25, 0 };  // Skyrim.esm's ranks (one record says 0)
	CHECK(Logic::PickRank(bandits, 1), 1);
	CHECK(Logic::PickRank(bandits, 3), 5);
	CHECK(Logic::PickRank(bandits, 10), 9);
	CHECK(Logic::PickRank(bandits, 12), 14);
	CHECK(Logic::PickRank(bandits, 30), 25);
	CHECK(Logic::PickRank(bandits, 81), 25);
	CHECK(Logic::PickRank({ 14, 19 }, 1), 14);  // all too strong: the weakest
	CHECK(Logic::PickRank({ 0, 0 }, 20), 0);
	CHECK(Logic::PickRank({}, 20), 0);

	CHECK(Logic::WantedGold(1000, 0, false, false, false), 1000);
	CHECK(Logic::WantedGold(1000, 2, false, false, false), 1500);
	CHECK(Logic::WantedGold(1000, 9, false, false, false), 2000);
	CHECK(Logic::WantedGold(40, 0, true, false, false), 60);
	CHECK(Logic::WantedGold(40, 0, false, true, false), 20);
	CHECK(Logic::WantedGold(40, 0, false, false, true), 50);
	CHECK(Logic::WantedGold(0, 4, true, false, true), 0);

	CHECK(Logic::AsksForWork("Skyrim.esm", "Heard any rumors lately?"), true);
	CHECK(Logic::AsksForWork("Dragonborn.esm", "Any work around here?"), true);
	CHECK(Logic::AsksForWork("HuntHold.esp", "Is there any work for a hunter?"), false);
	CHECK(Logic::AsksForWork("Skyrim.esm", "I'd like to rent a room."), false);

	CHECK(Logic::Listed("Blackthorn Guard", "Blackthorn Guard"), true);
	CHECK(Logic::Listed("Some Guard, blackthorn guard ", "Blackthorn Guard"), true);
	CHECK(Logic::Listed("Blackthorn Guard", "Blackthorn"), false);
	CHECK(Logic::Listed("Blackthorn Guard,", ""), false);
	CHECK(Logic::Listed("", "Blackthorn Guard"), false);

	if (!failures) {
		std::puts("all logic checks passed");
	}
	return failures ? 1 : 0;
}
