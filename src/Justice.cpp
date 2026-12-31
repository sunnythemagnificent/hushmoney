// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// Sentences: the guards' "off to jail" is Faction.SendPlayerToJail; we bind our own over it (as Fines.cpp does for
// paying) to offer labour or, in Riften, a Guild rescue first. Longer for Dunmer, Altmer and Argonians in Windhelm.
#include "Justice.h"
#include "Config.h"
#include "Court.h"
#include "Hush.h"
#include "Law.h"
#include "Talk.h"
#include "Plant.h"
#include "Util.h"
#include "Watch.h"

namespace Justice
{
	namespace
	{
		constexpr RE::FormID kRift = 0x0002816B, kEastmarch = 0x000267E3, kHaafingar = 0x00029DB0, kThievesGuild = 0x00029DA9,
							 kXMarker = 0x3B;
		constexpr int kSkills = 18;
		constexpr std::uint32_t kLabor = 1, kLengthSet = 2, kNoted = 4, kGuild = 8;  // bits of State::laboring (saved)

		std::int32_t g_lastSentence = 0;
		bool         g_choosing = false;   // the arrest question is up (a guard can ask to jail you again meanwhile)
		bool         g_stretched = false;  // skill progress has been noted for this sentence
		bool         g_grave = false;      // murder, or one offence too many
		float        g_xp[kSkills] = {};   // skill progress going in
		int          g_note = 0;          // seconds in the cell before the Guild gets word to you
		int          g_settle = 0;         // ticks left before the work is counted
		RE::ActorHandle g_hunter;
		bool            g_hunterSpoke = false;

		int ViolentAndNot(RE::TESFaction* a_hold)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			return static_cast<int>(player->GetCrimeGoldValue(a_hold));
		}

