// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
#include "Court.h"

#include "EspIds.h"
#include "Justice.h"
#include "Law.h"
#include "Util.h"
#include "Renown.h"

#include <chrono>

namespace Court
{
	namespace
	{
		constexpr RE::FormID kJarlFaction = 0x00050920, kImperialSide = 0x0002BF9A, kStormcloakSide = 0x0002BF9B;
		constexpr RE::FormID kArgonian = 0x013740, kDarkElf = 0x013742, kKhajiit = 0x013745;
		constexpr int kNames = 5, kWitnesses = 2;
		constexpr std::int32_t kWage = 500, kFix = 750;

		struct Trial
		{
			RE::FormID                            jarl = 0;
			RE::FormID                            hold = 0;
			std::uint32_t                         id = 0;  // the case
			int                                   defence = 0;
			std::vector<RE::FormID>               called, listed;
			std::int32_t                          calm = 0, violent = 0;  // your bounty, set aside while you're heard
			std::function<void()>                 refused;  // brought from an arrest
			std::chrono::steady_clock::time_point started;
			bool                                  seen = false, waiting = false;
		};
		std::optional<Trial>       g_trial;
		std::vector<std::uint32_t> g_judged;  // cases the Jarl has ruled on: no second hearing

		RE::TESFaction* g_jarls = nullptr;
		RE::TESFaction* g_bench = nullptr;    // ours: the Jarl hearing you
		RE::TESFaction* g_friend = nullptr;   // ours: the guard you pay
		RE::TESGlobal*  g_canStand = nullptr;
		RE::TESGlobal*  g_stage = nullptr;    // 1: your plea, 2: the names
		RE::TESGlobal*  g_names = nullptr;
		RE::TESGlobal*  g_canHire = nullptr;
		RE::TESGlobal*  g_canHear = nullptr;
		RE::TESTopic*   g_pay = nullptr;
		RE::TESTopic*   g_name[kNames]{};

		void Set(RE::TESGlobal* a_global, float a_value)
		{
			if (a_global) {
				a_global->value = a_value;
			}
		}

		RE::PlayerCharacter* Player() { return RE::PlayerCharacter::GetSingleton(); }
		RE::TESBoundObject*  Gold() { return RE::TESForm::LookupByID<RE::TESBoundObject>(0xF); }

		Law::Case* Find(std::uint32_t a_id)
		{
			for (auto& c : Law::Get().cases) {
				if (c.id == a_id) {
					return &c;
				}
			}
			return nullptr;
		}

		// the worst thing they could try you for in this hold
		Law::Case* Triable(RE::FormID a_hold)
		{
			Law::Case* best = nullptr;
			for (auto& c : Law::Get().cases) {
				if (c.hold == a_hold && (c.stage == Law::Stage::kWanted || c.stage == Law::Stage::kSuspect) && Law::SeverityOf(c.kind) > 0 &&
					std::find(g_judged.begin(), g_judged.end(), c.id) == g_judged.end() &&
					(!best || Law::SeverityOf(c.kind) > Law::SeverityOf(best->kind))) {
					best = &c;
				}
			}
			return best;
		}

		// how much harder this Jarl is on you: the other side of the war, and Ulfric with those he has no love for
		float Harshness(RE::Actor* a_jarl)
		{
			float      h = 1.0f;
			const int  side = Law::WarSide();
			const bool imperial = Util::PlayerIn(kImperialSide), stormcloak = Util::PlayerIn(kStormcloakSide);
			if ((side == 1 && stormcloak) || (side == 2 && imperial)) {
				h += 0.5f;
			}
			const char* name = a_jarl ? a_jarl->GetName() : nullptr;
			auto*       race = Player()->GetRace();
			const auto  r = race ? race->GetFormID() : 0;
			if (name && std::string_view(name) == "Ulfric Stormcloak" && (r == kKhajiit || r == kArgonian || r == kDarkElf)) {
				h += 0.5f;
			}
			return h;
		}

