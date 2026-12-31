// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
#pragma once
#include "State.h"

namespace Law
{
	void OnDataLoaded();
	void Update(float a_delta);  // every frame
	void Save(SKSE::SerializationInterface* a_intfc);
	void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version);
	void Revert();

	// a witness got to the guards: opens a case. The bounty (already off the player) is held in the case.
	// a_known: the witness knows you, so a hood doesn't help. Returns the case (valid until the next report).
	Case* Report(RE::FormID a_hold, int a_gold, Kind a_kind, const Looks& a_looks, RE::FormID a_owner, bool a_known);
	Looks       LooksNow();
	bool        WontTell(RE::Actor* a);  // friends, beggars, the Guild: some keep quiet on their own
	bool        Knows(RE::Actor* a);     // they know your name
	const char* HoldName(RE::FormID a_hold);
	std::string PlaceName();
	int         SeverityOf(Kind a_kind);  // 0 petty, 1 serious, 2 murder
	float       Bias(RE::FormID a_hold);  // how hard this hold looks at someone like you
	bool        Thane(RE::FormID a_hold);
	bool        WarOver();  // one side has taken the other's capital
	int         WarSide();  // who holds the hold you're in: 1 Empire, 2 Stormcloaks, 0 unknown
	std::uint32_t Convictions(RE::FormID a_hold);
	std::string Describe(const Looks& a_looks);
	std::string Headline(const Case& a_case);
	bool        Open(const Case& a_case);  // still being looked into
	bool        Proof(const Case& a_case);  // you still carry what was taken
	void        MakeWanted(Case& a_case, const std::string& a_why);
	void        Paid(RE::FormID a_hold);  // you paid your bounty there: what it covered is done with
}
