// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// A report no longer puts a bounty on at once: it opens a case. The bounty is held in the case while guards look.
//   clues:  your description (matches what you wear now), being near the scene, the stolen goods on you
//   one clue: a guard questions you.  two: you're a suspect and they search you.  matching goods: wanted.
// Suspicion also builds by the day when your face was seen. A case nobody can pin on you goes cold.
#include "Law.h"
#include "Config.h"
#include "Contracts.h"
#include "Justice.h"
#include "Util.h"

namespace Law
{
	namespace
	{
		constexpr std::uint32_t kRec = 'LAWS';
		constexpr std::uint32_t kVersion = 1;

		// crime factions
		constexpr RE::FormID kWhiterun = 0x000267EA, kEastmarch = 0x000267E3, kHaafingar = 0x00029DB0, kRift = 0x0002816B,
							 kReach = 0x0002816C, kHjaalmarch = 0x0002816D, kPale = 0x0002816E, kWinterhold = 0x0002816F,
							 kFalkreath = 0x00028170;
		// races
		constexpr RE::FormID kArgonian = 0x013740, kHighElf = 0x013743, kDarkElf = 0x013742, kKhajiit = 0x013745, kNord = 0x013746,
							 kWoodElf = 0x013749;
		constexpr RE::FormID kImperialSide = 0x0002BF9A, kStormcloakSide = 0x0002BF9B;
		constexpr RE::FormID kThievesGuild = 0x00029DA9, kCollege = 0x0001F258, kVampire = 0x000A82BB;
		constexpr RE::FormID kThaneQuest = 0x00087E24;  // FavorJarlsMakeFriends

		constexpr float kQuestionRange = 500.0f;
		constexpr float kSceneRange = 4000.0f;
		constexpr float kWanted = 100.0f;

		State g_state;
		float g_tick = 0.0f;
		bool  g_asking = false;
		float g_askingSince = 0.0f;
		float g_lastDay = -1.0f;

		struct HoldInfo
		{
			RE::FormID  id;
			const char* name;
			const char* thane;  // the thane variable's prefix
		};
		constexpr HoldInfo kHolds[] = { { kWhiterun, "Whiterun", "Whiterun" }, { kEastmarch, "Windhelm", "Eastmarch" },
			{ kHaafingar, "Solitude", "Haafingar" }, { kRift, "Riften", "Rift" }, { kReach, "Markarth", "Reach" },
			{ kHjaalmarch, "Morthal", "Hjaalmarch" }, { kPale, "Dawnstar", "Pale" }, { kWinterhold, "Winterhold", "Winterhold" },
			{ kFalkreath, "Falkreath", "Falkreath" } };

		bool QuestDone(const char* a_editorID)
		{
			auto* q = RE::TESForm::LookupByEditorID<RE::TESQuest>(a_editorID);
			return q && q->IsCompleted();
		}

		float ColdDays(const Case& c)
		{
			const auto& s = Config::Get();
			const int   severity = SeverityOf(c.kind);
			float       days = static_cast<float>(severity == 0 ? s.coldPetty : severity == 1 ? s.coldSerious : s.coldMurder);
			return c.hold == kHaafingar ? days * 1.5f : days;  // Solitude keeps records longest
		}

		int Stolen(const Case* a_match)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			int   n = 0;
			for (auto& [object, data] : player->GetInventory()) {
				auto& [count, entry] = data;
				if (count <= 0 || !entry || entry->IsOwnedBy(player, true)) {
					continue;
				}
				auto* owner = entry->GetOwner();
				if (!a_match || (owner && owner->GetFormID() == a_match->owner)) {
					n += count;
				}
			}
			return n;
		}

		bool Matches(const Looks& a_seen)
		{
			const Looks now = LooksNow();
			if (!a_seen.faceHidden && !now.faceHidden) {
				return true;  // they saw your face, and there it is
			}
			return (a_seen.body && a_seen.body == now.body) || (a_seen.head && a_seen.head == now.head);
		}

