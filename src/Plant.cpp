// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// Reverse-pickpocket something from a case onto someone, then tell a guard. The guard walks over and searches them. If
// you're standing there when it turns up, they accuse you back. Once out of jail, someone who knows may send blades
// after you, one of them carrying a letter that says why.
#include "Plant.h"

#include "EspIds.h"
#include "Justice.h"
#include "Law.h"
#include "Util.h"

#include <chrono>

namespace Plant
{
	namespace
	{
		struct Search  // a guard on the way (not saved: tell them again after a load)
		{
			RE::FormID                            guard = 0, suspect = 0;
			std::uint32_t                         caseId = 0;
			std::chrono::steady_clock::time_point started, walked;
		};
		std::optional<Search> g_search;
		RE::TESObjectBOOK*    g_letters[4]{};  // theft, assault, grave, murder

		Law::Case* FindCase(std::uint32_t a_id)
		{
			for (auto& c : Law::Get().cases) {
				if (c.id == a_id) {
					return &c;
				}
			}
			return nullptr;
		}

		bool Live(const Law::Case* c) { return c && c->stage != Law::Stage::kClosed && c->stage != Law::Stage::kCold; }

		bool Frameable(RE::Actor* a)
		{
			return a && !a->IsDead() && Util::IsPerson(a) && !a->IsChild() && !a->IsPlayerTeammate() && !a->IsEssential() &&
			       !a->IsProtected() && !a->HasQuestObject() && !Util::IsGuard(a);
		}

		// does this thing, now in their pockets, tie them to the case?
		bool Ties(const Law::Case& c, RE::Actor* a_who, RE::TESBoundObject* a_item)
		{
			const auto id = a_item->GetFormID();
			if (std::find(std::begin(c.taken), std::end(c.taken), id) != std::end(c.taken)) {
				return true;
			}
			if ((c.kind == Law::Kind::kMurder || c.kind == Law::Kind::kAssault) && c.looks.weapon == id) {
				return true;
			}
			if (!c.owner) {
				return false;
			}
			for (auto& [object, data] : a_who->GetInventory()) {
				auto& [count, entry] = data;
				if (object == a_item && count > 0 && entry) {
					auto* owner = entry->GetOwner();
					return owner && owner->GetFormID() == c.owner;
				}
			}
			return false;
		}

		void Moved(RE::FormID a_to, RE::FormID a_item)
		{
			auto* who = Util::ActorByID(a_to);
			auto* item = RE::TESForm::LookupByID<RE::TESBoundObject>(a_item);
			if (!Frameable(who) || !item) {
				return;
			}
			auto& s = Law::Get();
			for (auto it = s.cases.rbegin(); it != s.cases.rend(); ++it) {
				if (!Live(&*it) || !Ties(*it, who, item)) {
					continue;
				}
				std::erase_if(s.plants, [&](const Law::Plant& p) { return p.actor == a_to && p.caseId == it->id; });
				s.plants.push_back({ a_to, it->id, a_item });
				Util::Notify(fmt::format("That ties {} to the {}. Now tell a guard.", Util::NameOf(who), Law::Headline(*it)));
				return;
			}
			Util::Notify("Nothing ties that to any crime the guards know of.");
		}

		class PlantSink : public RE::BSTEventSink<RE::TESContainerChangedEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* a_event,
				RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
			{
				auto* player = RE::PlayerCharacter::GetSingleton();
				auto* ui = RE::UI::GetSingleton();
				// slipped into a pocket while sneaking, not handed over to a friend or a shopkeeper
				if (a_event && player && ui && a_event->oldContainer == player->GetFormID() && a_event->newContainer &&
					player->IsSneaking() && ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME)) {
					const auto to = a_event->newContainer;
					const auto item = a_event->baseObj;
					SKSE::GetTaskInterface()->AddTask([to, item] { Moved(to, item); });
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		void Convict(Law::Case& c, RE::Actor* a_who, bool a_knows)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			// it was your bounty: it isn't any more
			if (auto* hold = RE::TESForm::LookupByID<RE::TESFaction>(c.hold); hold && c.stage == Law::Stage::kWanted) {
				const bool violent = c.kind == Law::Kind::kAssault || c.kind == Law::Kind::kMurder;
				const int  off = (std::min)(c.bounty, static_cast<std::int32_t>(player->GetCrimeGoldValue(hold)));
				if (off > 0) {
					player->ModCrimeGoldValue(hold, violent, -off);
					Justice::Settled(hold);
				}
			}
			c.stage = Law::Stage::kClosed;
			Util::Notify(fmt::format("The guards take {} away for the {}.", Util::NameOf(a_who), Law::Headline(c)));
			Justice::Frame(a_who, c.hold, a_knows, c.kind);
		}

