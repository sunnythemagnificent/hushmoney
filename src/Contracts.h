// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// Announcements, bounties on other criminals, wrongful accusations and their culprits, and bodies.
#pragma once
#include "State.h"

namespace Contracts
{
	inline constexpr std::int32_t kThiefPay = 500, kAssaultPay = 650, kMurderPay = 800, kSerialPay = 2500;

	void OnDataLoaded();
	void Disband(const Law::Contract& a_contract, bool a_all);  // send a target's friends away
	void Update(float a_now);
	void News(RE::Actor* a_guard);      // "Any news?"
	void Bounties(RE::Actor* a_guard);  // "Any bounties going?"
	void AskedForWork(RE::FormID a_speaker);  // an innkeeper, asked about work or rumours
	void TurnIn(RE::Actor* a_guard);    // "I've brought your bounty."
	void Forget(RE::FormID a_id);               // they may give up again
	int  Attackers(int a_count);                // bandits set on you where you stand: how many came
	void Choose(RE::Actor* a_who, bool a_tie);  // someone who gave up: tie their hands, or finish it
	void Interview(RE::Actor* a_who);   // "Did you see anything strange?"
	bool CanInterview();
	bool CanTurnIn();
	void Post(RE::FormID a_hold, bool a_violent);  // a bounty for a board, not yet taken (violent: only if one is on offer)
}
