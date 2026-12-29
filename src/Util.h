// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// Small helpers. Everything here is called on the game's main thread.
#pragma once

	// run on the game's thread after a real-time wait (menus stop the player's update, so it can't count there)
	void Later(int a_ms, std::function<void()> a_then);

namespace Util
{
	void Notify(const std::string& a_text);
	// what closing a UIHOLD popup without picking means (the game's own box can't be closed)
	inline constexpr int kLast = -2;      // the last button
	inline constexpr int kAskAgain = -1;  // it has to be answered
	// a popup with choices; a_then gets the choice's index, later, on the main thread
	void Ask(const std::string& a_text, const std::vector<std::string>& a_buttons, std::function<void(int)> a_then,
		const std::string& a_title = "Sneakthief", int a_onClose = kLast);
	void DropPopups();  // a load: forget what was waiting
	// a Papyrus method on an actor (the game's own functions that have no C++ counterpart)
	// a Papyrus method on any form or alias, binding its base script first if it has none
	void Method(RE::VMTypeID a_type, const void* a_object, const char* a_class, const char* a_fn, RE::BSScript::IFunctionArguments* a_args);
	void Papyrus(RE::Actor* a_actor, const char* a_fn, RE::BSScript::IFunctionArguments* a_args);
	// an int variable or property of a script on a form (0 when there's none)
	int ScriptInt(RE::TESForm* a_form, const char* a_script, const char* a_name);

	int                     Roll(int a_low, int a_high);  // both included
	float                   Days();  // game days passed
	std::string             NameOf(RE::Actor* a);
	std::vector<RE::Actor*> Nearby(float a_radius);  // loaded, living people and creatures around the player
	bool                    IsPerson(RE::Actor* a);  // animals and creatures never count
	bool                    IsGuard(RE::Actor* a);
	RE::Actor*              NearestGuard(RE::Actor* a_from, float a_radius);
	bool                    PlayerIn(RE::FormID a_faction);
	RE::Actor*              ActorByID(RE::FormID a_id);
}