		bool NearScene(const Case& c)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* cell = player->GetParentCell();
			if (cell && cell->IsInteriorCell()) {
				return cell->GetFormID() == c.cell;
			}
			return player->GetPosition().GetDistance({ c.x, c.y, c.z }) < kSceneRange;
		}

		Case* Find(std::uint32_t a_id)
		{
			for (auto& c : g_state.cases) {
				if (c.id == a_id) {
					return &c;
				}
			}
			return nullptr;
		}

		void Answered() { g_asking = false; }

		void Blame(std::uint32_t a_case)
		{
			std::vector<RE::FormID>  who;
			std::vector<std::string> names;
			for (auto* a : Util::Nearby(2500.0f)) {
				// never children, followers, guards or anyone the game needs alive
				if (who.size() < 5 && Util::IsPerson(a) && !a->IsChild() && !a->IsPlayerTeammate() && !a->IsEssential() && !Util::IsGuard(a)) {
					who.push_back(a->GetFormID());
					names.push_back(Util::NameOf(a));
				}
			}
			if (who.empty()) {
				Util::Notify("There's nobody here to point at.");
				return;
			}
			names.push_back("Never mind");
			g_asking = true;
			Util::Ask("Who did it?", names, [a_case, who](int i) {
				Answered();
				auto* c = Find(a_case);
				if (!c || i < 0 || i >= static_cast<int>(who.size())) {
					return;
				}
				auto* target = Util::ActorByID(who[i]);
				if (!target) {
					return;
				}
				const float speech = RE::PlayerCharacter::GetSingleton()->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeech);
				if (Util::Roll(0, 99) < 25 + static_cast<int>(speech / 2.0f)) {
					const bool watching = target->GetPosition().GetDistance(RE::PlayerCharacter::GetSingleton()->GetPosition()) < 600.0f;
					Justice::Frame(target, c->hold, watching);
					Util::Notify(fmt::format("The guards take {} away.", Util::NameOf(target)));
					c->stage = Stage::kClosed;
				} else {
					Util::Notify(fmt::format("{} has an alibi. The guard's eyes come back to you.", Util::NameOf(target)));
					c->suspicion += 45.0f;
				}
			});
		}

		void Question(Case& c, const std::string& a_guard, int a_clues)
		{
			const std::uint32_t id = c.id;
			const int           bribe = (std::max)(25, c.bounty * (c.hold == kRift || c.hold == kPale ? 1 : 3));
			std::string text = fmt::format("{}: \"Stop there. I have questions about the {}.\"", a_guard, Headline(c));
			if (a_clues > 1) {
				text += " \"You're a suspect. Turn out your pockets.\"";
			}
			g_asking = true;
			g_askingSince = Util::Days();
			Util::Ask(text, { "Deny it", "Blame someone else", fmt::format("Bribe ({} gold)", bribe), "Confess", "Walk away" },
				[id, bribe, a_clues](int i) {
					Answered();
					auto* c = Find(id);
					auto* player = RE::PlayerCharacter::GetSingleton();
					if (!c || !player) {
						return;
					}
					const int speech = static_cast<int>(player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeech));
					const int roll = Util::Roll(0, 99);
					if (i != 3 && a_clues > 1 && Stolen(c) > 0) {
						MakeWanted(*c, "The search turns up what was taken.");
						return;
					}
					switch (i) {
					case 0:
						if (roll < 30 + speech / 2 - (a_clues - 1) * 20) {
							Util::Notify("The guard believes you, for now.");
							c->suspicion -= 40.0f;
						} else {
							Util::Notify("The guard doesn't believe you.");
							c->suspicion += 30.0f * Bias(c->hold);
						}
						break;
					case 1:
						Blame(id);
						break;
					case 2:
						{
							auto* gold = RE::TESForm::LookupByID<RE::TESBoundObject>(0xF);
							if (player->GetGoldAmount() < bribe) {
								Util::Notify("You don't have that much.");
								c->suspicion += 20.0f;
							} else if (roll < (c->hold == kHaafingar ? 30 : c->hold == kRift || c->hold == kPale ? 90 : 65)) {
								player->RemoveItem(gold, bribe, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
								Util::Notify("The guard pockets the gold. This never happened.");
								c->stage = Stage::kClosed;
							} else {
								Util::Notify("The guard won't be bought, and remembers that you tried.");
								c->suspicion += 50.0f;
							}
							break;
						}
					case 3:
						c->bounty = c->bounty / 2;  // a lighter sentence
						MakeWanted(*c, "You confess. The guard goes easier on you.");
						break;
					default:
						Util::Notify("You walk off. That looks bad.");
						c->suspicion += 35.0f * Bias(c->hold);
						break;
					}
					if (c->stage != Stage::kClosed && c->stage != Stage::kWanted && c->suspicion >= kWanted) {
						MakeWanted(*c, "The guards have made up their minds.");
					}
				});
		}

		void Investigate(float a_now)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			for (auto& c : g_state.cases) {
				if (c.stage == Stage::kClosed) {
					continue;
				}
				if (c.stage == Stage::kWanted) {
					// paid, served or pardoned
					auto* hold = RE::TESForm::LookupByID<RE::TESFaction>(c.hold);
					if (!hold || player->GetCrimeGoldValue(hold) == 0) {
						c.stage = Stage::kClosed;
					}
					continue;
				}
				if (!c.innocent && a_now - c.day > ColdDays(c)) {
					c.stage = Stage::kClosed;
					Util::Notify(fmt::format("The trail has gone cold: {}.", Headline(c)));
					continue;
				}
				if (c.innocent && a_now - c.day > ColdDays(c)) {
					c.stage = Stage::kClosed;
					continue;
				}
				// investigations take time: your name comes up by the day if your face was seen
				if (!c.looks.faceHidden && a_now - c.day > 0.5f) {
					if (c.suspicion >= kWanted) {
						MakeWanted(c, "Someone put a name to your face.");
						continue;
					}
					if (c.suspicion >= kWanted / 2.0f && c.stage == Stage::kReported) {
						c.stage = Stage::kSuspect;
						Util::Notify(fmt::format("The guards are looking for someone like you: {}.", Headline(c)));
					}
				}
			}
			// old closed cases are forgotten
			std::erase_if(g_state.cases, [a_now](const Case& c) { return c.stage == Stage::kClosed && a_now - c.day > 1.0f; });
		}

		void Patrol(float a_now)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* ui = RE::UI::GetSingleton();
			if (g_asking && a_now - g_askingSince > 0.05f) {
				g_asking = false;  // (a box the game dropped)
			}
			if (!Config::Get().questioning || g_asking || !ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) ||
				player->IsInCombat() || player->IsSneaking()) {
				return;
			}
			for (auto& c : g_state.cases) {
				if ((c.stage != Stage::kReported && c.stage != Stage::kSuspect) || a_now < c.nextQuestion || a_now - c.day < 0.04f) {
					continue;
				}
				auto* guard = Util::NearestGuard(player, kQuestionRange);
				if (!guard || guard->GetCrimeFaction() == nullptr || guard->GetCrimeFaction()->GetFormID() != c.hold) {
					continue;
				}
				const bool match = Matches(c.looks);
				const bool scene = NearScene(c);
				const bool goods = c.owner && Stolen(&c) > 0;
				const int  clues = (match ? 1 : 0) + (scene ? 1 : 0) + (goods ? 1 : 0) + (c.stage == Stage::kSuspect ? 1 : 0);
				if (clues == 0) {
					continue;
				}
				c.nextQuestion = a_now + 0.5f;
				if (clues > 1) {
					c.stage = Stage::kSuspect;
				}
				Question(c, Util::NameOf(guard), clues);
				break;
			}
		}

		// ---------------------------------------------------------------- co-save
		struct Writer
		{
			SKSE::SerializationInterface* i;
			template <class T>
			void operator()(T& v) { i->WriteRecordData(v); }
			void operator()(std::string& s)
			{
				std::uint32_t n = static_cast<std::uint32_t>(s.size());
				i->WriteRecordData(n);
				i->WriteRecordData(s.data(), n);
			}
			void Form(RE::FormID& f) { i->WriteRecordData(f); }
		};
		struct Reader
		{
			SKSE::SerializationInterface* i;
			template <class T>
			void operator()(T& v) { i->ReadRecordData(v); }
			void operator()(std::string& s)
			{
				std::uint32_t n = 0;
				i->ReadRecordData(n);
				s.assign((std::min)(n, 512u), '\0');
				i->ReadRecordData(s.data(), static_cast<std::uint32_t>(s.size()));
			}
			void Form(RE::FormID& f)
			{
				i->ReadRecordData(f);
				RE::FormID out = 0;
				f = f && i->ResolveFormID(f, out) ? out : 0;
			}
		};

		template <class IO, class T, class F>
		void List(IO& io, std::vector<T>& a_list, F a_each)
		{
			std::uint32_t n = static_cast<std::uint32_t>(a_list.size());
			io(n);
			a_list.resize((std::min)(n, 500u));
			for (auto& x : a_list) {
				a_each(x);
			}
		}

		template <class IO>
		void Fields(IO& io, State& s)
		{
			List(io, s.cases, [&](Case& c) {
				io(c.id); io.Form(c.hold); io(c.kind); io(c.stage); io(c.day); io(c.suspicion); io(c.nextQuestion); io(c.bounty);
				io.Form(c.looks.body); io.Form(c.looks.head); io(c.looks.faceHidden); io.Form(c.owner); io(c.x); io(c.y); io(c.z);
				io.Form(c.cell); io(c.place); io(c.innocent); io(c.clues); io.Form(c.culprit);
			});
			List(io, s.framed, [&](Framed& f) { io.Form(f.actor); io.Form(f.home); io(f.until); io(f.knows); });
			List(io, s.contracts, [&](Contract& c) { io.Form(c.target); io.Form(c.hold); io(c.alive); io(c.reward); io(c.done); io(c.title); });
			List(io, s.bodies, [&](Body& b) { io.Form(b.actor); io.Form(b.hold); io(b.x); io(b.y); io(b.z); io(b.found); io(b.place); });
			io(s.nextId); io(s.nextHunter); io(s.nextAccusation); io(s.laboring);
		}
	}

	State& Get() { return g_state; }

	const char* HoldName(RE::FormID a_hold)
	{
		for (const auto& h : kHolds) {
			if (h.id == a_hold) {
				return h.name;
			}
		}
		return "the hold";
	}

	std::string PlaceName()
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* cell = player->GetParentCell();
		if (cell && cell->IsInteriorCell() && cell->GetName() && *cell->GetName()) {
			return cell->GetName();
		}
		auto* location = player->GetCurrentLocation();
		return location && location->GetName() && *location->GetName() ? location->GetName() : "the road";
	}

	int SeverityOf(Kind a_kind) { return a_kind == Kind::kMurder ? 2 : a_kind == Kind::kAssault ? 1 : 0; }

	bool Thane(RE::FormID a_hold)
	{
		auto* quest = RE::TESForm::LookupByID<RE::TESQuest>(kThaneQuest);
		for (const auto& h : kHolds) {
			if (h.id == a_hold && quest) {
				for (const char* side : { "Imp", "Sons" }) {
					const auto name = fmt::format("{}{}GetOutofJail", h.thane, side);
					if (Util::ScriptInt(quest, "FavorJarlsMakeFriendsScript", name.c_str()) > 0) {
						return true;
					}
				}
			}
		}
		return false;
	}

	float Bias(RE::FormID a_hold)
	{
		if (!Config::Get().holdBias) {
			return 1.0f;
		}
		auto*            player = RE::PlayerCharacter::GetSingleton();
		auto*            race = player->GetRace();
		const RE::FormID r = race ? race->GetFormID() : 0;
		const bool       elf = r == kDarkElf || r == kWoodElf || r == kHighElf;
		auto*            vampire = RE::TESForm::LookupByID<RE::BGSKeyword>(kVampire);
		const bool       isVampire = race && vampire && race->HasKeyword(vampire);
		float            bias = 1.0f;

		if (a_hold == kEastmarch) {
			bias *= (elf || r == kArgonian || r == kKhajiit) ? 1.6f : r == kNord ? 0.7f : 1.0f;
			bias *= Util::PlayerIn(kImperialSide) ? 1.4f : 1.0f;
		} else if (r == kKhajiit) {
			bias *= 1.2f;
		}
		if (a_hold == kHaafingar) {
			bias *= Util::PlayerIn(kStormcloakSide) ? 1.4f : 1.0f;
		}
		if (a_hold == kWinterhold) {
			const bool magic = Util::PlayerIn(kCollege) ||
			                   player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kDestruction) >= 50.0f;
			bias *= magic ? 1.4f : 1.0f;
		}
		if (a_hold == kPale && QuestDone("DA16")) {
			bias *= isVampire ? 1.5f : 1.0f;
		}
		if (a_hold == kHjaalmarch) {
			bias *= (QuestDone("MS14") && isVampire) ? 1.5f : 1.0f;
			bias *= player->GetLevel() < 10 ? 1.3f : 1.0f;  // a newcomer
		}
		if (Thane(a_hold)) {
			bias *= 0.6f;
		}
		return bias;
	}

	Looks LooksNow()
	{
		using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
		auto* player = RE::PlayerCharacter::GetSingleton();
		Looks looks;
		if (auto* body = player->GetWornArmor(Slot::kBody)) {
			looks.body = body->GetFormID();
		}
		auto* head = player->GetWornArmor(Slot::kHair);
		if (!head) {
			head = player->GetWornArmor(Slot::kHead);
		}
		if (!head) {
			head = player->GetWornArmor(Slot::kCirclet);
		}
		if (head) {
			looks.head = head->GetFormID();
			// hoods, helmets and masks cover the hair or the head; a circlet hides nothing
			looks.faceHidden = head->HasPartOf(Slot::kHair) || head->HasPartOf(Slot::kHead) ? 1 : 0;
		}
		return looks;
	}

	std::string Describe(const Looks& a_looks)
	{
		auto name = [](RE::FormID id) -> std::string {
			auto* f = id ? RE::TESForm::LookupByID(id) : nullptr;
			return f && f->GetName() && *f->GetName() ? f->GetName() : "";
		};
		std::string out;
		if (auto body = name(a_looks.body); !body.empty()) {
			out = "wearing " + body;
		}
		if (auto head = name(a_looks.head); !head.empty()) {
			out += out.empty() ? "wearing " + head : " and " + head;
		}
		if (out.empty()) {
			out = "in next to nothing";
		}
		return out + (a_looks.faceHidden ? ", face hidden" : ", face seen");
	}

	std::string Headline(const Case& c)
	{
		static const char* words[] = { "theft", "pickpocketing", "break-in", "assault", "murder" };
		return fmt::format("{} at {}", words[(std::min)(static_cast<std::uint32_t>(c.kind), 4u)], c.place);
	}

	bool WontTell(RE::Actor* a)
	{
		if (!a) {
			return false;
		}
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (Util::NameOf(a) == "Beggar") {
			return true;
		}
		auto* guild = RE::TESForm::LookupByID<RE::TESFaction>(kThievesGuild);
		if (guild && player->IsInFaction(guild) && a->IsInFaction(guild)) {
			return true;
		}
		// friends, lovers and spouses
		auto* mine = player->GetActorBase();
		auto* theirs = a->GetActorBase();
		auto* r = mine && theirs ? RE::BGSRelationship::GetRelationship(mine, theirs) : nullptr;
		return r && r->level.underlying() <= static_cast<std::uint32_t>(RE::BGSRelationship::RELATIONSHIP_LEVEL::kFriend);
	}

	void Report(RE::TESFaction* a_hold, int a_gold, Kind a_kind, const Looks& a_looks, RE::FormID a_owner)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		Case  c;
		c.id = g_state.nextId++;
		c.hold = a_hold->GetFormID();
		c.kind = a_kind;
		c.day = Util::Days();
		c.bounty = a_gold;
		c.looks = a_looks;
		c.owner = a_owner;
		const auto pos = player->GetPosition();
		c.x = pos.x;
		c.y = pos.y;
		c.z = pos.z;
		c.cell = player->GetParentCell() ? player->GetParentCell()->GetFormID() : 0;
		c.place = PlaceName();
		c.suspicion = a_looks.faceHidden ? 0.0f : 25.0f * Bias(c.hold);
		g_state.cases.push_back(c);
		spdlog::info("Case {}: {} ({} gold held), {}", c.id, Headline(c), c.bounty, Describe(c.looks));
		Util::Notify(fmt::format("The guards of {} are looking into a {}.", HoldName(c.hold), Headline(c)));
	}

	void MakeWanted(Case& c, const std::string& a_why)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* hold = RE::TESForm::LookupByID<RE::TESFaction>(c.hold);
		if (!hold || c.stage == Stage::kWanted) {
			return;
		}
		c.stage = Stage::kWanted;
		int gold = c.bounty;
		if (Thane(c.hold) && c.kind != Kind::kMurder) {
			gold /= 2;
		}
		if (c.hold == kHaafingar) {
			gold += gold / 4;
		}
		if (gold > 0) {
			player->ModCrimeGoldValue(hold, c.kind == Kind::kAssault || c.kind == Kind::kMurder, gold);
		}
		// let the bounty watcher take this as settled, not as a new crime
		Justice::Settled(hold);
		Util::Notify(fmt::format("{} Wanted in {}: {} ({} gold).", a_why, HoldName(c.hold), Headline(c), gold));
		g_state.nextHunter = (std::max)(g_state.nextHunter, Util::Days() + 1.0f);
	}

	void OnDataLoaded()
	{
		Contracts::OnDataLoaded();
		Justice::OnDataLoaded();
	}

	void Update(float a_delta)
	{
		g_tick += a_delta;
		if (g_tick < 1.0f) {
			return;
		}
		const float now = Util::Days();
		if (Config::Get().investigations) {
			// suspicion is per game hour, so sleeping and waiting count
			const float hours = g_lastDay < 0.0f ? 0.0f : std::clamp((now - g_lastDay) * 24.0f, 0.0f, 240.0f);
			g_lastDay = now;
			for (auto& c : g_state.cases) {
				if ((c.stage == Stage::kReported || c.stage == Stage::kSuspect) && !c.looks.faceHidden && !c.innocent) {
					c.suspicion += hours * 0.9f * Bias(c.hold);
				}
			}
			Investigate(now);
		}
		Patrol(now);
		Justice::Update(now);
		Contracts::Update(now);
		g_tick = 0.0f;
	}

	void Save(SKSE::SerializationInterface* a_intfc)
	{
		if (a_intfc->OpenRecord(kRec, kVersion)) {
			Writer w{ a_intfc };
			Fields(w, g_state);
		}
	}

	void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version)
	{
		if (a_type == kRec && a_version == kVersion) {
			Reader r{ a_intfc };
			Fields(r, g_state);
			spdlog::info("Loaded {} case(s), {} contract(s)", g_state.cases.size(), g_state.contracts.size());
		}
	}

	void Revert()
	{
		g_state = {};
		g_asking = false;
		g_tick = 0.0f;
		g_lastDay = -1.0f;
	}
}
