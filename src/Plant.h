// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// Planting evidence on someone, the guard who searches them, and what they do about it later.
#pragma once
#include "State.h"

namespace Plant
{
	void OnDataLoaded();
	void Update(float a_now);
	void Revert();

	bool CanTell();                  // there's something on someone for a guard to find
	void Tell(RE::Actor* a_guard);   // "I saw who did it. Search them."
	void Grudge(RE::Actor* a_who, RE::FormID a_hold, Law::Kind a_kind);  // out of jail, and knows who put them there
}
