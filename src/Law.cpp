// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// A report no longer puts a bounty on at once: it opens a case. The bounty is held in the case while guards look.
//   clues:  your description (matches what you wear now), being near the scene, the stolen goods on you
//   one clue: a guard questions you.  two: you're a suspect and they search you.  matching goods: wanted.
// Suspicion also builds by the day when your face was seen. A case nobody can pin on you goes cold.
#include "Law.h"

#include "Courier.h"
#include "Marks.h"
#include "Plant.h"
#include "Talk.h"
#include "Config.h"
#include "Court.h"
#include "Contracts.h"
#include "EspIds.h"
#include "Extras.h"
#include "Justice.h"
#include "Notices.h"
#include "Posters.h"
#include "Renown.h"
#include "Rates.h"
#include "Util.h"
#include "Watch.h"
#include "Logic.h"

namespace Law
{
	namespace
	{
		constexpr std::uint32_t kRec = 'LAWS';
		constexpr std::uint32_t kVersion = 9;

		// crime factions
		constexpr RE::FormID kWhiterun = 0x000267EA, kEastmarch = 0x000267E3, kHaafingar = 0x00029DB0, kRift = 0x0002816B,
							 kReach = 0x0002816C, kHjaalmarch = 0x0002816D, kPale = 0x0002816E, kWinterhold = 0x0002816F,
							 kFalkreath = 0x00028170;
		// races
		constexpr RE::FormID kArgonian = 0x013740, kHighElf = 0x013743, kDarkElf = 0x013742, kKhajiit = 0x013745, kNord = 0x013746;
		constexpr RE::FormID kImperialSide = 0x0002BF9A, kStormcloakSide = 0x0002BF9B;
		constexpr RE::FormID kThievesGuild = 0x00029DA9, kCollege = 0x0001F258, kVampire = 0x000A82BB;
		constexpr RE::FormID kThaneQuest = 0x00087E24;  // FavorJarlsMakeFriends

		constexpr float kQuestionRange = 600.0f;
		constexpr float kNoticeRange = 2500.0f;   // a guard this close comes over
		constexpr float kSoon = 0.004f;           // game days after the report (seconds of play)
		constexpr float kSceneRange = 4000.0f;
		constexpr float kWanted = 100.0f;

		State g_state;
		float g_tick = 0.0f;
		bool  g_asking = false;
		float g_askingSince = 0.0f;
		float g_lastDay = -1.0f;
		float g_approach = 0.0f;  // the day a guard was last sent your way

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
			if (c.hold == kFalkreath && (c.kind == Kind::kMurder || c.kind == Kind::kGrave)) {
				days *= 2.0f;
			}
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

		bool HasTaken(const Case& c)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			for (const auto id : c.taken) {
				auto* f = id ? RE::TESForm::LookupByID<RE::TESBoundObject>(id) : nullptr;
				if (f && player->GetInventoryCounts()[f] > 0) {
					return true;
				}
			}
			return false;
		}

		bool Evidence(const Case& c) { return (c.owner && Stolen(&c) > 0) || HasTaken(c); }

		bool Race(RE::FormID a_race)
		{
			auto* race = RE::PlayerCharacter::GetSingleton()->GetRace();
			return race && race->GetFormID() == a_race;
		}

		// summoned or raised things at your side, or a vampire: what Morthal and Dawnstar fear
		bool DarkMagic()
		{
			auto* target = RE::PlayerCharacter::GetSingleton()->AsMagicTarget();
			auto* effects = target ? target->GetActiveEffectList() : nullptr;
			if (effects) {
				for (auto* e : *effects) {
					auto* base = e ? e->GetBaseObject() : nullptr;
					if (base && (base->HasArchetype(RE::EffectSetting::Archetype::kSummonCreature) ||
									base->HasArchetype(RE::EffectSetting::Archetype::kReanimate))) {
						return true;
					}
				}
			}
			return false;
		}

		bool Disguised()  // an illusion on you blurs what people saw
		{
			auto* target = RE::PlayerCharacter::GetSingleton()->AsMagicTarget();
			auto* effects = target ? target->GetActiveEffectList() : nullptr;
			if (effects) {
				for (auto* e : *effects) {
					auto* base = e ? e->GetBaseObject() : nullptr;
					if (base && (base->GetMagickSkill() == RE::ActorValue::kIllusion ||
									base->HasArchetype(RE::EffectSetting::Archetype::kInvisibility))) {
						return true;
					}
				}
			}
			return false;
		}

