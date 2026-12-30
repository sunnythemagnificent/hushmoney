// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// Bounties as quests in the journal, and as notices on a Missives board.
#pragma once
#include "State.h"

namespace Notices
{
	void OnDataLoaded();
	void Update(float a_now);

	void Pinup(RE::TESObjectREFR* a_board);  // the board is being read: make sure the bounty notes are on it
	void Unpin(Law::Contract& a_contract);
	int  FreeSlot();  // a bounty quest not in use, or 0
	constexpr int kTakenPerHold = 3;
	int  Taken(RE::FormID a_hold);  // bounties taken and not yet paid out, from that hold
	void Start(Law::Contract& a_contract, RE::TESObjectREFR* a_target, RE::BGSLocation* a_where);  // the quest behind a new bounty
	void Point(const Law::Contract& a_contract, RE::TESObjectREFR* a_target);
	void Finish(const Law::Contract& a_contract, bool a_paid);
}
