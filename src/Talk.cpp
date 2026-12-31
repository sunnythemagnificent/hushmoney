// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// While a guard's question is open they're in a faction of ours and a global says which of our lines apply. The player
// is made to talk to them; the lines are ordinary dialogue topics in Sneakthief.esp. Closing the conversation without an
// answer is walking away.
#include "Talk.h"

#include "EspIds.h"
#include "Util.h"

#include <chrono>

namespace Talk
{
	namespace
	{
		constexpr int kNames = 5;

		struct Open
		{
			RE::FormID                            guard = 0;
			Question                              q;
			std::vector<RE::FormID>               who;
			std::chrono::steady_clock::time_point started;
			bool                                  seen = false;  // the dialogue menu came up
			bool                                  waiting = false;  // for the conversation you're in to end
		};
		std::optional<Open> g_open;
		RE::TESFaction*     g_faction = nullptr;
		RE::TESGlobal*      g_stage = nullptr;  // 1: the answers, 2: the names
		RE::TESGlobal*      g_count = nullptr;
		RE::TESGlobal*      g_kind = nullptr;
		RE::TESTopic*       g_bribe = nullptr;
		RE::TESTopic*       g_names[kNames]{};

		void Stage(int a_stage, std::size_t a_names = 0)
		{
			if (g_stage && g_count) {
				g_stage->value = static_cast<float>(a_stage);
				g_count->value = static_cast<float>(a_names);
			}
		}

		void End()
		{
			if (g_open) {
				if (auto* guard = Util::ActorByID(g_open->guard); guard && g_faction) {
					guard->RemoveFromFaction(g_faction);
				}
			}
			g_open.reset();
			Stage(0);
		}
	}

	void OnDataLoaded()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		g_faction = dh->LookupForm<RE::TESFaction>(EspIds::kAskFaction, EspIds::kPlugin);
		g_stage = dh->LookupForm<RE::TESGlobal>(EspIds::kAskStage, EspIds::kPlugin);
		g_count = dh->LookupForm<RE::TESGlobal>(EspIds::kNameCount, EspIds::kPlugin);
		g_kind = dh->LookupForm<RE::TESGlobal>(EspIds::kAskKind, EspIds::kPlugin);
		g_bribe = dh->LookupForm<RE::TESTopic>(EspIds::kTopicQbribe, EspIds::kPlugin);
		const RE::FormID ids[kNames] = { EspIds::kTopicQnamea, EspIds::kTopicQnameb, EspIds::kTopicQnamec, EspIds::kTopicQnamed,
			EspIds::kTopicQnamee };
		for (int i = 0; i < kNames; ++i) {
			g_names[i] = dh->LookupForm<RE::TESTopic>(ids[i], EspIds::kPlugin);
		}
	}

	bool Ask(RE::Actor* a_guard, Question a_question)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* ui = RE::UI::GetSingleton();
		if (g_open || !a_guard || !g_faction || !g_stage || !g_count || !g_bribe || !ui || ui->GameIsPaused() ||
			ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) || a_guard->IsInCombat()) {
			return false;
		}
		g_bribe->fullName = fmt::format("Perhaps {} gold clears this up.", a_question.bribe).c_str();
		a_guard->AddToFaction(g_faction, 0);
		if (g_kind) {
			g_kind->value = static_cast<float>(a_question.kind);
		}
		Stage(1);
		g_open = Open{ a_guard->GetFormID(), std::move(a_question), {}, std::chrono::steady_clock::now(), false };
		a_guard->ActivateRef(player, 0, nullptr, 1, false);  // as if you had walked up and spoken to them
		return true;
	}

	bool AskSentence(RE::Actor* a_guard, std::function<void(int)> a_chosen, std::function<void()> a_fallback)
	{
		if (g_open || !a_guard || !g_faction || !g_stage || !g_count || a_guard->IsInCombat()) {
			return false;
		}
		Question q;
		q.answer = [a_chosen, a_fallback](int i) {
			if (i == 0 || i == 1 || i == 2) {
				a_chosen(i);
			} else {
				a_fallback();  // walked off: you're still under arrest
			}
		};
		q.fallback = a_fallback;
		a_guard->AddToFaction(g_faction, 0);
		Stage(3);
		g_open = Open{ a_guard->GetFormID(), std::move(q), {}, std::chrono::steady_clock::now(), false, true };
		return true;
	}

	void Said(int a_what)
	{
		if (!g_open) {
			return;
		}
		if (a_what == 11) {  // "it wasn't me": offer the people around
			g_open->who = g_open->q.suspects();
			if (g_open->who.empty()) {
				Util::Notify("There's nobody here to point at.");
				return;
			}
			std::size_t n = 0;
			for (; n < g_open->who.size() && n < kNames; ++n) {
				auto* a = Util::ActorByID(g_open->who[n]);
				if (g_names[n]) {
					g_names[n]->fullName = fmt::format("It was {}.", a ? Util::NameOf(a) : std::string("someone")).c_str();
				}
			}
			Stage(2, n);
			return;
		}
		if (a_what == 15) {
			Stage(1);
			return;
		}
		auto q = std::move(g_open->q);
		auto who = std::move(g_open->who);
		End();
		if (a_what >= 20 && a_what < 20 + static_cast<int>(who.size())) {
			q.named(who[a_what - 20]);
		} else if (a_what >= 10 && a_what <= 14) {
			q.answer(a_what - 10);
		} else if (a_what >= 16 && a_what <= 18) {
			q.answer(a_what - 16);
		}
	}

	void Update()
	{
		if (!g_open) {
			if (g_stage && g_stage->value != 0.0f) {
				Stage(0);  // left over in a save
			}
			return;
		}
		auto* ui = RE::UI::GetSingleton();
		auto* topics = RE::MenuTopicManager::GetSingleton();
		if (g_open->waiting) {
			if (ui && !ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) && !ui->GameIsPaused()) {
				g_open->waiting = false;
				g_open->started = std::chrono::steady_clock::now();
				if (auto* guard = Util::ActorByID(g_open->guard)) {
					guard->ActivateRef(RE::PlayerCharacter::GetSingleton(), 0, nullptr, 1, false);
				}
			}
			return;
		}
		const bool talking = ui && topics && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME);
		if (talking) {
			auto speaker = topics->speaker.get();
			if (speaker && speaker->GetFormID() == g_open->guard) {
				g_open->seen = true;
			}
			return;
		}
		if (g_open->seen) {  // you left without answering
			auto q = std::move(g_open->q);
			End();
			q.answer(4);
		} else if (std::chrono::steady_clock::now() - g_open->started > std::chrono::seconds(3)) {
			auto q = std::move(g_open->q);
			End();
			spdlog::info("The guard's dialogue didn't open: asking with a popup");
			q.fallback();
		}
	}

	void Revert()
	{
		g_open.reset();
		Stage(0);
	}
}
