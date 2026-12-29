// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// Names for wanted criminals: a first name and something they're known for.
#pragma once

namespace Names
{
	enum Sort : int
	{
		kThief,
		kBrawler,  // assault
		kKiller,
		kStranger,  // the culprit behind a wrongful accusation
		kSerial     // rare: a killer with a long list behind them
	};

	struct Who
	{
		RE::FormID race = 0;  // 0: not one of our names
		bool       female = false;
	};

	std::string Make(int a_sort);             // "Elyn the Quick-Fingered"
	Who         Of(const std::string& a_name);  // who that first name belongs to
}