		bool Matches(const Looks& a_seen)
		{
			const Looks now = LooksNow();
			// another shape or another body (werewolf, vampire lord) is someone else
			if (a_seen.race && (a_seen.race != now.race || a_seen.female != now.female)) {
				return false;
			}
			if (a_seen.weapon && a_seen.weapon == now.weapon) {
				return true;
			}
			if (!a_seen.faceHidden && !now.faceHidden) {
				return true;  // they saw your face, and there it is
			}
			return (a_seen.body && a_seen.body == now.body) || (a_seen.head && a_seen.head == now.head);
		}

		// what a witness described, carried in your pack: two pieces, or one that's rare or enchanted
		bool CarriesDescribed(const Looks& a_seen)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (a_seen.race && a_seen.race != LooksNow().race) {
				return false;
			}
			const auto counts = player->GetInventoryCounts();
			int        pieces = 0;
			bool       rare = false;
			for (const auto id : { a_seen.body, a_seen.head, a_seen.weapon }) {
				auto* item = id ? RE::TESForm::LookupByID<RE::TESBoundObject>(id) : nullptr;
				const auto have = item ? counts.find(item) : counts.end();
				if (have == counts.end() || have->second <= 0) {
					continue;
				}
				++pieces;
				auto* magic = item->As<RE::TESEnchantableForm>();
				rare = rare || (magic && magic->formEnchanting) || item->GetGoldValue() >= 500;
			}
			return rare || pieces >= 2;
		}

		bool NearScene(const Case& c)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* cell = player->GetParentCell();
			if (cell && cell->IsInteriorCell()) {
				return cell->GetFormID() == c.cell;
			}
			// something done indoors isn't near anywhere outside, whatever the numbers say
			auto* scene = c.cell ? RE::TESForm::LookupByID<RE::TESObjectCELL>(c.cell) : nullptr;
			if (scene && scene->IsInteriorCell()) {
				return false;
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

		void Forget(Case& c)  // the marker at the scene
		{
			Courier::Drop(c);
			auto* ref = c.marker ? RE::TESForm::LookupByID<RE::TESObjectREFR>(c.marker) : nullptr;
			if (ref) {
				ref->Disable();
				ref->SetDelete(true);
			}
			c.marker = 0;
		}

		// the guards finish looking into whoever you pointed at
		void Verdict(Case& c)
		{
			auto* target = Util::ActorByID(c.accused);
			c.accused = 0;
			c.verdict = 0.0f;
			if (!target || target->IsDead()) {
				c.suspicion += 20.0f;
				return;
			}
			const float speech = RE::PlayerCharacter::GetSingleton()->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeech);
			const int  chance = 25 + static_cast<int>(speech / 2.0f);
			if (Util::Roll(0, 99) < (c.kind == Kind::kMurder ? chance / 4 : chance)) {
				const bool watching = target->GetPosition().GetDistance(RE::PlayerCharacter::GetSingleton()->GetPosition()) < 600.0f;
				Justice::Frame(target, c.hold, watching, c.kind);
				Util::Notify(fmt::format("The guards take {} away for the {}.", Util::NameOf(target), Headline(c)));
				c.stage = Stage::kClosed;
			} else {
				Util::Notify(fmt::format("{} has an alibi. The guards are looking at you again, harder.", Util::NameOf(target)));
				c.suspicion += 45.0f;
				c.stage = Stage::kSuspect;
			}
		}

		std::vector<RE::FormID> Suspects()
		{
			std::vector<RE::FormID> who;
			for (auto* a : Util::Nearby(2500.0f)) {
				// never children, followers, guards, anyone the game needs alive or anyone holding up a quest
				if (who.size() < 5 && Util::IsPerson(a) && !a->IsChild() && !a->IsPlayerTeammate() && !a->IsEssential() && !a->IsProtected() &&
					!a->HasQuestObject() && !Util::IsGuard(a)) {
					who.push_back(a->GetFormID());
				}
			}
			return who;
		}

		void Named(std::uint32_t a_case, RE::FormID a_who)
		{
			auto* c = Find(a_case);
			if (!c) {
				return;
			}
			c->accused = a_who;
			c->verdict = Util::Days() + 0.1f;
			Util::Notify("\"We'll look into it.\"");
			// someone you point at within earshot knows who did it
			if (auto* t = Util::ActorByID(a_who);
				t && t->GetPosition().GetDistance(RE::PlayerCharacter::GetSingleton()->GetPosition()) < 600.0f) {
				Util::Papyrus(t, "SetRelationshipRank",
					RE::MakeFunctionArguments(static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton()), std::int32_t{ -1 }));
			}
		}

		void Blame(std::uint32_t a_case)  // the popup's list, when there's no dialogue
		{
			const auto               who = Suspects();
			std::vector<std::string> names;
			for (const auto id : who) {
				auto* a = Util::ActorByID(id);
				names.push_back(a ? Util::NameOf(a) : "Someone");
			}
			if (who.empty()) {
				Util::Notify("There's nobody here to point at.");
				return;
			}
			names.push_back("Never mind");
			g_asking = true;
			Util::Ask("Who did it?", names, [a_case, who](int i) {
				Answered();
				if (i >= 0 && i < static_cast<int>(who.size())) {
					Named(a_case, who[i]);
				}
			}, "Questioning");
		}

		void Question(Case& c, RE::Actor* a_who, int a_clues, bool a_packed)
		{
			const std::string   a_guard = Util::NameOf(a_who);
			const std::uint32_t id = c.id;
			const bool          sleepless = c.hold == kPale && !QuestDone("DA16");
			const bool          cheap = c.hold == kRift || sleepless;
			const bool          murder = c.kind == Kind::kMurder;  // hard to talk or buy your way out of
			const int           bribe = (std::max)(25, c.bounty * (cheap ? 1 : 3)) * (murder ? 3 : 1);
			// searched: what was taken is on you, and that's that
			if (a_clues > 1 && Evidence(c)) {
				MakeWanted(c, "The guard searches you and turns up what was taken.");
				return;
			}
			std::string text = fmt::format("{}: \"Stop there. I have questions about the {}.\"", a_guard, Headline(c));
			if (a_packed) {
				text += " \"And what's this in your pack? It's just what the witness described.\"";
			} else if (a_clues > 1) {
				text += " \"You're a suspect. Turn out your pockets.\"";
			}
			g_asking = true;
			g_askingSince = Util::Days();
			std::function<void(int)> answer =
				[id, bribe, a_clues, sleepless, cheap, murder](int i) {
					Answered();
					auto* c = Find(id);
					auto* player = RE::PlayerCharacter::GetSingleton();
					if (!c || !player) {
						return;
					}
					const int speech = static_cast<int>(player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeech));
					const int roll = Util::Roll(0, 99);
					switch (i) {
					case 0:
						if (const int chance = 30 + speech / 2 - (a_clues - 1) * 20 + (c->innocent ? 25 : 0) + (sleepless ? 20 : 0) -
											   (c->hold == kReach ? 15 : 0);
							roll < (murder && !c->innocent ? chance / 4 : chance)) {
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
							} else if (roll < (murder ? (c->hold == kHaafingar ? 5 : cheap ? 20 : 10) : c->hold == kHaafingar ? 30 : cheap ? 90 : 65)) {
								player->RemoveItem(gold, bribe, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
								Util::Notify("The guard pockets the gold. This never happened.");
								c->stage = Stage::kClosed;
							} else {
								Util::Notify("The guard won't be bought, and remembers that you tried.");
								Renown::Deed(c->hold, "you tried to bribe a guard", -3);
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
				};
			auto popup = [text, bribe, answer, a_guard] {
				g_asking = true;
				Util::Ask(text, { "Deny it", "Blame someone else", fmt::format("Bribe ({} gold)", bribe), "Confess", "Walk away" }, answer,
					a_guard);
			};
			Talk::Question spoken;
			spoken.bribe = bribe;
			spoken.kind = static_cast<int>(c.kind);
			spoken.answer = answer;
			spoken.suspects = Suspects;
			spoken.named = [id](RE::FormID who) {
				Answered();
				Named(id, who);
			};
			spoken.fallback = popup;
			if (Talk::Ask(a_who, std::move(spoken))) {
				Util::Notify(text);  // what they're asking, above the dialogue
			} else {
				popup();
			}
		}

		// a guard goes to the scene and asks around
		void Canvass(Case& c, float a_now)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (c.stage != Stage::kReported || a_now - c.day < 0.03f || g_state.hold != c.hold) {
				return;
			}
			auto* marker = c.marker ? RE::TESForm::LookupByID<RE::TESObjectREFR>(c.marker) : nullptr;
			auto* guard = marker && NearScene(c) ? Util::NearestGuard(player, 5000.0f) : nullptr;
			if (!guard) {
				return;
			}
			c.stage = Stage::kInvestigating;
			Util::Papyrus(guard, "PathToReference", RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(marker), 0.5f));
			Util::Notify(c.hold == kWhiterun ? fmt::format("The guards are knocking on doors about the {}.", Headline(c)) :
			                                   fmt::format("A guard goes to look over the scene of the {}.", Headline(c)));
			if (!c.looks.faceHidden && !c.innocent) {
				c.suspicion += 10.0f * Bias(c.hold);
			}
		}

		void Investigate(float a_now)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			for (auto& c : g_state.cases) {
				if (c.stage == Stage::kClosed || c.stage == Stage::kCold) {
					continue;
				}
				// word of an assault or grave robbing drifts to the other holds (a murder goes by courier)
				if (!c.spread && !c.innocent && SeverityOf(c.kind) == 1 && a_now - c.day > (c.hold == kHaafingar ? 0.5f : 2.0f)) {
					c.spread = 1;
					Util::Notify(fmt::format("Couriers carry word of the {} to the other holds.", Headline(c)));
				}
				if (c.stage == Stage::kWanted) {
					// paid, served or pardoned
					auto* hold = RE::TESForm::LookupByID<RE::TESFaction>(c.hold);
					if (!hold || player->GetCrimeGoldValue(hold) == 0) {
						c.stage = Stage::kClosed;
						Forget(c);
					}
					continue;
				}
				if (c.accused) {
					if (a_now >= c.verdict) {
						Verdict(c);
					}
					continue;
				}
				if (a_now - c.day > ColdDays(c)) {
					Forget(c);
					if (c.kind == Kind::kMurder && !c.innocent) {
						c.stage = Stage::kCold;
					} else {
						c.stage = Stage::kClosed;
					}
					if (!c.innocent) {
						Util::Notify(fmt::format("The trail has gone cold: {}.", Headline(c)));
					}
					continue;
				}
				Canvass(c, a_now);
				// investigations take time: your name comes up by the day if your face was seen
				if (!c.looks.faceHidden && a_now - c.day > 0.5f) {
					if (c.suspicion >= kWanted) {
						MakeWanted(c, "Someone put a name to your face.");
						continue;
					}
					if (c.suspicion >= kWanted / 2.0f && c.stage != Stage::kSuspect) {
						c.stage = Stage::kSuspect;
						Util::Notify(fmt::format("The guards are looking for someone like you: {}.", Headline(c)));
					}
				}
			}
			// old closed cases are forgotten
			std::erase_if(g_state.cases, [a_now](Case& c) {
				const bool gone = (c.stage == Stage::kClosed && a_now - c.day > 1.0f) || (c.stage == Stage::kCold && a_now - c.day > 90.0f);
				if (gone) {
					Forget(c);
				}
				return gone;
			});
		}

		// guards from other mods who aren't in the game's guard faction: added to it, for the hold you meet them in
		void OtherGuards()
		{
			const auto& names = Config::Get().guardNames;
			auto*       guards = RE::TESForm::LookupByID<RE::TESFaction>(EspIds::kGuardFaction);
			auto*       player = RE::PlayerCharacter::GetSingleton();
			if (names.empty() || !guards) {
				return;
			}
			for (auto* a : Util::Nearby(8000.0f)) {
				auto*       base = a->GetActorBase();
				const char* name = base ? base->GetName() : nullptr;
				if (!name || !Util::IsPerson(a) || !Logic::Listed(names, name)) {
					continue;
				}
				// hired as your follower, they're off duty
				if (a->IsPlayerTeammate()) {
					if (Util::IsGuard(a)) {
						a->RemoveFromFaction(guards);
						Util::Papyrus(a, "SetCrimeFaction", RE::MakeFunctionArguments(static_cast<RE::TESFaction*>(nullptr)));
					}
					continue;
				}
				if (a->IsHostileToActor(player)) {
					continue;
				}
				if (!Util::IsGuard(a)) {
					a->AddToFaction(guards, 0);
					spdlog::info("{} now counts as a guard", name);
				}
				auto* hold = g_state.hold ? RE::TESForm::LookupByID<RE::TESFaction>(g_state.hold) : nullptr;
				if (hold && !a->GetCrimeFaction()) {
					Util::Papyrus(a, "SetCrimeFaction", RE::MakeFunctionArguments(static_cast<RE::TESFaction*>(hold)));
				}
			}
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
			auto* guard = Util::NearestGuard(player, kNoticeRange);
			auto* faction = guard ? guard->GetCrimeFaction() : nullptr;
			if (!faction) {
				return;
			}
			// with a bounty already, talking to a guard is the game's arrest: it would take over the question, and closing
			// it would count as walking off
			if (player->GetCrimeGoldValue(faction) > 0) {
				return;
			}
			const auto here = faction->GetFormID();
			for (auto& c : g_state.cases) {
				// a murder gone cold: new evidence opens it again
				if (c.stage == Stage::kCold && c.hold == here && a_now - c.lastLook > 1.0f) {
					c.lastLook = a_now;
					if (HasTaken(c) || (c.looks.body && Matches(c.looks) && Util::Roll(0, 99) < 4)) {
						c.stage = Stage::kSuspect;
						c.day = a_now;
						Util::Notify(fmt::format("Something about you catches a guard's eye. The {} is open again.", Headline(c)));
					}
					continue;
				}
				if (!Open(c) || c.accused || a_now < c.nextQuestion || a_now - c.day < kSoon) {
					continue;
				}
				const bool local = c.hold == here;
				if (!local && !c.spread) {
					continue;
				}
				const bool match = Matches(c.looks);
				const bool scene = local && NearScene(c);
				const bool goods = Evidence(c);
				int        clues = (match ? 1 : 0) + (scene ? 1 : 0) + (c.stage == Stage::kSuspect ? 1 : 0);
				// Windhelm questions Khajiit for being in town at all
				clues += local && here == kEastmarch && Race(kKhajiit) ? 1 : 0;
				if (clues == 0) {
					continue;
				}
				// changed clothes? a guard with a reason to stop you goes through your pack
				const bool packed = !match && CarriesDescribed(c.looks);
				clues += packed ? 1 : 0;
				if (guard->GetPosition().GetDistance(player->GetPosition()) > kQuestionRange) {
					if (a_now - g_approach > 0.005f) {
						g_approach = a_now;
						Util::Papyrus(guard, "PathToReference",
							RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(player), 0.5f));
						spdlog::info("{} comes over about case {} ({} clue(s))", Util::NameOf(guard), c.id, clues);
					}
					break;
				}
				spdlog::info("{} questions you about case {} ({} clue(s))", Util::NameOf(guard), c.id, clues);
				c.nextQuestion = a_now + 0.5f;
				if (clues > 1) {
					c.stage = Stage::kSuspect;
				}
				if (goods && clues > 1) {
					MakeWanted(c, "The guard searches you and turns up what was taken.");
				} else {
					Question(c, guard, clues, packed);
				}
				break;
			}
		}

		// where you are: the hold of the last guard you were near
		void TrackHold()
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (auto* guard = Util::NearestGuard(player, 4000.0f)) {
				if (auto* f = guard->GetCrimeFaction()) {
					g_state.hold = f->GetFormID();
				}
			}
		}

		// ---------------------------------------------------------------- co-save
		struct Writer
		{
			SKSE::SerializationInterface* i;
			std::uint32_t                 version = kVersion;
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
			std::uint32_t                 version = kVersion;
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
				if (io.version >= 2) {
					io.Form(c.looks.race); io(c.looks.female); io.Form(c.looks.weapon); io(c.spread); io(c.verdict); io.Form(c.accused);
					io.Form(c.marker); io.Form(c.taken[0]); io.Form(c.taken[1]); io.Form(c.taken[2]); io(c.lastLook);
				}
			});
			List(io, s.framed, [&](Framed& f) { io.Form(f.actor); io.Form(f.home); io(f.until); io(f.knows); });
			List(io, s.contracts, [&](Contract& c) { io.Form(c.target); io.Form(c.hold); io(c.alive); io(c.reward); io(c.done); io(c.title); });
			List(io, s.bodies, [&](Body& b) { io.Form(b.actor); io.Form(b.hold); io(b.x); io(b.y); io(b.z); io(b.found); io(b.place); });
			io(s.nextId); io(s.nextHunter); io(s.nextAccusation); io(s.laboring);
			if (io.version < 2) {
				return;
			}
			List(io, s.posters, [&](Poster& p) { io.Form(p.ref); io.Form(p.hold); io.Form(p.cell); });
			List(io, s.thefts, [&](Theft& t) {
				io.Form(t.owner); io.Form(t.hold); io(t.value); io(t.due); io(t.x); io(t.y); io(t.z); io.Form(t.cell); io(t.place);
			});
			List(io, s.pending, [&](Pending& p) {
				io.Form(p.hold); io(p.kind); io(p.gold); io(p.left); io.Form(p.looks.body); io.Form(p.looks.head); io(p.looks.faceHidden);
				io.Form(p.looks.race); io(p.looks.female); io.Form(p.looks.weapon);
				for (auto& w : p.witnesses) {
					io.Form(w);
				}
				io(p.known);
			});
			for (auto& b : s.bodies) {
				io.Form(b.carried[0]); io.Form(b.carried[1]); io.Form(b.carried[2]);
			}
			List(io, s.convictions, [&](std::pair<RE::FormID, std::uint32_t>& c) { io.Form(c.first); io(c.second); });
			io.Form(s.hold); io.Form(s.scrap); io.Form(s.oddCell); io(s.oddDay);
			if (io.version < 3) {
				return;
			}
			io(s.nextNotice);
			for (auto& c : s.contracts) {
				io(c.slot); io.Form(c.note); io.Form(c.board); io.Form(c.place); io(c.posted); io(c.shown);
			}
			if (io.version >= 5) {
				for (auto& c : s.cases) {
					io.Form(c.courier); io(c.courierState); io(c.courierDue); io(c.courierLeg);
				}
			}
			if (io.version >= 6) {
				List(io, s.plants, [&](Plant& p) { io.Form(p.actor); io(p.caseId); io.Form(p.item); });
				List(io, s.grudges, [&](Grudge& g) { io.Form(g.actor); io.Form(g.hold); io(g.due); });
			}
			if (io.version >= 7) {
				for (auto& f : s.framed) {
					io(f.kind);
				}
				for (auto& g : s.grudges) {
					io(g.kind);
				}
			}
			if (io.version >= 4) {
				io.Form(s.heimskrSpot);
			}
			if (io.version >= 8) {
				List(io, s.murders, [&](std::pair<RE::FormID, std::uint32_t>& m) { io.Form(m.first); io(m.second); });
				io(s.faded);
				List(io, s.thieves, [&](std::string& n) { io(n); });
				for (auto& c : s.cases) {
					io(c.victims); io(c.serial);
				}
				io(s.guildFee);
				List(io, s.sprees, [&](std::pair<RE::FormID, std::uint32_t>& m) { io.Form(m.first); io(m.second); });
				for (auto& c : s.contracts) {
					List(io, c.gang, [&](RE::FormID& f) { io.Form(f); });
				}
				io(s.violentName); io(s.violent); io(s.violentUntil); io(s.violentRoll); io(s.nextAssault); io(s.nextMurder);
			}
			if (io.version >= 9) {
				List(io, s.blackmail, [&](Blackmail& b) { io.Form(b.actor); io.Form(b.hold); io(b.gold); io(b.kind); io(b.due); io(b.asked); });
				io.Form(s.payroll); io.Form(s.payrollHold); io(s.payrollUntil); io(s.payrollTold);
			}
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

	int SeverityOf(Kind a_kind) { return a_kind == Kind::kMurder ? 2 : a_kind == Kind::kAssault || a_kind == Kind::kGrave ? 1 : 0; }

	bool Proof(const Case& c) { return Evidence(c); }

	bool Open(const Case& c) { return c.stage == Stage::kReported || c.stage == Stage::kSuspect || c.stage == Stage::kInvestigating; }

	std::uint32_t Convictions(RE::FormID a_hold)
	{
		for (const auto& [hold, n] : g_state.convictions) {
			if (hold == a_hold) {
				return n;
			}
		}
		return 0;
	}

	bool WarOver()
	{
		auto* keyword = RE::TESForm::LookupByEditorID<RE::BGSKeyword>("CWOwner");
		for (auto* l : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocation>()) {
			const char* name = l && keyword ? l->GetName() : nullptr;
			if (!name) {
				continue;
			}
			// the Empire holding Eastmarch, or the Stormcloaks holding Haafingar
			const int taken = std::string_view(name) == "Eastmarch" ? 1 : std::string_view(name) == "Haafingar" ? 2 : 0;
			for (const auto& data : l->keywordData) {
				if (taken && data.keyword == keyword && static_cast<int>(data.data) == taken) {
					return true;
				}
			}
		}
		return false;
	}

	int WarSide()
	{
		auto* keyword = RE::TESForm::LookupByEditorID<RE::BGSKeyword>("CWOwner");
		for (auto* l = RE::PlayerCharacter::GetSingleton()->GetCurrentLocation(); keyword && l; l = l->parentLoc) {
			for (const auto& data : l->keywordData) {
				if (data.keyword == keyword) {
					return static_cast<int>(data.data);
				}
			}
		}
		return 0;
	}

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
		const bool       elf = r == kDarkElf || r == kHighElf;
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
			bias *= isVampire || DarkMagic() ? 1.5f : 1.0f;
		}
		if (a_hold == kHjaalmarch) {
			bias *= (QuestDone("MS14") && (isVampire || DarkMagic())) ? 1.5f : 1.0f;
			bias *= player->GetLevel() < 10 ? 1.3f : 1.0f;  // a newcomer
		}
		// whoever won the hold in the war sets its mood (only the hold you're standing in can be asked)
		if (a_hold == g_state.hold) {
			const int side = WarSide();
			if (side == 1 && a_hold != kHaafingar && Util::PlayerIn(kStormcloakSide)) {
				bias *= 1.3f;
			} else if (side == 2 && a_hold != kEastmarch && Util::PlayerIn(kImperialSide)) {
				bias *= 1.3f;
			} else if (side == 2 && (elf || r == kArgonian || r == kKhajiit)) {
				bias *= 1.15f;
			}
		}
		if (Thane(a_hold)) {
			bias *= 0.6f;
		}
		return bias * Renown::Bias(a_hold);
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
		if (auto* race = player->GetRace()) {
			looks.race = race->GetFormID();
		}
		auto* base = player->GetActorBase();
		looks.female = base && base->GetSex() == RE::SEX::kFemale ? 1 : 0;
		if (player->AsActorState()->IsWeaponDrawn()) {
			auto* held = player->GetEquippedObject(false);
			looks.weapon = held ? held->GetFormID() : 0;
		}
		if (Disguised()) {
			looks.faceHidden = 1;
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
		if (auto weapon = name(a_looks.weapon); !weapon.empty()) {
			out += ", holding " + weapon;
		}
		if (auto race = name(a_looks.race); !race.empty()) {
			out = fmt::format("a {} {} {}", race, a_looks.female ? "woman" : "man", out);
		}
		return out + (a_looks.faceHidden ? ", face hidden" : ", face seen");
	}

	std::string Headline(const Case& c)
	{
		static const char* words[] = { "theft", "pickpocketing", "break-in", "assault", "murder", "grave robbing" };
		const char* word = words[(std::min)(static_cast<std::uint32_t>(c.kind), 5u)];
		if (c.kind == Kind::kMurder && c.serial) {
			word = "serial killing";
		} else if (c.kind == Kind::kMurder && c.victims > 1) {
			word = c.victims == 2 ? "double murder" : "mass murder";
		}
		return fmt::format("{} at {}", word, c.place);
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

	bool Knows(RE::Actor* a)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* mine = player->GetActorBase();
		auto* theirs = a ? a->GetActorBase() : nullptr;
		return mine && theirs && RE::BGSRelationship::GetRelationship(mine, theirs);
	}

	Case* Report(RE::FormID a_hold, int a_gold, Kind a_kind, const Looks& a_looks, RE::FormID a_owner, bool a_known)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		// more killing in the same place within a few hours is the same case, only worse
		if (a_kind == Kind::kMurder) {
			const auto place = PlaceName();
			for (auto& x : g_state.cases) {
				if (x.kind != Kind::kMurder || x.hold != a_hold || x.innocent || !Open(x) || x.place != place || Util::Days() - x.day > 0.25f) {
					continue;
				}
				++x.victims;
				x.bounty += a_gold;
				x.suspicion += 15.0f;
				if (a_known || (x.looks.faceHidden && !a_looks.faceHidden)) {
					x.looks = a_looks;
					x.looks.faceHidden = 0;
					x.suspicion = (std::max)(x.suspicion, a_known ? 60.0f : 25.0f * Bias(x.hold));
				}
				spdlog::info("Case {} grows: {} ({} gold held)", x.id, Headline(x), x.bounty);
				Util::Notify(fmt::format("Word of another body: the guards now call it {} {}.", x.victims == 2 ? "a" : "the", Headline(x)));
				return &x;
			}
		}
		Case c;
		c.id = g_state.nextId++;
		c.hold = a_hold;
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
		if (a_known) {
			c.looks.faceHidden = 0;
			c.suspicion = (std::max)(c.suspicion, 60.0f);
		}
		// someone saw you creeping about here earlier
		if (c.cell == g_state.oddCell && c.day - g_state.oddDay < 1.0f) {
			c.suspicion += 20.0f;
		}
		if (auto* xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(0x3B)) {
			if (auto ref = player->PlaceObjectAtMe(xmarker, true)) {
				c.marker = ref->GetFormID();
			}
		}
		// killing again and again, on separate occasions, is another thing altogether
		if (c.kind == Kind::kMurder) {
			auto& list = g_state.sprees;
			auto  it = std::find_if(list.begin(), list.end(), [&](const auto& x) { return x.first == c.hold; });
			if (it == list.end()) {
				list.push_back({ c.hold, 1 });
			} else if (++it->second >= 3) {
				c.serial = 1;
			}
		}
		g_state.cases.push_back(c);
		spdlog::info("Case {}: {} ({} gold held), {}", c.id, Headline(c), c.bounty, Describe(c.looks));
		Util::Notify(a_known ? fmt::format("The witness knows you by name. The guards of {} are looking into a {}.", HoldName(c.hold), Headline(c)) :
		                       fmt::format("The guards of {} are looking into a {}.", HoldName(c.hold), Headline(c)));
		// in Riften the Guild can lose a file
		if (a_hold == kRift && Util::PlayerIn(kThievesGuild) && SeverityOf(a_kind) < 2) {
			const auto id = c.id;
			const int  fee = (std::max)(100, a_gold * 2);
			Util::Ask("A Guild runner: \"We can lose that file before anyone reads it.\"", { fmt::format("Pay {} gold", fee), "No" },
				[id, fee](int i) {
					auto* p = RE::PlayerCharacter::GetSingleton();
					if (i == 0 && p->GetGoldAmount() >= fee) {
						if (auto* x = Find(id)) {
							p->RemoveItem(RE::TESForm::LookupByID<RE::TESBoundObject>(0xF), fee, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
							x->stage = Stage::kClosed;
							Util::Notify("The file goes missing.");
						}
					}
				}, "A Guild runner");
		}
		return &g_state.cases.back();
	}

	void Paid(RE::FormID a_hold)
	{
		for (auto& c : g_state.cases) {
			// thefts and trespass are settled by the fine; a killing or beating you're not yet wanted for isn't
			const bool petty = c.kind == Kind::kSteal || c.kind == Kind::kPickpocket || c.kind == Kind::kTrespass;
			if (c.hold == a_hold && !c.innocent && c.stage != Stage::kClosed && (petty || c.stage == Stage::kWanted)) {
				spdlog::info("Fine paid: case {} closed", c.id);
				c.stage = Stage::kClosed;
			}
		}
	}

	void MakeWanted(Case& c, const std::string& a_why)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* hold = RE::TESForm::LookupByID<RE::TESFaction>(c.hold);
		if (!hold || c.stage == Stage::kWanted) {
			return;
		}
		c.stage = Stage::kWanted;
		const auto before = Convictions(c.hold);
		const int  gold = Logic::WantedGold(c.bounty, static_cast<int>((std::min)(before, 4u)),
			c.kind == Kind::kAssault || c.kind == Kind::kGrave, c.kind != Kind::kMurder && Thane(c.hold), c.hold == kHaafingar);
		if (gold > 0) {
			player->ModCrimeGoldValue(hold, c.kind == Kind::kAssault || c.kind == Kind::kMurder, gold);
		}
		// let the bounty watchers take this as settled, not as a new crime
		Justice::Settled(hold);
		auto it = std::find_if(g_state.convictions.begin(), g_state.convictions.end(), [&](const auto& x) { return x.first == c.hold; });
		if (it == g_state.convictions.end()) {
			g_state.convictions.push_back({ c.hold, 1 });
		} else {
			++it->second;
		}
		Util::Notify(fmt::format("{} Wanted in {}: {} ({} gold).", a_why, HoldName(c.hold), Headline(c), gold));
		g_state.nextHunter = (std::max)(g_state.nextHunter, Util::Days() + 1.0f);
	}

	void OnDataLoaded()
	{
		Contracts::OnDataLoaded();
		Extras::OnDataLoaded();
		Court::OnDataLoaded();
		Renown::OnDataLoaded();
		Justice::OnDataLoaded();
		Posters::OnDataLoaded();
		Watch::OnDataLoaded();
		Notices::OnDataLoaded();
		Courier::OnDataLoaded();
		Marks::OnDataLoaded();
		Talk::OnDataLoaded();
		::Plant::OnDataLoaded();
		Rates::OnDataLoaded();
	}

	void Update(float a_delta)
	{
		Watch::Frame(a_delta);
		Talk::Update();
		g_tick += a_delta;
		if (g_tick < 1.0f) {
			return;
		}
		const float now = Util::Days();
		TrackHold();
		if (Config::Get().investigations) {
			// suspicion is per game hour, so sleeping and waiting count
			const float hours = g_lastDay < 0.0f ? 0.0f : std::clamp((now - g_lastDay) * 24.0f, 0.0f, 240.0f);
			g_lastDay = now;
			for (auto& c : g_state.cases) {
				if (Open(c) && !c.looks.faceHidden && !c.innocent) {
					c.suspicion += hours * 0.9f * Bias(c.hold);
				}
			}
			Investigate(now);
		}
		OtherGuards();
		Patrol(now);
		Watch::Update(g_tick, now);
		Justice::Update(now);
		Contracts::Update(now);
		Extras::Update(now, g_tick);
		Court::Update(now);
		Renown::Update(g_tick);
		Posters::Update(now);
		Notices::Update(now);
		Courier::Update(now);
		Marks::Update();
		Rates::Update(now);
		::Plant::Update(now);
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
		if (a_type == kRec && a_version >= 1 && a_version <= kVersion) {
			Reader r{ a_intfc, a_version };
			Fields(r, g_state);
			spdlog::info("Loaded {} case(s), {} contract(s)", g_state.cases.size(), g_state.contracts.size());
			for (const auto& c : g_state.cases) {
				spdlog::info("  case {}: {} (crime faction {:08X}, stage {})", c.id, Headline(c), c.hold, static_cast<int>(c.stage));
			}
		}
	}

	void Revert()
	{
		g_state = {};
		Util::DropPopups();
		Extras::Revert();
		Court::Revert();
		Renown::Revert();
		g_asking = false;
		g_tick = 0.0f;
		g_lastDay = -1.0f;
		g_approach = 0.0f;
		Watch::Revert();
		Courier::Revert();
		Marks::Revert();
		Talk::Revert();
		::Plant::Revert();
	}
}
