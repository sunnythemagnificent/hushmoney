// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// The guard's questions, answered in the game's own dialogue menu (so UIHOLD draws it as dialogue).
#pragma once

namespace Talk
{
	struct Question
	{
		int                                   bribe = 0;
		int                                   kind = 0;  // Law::Kind: picks what the guard says first
		std::function<void(int)>              answer;    // 0 deny, 2 bribe, 3 confess, 4 walk away (or walked off)
		std::function<std::vector<RE::FormID>()> suspects;  // who can be pointed at right now
		std::function<void(RE::FormID)>       named;
		std::function<void()>                 fallback;  // the guard couldn't be talked to: ask some other way
	};

	void OnDataLoaded();
	void Update();
	bool Ask(RE::Actor* a_guard, Question a_question);  // false: no dialogue here
	// under arrest: 0 serve, 1 work, asked in dialogue once the guard's own conversation is over
	bool AskSentence(RE::Actor* a_guard, std::function<void(int)> a_chosen, std::function<void()> a_fallback);
	void Said(int a_what);                              // one of our lines was picked
	void Revert();
}
