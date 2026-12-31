// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// Trial before the Jarl for serious crimes, and a guard on your payroll.
#pragma once

namespace Court
{
	void OnDataLoaded();
	void Update(float a_now);  // about once a second
	void Revert();
	void Said(RE::Actor* a_speaker, int a_what);  // one of our lines was picked (30 to 45)
	// under arrest you asked for the Jarl; a_refused: there's no hearing after all, you're still under arrest
	void Hearing(RE::TESFaction* a_hold, std::function<void()> a_refused);
}
