// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// Attacks and killings: when a violent bounty goes up and no guard saw it, it comes straight back off. The townsfolk
// who saw it have to get to a guard first (stop all of them and nobody ever hears), and then it's a case like any
// other. A theft nobody saw may be missed by its owner later. Creeping about indoors is remembered. In Falkreath,
// opening the dead's resting places in front of someone is a crime.
#include "Watch.h"
#include "Config.h"
#include "Law.h"
#include "Util.h"

namespace Watch
{
	namespace
	{
		constexpr RE::FormID kFalkreath = 0x00028170;

		std::unordered_map<RE::TESFaction*, int> g_violent;
		bool  g_primed = false;
		float g_second = 0.0f;
		float g_noticed = -100.0f;  // seconds on our clock
		float g_clock = 0.0f;
		int   g_stolen = -1;

		bool Sees(RE::Actor* a_who, RE::Actor* a_target)
		{
			bool picked = false;
			return a_who->HasLineOfSight(a_target, picked);
		}

		std::vector<RE::Actor*> Onlookers(float a_radius)
		{
			auto*                   player = RE::PlayerCharacter::GetSingleton();
			std::vector<RE::Actor*> out;
			for (auto* a : Util::Nearby(a_radius)) {
				if (Util::IsPerson(a) && !a->IsPlayerTeammate() && Sees(a, player)) {
					out.push_back(a);
				}
			}
			return out;
		}

		// an attack or a killing just went on your bounty: did a guard see it?
		void Violent(RE::TESFaction* a_hold, int a_before, int a_now)
		{
			auto*      player = RE::PlayerCharacter::GetSingleton();
			const auto seen = Onlookers(3000.0f);
			if (std::any_of(seen.begin(), seen.end(), Util::IsGuard)) {
				return;
			}
			Law::Pending p;
			p.hold = a_hold->GetFormID();
			p.gold = a_now - a_before;
			p.kind = p.gold >= 1000 ? Law::Kind::kMurder : Law::Kind::kAssault;
			p.left = (std::max)(20.0f, Config::Get().townSeconds * 0.66f);
			p.looks = Law::LooksNow();
			std::size_t n = 0;
			for (auto* a : seen) {
				if (n < std::size(p.witnesses) && !Law::WontTell(a)) {
					p.witnesses[n++] = a->GetFormID();
					p.known |= Law::Knows(a) ? 1u : 0u;
				}
			}
			if (n == 0) {
				return;  // nobody we can follow: left as the game had it
			}
			player->SetCrimeGoldValue(a_hold, true, static_cast<std::uint32_t>(a_before));
			g_violent[a_hold] = a_before;
			Law::Get().pending.push_back(p);
			Util::Notify("Someone saw that, and they're going for the guards.");
		}

		void Carry(float a_delta)
		{
			std::erase_if(Law::Get().pending, [a_delta](Law::Pending& p) {
				p.left -= a_delta;
				bool alive = false, arrived = false;
				for (const auto id : p.witnesses) {
					auto* a = Util::ActorByID(id);
					if (!a || a->IsDead()) {
						continue;
					}
					alive = true;
					if (a->Is3DLoaded()) {
						if (auto* guard = Util::NearestGuard(a, 6000.0f)) {
							arrived = arrived || guard->GetPosition().GetDistance(a->GetPosition()) < 250.0f;
							if (!a->IsInCombat()) {
								Util::Papyrus(a, "PathToReference", RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(guard), 1.0f));
							}
						}
					}
				}
				if (!alive) {
					Util::Notify("There's nobody left to tell.");
					return true;
				}
				if (!arrived && p.left > 0.0f) {
					return false;
				}
				Law::Report(p.hold, p.gold, p.kind, p.looks, 0, p.known != 0);
				return true;
			});
		}

