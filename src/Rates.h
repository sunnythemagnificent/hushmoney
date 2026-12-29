// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// What crimes cost: your own prices per hold, who you hurt, murders after the first, small bounties fading, and the
// ledger of what each hold has on you.
#pragma once

namespace Rates
{
	inline constexpr int kHolds = 9, kCrimes = 7;  // prices are stored in this order:
	inline constexpr const char* kHoldNames[kHolds] = { "Whiterun", "Windhelm", "Solitude", "Riften", "Markarth", "Morthal",
		"Dawnstar", "Winterhold", "Falkreath" };
	inline constexpr const char* kCrimeNames[kCrimes] = { "Murder", "Assault", "Trespassing", "Pickpocketing",
		"Theft (% of value)", "Breaking out of jail", "Werewolf attack" };
	inline constexpr const char* kCrimeKeys[kCrimes] = { "Murder", "Assault", "Trespass", "Pickpocket", "Theft", "Escape", "Werewolf" };

	void OnDataLoaded();
	void Apply();                          // put the prices on the holds' factions
	int  Price(int a_hold, int a_crime);   // what that hold charges now
	int  MurderPrice(RE::TESFaction* a_hold);
	// an attack or killing just added a_gold: what to add on top (or take off) for who it was, and for repeat killings
	int  Surcharge(RE::TESFaction* a_hold, int a_gold, bool a_murder);
	void Update(float a_now);              // about once a second
	std::string Ledger();
	void        ShowLedger();
}
