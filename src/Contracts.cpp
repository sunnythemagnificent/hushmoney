// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
#include "Contracts.h"
#include "Config.h"
#include "EspIds.h"
#include "Extras.h"
#include "Justice.h"
#include "Law.h"
#include "Logic.h"
#include "Names.h"
#include "Notices.h"
#include "Util.h"
#include "Renown.h"

namespace Contracts
{
	namespace
	{
		constexpr RE::FormID kXMarker = 0x3B;
		RE::TESFaction*     g_captive = nullptr;  // ours, friendly to you: whoever has given up to you
		RE::TESFaction*     g_yield = nullptr;    // and while they're waiting to hear what happens to them
		std::uint32_t       g_beat = 0;           // ticks, about one a second
		RE::TESBoundObject* g_sack = nullptr;
		RE::TESObjectARMO*  g_noHead = nullptr;
		RE::TESBoundObject* g_scrap = nullptr;
		RE::TESBoundObject* g_bundle = nullptr;
		float               g_health = 0.0f;
		std::unordered_set<RE::FormID> g_asked;  // yield offered, or witness already questioned
		std::unordered_map<RE::FormID, int> g_offered;  // how often a beaten one has tried to speak up (-1: they have)

		bool Open(const Law::Contract& c) { return c.done == 0 || c.done == 3; }  // 3: the sack is on the body

		// targets just sent to their hideouts, to note in the log where they ended up
		struct Placed
		{
			RE::FormID actor, marker;
			int        waited = 0;
		};
		std::vector<Placed> g_placed;

		void CheckPlaced()
		{
			std::erase_if(g_placed, [](Placed& p) {
				if (++p.waited < 5) {
					return false;
				}
				auto* a = Util::ActorByID(p.actor);
				auto* m = RE::TESForm::LookupByID<RE::TESObjectREFR>(p.marker);
				if (a && m) {
					const bool same = a->GetWorldspace() == m->GetWorldspace();
					spdlog::info("Target {:08X}: {} hideout marker, {:.0f} units off", p.actor, same ? "same world as" : "NOT in the world of",
						a->GetPosition().GetDistance(m->GetPosition()));
				}
				return true;
			});
		}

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

		// the level a record fights at; 0: left to a leveled list, so unknown
		int Level(const RE::TESNPC* a_npc)
		{
			for (int depth = 0; a_npc && depth < 8; ++depth) {
				if (!a_npc->actorData.templateUseFlags.all(RE::ACTOR_BASE_DATA::TEMPLATE_USE_FLAG::kStats) || !a_npc->baseTemplateForm) {
					return a_npc->HasPCLevelMult() ? static_cast<int>(RE::PlayerCharacter::GetSingleton()->GetLevel()) : a_npc->actorData.level;
				}
				a_npc = a_npc->baseTemplateForm->As<RE::TESNPC>();
			}
			return 0;
		}

		// the game's bandits: the strongest rank that suits your level, and of the right race and sex for the name when there is one
		RE::TESNPC* Bandit(const Names::Who& a_who, std::string_view a_kind = "Bandit")
		{
			// the game names each rank of bandit differently, weakest first
			static constexpr std::string_view ranks[] = { "Bandit", "Bandit Outlaw", "Bandit Thug", "Bandit Highwayman",
				"Bandit Plunderer", "Bandit Marauder" };
			std::vector<std::pair<RE::TESNPC*, int>> named;
			std::vector<int>                         levels;
			for (auto* npc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
				const char* n = npc ? npc->GetName() : nullptr;
				if (!n || npc->IsUnique() || npc->IsEssential()) {
					continue;
				}
				const std::string_view name = n;
				if (name == a_kind || (a_kind == "Bandit" && std::find(std::begin(ranks), std::end(ranks), name) != std::end(ranks))) {
					named.emplace_back(npc, Level(npc));
					levels.push_back(named.back().second);
				}
			}
			// (0: no ranks to go by, as with the chiefs, whom the game levels itself)
			const int rank = Logic::PickRank(levels, static_cast<int>(RE::PlayerCharacter::GetSingleton()->GetLevel()));
			std::vector<RE::TESNPC*> all, sex, exact;
			for (const auto& [npc, level] : named) {
				if (rank && level != rank) {
					continue;
				}
				all.push_back(npc);
				const bool female = npc->GetSex() == RE::SEX::kFemale;
				if (a_who.race && female == a_who.female) {
					sex.push_back(npc);
					if (npc->GetRace() && npc->GetRace()->GetFormID() == a_who.race) {
						exact.push_back(npc);
					}
				}
			}
			const auto& from = !exact.empty() ? exact : !sex.empty() ? sex : all;
			return from.empty() ? nullptr : from[Util::Roll(0, static_cast<int>(from.size()) - 1)];
		}

		// a dungeon anywhere but the hold that wants them
		RE::BGSLocation* Lair(RE::FormID a_hold)
		{
			static const std::pair<RE::FormID, const char*> holds[] = { { 0x000267EA, "Whiterun" }, { 0x000267E3, "Eastmarch" },
				{ 0x00029DB0, "Haafingar" }, { 0x0002816B, "the Rift" }, { 0x0002816C, "the Reach" }, { 0x0002816D, "Hjaalmarch" },
				{ 0x0002816E, "the Pale" }, { 0x0002816F, "Winterhold" }, { 0x00028170, "Falkreath" } };
			const char* own = "";
			for (const auto& [id, name] : holds) {
				own = id == a_hold ? name : own;
			}
			auto*                         keyword = RE::TESForm::LookupByEditorID<RE::BGSKeyword>("LocTypeDungeon");
			std::vector<RE::BGSLocation*> found;
			for (auto* l : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocation>()) {
				if (!l || !keyword || !l->HasKeyword(keyword) || !l->worldLocMarker.get() || !l->GetName() || !*l->GetName()) {
					continue;
				}
				bool at_home = false;
				for (auto* p = l->parentLoc; p; p = p->parentLoc) {
					at_home = at_home || (p->GetName() && std::string_view(p->GetName()) == own);
				}
				if (!at_home) {
					found.push_back(l);
				}
			}
			return found.empty() ? Hideout() : found[Util::Roll(0, static_cast<int>(found.size()) - 1)];
		}

