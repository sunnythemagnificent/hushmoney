// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// Trouble on the road with a captive, lying low, blackmail and hot goods.
#pragma once
#include "State.h"

namespace Extras
{
	void OnDataLoaded();
	void Update(float a_now, float a_tick);  // about once a second
	void Revert();
	bool Fleeing(RE::FormID a_captive);  // bolted: not walking with you until caught
	// a witness took your gold to keep quiet: some come back for more
	void Paid(RE::Actor* a_who, RE::FormID a_hold, std::int32_t a_gold, Law::Kind a_kind);
	void Answer(RE::Actor* a_who, bool a_pay);  // your answer to a blackmailer
}
