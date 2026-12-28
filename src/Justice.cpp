// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// Sentences: the guards' "off to jail" is Faction.SendPlayerToJail; we bind our own over it (as Fines.cpp does for
// paying) to offer labour or, in Riften, a Guild rescue first. Longer for elves and Argonians in Windhelm.
#include "Justice.h"
#include "Config.h"
#include "Hush.h"
#include "Law.h"
#include "Util.h"

namespace Justice
{
	namespace
	{
		constexpr RE::FormID kRift = 0x0002816B, kEastmarch = 0x000267E3, kThievesGuild = 0x00029DA9, kXMarker = 0x3B;

		std::int32_t g_lastSentence = 0;
		bool         g_stretched = false;
		RE::ActorHandle g_hunter;
		bool            g_hunterSpoke = false;

		int ViolentAndNot(RE::TESFaction* a_hold)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			return static_cast<int>(player->GetCrimeGoldValue(a_hold));
		}

		void Jail(RE::TESFaction* a_hold, bool a_removeInventory, bool a_realJail, bool a_labor)
		{
			Law::Get().laboring = a_labor ? 1 : 0;
			g_stretched = false;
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
				std::vector<std::string> choices{ "Serve your time", "Work your sentence (smaller loss)" };
				const bool               guild = a_faction->GetFormID() == kRift && Util::PlayerIn(kThievesGuild);
				const int                owed = ViolentAndNot(a_faction);
				const int                fee = (std::max)(250, owed / 2);
				if (guild) {
					choices.push_back(fmt::format("Let the Guild get you out ({} gold, and they won't forget)", fee));
				}
				Util::Ask("The guard reaches for the irons.", choices, [=](int i) {
					auto* player = RE::PlayerCharacter::GetSingleton();
					if (i == 2 && guild) {
						if (player->GetGoldAmount() >= fee) {
							player->RemoveItem(RE::TESForm::LookupByID<RE::TESBoundObject>(0xF), fee, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
							player->SetCrimeGoldValue(a_faction, false, 0);
							player->SetCrimeGoldValue(a_faction, true, 0);
							Settled(a_faction);
							Util::Notify("A quiet word, a heavy purse, and the guard suddenly has the wrong person.");
							return;
						}
						Util::Notify("The Guild doesn't work on credit.");
					}
					Jail(a_faction, a_removeInventory, a_realJail, i == 1);
				});
			});
		}

		void WatchSentence()
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto& data = player->GetPlayerRuntimeData();
			const std::int32_t sentence = data.currentPrisonFaction ? data.jailSentence : 0;
			if (sentence > 0 && !g_stretched && Config::Get().holdBias && data.currentPrisonFaction->GetFormID() == kEastmarch) {
				auto* race = player->GetRace();
				const auto r = race ? race->GetFormID() : 0;
				if (r == 0x13740 || r == 0x13742 || r == 0x13743 || r == 0x13749) {
					data.jailSentence = sentence + (sentence + 1) / 2;
					g_stretched = true;
					Util::Notify("Windhelm gives your kind a longer sentence.");
				}
			}
			if (g_lastSentence > 0 && sentence == 0 && Law::Get().laboring) {
				player->AddSkillExperience(RE::ActorValue::kSmithing, 150.0f * static_cast<float>((std::min)(g_lastSentence, 14)));
				Util::Notify("The work left you with something: you know metal a little better.");
				Law::Get().laboring = 0;
			}
			g_lastSentence = sentence;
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
					// they find out if they saw you point, or if a guard lets it slip
					if (f.knows || RE::BSTRandomWrapper::Get(0, 99) < 30) {
						Util::Papyrus(a, "SetRelationshipRank",
							RE::MakeFunctionArguments(static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton()), std::int32_t{ -1 }));
						Util::Notify(fmt::format("{} is out of jail, and knows who put them there.", Util::NameOf(a)));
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
						}
						return;
					} else {
						fight();
						return;
					}
					if (h) {
						h->Disable();
					}
				});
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

	void Settled(RE::TESFaction* a_hold) { Hush::Settled(a_hold); }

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
		g_lastSentence = 0;
		g_stretched = false;
		g_hunter = {};
		g_hunterSpoke = false;
	}

	void Update(float a_now)
	{
		WatchSentence();
		Release(a_now);
		Hunt(a_now);
	}

	void Frame(RE::Actor* a_who, RE::FormID a_hold, bool a_knows)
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
		Law::Get().framed.push_back({ a_who->GetFormID(), home->GetFormID(), Util::Days() + 2.0f, a_knows ? 1u : 0u });
		a_who->MoveTo(marker);
		if (a_knows) {
			Util::Papyrus(a_who, "SetRelationshipRank",
				RE::MakeFunctionArguments(static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton()), std::int32_t{ -1 }));
		}
	}
}