		// one of the game's better enchanted things that isn't an artifact
		template <class T, class F>
		RE::TESBoundObject* Fine(F a_fits)
		{
			std::vector<T*> found;
			for (auto* item : RE::TESDataHandler::GetSingleton()->GetFormArray<T>()) {
				const auto* file = item ? item->GetFile(0) : nullptr;
				const char* name = item ? item->GetName() : nullptr;
				// (the game's own "... of ..." enchanted gear; named treasures stay where they are)
				if (file && name && std::string_view(file->GetFilename()) == "Skyrim.esm" && item->formEnchanting && item->GetPlayable() &&
					std::string_view(name).find(" of ") != std::string_view::npos && !item->HasKeywordString("DaedricArtifact") &&
					!item->HasKeywordString("VendorNoSale") && a_fits(item)) {
					found.push_back(item);
				}
			}
			if (found.empty()) {
				return nullptr;
			}
			std::sort(found.begin(), found.end(), [](const T* a, const T* b) { return a->GetGoldValue() > b->GetGoldValue(); });
			return found[Util::Roll(0, static_cast<int>((std::min)(found.size(), std::size_t{ 40 })) - 1)];
		}

		// a serial killer: hard to put down, and dressed in the takings
		void Arm(RE::Actor* a)
		{
			using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
			const auto worn = [](auto a_slot) {
				return Fine<RE::TESObjectARMO>([a_slot](RE::TESObjectARMO* x) { return x->HasPartOf(a_slot); });
			};
			const auto weapon = Fine<RE::TESObjectWEAP>([](RE::TESObjectWEAP* x) {
				return x->IsOneHandedSword() || x->IsTwoHandedSword() || x->IsOneHandedAxe() || x->IsTwoHandedAxe();
			});
			auto* equip = RE::ActorEquipManager::GetSingleton();
			for (auto* item : { worn(Slot::kBody), worn(Slot::kHands), worn(Slot::kFeet), worn(Slot::kHair), weapon }) {
				if (item && equip) {
					a->AddObjectToContainer(item, nullptr, 1, nullptr);
					equip->EquipObject(a, item);
					spdlog::info("Serial killer carries {} ({:08X})", item->GetName(), item->GetFormID());
				}
			}
			auto*       values = a->AsActorValueOwner();
			const float level = static_cast<float>(RE::PlayerCharacter::GetSingleton()->GetLevel());
			values->SetBaseActorValue(RE::ActorValue::kHealth, (std::min)(700.0f, 200.0f + 12.0f * level));
			values->SetBaseActorValue(RE::ActorValue::kStamina, (std::min)(300.0f, 100.0f + 5.0f * level));
			for (const auto skill : { RE::ActorValue::kOneHanded, RE::ActorValue::kTwoHanded, RE::ActorValue::kHeavyArmor,
					 RE::ActorValue::kLightArmor, RE::ActorValue::kBlock }) {
				values->SetBaseActorValue(skill, (std::min)(90.0f, 30.0f + 2.0f * level));
			}
		}

		// somebody at a hideout; a_spread: how far from its marker.
		// The game sends people with nothing better to do back to where they started, and guards kill a bandit who walks
		// into town: so they are made at the hideout's marker, never beside the player, and it is set as their home.
		RE::Actor* Place(RE::TESNPC* a_base, RE::TESObjectREFR* a_marker, RE::BGSLocation* a_home, int a_spread)
		{
			auto  ref = a_base ? a_marker->PlaceObjectAtMe(a_base, true) : nullptr;
			auto* a = ref ? ref->As<RE::Actor>() : nullptr;
			if (a) {
				auto& rd = a->GetActorRuntimeData();
				rd.editorLocCoord = a_marker->GetPosition();
				rd.editorLocForm = a_marker->GetWorldspace() ? static_cast<RE::TESForm*>(a_marker->GetWorldspace()) :
				                                               static_cast<RE::TESForm*>(a_marker->GetParentCell());
				rd.editorLocation = a_home;
				// the game's bandits stop at level 25 or so: past that they're only made tougher
				if (const int over = static_cast<int>(RE::PlayerCharacter::GetSingleton()->GetLevel()) - 27; over > 0) {
					auto* values = a->AsActorValueOwner();
					values->SetBaseActorValue(RE::ActorValue::kHealth, values->GetBaseActorValue(RE::ActorValue::kHealth) + 10.0f * over);
				}
				spdlog::info("Made {} ({:08X}) at level {}", Util::NameOf(a), a->GetFormID(), a->GetLevel());
				// spread them out (the game's own script move)
				Util::Papyrus(a, "MoveTo",
					RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(a_marker), static_cast<float>(Util::Roll(-a_spread, a_spread)),
						static_cast<float>(Util::Roll(-a_spread, a_spread)), 0.0f, true));
			}
			return a;
		}

		RE::Actor* Spawn(const std::string& a_name, const RE::BGSLocation* a_where, bool a_serial = false)
		{
			auto* marker = a_where ? a_where->worldLocMarker.get().get() : nullptr;
			if (!marker) {
				return nullptr;
			}
			auto* base = a_serial ? Bandit(Names::Of(a_name), "Bandit Chief") : nullptr;
			auto* a = Place(base ? base : Bandit(Names::Of(a_name)), marker, const_cast<RE::BGSLocation*>(a_where), 0);
			if (a) {
				a->SetDisplayName(a_name.c_str(), true);
				g_placed.push_back({ a->GetFormID(), marker->GetFormID() });
			}
			return a;
		}

		// their friends: a few for a thief, a whole band for a killer
		std::vector<RE::FormID> Gang(int a_sort, const RE::BGSLocation* a_where)
		{
			std::vector<RE::FormID> out;
			auto*                   marker = a_where ? a_where->worldLocMarker.get().get() : nullptr;
			const int size = a_sort == Names::kThief ? Util::Roll(1, 3) : a_sort == Names::kBrawler ? Util::Roll(2, 4) : Util::Roll(5, 7);
			for (int i = 0; marker && i < size; ++i) {
				if (auto* a = Place(Bandit({}), marker, const_cast<RE::BGSLocation*>(a_where), 250)) {
					out.push_back(a->GetFormID());
				}
			}
			return out;
		}

