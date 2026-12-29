// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// The game keeps each hold's crime prices on its crime faction, so your own prices are simply written there (the
// escape price too: the game charges it itself when you break out). The load order's values are kept to go back to.
#include "Rates.h"

#include "Config.h"
#include "Justice.h"
#include "Law.h"
#include "Util.h"

#include <atomic>
#include <chrono>

namespace Rates
{
	namespace
	{
		constexpr RE::FormID kFactions[kHolds] = { 0x000267EA, 0x000267E3, 0x00029DB0, 0x0002816B, 0x0002816C, 0x0002816D,
			0x0002816E, 0x0002816F, 0x00028170 };
		constexpr RE::FormID kJarlFaction = 0x00050920;

		RE::TESFaction* g_faction[kHolds] = {};
		int             g_base[kHolds][kCrimes] = {};

		std::atomic<RE::FormID>   g_hit{ 0 };  // whoever you last hurt
		std::atomic<std::int64_t> g_hitAt{ 0 };

		std::int64_t Now()
		{
			return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}

		int Read(const RE::TESFaction* a_f, int a_crime)
		{
			const auto& v = a_f->crimeData.crimevalues;
			switch (a_crime) {
			case 0: return v.murderCrimeGold;
			case 1: return v.assaultCrimeGold;
			case 2: return v.trespassCrimeGold;
			case 3: return v.pickpocketCrimeGold;
			case 4: return static_cast<int>(std::lround(v.stealCrimeGoldMult * 100.0f));
			case 5: return v.escapeCrimeGold;
			default: return v.werewolfCrimeGold;
			}
		}

		void Write(RE::TESFaction* a_f, int a_crime, int a_value)
		{
			auto&      v = a_f->crimeData.crimevalues;
			const auto gold = static_cast<std::uint16_t>(std::clamp(a_value, 0, 60000));
			switch (a_crime) {
			case 0: v.murderCrimeGold = gold; break;
			case 1: v.assaultCrimeGold = gold; break;
			case 2: v.trespassCrimeGold = gold; break;
			case 3: v.pickpocketCrimeGold = gold; break;
			case 4: v.stealCrimeGoldMult = static_cast<float>(gold) / 100.0f; break;
			case 5: v.escapeCrimeGold = gold; break;
			default: v.werewolfCrimeGold = gold; break;
			}
		}

		class HitSink : public RE::BSTEventSink<RE::TESHitEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent* a_event, RE::BSTEventSource<RE::TESHitEvent>*) override
			{
				if (a_event && a_event->cause && a_event->cause->IsPlayerRef() && a_event->target) {
					if (auto* a = a_event->target->As<RE::Actor>(); a && Util::IsPerson(a)) {
						g_hit = a->GetFormID();
						g_hitAt = Now();
					}
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		// how much the law cares about whoever that was: a multiple of the usual price
		float Standing(RE::Actor* a)
		{
			if (!a) {
				return 1.0f;
			}
			if (auto* jarls = RE::TESForm::LookupByID<RE::TESFaction>(kJarlFaction); jarls && a->IsInFaction(jarls)) {
				return 4.0f;
			}
			if (Util::NameOf(a) == "Beggar") {
				return 0.5f;
			}
			if (Util::IsGuard(a)) {
				return 2.0f;
			}
			auto* clothes = a->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kBody);
			if (clothes && clothes->HasKeywordString("ClothingRich")) {
				return 2.0f;
			}
			return clothes && clothes->HasKeywordString("ClothingPoor") ? 0.5f : 1.0f;
		}

		std::uint32_t Murders(RE::FormID a_hold)
		{
			for (const auto& [hold, n] : Law::Get().murders) {
				if (hold == a_hold) {
					return n;
				}
			}
			return 0;
		}

		// bounties too small to chase wear away, a day at a time
		void Fade(float a_now)
		{
			auto& s = Law::Get();
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (s.faded <= 0.0f || s.faded > a_now) {
				s.faded = a_now;
				return;
			}
			const int days = static_cast<int>(a_now - s.faded);
			if (days < 1) {
				return;
			}
			s.faded += static_cast<float>(days);
			const auto& set = Config::Get();
			if (!set.fade || player->GetPlayerRuntimeData().currentPrisonFaction) {
				return;
			}
			for (int h = 0; h < kHolds; ++h) {
				auto* f = g_faction[h];
				const int total = f ? static_cast<int>(player->GetCrimeGoldValue(f)) : 0;
				if (total <= 0 || total > set.fadeMax) {
					continue;
				}
				const int violent = static_cast<int>(player->GetViolentCrimeGoldValue(f));
				const int calm = (std::max)(0, total - violent);
				int       off = (std::min)(total, set.fadePerDay * days);
				const int fromCalm = (std::min)(off, calm);
				off -= fromCalm;
				player->SetCrimeGoldValue(f, false, static_cast<std::uint32_t>(calm - fromCalm));
				player->SetCrimeGoldValue(f, true, static_cast<std::uint32_t>((std::max)(0, violent - off)));
				Justice::Settled(f);
				spdlog::info("Bounty in {} faded from {} to {}", kHoldNames[h], total, player->GetCrimeGoldValue(f));
				if (player->GetCrimeGoldValue(f) == 0) {
					Util::Notify(fmt::format("Your small bounty in {} has been forgotten.", kHoldNames[h]));
				}
			}
		}
	}

