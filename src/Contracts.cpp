// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
#include "Contracts.h"
#include "Config.h"
#include "EspIds.h"
#include "Justice.h"
#include "Law.h"
#include "Util.h"

namespace Contracts
{
	namespace
	{
		RE::TESBoundObject* g_sack = nullptr;
		RE::TESObjectARMO*  g_noHead = nullptr;
		float               g_health = 0.0f;
		std::unordered_set<RE::FormID> g_asked;  // yield offered, or witness already questioned

		const char* kNames[] = { "Tyrus", "Brenna", "Hakon", "Mirela", "Skarn", "Dro'vash", "Ulfa", "Caius", "Ysra", "Gorm" };

		bool Open(const Law::Contract& c) { return c.done == 0 || c.done == 3; }  // 3: the sack is on the body

		// somewhere for a criminal to hide: a bandit camp
		RE::BGSLocation* Hideout()
		{
			auto*                         keyword = RE::TESForm::LookupByEditorID<RE::BGSKeyword>("LocTypeBanditCamp");
			std::vector<RE::BGSLocation*> camps;
			for (auto* l : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocation>()) {
				if (l && keyword && l->HasKeyword(keyword) && l->worldLocMarker.get() && l->GetName() && *l->GetName()) {
					camps.push_back(l);
				}
			}
			return camps.empty() ? nullptr : camps[Util::Roll(0, static_cast<int>(camps.size()) - 1)];
		}

		RE::Actor* Spawn(const std::string& a_name, const RE::BGSLocation* a_where)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* marker = a_where ? a_where->worldLocMarker.get().get() : nullptr;
			if (!marker) {
				return nullptr;
			}
			RE::TESNPC* base = nullptr;
			for (auto* npc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
				const char* n = npc ? npc->GetName() : nullptr;
				if (n && !npc->IsUnique() && !npc->IsEssential() && std::string_view(n) == "Bandit") {
					base = npc;
					break;
				}
			}
			if (!base) {
				return nullptr;
			}
			auto  ref = player->PlaceObjectAtMe(base, true);
			auto* a = ref ? ref->As<RE::Actor>() : nullptr;
			if (a) {
				a->MoveTo(marker);
				a->SetDisplayName(a_name.c_str(), true);
			}
			return a;
		}

		std::string Name(const char* a_title)
		{
			return fmt::format("{} the {}", kNames[Util::Roll(0, static_cast<int>(std::size(kNames)) - 1)], a_title);
		}

		void Take(RE::FormID a_hold, bool a_alive)
		{
			const auto* where = Hideout();
			const auto  name = Name(a_alive ? "Thief" : "Murderer");
			auto*       target = Spawn(name, where);
			if (!target) {
				Util::Notify("The notice is out of date.");
				return;
			}
			Law::Contract c;
			c.target = target->GetFormID();
			c.hold = a_hold;
			c.alive = a_alive ? 1 : 0;
			c.reward = a_alive ? 500 : 800;
			c.title = name;
			Law::Get().contracts.push_back(c);
			Util::Notify(fmt::format("Bounty taken: {}, last seen at {}.", name, where->GetName()));
		}

		void Wrongful(float a_now)
		{
			auto& s = Law::Get();
			if (!Config::Get().wrongful || a_now < s.nextAccusation) {
				return;
			}
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* guard = Util::NearestGuard(player, 3000.0f);
			auto* hold = guard ? guard->GetCrimeFaction() : nullptr;
			if (!hold) {
				return;
			}
			const bool first = s.nextAccusation == 0.0f;
			s.nextAccusation = a_now + 3.0f;
			// rare, and likelier where the guards are biased or careless
			const auto id = hold->GetFormID();
			const int  chance = (id == 0x267E3 || id == 0x29DB0 || id == 0x2816C || id == 0x2816E) ? 12 : 5;
			if (first || Util::Roll(0, 99) >= static_cast<int>(chance * Law::Bias(id))) {
				return;
			}
			if (std::any_of(s.cases.begin(), s.cases.end(), [](const Law::Case& c) { return c.innocent && c.stage != Law::Stage::kClosed; })) {
				return;
			}
			const auto* where = Hideout();
			auto*       culprit = Spawn(Name("Stranger"), where);
			if (!culprit) {
				return;
			}
			Law::Case c;
			c.id = s.nextId++;
			c.hold = id;
			c.day = a_now;
			c.bounty = 200;
			c.innocent = 1;
			c.culprit = culprit->GetFormID();
			c.looks = Law::LooksNow();  // the culprit "looked like you"
			const auto pos = player->GetPosition();
			c.x = pos.x;
			c.y = pos.y;
			c.z = pos.z;
			c.cell = player->GetParentCell() ? player->GetParentCell()->GetFormID() : 0;
			c.place = Law::PlaceName();
			s.cases.push_back(c);
			g_asked.clear();
			Util::Notify(fmt::format("Word is going round: {}. The description sounds a lot like you.", Law::Headline(c)));
		}