		int Standing(RE::Actor* a)  // how they feel about you: 4 lover ... -4 sworn enemy
		{
			auto* them = a->GetActorBase();
			auto* me = Player()->GetActorBase();
			auto* r = them && me ? RE::BGSRelationship::GetRelationship(them, me) : nullptr;
			return r ? 4 - static_cast<int>(r->level.underlying()) : 0;
		}

		// who you could call: whoever travels with you, then people of this hold who think something of you, good or bad
		std::vector<RE::FormID> Witnesses()
		{
			std::vector<std::pair<int, RE::FormID>> found;
			RE::ProcessLists::GetSingleton()->ForAllActors([&](RE::Actor* a) {
				if (!a || a == Player() || a->IsDead() || a->IsDisabled() || !Util::IsPerson(a) || a->GetFormID() == g_trial->jarl ||
					std::find(g_trial->called.begin(), g_trial->called.end(), a->GetFormID()) != g_trial->called.end()) {
					return RE::BSContainer::ForEachResult::kContinue;
				}
				auto*     crime = a->GetCrimeFaction();
				const int rank = Standing(a);
				const int weight = a->IsPlayerTeammate() ? 100 : crime && crime->GetFormID() == g_trial->hold && rank != 0 ? std::abs(rank) * 10 + (rank > 0) : 0;
				if (weight > 0) {
					found.push_back({ weight, a->GetFormID() });
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			std::sort(found.rbegin(), found.rend());
			std::vector<RE::FormID> who;
			for (std::size_t i = 0; i < found.size() && i < kNames; ++i) {
				who.push_back(found[i].second);
			}
			return who;
		}

		void Call(RE::Actor* a)
		{
			const int  rank = a->IsPlayerTeammate() ? (std::max)(3, Standing(a)) : Standing(a);
			const auto name = Util::NameOf(a);
			const int  roll = Util::Roll(0, 99);
			g_trial->called.push_back(a->GetFormID());
			if (rank >= 3) {
				g_trial->defence += 35;
				Util::Notify(fmt::format("{} swears you were with them the whole time.", name));
			} else if (rank == 2 || (rank == 1 && roll < 75)) {
				g_trial->defence += rank == 2 ? 25 : 20;
				Util::Notify(fmt::format("{} says you were with them.", name));
			} else if (rank >= 0) {
				Util::Notify(fmt::format("{} can't honestly say where you were.", name));
			} else {
				g_trial->defence -= 25;
				Util::Notify(fmt::format("{} says they saw you there, and they're glad to say it.", name));
			}
		}

		void Bounty(std::int32_t a_calm, std::int32_t a_violent)
		{
			if (auto* hold = RE::TESForm::LookupByID<RE::TESFaction>(g_trial->hold)) {
				Player()->SetCrimeGoldValue(hold, false, (std::max)(0, a_calm));
				Player()->SetCrimeGoldValue(hold, true, (std::max)(0, a_violent));
				Justice::Settled(hold);
			}
		}

		void Leave()
		{
			if (g_trial) {
				if (auto* jarl = Util::ActorByID(g_trial->jarl); jarl && g_bench) {
					jarl->RemoveFromFaction(g_bench);
				}
			}
			g_trial.reset();
			Set(g_stage, 0);
			Set(g_names, 0);
		}

		// no verdict: you walked off, or it never got going
		void Abandon()
		{
			if (!g_trial) {
				return;
			}
			Bounty(g_trial->calm, g_trial->violent);
			auto refused = std::move(g_trial->refused);
			Leave();
			Util::Notify("The Jarl will not forget that you walked out.");
			if (refused) {
				refused();
			}
		}

		// the case's share of your bounty comes off (it was added when you became wanted)
		void Forgive(const Law::Case& c)
		{
			if (c.stage != Law::Stage::kWanted) {
				return;
			}
			const auto from_violent = (std::min)(g_trial->violent, c.bounty);
			g_trial->violent -= from_violent;
			g_trial->calm = (std::max)(0, g_trial->calm - (c.bounty - from_violent));
		}

		void Convict(Law::Case& c, float a_harsh)
		{
			auto*      hold = RE::TESForm::LookupByID<RE::TESFaction>(c.hold);
			const bool violent = c.kind == Law::Kind::kAssault || c.kind == Law::Kind::kMurder;
			const auto extra = static_cast<std::int32_t>(c.bounty * (a_harsh - 1.0f));
			g_judged.push_back(c.id);
			Renown::Deed(c.hold, "the Jarl found you guilty", -6);
			Bounty(g_trial->calm, g_trial->violent);
			Law::MakeWanted(c, "Guilty.");
			Leave();
			if (hold) {
				if (extra > 0) {
					Player()->ModCrimeGoldValue(hold, violent, extra);
					Justice::Settled(hold);
					Util::Notify("The Jarl makes an example of you.");
				}
				Justice::Arrest(hold);
			}
		}

		// falsely accused, someone who can't stand you may step up and swear they saw you do it
		int Liar(const Law::Case& c)
		{
			if (!c.innocent) {
				return 0;
			}
			std::vector<RE::Actor*> foes;
			RE::ProcessLists::GetSingleton()->ForAllActors([&](RE::Actor* a) {
				auto* crime = a && a != Player() ? a->GetCrimeFaction() : nullptr;
				if (crime && crime->GetFormID() == c.hold && !a->IsDead() && !a->IsDisabled() && a->GetFormID() != g_trial->jarl &&
					Util::IsPerson(a) && Standing(a) < 0 &&
					std::find(g_trial->called.begin(), g_trial->called.end(), a->GetFormID()) == g_trial->called.end()) {
					foes.push_back(a);
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			if (foes.empty() || Util::Roll(0, 99) >= 50) {  // "sometimes"
				return 0;
			}
			auto* a = foes[Util::Roll(0, static_cast<int>(foes.size()) - 1)];
			Util::Notify(fmt::format("{} steps forward: \"I saw them do it!\" It's a lie.", Util::NameOf(a)));
			return 25;
		}

		void Verdict(int a_plea)  // 0 innocent, 1 settle, 2 confess
		{
			auto* jarl = Util::ActorByID(g_trial->jarl);
			auto* c = Find(g_trial->id);
			if (!c) {
				Abandon();
				return;
			}
			const float harsh = Harshness(jarl);
			auto*       player = Player();
			if (a_plea == 1) {
				const auto price = static_cast<std::int32_t>((std::max)(500, c->bounty * 3) * harsh);
				if (player->GetGoldAmount() < price) {
					Util::Notify("You can't cover it, and the Jarl has no patience for promises.");
					Abandon();
					return;
				}
				player->RemoveItem(Gold(), price, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
				Forgive(*c);
				c->stage = Law::Stage::kClosed;
				Renown::Deed(c->hold, "you bought your way out before the Jarl", -2);
				Bounty(g_trial->calm, g_trial->violent);
				Leave();
				Util::Notify("The Jarl accepts your settlement. The matter is closed.");
				return;
			}
			if (a_plea == 2) {
				const auto half = static_cast<std::int32_t>(c->bounty * harsh / 2.0f);
				if (player->GetGoldAmount() >= half) {
					player->RemoveItem(Gold(), half, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
					Forgive(*c);
					c->stage = Law::Stage::kClosed;
					const auto a_hold = c->hold;
					Bounty(g_trial->calm, g_trial->violent);
					Leave();
					Util::Notify(fmt::format("For your honesty the Jarl halves it: {} gold, and you walk free.", half));
					Renown::Deed(a_hold, "you owned up before the Jarl", 2);
					return;
				}
				Convict(*c, 1.0f);
				return;
			}
			int evidence = 35 + static_cast<int>((std::min)(c->suspicion, 100.0f) * 0.3f) + (Law::Proof(*c) ? 30 : 0) +
				(c->stage == Law::Stage::kWanted ? 15 : 0) + static_cast<int>((std::min)(Law::Convictions(c->hold), 3u)) * 10 +
				(harsh > 1.0f ? 15 : 0) + Liar(*c);
			const int speech = static_cast<int>(player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeech));
			const int defence = g_trial->defence + Renown::Standing(c->hold) * 10 + speech / 3 + (c->innocent ? 25 : 0) + (Law::Thane(c->hold) ? 15 : 0);
			const int chance = std::clamp(evidence - defence, 5, 95);
			spdlog::info("Trial of case {}: {} against, {} for", c->id, evidence, defence);
			if (Util::Roll(0, 99) < chance) {
				Convict(*c, harsh);
				return;
			}
			Forgive(*c);
			c->stage = Law::Stage::kClosed;
			Renown::Deed(c->hold, "the Jarl cleared you", 3);
			Bounty(g_trial->calm, g_trial->violent);
			Leave();
			Util::Notify("Not guilty. The Jarl dismisses the charge.");
		}

		bool Begin(RE::Actor* a_jarl, RE::TESFaction* a_hold, std::function<void()> a_refused)
		{
			auto* c = a_hold ? Triable(a_hold->GetFormID()) : nullptr;
			if (!c || !a_jarl || !g_bench) {
				return false;
			}
			Trial t;
			t.jarl = a_jarl->GetFormID();
			t.hold = a_hold->GetFormID();
			t.id = c->id;
			const auto violent = Player()->GetViolentCrimeGoldValue(a_hold);
			const auto total = Player()->GetCrimeGoldValue(a_hold);
			t.violent = violent;
			t.calm = total > violent ? total - violent : 0;
			t.refused = std::move(a_refused);
			t.started = std::chrono::steady_clock::now();
			g_trial = std::move(t);
			Bounty(0, 0);
			a_jarl->AddToFaction(g_bench, 0);
			if (g_pay) {
				g_pay->fullName = fmt::format("I'll pay a settlement. ({} gold)",
					static_cast<std::int32_t>((std::max)(500, c->bounty * 3) * Harshness(a_jarl))).c_str();
			}
			Set(g_stage, 1);
			Util::Notify(fmt::format("You stand accused: {}.", Law::Headline(*c)));
			return true;
		}

		RE::Actor* JarlOf(RE::FormID a_hold)
		{
			RE::Actor* jarl = nullptr;
			RE::ProcessLists::GetSingleton()->ForAllActors([&](RE::Actor* a) {
				auto* crime = a ? a->GetCrimeFaction() : nullptr;
				if (crime && crime->GetFormID() == a_hold && g_jarls && a->IsInFaction(g_jarls) && !a->IsDead() && !a->IsDisabled()) {
					jarl = a;
					return RE::BSContainer::ForEachResult::kStop;
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			return jarl;
		}

		void Watch()
		{
			auto* ui = RE::UI::GetSingleton();
			auto* topics = RE::MenuTopicManager::GetSingleton();
			if (!g_trial || !ui || !topics) {
				return;
			}
			const auto waited = std::chrono::steady_clock::now() - g_trial->started;
			auto*      jarl = Util::ActorByID(g_trial->jarl);
			if (g_trial->waiting) {  // brought from an arrest: speak once you're both there
				if (jarl && jarl->Is3DLoaded() && !ui->GameIsPaused() && !ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) &&
					jarl->GetPosition().GetDistance(Player()->GetPosition()) < 600.0f && waited > std::chrono::seconds(3)) {
					g_trial->waiting = false;
					g_trial->started = std::chrono::steady_clock::now();
					jarl->ActivateRef(Player(), 0, nullptr, 1, false);
				} else if (waited > std::chrono::seconds(30)) {
					Abandon();
				}
				return;
			}
			if (ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) {
				auto speaker = topics->speaker.get();
				if (speaker && speaker->GetFormID() == g_trial->jarl) {
					g_trial->seen = true;
				}
			} else if (g_trial->seen || waited > std::chrono::seconds(8)) {
				Abandon();
			}
		}

		// ------------------------------------------------------------ the guard you pay
		void Payroll(float a_now)
		{
			auto& s = Law::Get();
			auto* guard = s.payroll ? Util::ActorByID(s.payroll) : nullptr;
			if (s.payroll && (a_now >= s.payrollUntil || (guard && guard->IsDead()))) {
				if (guard && g_friend) {
					guard->RemoveFromFaction(g_friend);
				}
				Util::Notify("Your arrangement in the watch is over.");
				s.payroll = 0;
			}
			Set(g_canHire, !s.payroll && Player()->GetGoldAmount() >= kWage ? 1.0f : 0.0f);
			if (!s.payroll) {
				return;
			}
			for (const auto& c : s.cases) {
				if (c.hold == s.payrollHold && c.id > s.payrollTold && (c.stage == Law::Stage::kSuspect || c.stage == Law::Stage::kWanted)) {
					s.payrollTold = c.id;
					Util::Notify(fmt::format("Word from your man in the watch: they're looking at you for {}.", Law::Headline(c)));
					break;
				}
			}
		}

		void Hire(RE::Actor* a_guard)
		{
			auto& s = Law::Get();
			auto* hold = a_guard->GetCrimeFaction();
			if (!hold) {  // some guards name no hold of their own: it's the one you're standing in
				hold = RE::TESForm::LookupByID<RE::TESFaction>(s.hold);
			}
			spdlog::info("Hiring {}: hold {:X}, gold {}, already paying {:X}", Util::NameOf(a_guard), hold ? hold->GetFormID() : 0,
				Player()->GetGoldAmount(), s.payroll);
			if (s.payroll) {
				Util::Notify("You're already paying someone in the watch.");
				return;
			}
			if (!hold) {
				Util::Notify("\"Not here. I don't answer to any hold.\"");
				return;
			}
			if (Player()->GetGoldAmount() < kWage) {
				Util::Notify("\"Come back with 500 gold.\"");
				return;
			}
			Player()->RemoveItem(Gold(), kWage, RE::ITEM_REMOVE_REASON::kRemove, nullptr, a_guard);
			s.payroll = a_guard->GetFormID();
			s.payrollHold = hold->GetFormID();
			s.payrollUntil = Util::Days() + 7.0f;
			if (g_friend) {
				a_guard->AddToFaction(g_friend, 0);
			}
			Util::Notify(fmt::format("{} is on your payroll for a week.", Util::NameOf(a_guard)));
		}

		void Fix(RE::Actor* a_guard)
		{
			auto& s = Law::Get();
			Law::Case* open = nullptr;
			for (auto& c : s.cases) {
				if (c.hold == s.payrollHold && Law::Open(c)) {
					open = &c;  // the newest
				}
			}
			if (!open) {
				Util::Notify("\"There's nothing on the books to lose.\"");
				return;
			}
			if (Player()->GetGoldAmount() < kFix) {
				Util::Notify("\"Come back with the full sum.\"");
				return;
			}
			Player()->RemoveItem(Gold(), kFix, RE::ITEM_REMOVE_REASON::kRemove, nullptr, a_guard);
			if (Util::Roll(0, 99) < 10) {
				if (g_friend) {
					a_guard->RemoveFromFaction(g_friend);
				}
				s.payroll = 0;
				Renown::Deed(open->hold, "you were caught paying off the watch", -5);
				Law::MakeWanted(*open, fmt::format("{} sold you out.", Util::NameOf(a_guard)));
				return;
			}
			open->stage = Law::Stage::kClosed;
			Util::Notify("The evidence goes missing.");
		}
	}

	void OnDataLoaded()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		g_jarls = RE::TESForm::LookupByID<RE::TESFaction>(kJarlFaction);
		g_bench = dh->LookupForm<RE::TESFaction>(EspIds::kTrialFaction, EspIds::kPlugin);
		g_friend = dh->LookupForm<RE::TESFaction>(EspIds::kPayrollFaction, EspIds::kPlugin);
		g_canStand = dh->LookupForm<RE::TESGlobal>(EspIds::kCanStand, EspIds::kPlugin);
		g_stage = dh->LookupForm<RE::TESGlobal>(EspIds::kTrialStage, EspIds::kPlugin);
		g_names = dh->LookupForm<RE::TESGlobal>(EspIds::kTrialNames, EspIds::kPlugin);
		g_canHire = dh->LookupForm<RE::TESGlobal>(EspIds::kCanHire, EspIds::kPlugin);
		g_canHear = dh->LookupForm<RE::TESGlobal>(EspIds::kCanHear, EspIds::kPlugin);
		g_pay = dh->LookupForm<RE::TESTopic>(EspIds::kTopicQtpay, EspIds::kPlugin);
		const RE::FormID ids[kNames] = { EspIds::kTopicQtnamea, EspIds::kTopicQtnameb, EspIds::kTopicQtnamec, EspIds::kTopicQtnamed,
			EspIds::kTopicQtnamee };
		for (int i = 0; i < kNames; ++i) {
			g_name[i] = dh->LookupForm<RE::TESTopic>(ids[i], EspIds::kPlugin);
		}
	}

	void Update(float a_now)
	{
		Watch();
		if (!g_trial && g_stage && g_stage->value != 0.0f) {
			Set(g_stage, 0);  // left over in a save
		}
		const bool can = !g_trial && Triable(Law::Get().hold);
		Set(g_canStand, can ? 1.0f : 0.0f);
		Set(g_canHear, can && JarlOf(Law::Get().hold) ? 1.0f : 0.0f);
		Payroll(a_now);
	}

	void Revert()
	{
		g_trial.reset();
		g_judged.clear();
		Set(g_stage, 0);
		Set(g_names, 0);
	}

	void Said(RE::Actor* a_speaker, int a_what)
	{
		if (a_what == 41 && a_speaker) {
			Hire(a_speaker);
		} else if (a_what == 42 && a_speaker) {
			Fix(a_speaker);
		} else if (a_what == 30 && a_speaker && !g_trial) {
			auto* hold = a_speaker->GetCrimeFaction();
			if (Begin(a_speaker, hold, {})) {
				g_trial->seen = true;
			}
		} else if (!g_trial) {
			return;
		} else if (a_what == 31) {
			Verdict(0);
		} else if (a_what == 32) {
			Verdict(1);
		} else if (a_what == 34) {
			Verdict(2);
		} else if (a_what == 33) {
			g_trial->listed = g_trial->called.size() < kWitnesses ? Witnesses() : std::vector<RE::FormID>{};
			if (g_trial->listed.empty()) {
				Util::Notify("There's no one else you can call.");
				return;
			}
			for (std::size_t i = 0; i < g_trial->listed.size(); ++i) {
				auto* a = Util::ActorByID(g_trial->listed[i]);
				if (g_name[i]) {
					g_name[i]->fullName = fmt::format("I call {}.", a ? Util::NameOf(a) : std::string("a witness")).c_str();
				}
			}
			Set(g_names, static_cast<float>(g_trial->listed.size()));
			Set(g_stage, 2);
		} else if (a_what >= 35 && a_what < 35 + static_cast<int>(g_trial->listed.size())) {
			if (auto* a = Util::ActorByID(g_trial->listed[a_what - 35])) {
				Call(a);
			}
			Set(g_stage, 1);
		} else if (a_what == 40) {
			Set(g_stage, 1);
		}
	}

	void Hearing(RE::TESFaction* a_hold, std::function<void()> a_refused)
	{
		auto* jarl = a_hold ? JarlOf(a_hold->GetFormID()) : nullptr;
		if (g_trial || !jarl || !Begin(jarl, a_hold, a_refused)) {
			a_refused();
			return;
		}
		g_trial->waiting = true;
		Util::Notify("The guards march you before the Jarl.");
		Player()->MoveTo(jarl);
	}
}
