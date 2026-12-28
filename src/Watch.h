// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// What the law notices on its own: attacks townsfolk saw, things that went missing, creeping about, robbed graves.
#pragma once

namespace Watch
{
	void OnDataLoaded();
	void Frame(float a_delta);
	void Update(float a_delta, float a_now);  // about once a second
	void Revert();
	void Noticed();                      // the game raised a bounty: whatever was just taken was seen
	void Settled(RE::TESFaction* a_hold);  // a bounty we changed ourselves
}