		void Culprits()
		{
			for (auto& c : Law::Get().cases) {
				if (!c.innocent || c.stage == Law::Stage::kClosed) {
					continue;
				}
				auto* a = Util::ActorByID(c.culprit);
				if (a && a->IsDead()) {
					// only this case's share of the bounty comes off
					if (auto* hold = RE::TESForm::LookupByID<RE::TESFaction>(c.hold); hold && c.stage == Law::Stage::kWanted) {
						RE::PlayerCharacter::GetSingleton()->ModCrimeGoldValue(hold, false, -c.bounty);
						Justice::Settled(hold);
					}
					c.stage = Law::Stage::kClosed;
					Util::Notify("You found the real culprit, with the stolen goods still on them. Your name is clear.");
				}
			}
		}

		void TakeHead(RE::Actor* a_body)
		{
			if (g_noHead && a_body && a_body->IsDead()) {
				RE::ActorEquipManager::GetSingleton()->EquipObject(a_body, g_noHead);
			}
		}

		void Targets()
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			for (auto& c : Law::Get().contracts) {
				if (!Open(c)) {
					continue;
				}
				auto* a = Util::ActorByID(c.target);
				if (!a) {
					continue;
				}
				if (a->IsDead()) {
					if (!g_sack) {
						continue;
					}
					// the head goes in a sack on the body; taking it is the proof
					if (c.done == 0) {
						a->AddObjectToContainer(g_sack, nullptr, 1, nullptr);
						c.done = 3;
						Util::Notify(fmt::format("{} is dead. Take the sack from the body as proof.", c.title));
					} else if (a->GetInventoryCounts()[g_sack] == 0 && player->GetInventoryCounts()[g_sack] > 0) {
						c.done = 2;
						TakeHead(a);
						Util::Notify(fmt::format("Proof in hand. Take it to a guard to collect for {}.", c.title));
					}
					continue;
				}
				// wanted alive: beaten, they give up
				const float health = a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
				const float max = a->GetActorValueMax(RE::ActorValue::kHealth);
				if (a->Is3DLoaded() && a->IsInCombat() && max > 0.0f && health / max < 0.3f && !g_asked.contains(c.target)) {
					g_asked.insert(c.target);
					const auto id = c.target;
					Util::Ask(fmt::format("{} throws down their weapon. \"Enough!\"", c.title), { "Tie them up", "Finish it" }, [id](int i) {
						if (i != 0) {
							return;
						}
						for (auto& x : Law::Get().contracts) {
							if (x.target == id && Open(x)) {
								x.done = 1;
								if (auto* t = Util::ActorByID(id)) {
									t->StopCombat();
									t->Disable();  // marched off to the cells
								}
								Util::Notify(fmt::format("{} is taken. A guard will pay you.", x.title));
							}
						}
					});
				}
			}
		}

		void Bodies(float a_now)
		{
			auto& s = Law::Get();
			std::erase_if(s.bodies, [a_now](const Law::Body& b) {
				if (a_now < b.found) {
					return false;
				}
				auto* a = Util::ActorByID(b.actor);
				// moved well away, or gone: the victim is just missing
				if (!a || a->IsDisabled() || a->GetPosition().GetDistance({ b.x, b.y, b.z }) > 1200.0f) {
					return true;
				}
				Law::Case c;
				c.id = Law::Get().nextId++;
				c.hold = b.hold;
				c.kind = Law::Kind::kMurder;
				c.day = a_now;
				c.bounty = 1000;
				c.looks.faceHidden = 1;  // nobody saw anything
				c.x = b.x;
				c.y = b.y;
				c.z = b.z;
				c.place = b.place;
				Law::Get().cases.push_back(c);
				Util::Notify(fmt::format("A body has been found: {}.", Law::Headline(c)));
				return true;
			});
		}

		class DeathSink : public RE::BSTEventSink<RE::TESDeathEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* a_event, RE::BSTEventSource<RE::TESDeathEvent>*) override
			{
				if (!a_event || !a_event->dead || !a_event->actorDying || !a_event->actorKiller || !a_event->actorKiller->IsPlayerRef()) {
					return RE::BSEventNotifyControl::kContinue;
				}
				const auto id = a_event->actorDying->GetFormID();
				SKSE::GetTaskInterface()->AddTask([id] {
					auto* a = Util::ActorByID(id);
					auto* player = RE::PlayerCharacter::GetSingleton();
					auto* hold = a ? a->GetCrimeFaction() : nullptr;
					// townsfolk only; a killing someone saw is the game's (and the witness system's) business
					if (!hold || !Util::IsPerson(a) || a->IsHostileToActor(player) || !Config::Get().investigations) {
						return;
					}
					for (auto* other : Util::Nearby(2000.0f)) {
						bool seen = false;
						if (other != a && Util::IsPerson(other) && !other->IsPlayerTeammate() && other->HasLineOfSight(player, seen)) {
							return;
						}
					}
					const auto p = a->GetPosition();
					Law::Get().bodies.push_back({ id, hold->GetFormID(), p.x, p.y, p.z, Util::Days() + 0.5f, Law::PlaceName() });
				});
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		// the Missives board, when the mod is there: reading it shows the crime notices too
		class BoardSink : public RE::BSTEventSink<RE::TESActivateEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_event, RE::BSTEventSource<RE::TESActivateEvent>*) override
			{
				if (!a_event || !a_event->objectActivated || !a_event->actionRef || !a_event->actionRef->IsPlayerRef()) {
					return RE::BSEventNotifyControl::kContinue;
				}
				auto* base = a_event->objectActivated->GetBaseObject();
				auto* file = base ? base->GetFile(0) : nullptr;
				const char* name = base ? base->GetName() : nullptr;
				if (file && name && std::string_view(file->GetFilename()).starts_with("Missives") &&
					std::string_view(name).find("Board") != std::string_view::npos) {
					SKSE::GetTaskInterface()->AddTask([] { News(nullptr); });
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void OnDataLoaded()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		g_sack = dh->LookupForm<RE::TESObjectMISC>(EspIds::kSack, EspIds::kPlugin);
		g_noHead = dh->LookupForm<RE::TESObjectARMO>(EspIds::kNoHead, EspIds::kPlugin);
		// the sack borrows the model of a sack already in the game
		if (auto* misc = g_sack ? g_sack->As<RE::TESObjectMISC>() : nullptr) {
			for (auto* c : dh->GetFormArray<RE::TESObjectCONT>()) {
				const char* model = c ? c->GetModel() : nullptr;
				std::string lower = model ? model : "";
				std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
				if (lower.find("sack") != std::string::npos) {
					misc->SetModel(model);
					spdlog::info("Proof sack uses {}", model);
					break;
				}
			}
		}
		static DeathSink death;
		static BoardSink board;
		auto*            events = RE::ScriptEventSourceHolder::GetSingleton();
		events->AddEventSink<RE::TESDeathEvent>(&death);
		events->AddEventSink<RE::TESActivateEvent>(&board);
	}

	void Update(float a_now)
	{
		if (Config::Get().bounties) {
			Targets();
		}
		Culprits();
		Wrongful(a_now);
		Bodies(a_now);
	}

	void News(RE::Actor*)
	{
		if (!Config::Get().announcements) {
			return;
		}
		auto*       player = RE::PlayerCharacter::GetSingleton();
		std::string text;
		int         shown = 0;
		for (auto it = Law::Get().cases.rbegin(); it != Law::Get().cases.rend() && shown < 4; ++it) {
			const auto& c = *it;
			if (c.stage == Law::Stage::kClosed) {
				continue;
			}
			// three levels: reported, the suspect described, wanted by name
			if (c.stage == Law::Stage::kReported) {
				text += fmt::format("{}: {}. A witness has gone to the guards, who are investigating.\n\n", Law::HoldName(c.hold), Law::Headline(c));
			} else if (c.stage == Law::Stage::kSuspect) {
				text += fmt::format("{}: description of a suspect in the {}. Guards want to question someone {}.\n\n", Law::HoldName(c.hold),
					Law::Headline(c), Law::Describe(c.looks));
			} else {
				text += fmt::format("WANTED in {}: {}, for {}. Last seen {}.\n\n", Law::HoldName(c.hold), Util::NameOf(player), Law::Headline(c),
					Law::Describe(c.looks));
			}
			++shown;
		}
		if (text.empty()) {
			text = "No crimes worth a notice.";
		}
		Util::Ask(text, { "Close" }, [](int) {});
	}

	void Bounties(RE::Actor* a_guard)
	{
		auto* hold = a_guard ? a_guard->GetCrimeFaction() : nullptr;
		if (!hold || !Config::Get().bounties) {
			return;
		}
		const auto open = std::count_if(Law::Get().contracts.begin(), Law::Get().contracts.end(), Open);
		if (open >= 3) {
			Util::Notify("\"Finish the ones you have first.\"");
			return;
		}
		const auto id = hold->GetFormID();
		Util::Ask("Notices:", { "A thief, wanted alive (500 gold, half if dead)", "A murderer, dead or alive (800 gold)", "Not today" }, [id](int i) {
			if (i == 0 || i == 1) {
				Take(id, i == 0);
			}
		});
	}

	void AskedForWork(RE::FormID a_speaker)
	{
		constexpr RE::FormID kInnkeeper = 0x0005091B;  // JobInnkeeperFaction
		static RE::FormID    last = 0;
		static auto          when = std::chrono::steady_clock::now();

		auto* a = Util::ActorByID(a_speaker);
		auto* faction = RE::TESForm::LookupByID<RE::TESFaction>(kInnkeeper);
		auto* topics = RE::MenuTopicManager::GetSingleton();
		if (!a || !faction || !a->IsInFaction(faction) || !topics || !topics->lastSelectedDialogue ||
			!Config::Get().innkeeperWork || !Config::Get().bounties) {
			return;
		}
		std::string said = topics->lastSelectedDialogue->topicText.c_str();
		std::transform(said.begin(), said.end(), said.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if (said.find("work") == std::string::npos && said.find("rumor") == std::string::npos && said.find("rumour") == std::string::npos) {
			return;
		}
		// (an answer of several lines raises the event for each: offer once)
		const auto now = std::chrono::steady_clock::now();
		if (a_speaker == last && now - when < 30s) {
			return;
		}
		last = a_speaker;
		when = now;
		// no nagging when your hands are already full
		if (std::count_if(Law::Get().contracts.begin(), Law::Get().contracts.end(), Open) < 3) {
			Bounties(a);
		}
	}

	bool CanTurnIn()
	{
		return std::any_of(Law::Get().contracts.begin(), Law::Get().contracts.end(), [](const Law::Contract& c) { return !Open(c); });
	}

	void TurnIn(RE::Actor*)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* gold = RE::TESForm::LookupByID<RE::TESBoundObject>(0xF);
		std::erase_if(Law::Get().contracts, [&](const Law::Contract& c) {
			if (Open(c)) {
				return false;
			}
			int pay = c.reward;
			if (c.done == 2) {
				if (c.alive) {
					pay /= 2;
				}
				if (g_sack && player->GetInventoryCounts()[g_sack] > 0) {
					player->RemoveItem(g_sack, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
				}
			}
			player->AddObjectToContainer(gold, nullptr, pay, nullptr);
			Util::Notify(fmt::format("{} gold for {}.", pay, c.title));
			return true;
		});
	}

	bool CanInterview()
	{
		return std::any_of(Law::Get().cases.begin(), Law::Get().cases.end(),
			[](const Law::Case& c) { return c.innocent && c.stage != Law::Stage::kClosed; });
	}

	void Interview(RE::Actor* a_who)
	{
		for (auto& c : Law::Get().cases) {
			if (!c.innocent || c.stage == Law::Stage::kClosed || !a_who) {
				continue;
			}
			if (g_asked.contains(a_who->GetFormID())) {
				Util::Notify("\"I've told you what I know.\"");
				return;
			}
			g_asked.insert(a_who->GetFormID());
			auto* culprit = Util::ActorByID(c.culprit);
			if (!culprit || Util::Roll(0, 99) < 35) {
				Util::Notify("\"Didn't see a thing.\"");
				return;
			}
			++c.clues;
			if (c.clues == 1) {
				Util::Notify(fmt::format("\"A stranger, about your build, dressed much like you. I heard the name {}.\"", Util::NameOf(culprit)));
			} else if (c.clues == 2) {
				Util::Notify("\"They left in a hurry and dropped a scrap of a map. Bandit country.\"");
			} else {
				auto* location = culprit->GetCurrentLocation();
				Util::Notify(fmt::format("\"I followed the trail a way. It leads to {}.\"",
					location && location->GetName() && *location->GetName() ? location->GetName() : "a camp out in the wilds"));
			}
			return;
		}
	}
}