		void Accused(std::uint32_t a_case, RE::FormID a_who)
		{
			auto* who = Util::ActorByID(a_who);
			if (!who) {
				return;
			}
			Util::Ask(fmt::format("{}: \"That isn't mine! I saw you. You put it on me!\"", Util::NameOf(who)),
				{ "Talk the guard round (Speech)", "Stare them into silence", "Turn out your own pockets" },
				[a_case, a_who](int i) {
					auto* c = FindCase(a_case);
					auto* who = Util::ActorByID(a_who);
					auto* player = RE::PlayerCharacter::GetSingleton();
					if (!Live(c) || !who) {
						return;
					}
					const int speech = static_cast<int>(player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeech));
					const int looks = 20 + speech / 2;
					const int glare = 30 + (static_cast<int>(player->GetLevel()) - static_cast<int>(who->GetLevel())) * 3;
					bool      clean = true;  // for the third choice: nothing stolen on you
					for (auto& [object, data] : player->GetInventory()) {
						auto& [count, entry] = data;
						clean = clean && !(count > 0 && entry && !entry->IsOwnedBy(player, true));
					}
					const bool believed = i == 0 ? Util::Roll(0, 99) < looks : i == 1 ? Util::Roll(0, 99) < glare : clean;
					if (believed) {
						Util::Notify("\"Save it for the cells.\"");
						Convict(*c, who, true);
						return;
					}
					Util::Notify(i == 2 ? "The guard finds things on you that aren't yours. That changes matters." :
										  "The guard looks from them to you, and believes them.");
					c->suspicion += 45.0f;
					c->stage = Law::Stage::kSuspect;
					Util::Papyrus(who, "SetRelationshipRank", RE::MakeFunctionArguments(static_cast<RE::Actor*>(player), std::int32_t{ -1 }));
					if (i == 2) {
						Law::MakeWanted(*c, "The guard has seen enough.");
					}
				},
				Util::NameOf(who));
		}