		using Names::kThief;
		using Names::kBrawler;
		using Names::kKiller;

		void Delete(RE::FormID a_ref)
		{
			if (auto* ref = a_ref ? RE::TESForm::LookupByID<RE::TESObjectREFR>(a_ref) : nullptr) {
				ref->Disable();
				ref->SetDelete(true);
			}
		}

		std::int32_t Pay(int a_sort)
		{
			return a_sort == kThief ? kThiefPay : a_sort == kBrawler ? kAssaultPay : a_sort == Names::kSerial ? kSerialPay : kMurderPay;
		}

		// three thieves are always wanted; someone worse only now and then, each kind resting a while after
		void Refresh()
		{
			auto&      s = Law::Get();
			const auto now = Util::Days();
			for (int tries = 0; s.thieves.size() < 3 && tries < 20; ++tries) {
				auto name = Names::Make(kThief);
				if (std::find(s.thieves.begin(), s.thieves.end(), name) == s.thieves.end()) {
					s.thieves.push_back(std::move(name));
				}
			}
			if (s.violent && now > s.violentUntil) {
				s.violent = 0;  // nobody took it up
			}
			if (s.violent || now < s.violentRoll) {
				return;
			}
			s.violentRoll = now + 0.5f;
			std::vector<int> ready;
			if (now >= s.nextAssault) {
				ready.push_back(kBrawler);
			}
			if (now >= s.nextMurder) {
				ready.push_back(kKiller);
			}
			if (ready.empty() || Util::Roll(0, 99) >= 40) {
				return;
			}
			int sort = ready[Util::Roll(0, static_cast<int>(ready.size()) - 1)];
			if (sort == kKiller && Util::Roll(0, 99) < 20) {
				sort = Names::kSerial;  // one murder bounty in five
			}
			s.violent = static_cast<std::uint32_t>(sort);
			s.violentName = Names::Make(sort);
			s.violentUntil = now + 2.0f;
			(sort == kBrawler ? s.nextAssault : s.nextMurder) =
				now + static_cast<float>(sort == kBrawler ? Config::Get().assaultCooldown : Config::Get().murderCooldown);
		}

