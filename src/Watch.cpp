// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// Attacks and killings: when a violent bounty goes up and no guard saw it, it comes straight back off. The townsfolk
// who saw it have to get to a guard first (stop all of them and nobody ever hears), and then it's a case like any
// other. A theft nobody saw may be missed by its owner later. Creeping about indoors is remembered. In Falkreath,
// opening the dead's resting places in front of someone is a crime.
#include "Watch.h"
#include "Config.h"
#include "Hush.h"
#include "Justice.h"
#include "Law.h"
#include "Rates.h"
#include "Util.h"

namespace Watch
{
	namespace
	{
		constexpr RE::FormID kFalkreath = 0x00028170;
		constexpr RE::FormID kHeimskr = 0x0001A682;

		struct Arrest  // the Justiciars are on their way
		{
			RE::FormID      hold = 0;
			float           left = -1.0f;  // real seconds; below zero: nobody's coming
			RE::ActorHandle seer;          // a Thalmor who saw it themselves
		};
		Arrest g_arrest;
		float  g_released = -10.0f;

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
		void Violent(RE::TESFaction* a_hold, int a_before, int a_now, bool a_murder)
		{
			auto*      player = RE::PlayerCharacter::GetSingleton();
			const auto seen = Onlookers(3000.0f);
			if (std::any_of(seen.begin(), seen.end(), Util::IsGuard)) {
				return;
			}
			Law::Pending p;
			p.hold = a_hold->GetFormID();
			p.gold = a_now - a_before;
			p.kind = a_murder ? Law::Kind::kMurder : Law::Kind::kAssault;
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
				// while you're talking to one of them, nobody gets any closer
				auto*       ui = RE::UI::GetSingleton();
				auto*       topics = RE::MenuTopicManager::GetSingleton();
				RE::FormID  talking = 0;
				if (ui && topics && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) {
					if (auto ref = topics->speaker.get()) {
						talking = ref->GetFormID();
					}
				}
				if (talking && std::find(std::begin(p.witnesses), std::end(p.witnesses), talking) != std::end(p.witnesses)) {
					return false;
				}
				p.left -= a_delta;
				bool alive = false, arrived = false;
				for (const auto id : p.witnesses) {
					auto* a = Util::ActorByID(id);
					if (!a || a->IsDead()) {
						continue;
					}
					alive = true;
					Hush::Offer(a);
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
					if (std::any_of(std::begin(p.witnesses), std::end(p.witnesses), [](RE::FormID id) { return id != 0; })) {
						Util::Notify("There's nobody left to tell.");
					}
					return true;
				}
				if (!arrived && p.left > 0.0f) {
					return false;
				}
				for (const auto id : p.witnesses) {
					Hush::Withdraw(Util::ActorByID(id));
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


		// somewhere people would miss their things: homes, businesses, inns, settlements and army camps.
		// Never a dungeon or fort, and not out in the wilds.
		bool Missed(const RE::BGSLocation* a_here)
		{
			for (auto* loc = a_here; loc; loc = loc->parentLoc) {
				if (loc->HasKeywordString("LocTypeDungeon") || loc->HasKeywordString("LocTypeMilitaryFort")) {
					return false;
				}
			}
			for (auto* loc = a_here; loc; loc = loc->parentLoc) {
				for (const char* k : { "LocTypeHouse", "LocTypePlayerHouse", "LocTypeDwelling", "LocTypeStore", "LocTypeInn",
						 "LocTypeHabitation", "LocTypeTemple", "LocTypeGuild", "LocTypeFarm", "LocTypeLumberMill", "LocTypeMilitaryCamp" }) {
					if (loc->HasKeywordString(k)) {
						return true;
					}
				}
			}
			return false;
		}

		// your own property: a cell that belongs to you or your household (estates added by mods do this), or a player home
		bool Yours(const RE::TESObjectCELL* a_cell, const RE::BGSLocation* a_here)
		{
			constexpr RE::FormID kPlayerFaction = 0x00000DB1;
			if (auto* owner = a_cell ? const_cast<RE::TESObjectCELL*>(a_cell)->GetOwner() : nullptr) {
				if (owner == RE::PlayerCharacter::GetSingleton()->GetActorBase() || owner->GetFormID() == kPlayerFaction) {
					return true;
				}
			}
			for (auto* loc = a_here; loc; loc = loc->parentLoc) {
				if (loc->HasKeywordString("LocTypePlayerHouse")) {
					return true;
				}
			}
			return false;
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
			if (more >= 100 && g_clock - g_noticed > 5.0f && s.hold && s.thefts.size() < 8 && Missed(player->GetCurrentLocation()) &&
				!Yours(player->GetParentCell(), player->GetCurrentLocation()) &&
				Onlookers(3000.0f).empty() &&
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
			// nothing goes "missing" from your own home: drop any an older version opened there
			const auto at_home = [](RE::FormID a_cell) {
				return a_cell && Yours(RE::TESForm::LookupByID<RE::TESObjectCELL>(a_cell), nullptr);
			};
			std::erase_if(s.thefts, [&](const Law::Theft& t) { return at_home(t.cell); });
			for (auto& c : s.cases) {
				if (c.kind == Law::Kind::kSteal && c.looks.faceHidden && !c.innocent && c.stage != Law::Stage::kClosed && at_home(c.cell)) {
					c.stage = Law::Stage::kClosed;
					spdlog::info("Dropped case {}: {} is your own property", c.id, c.place);
				}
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

		bool Thalmor(RE::Actor* a)
		{
			const auto name = Util::NameOf(a);
			return name.find("Thalmor") != std::string::npos || name == "Elenwen" || name == "Ondolemar" || name == "Ancano";
		}

		constexpr int kTipChance = 25;          // percent
		constexpr int kImperialTipChance = 45;  // while the Empire enforces the ban

		// a Thalmor who sees it acts at once; anyone else who sees may go and tip them off,
		// more readily in an Imperial hold while the war runs
		void Worship()
		{
			auto&      s = Law::Get();
			auto*      player = RE::PlayerCharacter::GetSingleton();
			const bool strict = !Law::WarOver() && Law::WarSide() == 1;
			if (!Config::Get().talos || !s.hold || g_arrest.left >= 0.0f) {
				return;
			}
			RE::Actor* seer = nullptr;
			RE::Actor* teller = nullptr;
			for (auto* a : Onlookers(2500.0f)) {
				if (a->IsHostileToActor(player)) {
					continue;
				}
				if (Thalmor(a)) {
					seer = a;
					break;
				}
				if (!teller && !Law::WontTell(a)) {
					teller = a;
				}
			}
			if (!seer && (!teller || Util::Roll(0, 99) >= (strict ? kImperialTipChance : kTipChance))) {
				return;
			}
			g_arrest.hold = s.hold;
			g_arrest.seer = seer ? seer->GetHandle() : RE::ActorHandle();
			g_arrest.left = seer ? 3.0f : (std::max)(20.0f, Config::Get().townSeconds * 0.66f);
			Util::Notify(seer ? fmt::format("{} saw you pray to Talos.", Util::NameOf(seer)) :
			                    fmt::format("{} saw you pray to Talos, and slips away to tell the Thalmor.", Util::NameOf(teller)));
		}

		RE::TESNPC* Justiciar()
		{
			for (auto* npc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
				const char* n = npc ? npc->GetName() : nullptr;
				if (n && !npc->IsUnique() && !npc->IsEssential() && std::string_view(n) == "Thalmor Justiciar") {
					return npc;
				}
			}
			return nullptr;
		}

		void Fight(const std::vector<RE::ActorHandle>& a_who)
		{
			for (const auto& h : a_who) {
				if (auto a = h.get()) {
					Util::Papyrus(a.get(), "StartCombat", RE::MakeFunctionArguments(static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton())));
				}
			}
		}

		void Confront()
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* hold = RE::TESForm::LookupByID<RE::TESFaction>(g_arrest.hold);
			if (!hold) {
				return;
			}
			std::vector<RE::ActorHandle> who, spawned;
			if (auto seer = g_arrest.seer.get(); seer && !seer->IsDead()) {
				who.push_back(g_arrest.seer);
			}
			if (who.empty()) {
				auto* base = Justiciar();
				for (int i = 0; base && i < 2; ++i) {
					auto ref = player->PlaceObjectAtMe(base, false);
					auto* a = ref ? ref->As<RE::Actor>() : nullptr;
					if (!a) {
						continue;
					}
					const float angle = player->data.angle.z + 3.14159f + (i ? 0.4f : -0.4f);
					a->SetPosition({ player->GetPositionX() + 220.0f * std::sin(angle), player->GetPositionY() + 220.0f * std::cos(angle),
									   player->GetPositionZ() + 10.0f },
						true);
					who.push_back(a->GetHandle());
					spawned.push_back(a->GetHandle());
				}
			}
			if (who.empty()) {
				return;
			}
			const auto id = g_arrest.hold;
			Util::Ask("Thalmor Justiciar: \"Talos worship is forbidden by the White-Gold Concordat. You will come with us.\"",
				{ "Surrender", "I was only looking (Speech)", "Resist" }, [id, who, spawned](int i) {
					auto* p = RE::PlayerCharacter::GetSingleton();
					auto* h = RE::TESForm::LookupByID<RE::TESFaction>(id);
					if (!h) {
						return;
					}
					if (i == 2) {
						Fight(who);
						return;
					}
					const int  speech = static_cast<int>(p->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeech));
					const bool talked = i == 1 && Util::Roll(0, 99) < speech / 2;
					if (talked) {
						Util::Notify("\"See that looking is all you do.\"");
					} else {
						if (i == 1) {
							Util::Notify("\"You were on your knees. Take them.\"");
						}
						p->ModCrimeGoldValue(h, false, 500);
						Justice::Settled(h);
						Justice::Arrest(h);
					}
					for (const auto& x : spawned) {
						if (auto a = x.get()) {
							a->Disable();
							a->SetDelete(true);
						}
					}
				}, "Thalmor Justiciar", Util::kAskAgain);
		}

		// Heimskr goes back to preaching once the war is over
		void Heimskr(float a_now)
		{
			auto& s = Law::Get();
			auto* h = Util::ActorByID(kHeimskr);
			auto* cell = h && !h->IsDead() ? h->GetParentCell() : nullptr;
			if (!Config::Get().talos || !cell) {
				return;
			}
			if (!Law::WarOver()) {
				if (!s.heimskrSpot && !cell->IsInteriorCell() && h->Is3DLoaded()) {
					auto* xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(0x3B);
					if (auto ref = xmarker ? h->PlaceObjectAtMe(xmarker, true) : nullptr) {
						s.heimskrSpot = ref->GetFormID();
					}
				}
				return;
			}
			const char* name = cell->GetName();
			auto*       spot = s.heimskrSpot ? RE::TESForm::LookupByID<RE::TESObjectREFR>(s.heimskrSpot) : nullptr;
			if (spot && name && std::string_view(name).find("Dragonsreach") != std::string_view::npos && a_now - g_released > 1.0f &&
				RE::PlayerCharacter::GetSingleton()->GetParentCell() != cell) {
				g_released = a_now;
				h->MoveTo(spot);
				h->EvaluatePackage(false, false);
				Util::Notify("With the war over, Heimskr has been let go.");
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
				// praying at a shrine of Talos
				const char* shrine = base && base->Is(RE::FormType::Activator) ? base->GetName() : nullptr;
				if (shrine && std::string_view(shrine).find("Talos") != std::string_view::npos) {
					SKSE::GetTaskInterface()->AddTask([] { Worship(); });
				}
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
			// who it was, and how many before them, change the price
			const int  gold = static_cast<int>(player->GetViolentCrimeGoldValue(f)) - before;
			const bool murder = gold >= Rates::MurderPrice(f);
			if (const int extra = Rates::Surcharge(f, gold, murder)) {
				player->ModCrimeGoldValue(f, true, extra);
				g_violent[f] = static_cast<int>(player->GetViolentCrimeGoldValue(f));
			}
			if (Config::Get().investigations) {
				Violent(f, before, static_cast<int>(player->GetViolentCrimeGoldValue(f)), murder);
			}
		}
		if (g_arrest.left >= 0.0f) {
			auto* ui = RE::UI::GetSingleton();
			g_arrest.left -= a_delta;
			if (g_arrest.left < 0.0f) {
				if (ui && !ui->GameIsPaused() && !player->IsInCombat()) {
					Confront();
					g_arrest.left = -1.0f;
				} else {
					g_arrest.left = 1.0f;  // not now: a little later
				}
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
		Heimskr(a_now);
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
		g_arrest = {};
		g_released = -10.0f;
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