		// stolen things on you, by what they're worth, and one owner of them
		int StolenValue(RE::FormID& a_owner)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			int   total = 0;
			for (auto& [object, data] : player->GetInventory()) {
				auto& [count, entry] = data;
				if (count <= 0 || !entry || entry->IsOwnedBy(player, true)) {
					continue;
				}
				if (auto* owner = entry->GetOwner()) {
					a_owner = owner->GetFormID();
					total += count * object->GetGoldValue();
				}
			}
			return total;
		}

		// thefts nobody saw: the owner may notice
		void Missing(float a_now)
		{
			auto&      s = Law::Get();
			auto*      player = RE::PlayerCharacter::GetSingleton();
			RE::FormID owner = 0;
			const int  value = StolenValue(owner);
			const int  more = g_stolen < 0 ? 0 : value - g_stolen;
			g_stolen = value;
			if (more >= 100 && g_clock - g_noticed > 5.0f && s.hold && s.thefts.size() < 8 && Onlookers(3000.0f).empty() &&
				Util::Roll(0, 99) < 35) {
				Law::Theft t;
				t.owner = owner;
				t.hold = s.hold;
				t.value = more;
				t.due = a_now + 0.5f + Util::Roll(0, 100) / 100.0f;
				const auto pos = player->GetPosition();
				t.x = pos.x;
				t.y = pos.y;
				t.z = pos.z;
				t.cell = player->GetParentCell() ? player->GetParentCell()->GetFormID() : 0;
				t.place = Law::PlaceName();
				s.thefts.push_back(t);
			}
			std::erase_if(s.thefts, [&](const Law::Theft& t) {
				if (a_now < t.due) {
					return false;
				}
				Law::Case c;
				c.id = s.nextId++;
				c.hold = t.hold;
				c.day = a_now;
				c.bounty = (std::max)(25, t.value / 2);
				c.owner = t.owner;
				c.looks.faceHidden = 1;  // nobody saw: only the goods can give you away
				c.x = t.x;
				c.y = t.y;
				c.z = t.z;
				c.cell = t.cell;
				c.place = t.place;
				s.cases.push_back(c);
				Util::Notify(fmt::format("Someone has noticed things missing: {}.", Law::Headline(c)));
				return true;
			});
		}

		void ActingOdd(float a_now)
		{
			auto& s = Law::Get();
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* cell = player->GetParentCell();
			if (!cell || !cell->IsInteriorCell() || player->IsInCombat() || !(player->IsSneaking() || player->AsActorState()->IsWeaponDrawn()) ||
				(s.oddCell == cell->GetFormID() && a_now - s.oddDay < 1.0f) || cell->GetOwner() == player->GetActorBase()) {
				return;
			}
			for (auto* a : Onlookers(700.0f)) {
				if (a->GetCrimeFaction() && !a->IsHostileToActor(player) && !a->IsInCombat()) {
					s.oddCell = cell->GetFormID();
					s.oddDay = a_now;
					Util::Notify(fmt::format("{}: \"What are you up to?\"", Util::NameOf(a)));
					return;
				}
			}
		}

		class GraveSink : public RE::BSTEventSink<RE::TESActivateEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_event, RE::BSTEventSource<RE::TESActivateEvent>*) override
			{
				if (!a_event || !a_event->objectActivated || !a_event->actionRef || !a_event->actionRef->IsPlayerRef()) {
					return RE::BSEventNotifyControl::kContinue;
				}
				auto*       base = a_event->objectActivated->GetBaseObject();
				const char* name = base && base->Is(RE::FormType::Container) ? base->GetName() : nullptr;
				const std::string_view n = name ? name : "";
				if (n.find("Coffin") != n.npos || n.find("Urn") != n.npos || n.find("Sarcophagus") != n.npos) {
					SKSE::GetTaskInterface()->AddTask([] {
						auto& s = Law::Get();
						if (s.hold != kFalkreath || !Config::Get().investigations) {
							return;
						}
						for (const auto& c : s.cases) {
							if (c.kind == Law::Kind::kGrave && Law::Open(c)) {
								return;
							}
						}
						for (auto* a : Onlookers(2000.0f)) {
							if (!Law::WontTell(a) && !a->IsHostileToActor(RE::PlayerCharacter::GetSingleton())) {
								Law::Report(s.hold, 200, Law::Kind::kGrave, Law::LooksNow(), 0, Law::Knows(a));
								return;
							}
						}
					});
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void OnDataLoaded()
	{
		static GraveSink graves;
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESActivateEvent>(&graves);
	}

	void Frame(float a_delta)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		g_clock += a_delta;
		std::vector<std::pair<RE::TESFaction*, int>> rose;
		for (auto& entry : player->GetCrimeValue().crimeGoldMap) {
			auto* f = const_cast<RE::TESFaction*>(entry.first);
			if (!f) {
				continue;
			}
			const int  now = static_cast<int>(player->GetViolentCrimeGoldValue(f));
			const auto last = g_violent.find(f);
			const int  before = last != g_violent.end() ? last->second : 0;
			if (g_primed && now > before) {
				rose.push_back({ f, before });
			}
			g_violent[f] = now;
		}
		g_primed = true;
		for (const auto& [f, before] : rose) {
			g_noticed = g_clock;
			if (Config::Get().investigations) {
				Violent(f, before, static_cast<int>(player->GetViolentCrimeGoldValue(f)));
			}
		}
		g_second += a_delta;
		if (g_second >= 1.0f) {
			Carry(g_second);
			g_second = 0.0f;
		}
	}

	void Update(float, float a_now)
	{
		if (!Config::Get().investigations) {
			return;
		}
		Missing(a_now);
		ActingOdd(a_now);
	}

	void Revert()
	{
		g_violent.clear();
		g_primed = false;
		g_stolen = -1;
		g_second = 0.0f;
		g_noticed = -100.0f;
	}

	void Noticed() { g_noticed = g_clock; }

	void Settled(RE::TESFaction* a_hold)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (player && a_hold) {
			g_violent[a_hold] = static_cast<int>(player->GetViolentCrimeGoldValue(a_hold));
		}
	}
}