		// spawns the target and opens the bounty's quest; a_posted: on a board, not yet taken
		bool Take(RE::FormID a_hold, int a_sort, const std::string& a_name, bool a_posted)
		{
			const int slot = Notices::FreeSlot();
			const bool serial = a_sort == Names::kSerial;
			auto*     where = !slot ? nullptr : serial ? Lair(a_hold) : Hideout();
			// "of Riften": the hold that wants them
			const std::string hold = Law::HoldName(a_hold);
			const auto        full = hold == "the hold" ? a_name : fmt::format("{} of {}", a_name, hold);
			auto*             marker = where ? where->worldLocMarker.get().get() : nullptr;
			spdlog::info("Bounty asked for: slot {}, hideout {}", slot, marker ? where->GetName() : "none");
			if (!marker) {
				return false;
			}
			Law::Contract c;  // no target yet: see Appear
			auto*         xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker);
			auto          stand = xmarker ? marker->PlaceObjectAtMe(xmarker, true) : nullptr;
			if (stand) {
				stand->SetDisplayName(full.c_str(), true);
				c.target = stand->GetFormID();
			}
			c.hold = a_hold;
			c.alive = a_sort == kKiller || serial ? 0 : 1;
			c.reward = Pay(a_sort);
			c.title = full;
			c.slot = static_cast<std::uint32_t>(slot);
			c.done = a_posted ? 4 : 0;
			c.posted = Util::Days();
			Notices::Start(c, stand ? stand.get() : marker, where);
			Law::Get().contracts.push_back(c);
			if (!a_posted) {
				Util::Notify(fmt::format("Bounty taken: {}, last seen at {}.{}", full, where->GetName(),
					serial ? " They work alone, and they're very dangerous." : " They have company."));
			}
			return true;
		}

		// takes one off the list of who's wanted
		bool TakeWanted(RE::FormID a_hold, int a_sort, const std::string& a_name, bool a_posted)
		{
			if (!Take(a_hold, a_sort, a_name, a_posted)) {
				return false;
			}
			auto& s = Law::Get();
			if (a_sort == kThief) {
				std::erase(s.thieves, a_name);
			} else {
				s.violent = 0;
			}
			return true;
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
			// careless or biased holds; a sleepless Dawnstar worst of all until the nightmares stop
			auto*     dawn = RE::TESForm::LookupByEditorID<RE::TESQuest>("DA16");
			const int chance = id == 0x2816E ? (dawn && dawn->IsCompleted() ? 5 : 15) : (id == 0x267E3 || id == 0x2816C) ? 12 : 4;
			if (first || Util::Roll(0, 99) >= static_cast<int>(chance * Law::Bias(id))) {
				return;
			}
			if (std::any_of(s.cases.begin(), s.cases.end(), [](const Law::Case& c) { return c.innocent && c.stage != Law::Stage::kClosed; })) {
				return;
			}
			const auto* where = Hideout();
			auto*       culprit = Spawn(Names::Make(Names::kStranger), where);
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
			g_offered.clear();
			// the culprit holds the goods, and something of theirs lies where it happened
			if (g_bundle) {
				culprit->AddObjectToContainer(g_bundle, nullptr, 1, nullptr);
			}
			if (g_scrap) {
				if (auto ref = guard->PlaceObjectAtMe(g_scrap, true)) {
					s.scrap = ref->GetFormID();
				}
			}
			Util::Notify(fmt::format("Word is going round: {}. The description sounds a lot like you. Ask around to find who did it.", Law::Headline(c)));
		}

		void Culprits()
		{
			for (auto& c : Law::Get().cases) {
				if (!c.innocent || c.stage == Law::Stage::kClosed) {
					continue;
				}
				auto* a = Util::ActorByID(c.culprit);
				auto* player = RE::PlayerCharacter::GetSingleton();
				// the goods taken off them clear you just as well
				const bool goods = g_bundle && player->GetInventoryCounts()[g_bundle] > 0;
				if (a && (a->IsDead() || a->IsDisabled() || goods)) {
					// only this case's share of the bounty comes off
					if (auto* hold = RE::TESForm::LookupByID<RE::TESFaction>(c.hold); hold && c.stage == Law::Stage::kWanted) {
						RE::PlayerCharacter::GetSingleton()->ModCrimeGoldValue(hold, false, -c.bounty);
						Justice::Settled(hold);
					}
					c.stage = Law::Stage::kClosed;
					if (goods) {
						player->RemoveItem(g_bundle, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
					}
					Util::Notify("You found the real culprit and the stolen goods. Your name is clear.");
					Renown::Deed(c.hold, "you cleared your own name and found the real culprit", 3);
				}
			}
		}

		// the scrap the culprit dropped
		void Scrap()
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!g_scrap || player->GetInventoryCounts()[g_scrap] <= 0) {
				return;
			}
			player->RemoveItem(g_scrap, 99, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			Law::Get().scrap = 0;
			for (auto& c : Law::Get().cases) {
				auto* culprit = c.innocent && c.stage != Law::Stage::kClosed ? Util::ActorByID(c.culprit) : nullptr;
				if (culprit) {
					c.clues = (std::max)(c.clues, 2u);
					auto* location = culprit->GetActorRuntimeData().editorLocation;
					Util::Ask(fmt::format("A torn scrap, dropped in a hurry. A scrawl reads, \"...{}... lie low at {}...\"", Util::NameOf(culprit),
								  location && location->GetName() && *location->GetName() ? location->GetName() : "the camp"),
						{ "Keep that in mind" }, [](int) {}, "A torn scrap");
					return;
				}
			}
		}

		void TakeHead(RE::Actor* a_body)
		{
			if (g_noHead && a_body && a_body->IsDead()) {
				RE::ActorEquipManager::GetSingleton()->EquipObject(a_body, g_noHead);
			}
		}

		int SortOf(const Law::Contract& c)
		{
			return c.reward == kThiefPay   ? kThief :
			       c.reward == kAssaultPay ? kBrawler :
			       c.reward == kSerialPay  ? static_cast<int>(Names::kSerial) :
			                                 kKiller;
		}

		// the invisible marker standing in for a target who isn't made yet, or null
		RE::TESObjectREFR* StandIn(const Law::Contract& c)
		{
			auto* ref = c.target ? RE::TESForm::LookupByID<RE::TESObjectREFR>(c.target) : nullptr;
			auto* base = ref ? ref->GetBaseObject() : nullptr;
			return base && base->GetFormID() == kXMarker ? ref : nullptr;
		}

		// the target and their friends are only made once you're close: nothing can kill them first, and they suit your
		// level on the day
		void Appear(Law::Contract& c)
		{
			auto* where = c.place ? RE::TESForm::LookupByID<RE::BGSLocation>(c.place) : nullptr;
			auto* marker = where ? where->worldLocMarker.get().get() : nullptr;
			if (!marker) {
				return;
			}
			auto* player = RE::PlayerCharacter::GetSingleton();
			bool  close = player->GetWorldspace() && player->GetWorldspace() == marker->GetWorldspace() &&
				player->GetPosition().GetDistance(marker->GetPosition()) < 10000.0f;
			for (auto* l = player->GetCurrentLocation(); l && !close; l = l->parentLoc) {
				close = l == where;
			}
			if (!close) {
				return;
			}
			const int sort = SortOf(c);
			const bool serial = sort == static_cast<int>(Names::kSerial);
			auto* target = Spawn(c.title, where, serial);
			if (!target) {
				return;
			}
			if (serial) {
				Arm(target);
			}
			Delete(c.target);
			c.target = target->GetFormID();
			c.gang = serial ? std::vector<RE::FormID>{} : Gang(sort, where);  // a serial killer works alone
			Notices::Point(c, target);
		}

		bool Yielded(RE::Actor* a) { return g_yield && a->IsInFaction(g_yield); }
		bool Captive(RE::Actor* a) { return g_captive && a->IsInFaction(g_captive); }

		void Calm(RE::Actor* a)
		{
			if (a->IsInCombat()) {
				if (auto* lists = RE::ProcessLists::GetSingleton()) {
					lists->StopCombatAndAlarmOnActor(a, false);
				}
			}
			a->AsActorValueOwner()->SetActorValue(RE::ActorValue::kAggression, 0.0f);
			a->AsActorValueOwner()->SetActorValue(RE::ActorValue::kAssistance, 0.0f);
			if (g_captive && !Captive(a)) {
				a->AddToFaction(g_captive, 0);
			}
			// only when something is out: a sheathe order every second knocks the tied-hands pose off again
			if (a->AsActorState()->IsWeaponDrawn()) {
				a->DrawWeaponMagicHands(false);
			}
		}

		// bound and walking: they stay with you, however you travel, with their hands tied
		void Escort(RE::Actor* a)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			Calm(a);
			if (Extras::Fleeing(a->GetFormID())) {
				return;
			}
			auto* here = player->GetParentCell();
			auto* there = a->GetParentCell();
			const bool apart = here && there != here && (here->IsInteriorCell() || (there && there->IsInteriorCell()));
			if (apart || a->GetPosition().GetDistance(player->GetPosition()) > 3000.0f) {
				a->MoveTo(player);
			}
			Util::Papyrus(a, "KeepOffsetFromActor",
				RE::MakeFunctionArguments(static_cast<RE::Actor*>(player), 0.0f, -120.0f, 0.0f, 0.0f, 0.0f, 0.0f, 300.0f, 100.0f));
			// the game's own tied-hands pose; a door, a stumble or a load drops it, so it's put back every few seconds
			if (a->Is3DLoaded() && g_beat % 4 == 0) {
				const bool taken = a->NotifyAnimationGraph("OffsetBoundStandingStart");
				auto*      idle = RE::TESForm::LookupByID<RE::TESIdleForm>(0x000B600A);  // the same pose, as the game's own idle
				if (!taken && idle) {
					Util::Papyrus(a, "PlayIdle", RE::MakeFunctionArguments(static_cast<RE::TESIdleForm*>(idle)));
				}
				if (g_beat % 20 == 0) {
					spdlog::info("Bound pose on {}: {}", Util::NameOf(a), taken ? "taken" : "refused, played as an idle");
				}
			}
		}

		// someone beaten throws down their weapon: the fight ends and they can be talked to, with the choice as dialogue
		void Surrender(RE::FormID a_id)
		{
			auto* a = Util::ActorByID(a_id);
			if (!a) {
				return;
			}
			Util::Papyrus(a, "RemoveFromAllFactions", RE::MakeFunctionArguments());
			Util::Notify(fmt::format("{} throws down their weapon. Speak to them.", Util::NameOf(a)));
			// (the factions go a moment later, so ours is added after that)
			Util::Later(500, [a_id] {
				auto* t = Util::ActorByID(a_id);
				if (!t || t->IsDead() || !g_yield) {
					return;
				}
				t->AddToFaction(g_yield, 0);
				Calm(t);
			});
		}

		// the beaten one speaks first, once the fighting around you is over and you're near (three tries, then it's up to you)
		void Offer(RE::Actor* a)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* ui = RE::UI::GetSingleton();
			auto* topics = RE::MenuTopicManager::GetSingleton();
			auto& tries = g_offered[a->GetFormID()];
			if (tries < 0 || !ui || !topics) {
				return;
			}
			if (ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME)) {
				auto speaker = topics->speaker.get();
				if (speaker && speaker->GetFormID() == a->GetFormID()) {
					tries = -1;
				}
				return;
			}
			if (tries < 3 && g_beat % 4 == 0 && !ui->GameIsPaused() && !player->IsInCombat() && a->Is3DLoaded() &&
				a->GetPosition().GetDistance(player->GetPosition()) < 500.0f) {
				++tries;
				spdlog::info("{} has given up: opening the conversation (try {})", Util::NameOf(a), tries);
				a->ActivateRef(player, 0, nullptr, 1, false);
			}
		}

		void Targets()
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			for (auto& c : Law::Get().contracts) {
				if (c.done == 0 && (!c.target || StandIn(c))) {
					Appear(c);
					continue;
				}
				auto* a = Util::ActorByID(c.target);
				if (!a) {
					continue;
				}
				if (c.done == 1 && !a->IsDisabled()) {
					if (a->IsDead()) {
						c.done = 0;  // died on the way: bring proof instead
						continue;
					}
					Escort(a);
					continue;
				}
				if (!Open(c)) {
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
				if (Yielded(a)) {
					Calm(a);
					Offer(a);
					continue;
				}
				// wanted alive: beaten, they give up
				const float health = a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
				const float max = a->GetActorValueMax(RE::ActorValue::kHealth);
				if (a->Is3DLoaded() && a->IsInCombat() && max > 0.0f && health / max < 0.3f && !Captive(a) && !g_asked.contains(c.target)) {
					g_asked.insert(c.target);
					Surrender(c.target);
				}
			}
		}

		void GiveUp()  // a beaten culprit gives up, and can be marched to a guard
		{
			for (const auto& c : Law::Get().cases) {
				auto* a = c.innocent && c.stage != Law::Stage::kClosed ? Util::ActorByID(c.culprit) : nullptr;
				if (!a || a->IsDead() || a->IsDisabled()) {
					continue;
				}
				if (Yielded(a)) {
					Calm(a);
					Offer(a);
					continue;
				}
				if (Captive(a)) {
					Escort(a);
					if (Util::NearestGuard(a, 600.0f)) {
						Util::Notify(fmt::format("The guards take {} away.", Util::NameOf(a)));
						a->Disable();
					}
					continue;
				}
				if (!a->Is3DLoaded() || !a->IsInCombat() || g_asked.contains(c.culprit)) {
					continue;
				}
				const float max = a->GetActorValueMax(RE::ActorValue::kHealth);
				if (max > 0.0f && a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth) / max < 0.3f) {
					g_asked.insert(c.culprit);
					Surrender(c.culprit);
				}
			}
		}

		void Bodies(float a_now)
		{
			auto& s = Law::Get();
			std::erase_if(s.bodies, [a_now](const Law::Body& b) {
				auto* a = Util::ActorByID(b.actor);
				// anyone who comes upon it raises the alarm; otherwise it turns up after half a day
				bool found = a_now >= b.found;
				if (!found && a && a->Is3DLoaded()) {
					for (auto* other : Util::Nearby(4000.0f)) {
						bool picked = false;
						const float reach = Util::IsGuard(other) ? 1500.0f : 700.0f;
						if (other != a && Util::IsPerson(other) && !other->IsPlayerTeammate() &&
							other->GetPosition().GetDistance(a->GetPosition()) < reach && other->HasLineOfSight(a, picked)) {
							spdlog::info("{} came upon the body of {}", Util::NameOf(other), Util::NameOf(a));
							found = true;
							break;
						}
					}
				}
				if (!found) {
					return false;
				}
				// seen being done: the law already has it
				auto* hold = RE::TESForm::LookupByID<RE::TESFaction>(b.hold);
				const auto& s2 = Law::Get();
				if ((hold && RE::PlayerCharacter::GetSingleton()->GetViolentCrimeGoldValue(hold) > 0) ||
					std::any_of(s2.pending.begin(), s2.pending.end(), [](const Law::Pending& p) { return p.kind == Law::Kind::kMurder; })) {
					return true;
				}
				// moved well away, or gone: the victim is just missing
				if (!a || a->IsDisabled() || a->GetPosition().GetDistance({ b.x, b.y, b.z }) > 1200.0f) {
					return true;
				}
				// another body from the same killing is the same case, only worse
				for (auto& x : Law::Get().cases) {
					if (x.kind != Law::Kind::kMurder || x.hold != b.hold || x.innocent || !Law::Open(x) || x.place != b.place ||
						std::abs(a_now - x.day) > 0.25f) {
						continue;
					}
					++x.victims;
					x.bounty += b.hold == 0x28170 ? 1500 : 1000;
					x.suspicion += 15.0f;
					Util::Notify(fmt::format("Another body has been found: the guards now call it {} {}.", x.victims == 2 ? "a" : "the",
						Law::Headline(x)));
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
				if (auto* cell = a->GetParentCell()) {
					c.cell = cell->GetFormID();
				}
				if (auto* xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker)) {
					if (auto ref = a->PlaceObjectAtMe(xmarker, true)) {
						c.marker = ref->GetFormID();
					}
				}
				for (int i = 0; i < 3; ++i) {
					c.taken[i] = b.carried[i];
				}
				if (b.hold == 0x28170) {
					c.bounty = 1500;  // Falkreath digs deep into any unexplained death
				}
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
					// (the dying are always hostile by now: judge them by their nature instead)
					const bool killer = a && a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kAggression) >= 2.0f;
					spdlog::info("Killed {}: townsfolk {}, person {}", Util::NameOf(a), hold != nullptr, a && Util::IsPerson(a));
					if (!hold || !Util::IsPerson(a) || killer || !Config::Get().investigations) {
						return;
					}
					const auto p = a->GetPosition();
					Law::Body body{ id, hold->GetFormID(), p.x, p.y, p.z, Util::Days() + 0.5f, Law::PlaceName() };
					// their better things: found on you later, they tell a story
					int n = 0;
					for (auto& [object, data] : a->GetInventory()) {
						if (n < 3 && data.first > 0 && object->GetFormID() != 0xF && object->GetGoldValue() >= 50 && data.second &&
							!data.second->IsWorn()) {
							body.carried[n++] = object->GetFormID();
						}
					}
					Law::Get().bodies.push_back(body);
				});
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		// the Missives board, when the mod is there: reading it shows the crime notices too
		void Offer(RE::FormID a_hold)
		{
			Refresh();
			struct Choice
			{
				std::uint32_t posted = 0;  // already on a board: its slot
				int         sort = kThief;
				std::string name;
			};
			auto&                    law = Law::Get();
			std::vector<Choice>      choices;
			std::vector<std::string> rows;
			const auto               add = [&](std::uint32_t a_posted, int a_sort, const std::string& a_name) {
				choices.push_back({ a_posted, a_sort, a_name });
				const std::string hold = Law::HoldName(a_hold);
				const auto        shown = a_posted || hold == "the hold" ? a_name : fmt::format("{} of {}", a_name, hold);
				rows.push_back(a_sort == Names::kSerial ? fmt::format("{}, a serial killer, dead or alive ({} gold)", shown, Pay(a_sort)) :
				               a_sort == kKiller         ? fmt::format("{}, dead or alive ({} gold)", shown, Pay(a_sort)) :
				                                   fmt::format("{}, wanted alive ({} gold, half if dead)", shown, Pay(a_sort)));
			};
			int thieves = 0;
			for (const auto& c : law.contracts) {
				if (c.done == 4) {
					const int sort = SortOf(c);
					add(c.slot, sort, c.title);
					thieves += sort == kThief ? 1 : 0;
				}
			}
			for (const auto& name : law.thieves) {
				if (thieves++ < 3) {
					add(0, kThief, name);
				}
			}
			if (law.violent) {
				add(0, static_cast<int>(law.violent), law.violentName);
			}
			rows.push_back("Not today");
			Util::Ask("Which one will you take?", rows, [a_hold, choices](int i) {
				if (i < 0 || i >= static_cast<int>(choices.size())) {
					return;
				}
				const auto& pick = choices[i];
				if (Notices::Taken(a_hold) >= Notices::kTakenPerHold) {
					Util::Notify("\"You've three of ours already. Finish one first.\"");
				} else if (pick.posted) {
					for (auto& c : Law::Get().contracts) {
						if (c.done == 4 && c.slot == pick.posted) {
							c.done = 0;
							Notices::Unpin(c);
							Util::Notify(fmt::format("Bounty taken: {}.", c.title));
						}
					}
				} else if (!Notices::FreeSlot()) {
					Util::Notify("\"Finish the ones you have first.\"");
				} else if (!TakeWanted(a_hold, pick.sort, pick.name, false)) {
					Util::Notify("\"Nothing like that just now.\"");
				}
			}, "Bounties");
		}

		// what's posted here: only this hold's own business
		std::string CrimeNews(RE::FormID a_hold)
		{
			auto*                    player = RE::PlayerCharacter::GetSingleton();
			std::vector<std::string> lines;
			for (auto it = Law::Get().cases.rbegin(); it != Law::Get().cases.rend() && lines.size() < 4; ++it) {
				const auto& c = *it;
				if (c.hold != a_hold || c.stage == Law::Stage::kClosed || c.stage == Law::Stage::kCold) {
					continue;
				}
				// some crimes belong to no hold (other peoples' own law): leave the name off those
				std::string hold = Law::HoldName(c.hold);
				if (hold == "the hold") {
					hold.clear();
				}
				const auto  lead = hold.empty() ? std::string() : hold + ". ";
				std::string line;
				// three levels: reported, the suspect described, wanted by name
				if (c.stage == Law::Stage::kWanted) {
					line = fmt::format("WANTED{}. {}, for {}. Last seen {}.", hold.empty() ? "" : " in " + hold, Util::NameOf(player),
						Law::Headline(c), Law::Describe(c.looks));
				} else if (c.stage == Law::Stage::kSuspect) {
					line = fmt::format("{}Guards are looking into the {}. They want to question {}.", lead, Law::Headline(c),
						Law::Describe(c.looks));
				} else {
					line = fmt::format("{}A witness has reported the {}, and the guards are investigating.", lead, Law::Headline(c));
				}
				if (c.serial) {
					line += " A serial killer is at work.";
				}
				// (two killings in one place read the same: once is enough)
				if (std::find(lines.begin(), lines.end(), line) == lines.end()) {
					lines.push_back(std::move(line));
				}
			}
			std::string text;
			for (const auto& line : lines) {
				text += line + "\n\n";
			}
			return text.empty() ? "Nothing new to report. It's been quiet lately." : text;
		}

		RE::FormID g_reopened = 0;  // a board we opened again ourselves: no second question

		void CloseBoard()
		{
			if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
				queue->AddMessage(RE::ContainerMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
			}
		}

		void OpenBoard(RE::FormID a_board)
		{
			auto* board = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_board);
			auto* ui = RE::UI::GetSingleton();
			if (board && ui && !ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME)) {
				g_reopened = a_board;
				board->ActivateRef(RE::PlayerCharacter::GetSingleton(), 0, nullptr, 1, false);
			}
		}

		// a board holds the missives; bounties and crime notices are read there too
		void Board(RE::FormID a_board)
		{
			auto* board = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_board);
			Notices::Pinup(board);
			const auto& law = Law::Get();
			const bool  news = Config::Get().announcements &&
			                  std::any_of(law.cases.begin(), law.cases.end(), [&](const Law::Case& c) { return c.hold == law.hold; });
			const bool bounties = Config::Get().bounties;
			if (!news && !bounties) {
				return;
			}
			std::vector<std::string> rows{ "The missives" };
			std::vector<int>         what{ 0 };
			if (bounties) {
				rows.push_back("The bounties");
				what.push_back(1);
			}
			if (news) {
				rows.push_back("The crime notices");
				what.push_back(2);
			}
			rows.push_back("Step away");
			what.push_back(3);
			// shut the board first and ask once it's gone: UIHOLD can't draw over its own container screen
			Util::Later(150, [a_board, rows, what] {
				CloseBoard();
				Util::Later(350, [a_board, rows, what] {
					Util::Ask("What will you read?", rows, [a_board, what](int i) {
						const int pick = i >= 0 && i < static_cast<int>(what.size()) ? what[i] : 3;
						if (pick == 0) {
							OpenBoard(a_board);
						} else if (pick == 1) {
							const auto here = Law::Get().hold;
							Offer(here ? here : RE::FormID{ 0x000267EA });
						} else if (pick == 2) {
							Util::Ask(CrimeNews(Law::Get().hold), { "Look at the missives", "Close" }, [a_board](int next) {
								if (next == 0) {
									OpenBoard(a_board);
								}
							}, "Crime notices");
						}
					}, "Notice board");
				});
			});
		}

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
				if (file && name && std::string_view(file->GetFilename()).find("Missives") != std::string_view::npos &&
					std::string_view(name).find("Board") != std::string_view::npos) {
					const auto id = a_event->objectActivated->GetFormID();
					SKSE::GetTaskInterface()->AddTask([id] {
						if (g_reopened == id) {
							g_reopened = 0;
							return;
						}
						Board(id);
					});
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void Post(RE::FormID a_hold, bool a_violent)
	{
		if (!Config::Get().bounties) {
			return;
		}
		Refresh();
		const auto& law = Law::Get();
		if (a_violent) {
			if (law.violent) {
				TakeWanted(a_hold, static_cast<int>(law.violent), std::string(law.violentName), true);
			}
		} else if (!law.thieves.empty()) {
			TakeWanted(a_hold, kThief, std::string(law.thieves.front()), true);
		}
	}

	void OnDataLoaded()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		g_captive = dh->LookupForm<RE::TESFaction>(EspIds::kCaptiveFaction, EspIds::kPlugin);
		g_yield = dh->LookupForm<RE::TESFaction>(EspIds::kYieldFaction, EspIds::kPlugin);
		g_sack = dh->LookupForm<RE::TESObjectMISC>(EspIds::kSack, EspIds::kPlugin);
		g_noHead = dh->LookupForm<RE::TESObjectARMO>(EspIds::kNoHead, EspIds::kPlugin);
		g_scrap = dh->LookupForm<RE::TESObjectMISC>(EspIds::kScrap, EspIds::kPlugin);
		g_bundle = dh->LookupForm<RE::TESObjectMISC>(EspIds::kBundle, EspIds::kPlugin);
		// the sack borrows the model of a sack already in the game: the plain burlap ones first, then one you can carry (those show in
		// the inventory), a container's if not
		if (auto* misc = g_sack ? g_sack->As<RE::TESObjectMISC>() : nullptr) {
			const auto lower = [](const char* a_text) {
				std::string out = a_text ? a_text : "";
				std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
				return out;
			};
			RE::TESBoundObject* source = nullptr;
			const char*         model = nullptr;
			int                 best = 0;
			const auto          consider = [&](RE::TESBoundObject* a_form, const char* a_model, int a_rank) {
				const auto path = lower(a_model);
				if (a_form == g_sack || a_form == g_bundle || a_form == g_scrap || path.find("sack") == std::string::npos) {
					return;
				}
				// the game's brown burlap sacks; a flour sack (white, printed) only if there's neither
				const int rank = path.find("miscsacksmall") != std::string::npos ? 9 :
				                 path.find("miscsacklarge") != std::string::npos ? 8 :
				                                                                   a_rank;
				if (rank > best) {
					best = rank;
					source = a_form;
					model = a_model;
				}
			};
			for (auto* f : dh->GetFormArray<RE::TESObjectMISC>()) {
				if (f) {
					consider(f, f->GetModel(), 4);
				}
			}
			for (auto* f : dh->GetFormArray<RE::IngredientItem>()) {
				if (f) {
					consider(f, f->GetModel(), 4);
				}
			}
			for (auto* f : dh->GetFormArray<RE::AlchemyItem>()) {
				if (f) {
					consider(f, f->GetModel(), 4);
				}
			}
			for (auto* f : dh->GetFormArray<RE::TESObjectCONT>()) {
				if (f) {
					consider(f, f->GetModel(), 1);
				}
			}
			if (source) {
				misc->SetModel(model);
				misc->boundData = source->boundData;
				if (auto* bundle = g_bundle ? g_bundle->As<RE::TESObjectMISC>() : nullptr) {
					bundle->SetModel(model);
					bundle->boundData = source->boundData;
				}
				spdlog::info("Proof sack uses {} (from {:08X})", model, source->GetFormID());
			}
		}
		static DeathSink death;
		static BoardSink board;
		auto*            events = RE::ScriptEventSourceHolder::GetSingleton();
		events->AddEventSink<RE::TESDeathEvent>(&death);
		events->AddEventSink<RE::TESActivateEvent>(&board);
	}

	void Forget(RE::FormID a_id)
	{
		g_asked.erase(a_id);
		g_offered.erase(a_id);
	}

	int Attackers(int a_count)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		int   n = 0;
		for (int i = 0; i < a_count; ++i) {
			auto* a = Place(Bandit({}), player, player->GetCurrentLocation(), 1400);
			if (a) {
				Util::Papyrus(a, "StartCombat", RE::MakeFunctionArguments(static_cast<RE::Actor*>(player)));
				++n;
			}
		}
		return n;
	}

	void Choose(RE::Actor* a_who, bool a_tie)
	{
		if (!a_who || !g_yield || !g_captive || !a_who->IsInFaction(g_yield)) {
			return;
		}
		a_who->RemoveFromFaction(g_yield);
		const auto id = a_who->GetFormID();
		if (a_tie) {
			for (auto& x : Law::Get().contracts) {
				if (x.target == id && Open(x)) {
					x.done = 1;
				}
			}
			g_beat = 0;
			Util::Notify(fmt::format("{} is bound. Walk them to a guard.", Util::NameOf(a_who)));
			return;
		}
		// a bandit again first, so finishing them is no crime
		a_who->RemoveFromFaction(g_captive);
		if (auto* bandits = RE::TESForm::LookupByID<RE::TESFaction>(0x0001BCC0)) {
			a_who->AddToFaction(bandits, 0);
		}
		Util::Later(1500, [id] {  // after they've had their last word
			if (auto* t = Util::ActorByID(id); t && !t->IsDead()) {
				Util::Papyrus(t, "Kill", RE::MakeFunctionArguments(static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton())));
			}
		});
	}

	void Update(float a_now)
	{
		++g_beat;
		if (Config::Get().bounties) {
			Targets();
		}
		CheckPlaced();
		Scrap();
		GiveUp();
		Culprits();
		Wrongful(a_now);
		Bodies(a_now);
	}

	void News(RE::Actor* a_guard)
	{
		if (Config::Get().announcements) {
			auto* hold = a_guard ? a_guard->GetCrimeFaction() : nullptr;
			Util::Ask(CrimeNews(hold ? hold->GetFormID() : Law::Get().hold), { "Close" }, [](int) {}, "Crime notices");
		}
	}

	void Bounties(RE::Actor* a_guard)
	{
		auto* hold = a_guard ? a_guard->GetCrimeFaction() : nullptr;
		const auto id = hold ? hold->GetFormID() : Law::Get().hold;
		if (id && Config::Get().bounties) {
			Offer(id);
		}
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
		auto*       topic = topics->lastSelectedDialogue->parentTopic;
		const auto* plugin = topic ? topic->GetFile(0) : nullptr;
		if (!plugin || !Logic::AsksForWork(plugin->GetFilename(), topics->lastSelectedDialogue->topicText.c_str())) {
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
		auto* hold = a->GetCrimeFaction();
		if (Notices::FreeSlot() != 0 && (!hold || Notices::Taken(hold->GetFormID()) < Notices::kTakenPerHold)) {
			Bounties(a);
		}
	}

	bool CanTurnIn()
	{
		return std::any_of(Law::Get().contracts.begin(), Law::Get().contracts.end(), [](const Law::Contract& c) { return c.done == 1 || c.done == 2; });
	}

	void TurnIn(RE::Actor* a_guard)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* gold = RE::TESForm::LookupByID<RE::TESBoundObject>(0xF);
		// only the hold that posted a bounty pays it (a guard who names no hold speaks for the one you're standing in)
		auto*       theirs = a_guard ? a_guard->GetCrimeFaction() : nullptr;
		const auto  here = theirs ? theirs->GetFormID() : Law::Get().hold;
		bool        ours = false;
		RE::FormID  elsewhere = 0;
		std::erase_if(Law::Get().contracts, [&](const Law::Contract& c) {
			if (c.done != 1 && c.done != 2) {
				return false;
			}
			if (c.hold && c.hold != here) {
				elsewhere = c.hold;
				return false;
			}
			ours = true;
			if (c.done == 1) {  // the captive has to be here
				auto* t = Util::ActorByID(c.target);
				if (t && !t->IsDisabled()) {
					if (t->GetPosition().GetDistance(player->GetPosition()) > 1500.0f) {
						Util::Notify(fmt::format("\"Where's {}? Bring them here.\"", c.title));
						return false;
					}
					t->Disable();
				}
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
			if (SortOf(c) == static_cast<int>(Names::kSerial)) {
				Renown::Deed(c.hold, fmt::format("you ended {}", c.title), 20);  // big enough for the neighbours to hear
			} else if (c.done == 1) {
				Renown::Deed(c.hold, fmt::format("you brought {} in alive", c.title), 4);
			} else {
				Renown::Deed(c.hold, fmt::format("you collected the bounty on {}", c.title), 2);
			}
			Notices::Finish(c, true);
			Disband(c, false);
			return true;
		});
		if (!ours && elsewhere) {
			Util::Notify(fmt::format("\"Not our bounty. Take it to a guard in {}.\"", Law::HoldName(elsewhere)));
		}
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
			if (!culprit || Util::Roll(0, 99) >= 20) {   // one in five knows anything: it takes some asking
				Util::Notify("\"Didn't see a thing.\"");
				return;
			}
			++c.clues;
			if (c.clues == 1) {
				Util::Notify(fmt::format("\"A stranger, about your build, dressed much like you. I heard the name {}.\"", Util::NameOf(culprit)));
			} else {
				auto* location = culprit->GetActorRuntimeData().editorLocation;
				Util::Notify(fmt::format("\"I saw which way {} went. Try {}.\"", Util::NameOf(culprit),
					location && location->GetName() && *location->GetName() ? location->GetName() : "the camps out in the wilds"));
			}
			return;
		}
	}

	// the bounty's over: their friends go (a_all: even ones standing in front of you)
	void Disband(const Law::Contract& c, bool a_all)
	{
		for (const auto id : c.gang) {
			auto* a = Util::ActorByID(id);
			if (a && !a->IsDead() && (a_all || !a->Is3DLoaded())) {
				a->Disable();
				a->SetDelete(true);
			}
		}
	}
}
