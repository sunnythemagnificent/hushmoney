// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// Sentences (serve, work, or be broken out), the person you framed, and bounty hunters.
#pragma once
#include "State.h"

namespace Justice
{
	bool Register(RE::BSScript::IVirtualMachine* a_vm);
	void OnDataLoaded();
	void OnLoaded();  // a save loaded or a new game
	void Update(float a_now);
	void Frame(RE::Actor* a_who, RE::FormID a_hold, bool a_knows, Law::Kind a_kind);
	void Arrest(RE::TESFaction* a_hold);   // off to jail, with the usual choices
	void Settled(RE::TESFaction* a_hold);  // a bounty we put on ourselves
}