		void DoSearch()
		{
			const auto s = *g_search;
			g_search.reset();
			auto* c = FindCase(s.caseId);
			auto* who = Util::ActorByID(s.suspect);
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!Live(c) || !who || who->IsDead()) {
				return;
			}
			auto&      plants = Law::Get().plants;
			const auto it = std::find_if(plants.begin(), plants.end(), [&](const Law::Plant& p) { return p.actor == s.suspect && p.caseId == s.caseId; });
			auto*      item = it != plants.end() ? RE::TESForm::LookupByID<RE::TESBoundObject>(it->item) : nullptr;
			const bool there = item && who->GetInventoryCounts()[item] > 0;
			if (it != plants.end()) {
				plants.erase(it);
			}
			if (!there) {
				Util::Notify(fmt::format("The guard searches {} and finds nothing. They're looking at you now.", Util::NameOf(who)));
				c->suspicion += 25.0f;
				return;
			}
			const std::string name = item->GetName() && *item->GetName() ? item->GetName() : "the evidence";
			who->RemoveItem(item, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			const int speech = static_cast<int>(player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeech));
			// a killing needs more than one thing in a pocket
			const int odds = (c->kind == Law::Kind::kMurder ? 35 : 70) + speech / 4;
			Util::Notify(fmt::format("The guard turns out {}'s pockets and finds {}.", Util::NameOf(who), name));
			if (Util::Roll(0, 99) >= odds) {
				Util::Notify("The guard isn't convinced.");
				c->suspicion += 20.0f;
				return;
			}
			if (!player->IsSneaking() && who->GetPosition().GetDistance(player->GetPosition()) < 900.0f) {
				Accused(s.caseId, s.suspect);
			} else {
				Convict(*c, who, false);
			}
		}

		int LetterFor(Law::Kind a_kind)
		{
			return a_kind == Law::Kind::kMurder ? 3 : a_kind == Law::Kind::kGrave ? 2 : a_kind == Law::Kind::kAssault ? 1 : 0;
		}

		void SendThugs(const Law::Grudge& g)
		{
			auto*       player = RE::PlayerCharacter::GetSingleton();
			RE::TESNPC* base = nullptr;
			for (const char* want : { "Hired Thug", "Bandit Outlaw", "Bandit" }) {
				for (auto* npc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
					const char* n = npc ? npc->GetName() : nullptr;
					if (n && !npc->IsUnique() && !npc->IsEssential() && std::string_view(n) == want) {
						base = npc;
						break;
					}
				}
				if (base) {
					break;
				}
			}
			if (!base) {
				spdlog::warn("No thugs to be hired");
				return;
			}
			auto* who = Util::ActorByID(g.actor);
			auto* letter = g_letters[LetterFor(g.kind)];
			const int count = 2 + Law::SeverityOf(g.kind);  // the worse the lie, the more they pay for
			if (letter && who) {
				letter->fullName = fmt::format("{}'s Letter", Util::NameOf(who)).c_str();
			}
			const float behind = player->data.angle.z + 3.14159f;
			for (int i = 0; i < count; ++i) {
				auto  ref = player->PlaceObjectAtMe(base, false);
				auto* a = ref ? ref->As<RE::Actor>() : nullptr;
				if (!a) {
					continue;
				}
				const float angle = behind + 0.45f * (static_cast<float>(i) - static_cast<float>(count - 1) / 2.0f);
				Util::Papyrus(a, "RemoveFromAllFactions", RE::MakeFunctionArguments());
				a->SetPosition({ player->GetPositionX() + 700.0f * std::sin(angle), player->GetPositionY() + 700.0f * std::cos(angle),
								   player->GetPositionZ() + 30.0f },
					true);
				a->SetDisplayName("Hired Blade", true);
				if (i == 0 && letter) {
					a->AddObjectToContainer(letter, nullptr, 1, nullptr);
				}
				Util::Papyrus(a, "StartCombat", RE::MakeFunctionArguments(static_cast<RE::Actor*>(player)));
			}
			Util::Notify("Hired blades. Someone paid for this.");
		}
	}

	void OnDataLoaded()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		RE::TESObjectBOOK* like = nullptr;  // the letters look like one of the game's notes
		for (auto* book : dh->GetFormArray<RE::TESObjectBOOK>()) {
			const char* model = book ? book->GetModel() : nullptr;
			std::string lower = model ? model : "";
			std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
			if (lower.find("note") != std::string::npos && book->data.type.underlying() == 255) {
				like = book;
				break;
			}
		}
		for (int i = 0; i < 4; ++i) {
			g_letters[i] = dh->LookupForm<RE::TESObjectBOOK>(EspIds::kLetter + i, EspIds::kPlugin);
			if (g_letters[i] && like) {
				g_letters[i]->SetModel(like->GetModel());
				g_letters[i]->inventoryModel = like->inventoryModel;
			}
		}
		static PlantSink sink;
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESContainerChangedEvent>(&sink);
	}

	bool CanTell()
	{
		const auto& plants = Law::Get().plants;
		return std::any_of(plants.begin(), plants.end(), [](const Law::Plant& p) { return Live(FindCase(p.caseId)); });
	}

	void Tell(RE::Actor* a_guard)
	{
		if (!a_guard) {
			return;
		}
		if (g_search) {
			Util::Notify("\"One thing at a time.\"");
			return;
		}
		auto& plants = Law::Get().plants;
		for (auto it = plants.rbegin(); it != plants.rend(); ++it) {
			auto* who = Util::ActorByID(it->actor);
			if (!Live(FindCase(it->caseId)) || !who || who->IsDead() || !who->Is3DLoaded()) {
				continue;
			}
			const auto now = std::chrono::steady_clock::now();
			g_search = Search{ a_guard->GetFormID(), it->actor, it->caseId, now, {} };
			Util::Notify(fmt::format("\"{}, is it? Stay here.\"", Util::NameOf(who)));
			return;
		}
		Util::Notify("\"Bring me to where they are.\"");
	}

	void Update(float a_now)
	{
		if (g_search) {
			auto*      guard = Util::ActorByID(g_search->guard);
			auto*      who = Util::ActorByID(g_search->suspect);
			const auto now = std::chrono::steady_clock::now();
			if (!guard || !who || guard->IsDead() || guard->IsInCombat()) {
				g_search.reset();
			} else if (guard->GetParentCell() == who->GetParentCell() && guard->GetPosition().GetDistance(who->GetPosition()) < 200.0f) {
				DoSearch();
			} else if (now - g_search->started > std::chrono::seconds(60)) {
				g_search.reset();
				Util::Notify("The guard can't get to them. Try again when they're nearer.");
			} else if (now - g_search->walked > std::chrono::seconds(4)) {
				g_search->walked = now;
				Util::Papyrus(guard, "PathToReference", RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(who), 1.0f));
			}
		}
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* cell = player->GetParentCell();
		if (!cell || cell->IsInteriorCell() || player->IsInCombat()) {
			return;
		}
		auto& grudges = Law::Get().grudges;
		const auto it = std::find_if(grudges.begin(), grudges.end(), [a_now](const Law::Grudge& g) { return a_now >= g.due; });
		if (it != grudges.end()) {
			const auto g = *it;
			grudges.erase(it);
			SendThugs(g);
		}
	}

	void Grudge(RE::Actor* a_who, RE::FormID a_hold, Law::Kind a_kind)
	{
		const int severity = Law::SeverityOf(a_kind);
		if (!a_who || Util::Roll(0, 99) >= (severity == 2 ? 90 : severity == 1 ? 65 : 45)) {
			return;  // some let it lie
		}
		const float due = Util::Days() + 0.5f + Util::Roll(0, 150) / 100.0f;
		Law::Get().grudges.push_back({ a_who->GetFormID(), a_hold, due, a_kind });
		spdlog::info("{} will send someone after you", Util::NameOf(a_who));
	}

	void Revert() { g_search.reset(); }
}
