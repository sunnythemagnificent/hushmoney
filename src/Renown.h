// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// An optional tie-in with Seth Summers' Reputation, through the two mod events its author gives for other mods. Nothing
// happens without Reputation.esp.
#pragma once

namespace Renown
{
	void OnDataLoaded();
	void Update(float a_tick);  // about once a second: asks how the holds see you, now and then
	void Revert();
	// tell a hold what you did: plus for good, minus for bad
	void  Deed(RE::FormID a_hold, const std::string& a_reason, int a_points);
	int   Standing(RE::FormID a_hold);  // -2 hated ... 2 honoured; 0 without Reputation
	float Bias(RE::FormID a_hold);      // how hard its guards look at you for it
}