		// the Guild's price for a rescue: one more job for Delvin or Vex in the city nearest its special job
		bool OweTheGuild()
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (!policy) {
				return false;
			}
			for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
				const auto handle = policy->GetHandleForObject(static_cast<RE::VMTypeID>(RE::TESQuest::FORMTYPE), quest);
				RE::BSTSmartPointer<RE::BSScript::Object> script;
				if (!vm->FindBoundObject(handle, "TGRShellScript", script) || !script) {
					continue;
				}
				const char*             best = nullptr;
				RE::BSScript::Variable* var = nullptr;
				int                     most = -1000;
				for (const char* city : { "Whiterun", "Windhelm", "Markarth", "Solitude" }) {
					auto* v = script->GetProperty(fmt::format("pTGR{}Count", city).c_str());
					if (v && v->IsInt() && v->GetSInt() < 5 && v->GetSInt() > most) {
						most = v->GetSInt();
						var = v;
						best = city;
					}
				}
				if (!var) {
					return false;
				}
				var->SetSInt(most - 1);
				Util::Notify(fmt::format("The Guild marks it down: one more job owed in {}.", best));
				return true;
			}
			return false;
		}

		void Snapshot()
		{
			auto* skills = RE::PlayerCharacter::GetSingleton()->GetInfoRuntimeData().skills;
			for (int i = 0; i < kSkills; ++i) {
				g_xp[i] = skills && skills->data ? skills->data->skills[i].xp : 0.0f;
			}
		}

		// reveal somewhere a cellmate talked about
		void Contact()
		{
			auto*                           keyword = RE::TESForm::LookupByEditorID<RE::BGSKeyword>("LocTypeBanditCamp");
			std::vector<RE::BGSLocation*>   camps;
			std::vector<RE::MapMarkerData*> markers;
			for (auto* l : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocation>()) {
				auto  ref = l && keyword && l->HasKeyword(keyword) ? l->worldLocMarker.get() : RE::NiPointer<RE::TESObjectREFR>();
				auto* extra = ref ? ref->extraList.GetByType<RE::ExtraMapMarker>() : nullptr;
				if (extra && extra->mapData && !extra->mapData->flags.all(RE::MapMarkerData::Flag::kVisible) && l->GetName() && *l->GetName()) {
					camps.push_back(l);
					markers.push_back(extra->mapData);
				}
			}
			if (camps.empty()) {
				return;
			}
			const int i = Util::Roll(0, static_cast<int>(camps.size()) - 1);
			markers[i]->SetVisible(true);
			const auto* tip = Util::PlayerIn(kThievesGuild) ? "a stash the Guild would want to hear about" : "a fence who asks no questions";
			Util::Ask(fmt::format("Your cellmate leans close. \"You did your share. There's {} with the crowd at {}. I've marked it for you.\"", tip,
						  camps[i]->GetName()),
				{ "Remember it" }, [](int) {}, "Your cellmate");
		}

		void Jail(RE::TESFaction* a_hold, bool a_removeInventory, bool a_realJail, bool a_labor)
		{
			Law::Get().laboring = a_labor ? kLabor : 0;
			g_stretched = false;
			auto* player = RE::PlayerCharacter::GetSingleton();
			// Solitude takes more than its due
			if (a_hold->GetFormID() == kHaafingar) {
				const int extra = (std::min)(300, static_cast<int>(player->GetGoldAmount()) * 15 / 100);
				if (extra > 0) {
					player->RemoveItem(RE::TESForm::LookupByID<RE::TESBoundObject>(0xF), extra, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
					Util::Notify(fmt::format("Solitude's clerks \"hold\" {} gold of yours as well.", extra));
				}
			}
			// whoever you put in here has something to say
			for (auto& f : Law::Get().framed) {
				auto* a = Util::ActorByID(f.actor);
				if (a && a->GetCrimeFaction() == a_hold) {
					Util::Ask(fmt::format("{} speaks through the bars. \"{}\"", Util::NameOf(a),
								  f.knows ? "You pointed at me. I saw you do it. I won't forget this." :
											"I'm in here for something I never did. If I find who put my name about..."),
						{ "Say nothing" }, [](int) {}, Util::NameOf(a));
					break;
				}
			}
			for (auto& c : Law::Get().cases) {
				if (c.hold == a_hold->GetFormID() && c.stage == Law::Stage::kWanted) {
					c.stage = Law::Stage::kClosed;
				}
			}
			a_hold->SendPlayerToJail(a_removeInventory, a_realJail);
		}

		void SendPlayerToJail(RE::TESFaction* a_faction, bool a_removeInventory, bool a_realJail)
		{
			if (!a_faction) {
				return;
			}
			if (!Config::Get().punishments || !a_realJail) {
				a_faction->SendPlayerToJail(a_removeInventory, a_realJail);
				return;
			}
			SKSE::GetTaskInterface()->AddTask([a_faction, a_removeInventory, a_realJail] {
				if (g_choosing) {
					return;  // one arrest, one answer
				}
				g_choosing = true;
				g_grave = Law::Convictions(a_faction->GetFormID()) >= 3;
				for (const auto& c : Law::Get().cases) {
					g_grave = g_grave || (c.hold == a_faction->GetFormID() && c.stage == Law::Stage::kWanted && c.kind == Law::Kind::kMurder);
				}
				const auto jail = [=](bool a_labor) {
					g_choosing = false;
					Jail(a_faction, a_removeInventory, a_realJail, a_labor);
				};
				const auto go = [=](int i) {
					if (i == 2) {  // "I demand a hearing before the Jarl."
						g_choosing = false;
						Court::Hearing(a_faction, [=] { jail(false); });
						return;
					}
					jail(i == 1);
				};
				const auto popup = [go] {
					Util::Ask("The guard reaches for the irons.",
						g_grave ? std::vector<std::string>{ "Serve the long sentence", "Forced labour (smaller loss)" } :
								  std::vector<std::string>{ "Serve your time", "Work your sentence (smaller loss)" },
						go, "Under arrest", 0);
				};
				// The choice is a conversation with the guard. With a bounty on, talking to them only starts the arrest over,
				// so it's set aside until you've answered.
				auto*      player = RE::PlayerCharacter::GetSingleton();
				auto*      guard = Util::NearestGuard(player, 1500.0f);
				const auto violent = player->GetViolentCrimeGoldValue(a_faction);
				const auto total = player->GetCrimeGoldValue(a_faction);
				const auto calm = total > violent ? total - violent : 0;
				const auto restore = [=] {
					auto* p = RE::PlayerCharacter::GetSingleton();
					p->SetCrimeGoldValue(a_faction, false, calm);
					p->SetCrimeGoldValue(a_faction, true, violent);
					Settled(a_faction);
				};
				const bool spoken = guard && Talk::AskSentence(
					guard,
					[=](int i) {
						restore();
						go(i);
					},
					[=] {
						restore();
						popup();
					});
				if (spoken) {
					player->SetCrimeGoldValue(a_faction, false, 0);
					player->SetCrimeGoldValue(a_faction, true, 0);
					Settled(a_faction);
					Util::Notify("The guard reaches for the irons.");
				} else {
					popup();
				}
			});
		}

		// a note passed along in the cell: the Guild can have you out, for a price
		void GuildNote(RE::TESFaction* a_hold)
		{
			auto*       tg05 = RE::TESForm::LookupByEditorID<RE::TESQuest>("TG05");  // the truth about Mercer comes out
			const char* boss = tg05 && tg05->IsCompleted() ? "Brynjolf" : "Mercer";
			const char* lines[] = {
				"{} is very upset at you landing yourself in a cell. We can get you out, but you'll have to prove useful to the Guild.",
				"{} says a thief in irons earns nothing. We'll open the door, and you'll pay it back in work.",
				"Word reached {} that you got careless. There's a way out if you're willing to owe us.",
				"{} won't admit to being disappointed, so I will. The paperwork can vanish. Your debt won't.",
			};
			const auto line = fmt::format(fmt::runtime(lines[Util::Roll(0, 3)]), boss);
			const int  fee = (std::max)(250, ViolentAndNot(a_hold) / 2);
			Util::Ask(fmt::format("Another prisoner slips you a note with the Guild's symbol on it. It reads:\n\n\"{}\"", line),
				{ "Take the Guild's way out", "Serve your sentence" }, [fee](int i) {
					auto& data = RE::PlayerCharacter::GetSingleton()->GetPlayerRuntimeData();
					if (i != 0 || !data.currentPrisonFaction) {
						return;
					}
					Law::Get().guildFee = OweTheGuild() ? 0 : (std::max)(500, fee);
					Law::Get().laboring = (Law::Get().laboring & ~kLabor) | kGuild;
					data.jailSentence = 1;
					Util::Notify("Lie down and wait for morning. Your release will be signed, and your skills won't suffer for it.");
				}, "A note");
		}

		void WatchSentence()
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto& data = player->GetPlayerRuntimeData();
			const std::int32_t sentence = data.currentPrisonFaction ? data.jailSentence : 0;
			if (sentence > 0 && !g_stretched) {
				g_stretched = true;
				Snapshot();
			}
			// once per sentence, even across a save made in the cell
			if (sentence > 0 && !(Law::Get().laboring & kLengthSet)) {
				Law::Get().laboring |= kLengthSet;
				const auto hold = data.currentPrisonFaction->GetFormID();
				float      length = static_cast<float>(sentence);
				if (g_grave) {
					length *= 2.0f;
					Util::Notify("For a crime like yours, the sentence is long.");
				}
				if (Config::Get().holdBias && hold == kEastmarch) {
					auto* race = player->GetRace();
					const auto r = race ? race->GetFormID() : 0;
					if (r == 0x13740 || r == 0x13742 || r == 0x13743) {
						length *= 1.5f;
						Util::Notify("Windhelm gives your kind a longer sentence.");
					}
				}
				if (!g_grave && Law::Thane(hold)) {
					length *= 0.5f;
					Util::Notify("A Thane's sentence is a short one.");
				}
				data.jailSentence = (std::max)(1, static_cast<int>(std::ceil(length)));
			}
			// the Guild hears where you are a little after the door shuts
			if (sentence > 0 && !(Law::Get().laboring & kNoted) && data.currentPrisonFaction->GetFormID() == kRift &&
				Util::PlayerIn(kThievesGuild)) {
				if (++g_note >= 6) {
					g_note = 0;
					Law::Get().laboring |= kNoted;
					GuildNote(data.currentPrisonFaction);
				}
			}
			if (g_lastSentence > 0 && sentence == 0) {
				g_settle = 3;  // let the game take its toll first
			}
			if (g_settle > 0 && --g_settle == 0) {
				const bool worked = Law::Get().laboring & kLabor;
				auto* skills = player->GetInfoRuntimeData().skills;
				bool  served = false;
				for (int i = 0; worked && skills && skills->data && i < kSkills; ++i) {
					auto& xp = skills->data->skills[i].xp;
					if (xp < g_xp[i]) {
						xp += (g_xp[i] - xp) / 2.0f;  // the work kept your hand in: half of what was lost stays
						served = true;
					}
				}
				// out early on the Guild's papers: nothing lost, and the fee if there was no job to owe
				if (Law::Get().laboring & kGuild) {
					for (int i = 0; skills && skills->data && i < kSkills; ++i) {
						auto& xp = skills->data->skills[i].xp;
						xp = (std::max)(xp, g_xp[i]);
					}
					const int owed = (std::min)(Law::Get().guildFee, static_cast<std::int32_t>(player->GetGoldAmount()));
					if (owed > 0) {
						player->RemoveItem(RE::TESForm::LookupByID<RE::TESBoundObject>(0xF), owed, RE::ITEM_REMOVE_REASON::kRemove,
							nullptr, nullptr);
						Util::Notify(fmt::format("The Guild takes {} gold for its trouble.", owed));
					}
					Law::Get().guildFee = 0;
					Law::Get().laboring = 0;
				}
				if (served) {
					player->AddSkillExperience(RE::ActorValue::kSmithing, 150.0f * static_cast<float>((std::min)(g_lastSentence, 14)));
					Util::Notify("The work left you with something: you've lost less, and know metal a little better.");
					Contact();
				}
				Law::Get().laboring = 0;
			}
			if (sentence == 0 && g_settle == 0) {
				g_stretched = false;
			}
			if (sentence > 0) {
				g_lastSentence = sentence;
			} else if (g_settle == 0) {
				g_lastSentence = 0;
			}
		}

		void Release(float a_now)
		{
			auto& framed = Law::Get().framed;
			std::erase_if(framed, [a_now](const Law::Framed& f) {
				if (a_now < f.until) {
					return false;
				}
				auto* a = Util::ActorByID(f.actor);
				auto* home = f.home ? RE::TESForm::LookupByID<RE::TESObjectREFR>(f.home) : nullptr;
				if (a && home && !a->IsDead()) {
					a->MoveTo(home);
					a->EvaluatePackage(false, false);
					// they find out if they saw you point, or if a guard lets your name slip
					int slip = 25;
					auto* faction = a->GetCrimeFaction();
					const auto hold = faction ? faction->GetFormID() : 0;
					auto* race = RE::PlayerCharacter::GetSingleton()->GetRace();
					const auto r = race ? race->GetFormID() : 0;
					if (hold == kEastmarch) {
						slip = (r == 0x13742 || r == 0x13743 || r == 0x13740) ? 60 : r == 0x13746 ? 10 : 30;  // Dunmer, Altmer, Argonians; Nords
					} else if (hold == kHaafingar) {
						slip = 10;
					} else if (hold == kRift) {
						slip = 40;
					}
					if (f.knows || Util::Roll(0, 99) < slip) {
						Util::Papyrus(a, "SetRelationshipRank",
							RE::MakeFunctionArguments(static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton()), std::int32_t{ -1 }));
						Util::Notify(fmt::format("{} is out of jail, and knows who put them there.", Util::NameOf(a)));
						Plant::Grudge(a, hold, f.kind);
					}
				}
				return true;
			});
		}

		RE::TESNPC* FindNPC(std::initializer_list<const char*> a_names)
		{
			auto* dh = RE::TESDataHandler::GetSingleton();
			for (const char* want : a_names) {
				for (auto* npc : dh->GetFormArray<RE::TESNPC>()) {
					const char* n = npc ? npc->GetName() : nullptr;
					if (n && !npc->IsUnique() && !npc->IsEssential() && std::string_view(n) == want) {
						return npc;
					}
				}
			}
			return nullptr;
		}

		void Meet(RE::Actor* a_hunter, RE::TESFaction* a_hold, bool a_deadly)
		{
			const auto handle = a_hunter->GetHandle();
			auto*      player = RE::PlayerCharacter::GetSingleton();
			auto       fight = [handle] {
				if (auto h = handle.get()) {
					Util::Papyrus(h.get(), "StartCombat", RE::MakeFunctionArguments(static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton())));
				}
			};
			const int owed = ViolentAndNot(a_hold);
			if (a_deadly) {
				Util::Notify("\"Murderer. There's gold on your head, and they don't care if it's still talking.\"");
				fight();
				return;
			}
			const int bribe = (std::max)(100, owed + owed / 2);
			Util::Ask(fmt::format("Bounty hunter: \"{} wants you. {} gold says you come along quietly.\"", Law::HoldName(a_hold->GetFormID()), owed),
				{ "Surrender", fmt::format("Bribe ({} gold)", bribe), "Fight", "Run for it" }, [handle, a_hold, bribe, fight, player](int i) {
					auto h = handle.get();
					if (i == 0) {
						SendPlayerToJail(a_hold, true, true);
					} else if (i == 1 && player->GetGoldAmount() >= bribe) {
						player->RemoveItem(RE::TESForm::LookupByID<RE::TESBoundObject>(0xF), bribe, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
						Util::Notify("\"Never saw you.\"");
						if (h) {
							h->Disable();
							h->SetDelete(true);
						}
						return;
					} else {
						fight();
						return;
					}
					if (h) {
						h->Disable();
						h->SetDelete(true);
					}
				}, "Bounty hunter", Util::kAskAgain);
		}

		void Hunt(float a_now)
		{
			if (!Config::Get().hunters) {
				return;
			}
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* cell = player->GetParentCell();
			if (auto h = g_hunter.get()) {
				if (!h->IsDead() && !h->IsDisabled()) {
					if (!g_hunterSpoke && h->Is3DLoaded() && h->GetPosition().GetDistance(player->GetPosition()) < 600.0f && !player->IsInCombat()) {
						g_hunterSpoke = true;
						for (const auto& c : Law::Get().cases) {
							if (c.stage == Law::Stage::kWanted && Law::SeverityOf(c.kind) > 0) {
								if (auto* hold = RE::TESForm::LookupByID<RE::TESFaction>(c.hold)) {
									Meet(h.get(), hold, c.kind == Law::Kind::kMurder);
									break;
								}
							}
						}
					}
					return;
				}
				g_hunter = {};
			}
			if (a_now < Law::Get().nextHunter || !cell || cell->IsInteriorCell() || player->IsInCombat()) {
				return;
			}
			for (const auto& c : Law::Get().cases) {
				// only for serious crimes
				if (c.stage != Law::Stage::kWanted || Law::SeverityOf(c.kind) == 0) {
					continue;
				}
				auto* base = FindNPC({ "Hired Thug", "Bandit Outlaw", "Bandit" });
				if (!base) {
					return;
				}
				auto ref = player->PlaceObjectAtMe(base, false);
				auto* a = ref ? ref->As<RE::Actor>() : nullptr;
				if (!a) {
					return;
				}
				Util::Papyrus(a, "RemoveFromAllFactions", RE::MakeFunctionArguments());
				const float angle = player->data.angle.z + 3.14159f;
				a->SetPosition({ player->GetPositionX() + 450.0f * std::sin(angle), player->GetPositionY() + 450.0f * std::cos(angle),
								   player->GetPositionZ() + 30.0f },
					true);
				a->SetDisplayName("Bounty Hunter", true);
				g_hunter = a->GetHandle();
				g_hunterSpoke = false;
				Law::Get().nextHunter = a_now + 3.0f;
				Util::Notify("Someone has been following you.");
				return;
			}
		}
	}

	void Settled(RE::TESFaction* a_hold)
	{
		Hush::Settled(a_hold);
		Watch::Settled(a_hold);
	}

	void Arrest(RE::TESFaction* a_hold) { SendPlayerToJail(a_hold, true, true); }

	bool Register(RE::BSScript::IVirtualMachine* a_vm)
	{
		if (!a_vm) {
			return false;
		}
		a_vm->RegisterFunction("SendPlayerToJail"sv, "Faction"sv, SendPlayerToJail);
		return true;
	}

	void OnDataLoaded() {}

	void OnLoaded()
	{
		g_choosing = false;
		g_note = 0;
		g_lastSentence = 0;
		g_stretched = false;
		g_grave = false;
		g_settle = 0;
		g_hunter = {};
		g_hunterSpoke = false;
	}

	void Update(float a_now)
	{
		WatchSentence();
		Release(a_now);
		Hunt(a_now);
	}

	void Frame(RE::Actor* a_who, RE::FormID a_hold, bool a_knows, Law::Kind a_kind)
	{
		auto* hold = RE::TESForm::LookupByID<RE::TESFaction>(a_hold);
		auto* marker = hold ? hold->crimeData.factionJailMarker : nullptr;
		auto* xmarker = RE::TESForm::LookupByID<RE::TESBoundObject>(kXMarker);
		if (!marker || !xmarker || !a_who) {
			return;
		}
		auto home = a_who->PlaceObjectAtMe(xmarker, true);
		if (!home) {
			return;
		}
		Law::Get().framed.push_back({ a_who->GetFormID(), home->GetFormID(), Util::Days() + 2.0f, a_knows ? 1u : 0u, a_kind });
		a_who->MoveTo(marker);
		if (a_knows) {
			Util::Papyrus(a_who, "SetRelationshipRank",
				RE::MakeFunctionArguments(static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton()), std::int32_t{ -1 }));
		}
	}
}