	void OnDataLoaded()
	{
		for (int h = 0; h < kHolds; ++h) {
			g_faction[h] = RE::TESForm::LookupByID<RE::TESFaction>(kFactions[h]);
			for (int c = 0; g_faction[h] && c < kCrimes; ++c) {
				g_base[h][c] = Read(g_faction[h], c);
			}
		}
		Apply();
		static HitSink hits;
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESHitEvent>(&hits);
	}

	int Price(int a_hold, int a_crime)
	{
		const auto& set = Config::Get();
		const int   own = set.prices[a_hold][a_crime];
		if (own >= 0) {
			return own;
		}
		return a_crime == 5 ? set.escapeGold : g_base[a_hold][a_crime];
	}

	void Apply()
	{
		for (int h = 0; h < kHolds; ++h) {
			for (int c = 0; g_faction[h] && c < kCrimes; ++c) {
				Write(g_faction[h], c, Price(h, c));
			}
		}
	}

	int MurderPrice(RE::TESFaction* a_hold)
	{
		const int gold = a_hold ? a_hold->crimeData.crimevalues.murderCrimeGold : 0;
		return gold > 0 ? gold : 1000;
	}

	int Surcharge(RE::TESFaction* a_hold, int a_gold, bool a_murder)
	{
		const auto& set = Config::Get();
		const auto  id = a_hold->GetFormID();
		if (std::find(std::begin(kFactions), std::end(kFactions), id) == std::end(kFactions)) {
			return 0;
		}
		float factor = 1.0f;
		if (set.victimStatus && g_hit && Now() - g_hitAt < 15) {
			factor = Standing(Util::ActorByID(g_hit));
		}
		if (a_murder) {
			if (set.repeatMurder) {
				factor *= 1.0f + 0.25f * static_cast<float>((std::min)(Murders(id), 4u));
			}
			auto& list = Law::Get().murders;
			auto  it = std::find_if(list.begin(), list.end(), [&](const auto& x) { return x.first == id; });
			if (it == list.end()) {
				list.push_back({ id, 1 });
			} else {
				++it->second;
			}
		}
		const int extra = static_cast<int>(static_cast<float>(a_gold) * factor) - a_gold;
		if (extra != 0) {
			spdlog::info("{} gold {} priced x{:.2f}: {:+} gold", a_gold, a_murder ? "murder" : "assault", factor, extra);
		}
		return extra;
	}

	void Update(float a_now) { Fade(a_now); }

	std::string Ledger()
	{
		auto*       player = RE::PlayerCharacter::GetSingleton();
		const auto& s = Law::Get();
		std::string out;
		for (int h = 0; h < kHolds; ++h) {
			auto* f = g_faction[h];
			if (!f || f->GetFormID() != s.hold) {
				continue;  // only the hold you're in
			}
			const int   bounty = static_cast<int>(player->GetCrimeGoldValue(f));
			const auto  id = f->GetFormID();
			const auto  times = Law::Convictions(id);
			const auto  killed = Murders(id);
			std::string cases;
			for (const auto& c : s.cases) {
				if (c.hold == id && Law::Open(c)) {
					cases += fmt::format("\n   Looking into the {}{}", Law::Headline(c),
						c.stage == Law::Stage::kSuspect ? " (you're a suspect)" : "");
				}
			}
			if (bounty <= 0 && !times && !killed && cases.empty()) {
				continue;
			}
			out += fmt::format("{}{}: {} gold bounty", out.empty() ? "" : "\n", kHoldNames[h], bounty);
			if (times) {
				out += fmt::format(", wanted {} time{}", times, times == 1 ? "" : "s");
			}
			if (killed) {
				out += fmt::format(", {} killing{}", killed, killed == 1 ? "" : "s");
			}
			out += cases;
		}
		for (int h = 0; h < kHolds; ++h) {
			if (g_faction[h] && g_faction[h]->GetFormID() == s.hold) {
				return out.empty() ? fmt::format("{} has nothing on you.", kHoldNames[h]) : out;
			}
		}
		return "You're in no hold's jurisdiction here.";
	}

	void ShowLedger()
	{
		Util::Ask(Ledger(), { "Close" }, [](int) {}, "Crime ledger");
	}
}
