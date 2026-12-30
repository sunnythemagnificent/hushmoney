// Hush Money - pay off the witness before they tell the guards, in Skyrim Special Edition.
// Copyright (C) 2026 evodube. GPL-3.0 (LICENSE.txt).
#pragma once

namespace Hush
{
	void Install();       // the co-save and the frame hook (at load)
	void OnDataLoaded();  // our forms, the dialogue event
	void OnGameLoaded();  // after a save loads or a new game starts
	void Settled(RE::TESFaction* a_faction);  // we changed this bounty ourselves: not a new crime

	struct WitnessRow
	{
		std::string name;
		std::string crime;  // "steal", ...
		int         price = 0;
		int         bounty = 0;
		float       secondsLeft = 0.0f;
		bool        talking = false;
	};
	struct Status
	{
		bool                    ready = false;  // Sneakthief.esp found and a game loaded
		std::vector<WitnessRow> witnesses;      // everyone waiting to be paid
	};
	Status Snapshot();

	// someone who saw an attack or a killing and is on the way to a guard: they can be talked to and paid too
	void Offer(RE::Actor* a_who);     // still walking: give them the lines and the glow
	void Withdraw(RE::Actor* a_who);  // told, dropped or paid

	std::vector<RE::FormID> Waiting();  // witnesses who haven't told, been paid or died
}
