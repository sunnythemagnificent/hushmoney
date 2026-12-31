// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
#include "Extras.h"

#include "Contracts.h"
#include "EspIds.h"
#include "Law.h"
#include "Util.h"

#include <unordered_map>

namespace Extras
{
	namespace
	{
		RE::TESFaction*     g_blackmail = nullptr;  // ours: the two lines apply
		RE::TESFaction*     g_captive = nullptr;
		RE::TESTopic*       g_payTopic = nullptr;

		// ---- captives on the road (nothing of this is saved: after a load they just walk on)
		struct Walk
		{
			float walked = 0.0f;  // seconds out of doors with you
			float due = 0.0f;     // when trouble comes, if it does
			bool  done = false;
			float fled = -1.0f;  // seconds since they bolted (-1: they haven't)
		};
		std::unordered_map<RE::FormID, Walk> g_walks;

		// ---- lying low
		float g_last = -1.0f, g_low = 0.0f;
		bool  g_said = false;

		// ---- hot goods
		std::unordered_map<std::uint32_t, float> g_spotted;  // case -> the day a guard last noticed
		std::unordered_map<std::uint32_t, int>   g_before;   // case -> hot things on you as a shop opened

		std::unordered_map<RE::FormID, float> g_approached;  // blackmailer -> when they last came up to you

		bool Indoors()
		{
			auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
			return cell && cell->IsInteriorCell();
		}

		// ------------------------------------------------------------ the road
		void Flee(RE::Actor* a, const RE::TESObjectREFR* a_to)
		{
			Util::Papyrus(a, "ClearKeepOffsetFromActor", RE::MakeFunctionArguments());
			Util::Papyrus(a, "PathToReference",
				RE::MakeFunctionArguments(const_cast<RE::TESObjectREFR*>(a_to), 1.0f));
		}

		// where they'd run to: their old hideout, or the scene
		RE::TESObjectREFR* Refuge(RE::FormID a_who)
		{
			for (const auto& c : Law::Get().contracts) {
				if (c.target == a_who) {
					auto* where = c.place ? RE::TESForm::LookupByID<RE::BGSLocation>(c.place) : nullptr;
					return where ? where->worldLocMarker.get().get() : nullptr;
				}
			}
			for (const auto& c : Law::Get().cases) {
				if (c.culprit == a_who) {
					return c.marker ? RE::TESForm::LookupByID<RE::TESObjectREFR>(c.marker) : nullptr;
				}
			}
			return nullptr;
		}

		// their friends, come to take them back
		void Ambush(RE::FormID a_captive)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			std::vector<RE::FormID> friends;
			for (const auto& c : Law::Get().contracts) {
				if (c.target == a_captive) {
					friends = c.gang;
				}
			}
			int came = 0;
			for (const auto id : friends) {
				auto* a = Util::ActorByID(id);
				if (a && !a->IsDead() && !a->IsDisabled()) {
					a->MoveTo(player);
					Util::Papyrus(a, "StartCombat", RE::MakeFunctionArguments(static_cast<RE::Actor*>(player)));
					++came;
				}
			}
			came += Contracts::Attackers(came ? 1 : Util::Roll(2, 3));
			if (came) {
				Util::Notify("Ambush! Someone wants your captive back.");
			}
		}

		void Lose(RE::Actor* a)
		{
			const auto id = a->GetFormID();
			if (g_captive) {
				a->RemoveFromFaction(g_captive);
			}
			if (auto* bandits = RE::TESForm::LookupByID<RE::TESFaction>(0x0001BCC0)) {
				a->AddToFaction(bandits, 0);
			}
			a->AsActorValueOwner()->SetActorValue(RE::ActorValue::kAggression, 1.0f);
			for (auto& c : Law::Get().contracts) {
				if (c.target == id && c.done == 1) {
					c.done = 0;
				}
			}
			Contracts::Forget(id);  // beaten again, they can give up again
			Util::Notify(fmt::format("{} has got away. Find them again.", Util::NameOf(a)));
		}

		void Road(float a_tick)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			std::vector<RE::FormID> captives;
			for (const auto& c : Law::Get().contracts) {
				if (c.done == 1) {
					captives.push_back(c.target);
				}
			}
			for (const auto& c : Law::Get().cases) {
				auto* a = c.culprit && c.stage != Law::Stage::kClosed ? Util::ActorByID(c.culprit) : nullptr;
				if (a && g_captive && a->IsInFaction(g_captive)) {
					captives.push_back(c.culprit);
				}
			}
			for (const auto id : captives) {
				auto* a = Util::ActorByID(id);
				if (!a || a->IsDead() || a->IsDisabled()) {
					continue;
				}
				auto&       w = g_walks[id];
				const float apart = a->GetPosition().GetDistance(player->GetPosition());
				if (w.fled >= 0.0f) {
					w.fled += a_tick;
					if (w.fled > 3.0f && apart < 180.0f) {
						w.fled = -1.0f;
						Util::Notify(fmt::format("You catch hold of {}. Back in line.", Util::NameOf(a)));
					} else if (w.fled > 90.0f || apart > 6000.0f) {
						w.fled = -1.0f;
						Lose(a);
					} else if (auto* to = Refuge(id)) {
						Flee(a, to);
					}
					continue;
				}
				if (w.done || Indoors() || apart > 1000.0f) {
					continue;
				}
				if (w.due <= 0.0f) {
					w.due = static_cast<float>(Util::Roll(45, 150));
				}
				w.walked += a_tick;
				if (w.walked < w.due || player->IsInCombat()) {
					continue;
				}
				w.done = true;  // one try per captive
				const int  roll = Util::Roll(0, 99);
				const bool ambush = roll < 55;
				const bool bolts = ambush ? roll < 25 : roll < 70;
				if (ambush) {
					Ambush(id);
				}
				if (auto* to = bolts ? Refuge(id) : nullptr) {
					w.fled = 0.0f;
					Util::Notify(fmt::format("{} makes a run for it! Catch them.", Util::NameOf(a)));
					Flee(a, to);
				}
			}
		}

		// ------------------------------------------------------------ lying low
		void LieLow(float a_now)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			const float hours = g_last < 0.0f ? 0.0f : std::clamp((a_now - g_last) * 24.0f, 0.0f, 240.0f);
			g_last = a_now;
			bool hidden = false;
			for (auto* l = player->GetCurrentLocation(); l && Indoors(); l = l->parentLoc) {
				hidden = hidden || l->HasKeywordString("LocTypePlayerHouse") || l->HasKeywordString("LocTypeInn");
			}
			if (!hidden) {
				g_low = 0.0f;
				g_said = false;
				return;
			}
			bool cooled = false;
			for (auto& c : Law::Get().cases) {
				if (!Law::Open(c) || c.innocent || a_now - c.day < 1.0f) {
					continue;  // too fresh: the guards are still at it
				}
				c.day -= hours / 24.0f;  // the trail ages twice as fast
				if (!c.looks.faceHidden) {
					c.suspicion = (std::max)(0.0f, c.suspicion - hours * 0.9f * Law::Bias(c.hold));  // and nobody sees your face
				}
				cooled = true;
			}
			g_low += cooled ? hours : 0.0f;
			if (g_low > 2.0f && !g_said) {
				g_said = true;
				Util::Notify("You're lying low. The trail is cooling.");
			}
		}

		// ------------------------------------------------------------ hot goods
		bool Hot(const Law::Case& c, float a_now)
		{
			return !c.innocent && c.stage != Law::Stage::kClosed && c.stage != Law::Stage::kWanted && a_now - c.day < 3.0f &&
				(c.owner || c.taken[0] || c.taken[1] || c.taken[2]);
		}

		// how many of this case's things you're carrying
		int Carried(const Law::Case& c)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			int   n = 0;
			for (const auto& [object, data] : player->GetInventory()) {
				const auto& [count, entry] = data;
				if (!object || !entry || count <= 0) {
					continue;
				}
				const auto id = object->GetFormID();
				auto*      owner = entry->GetOwner();
				if ((c.owner && owner && owner->GetFormID() == c.owner && !entry->IsOwnedBy(player, true)) || id == c.taken[0] ||
					id == c.taken[1] || id == c.taken[2]) {
					n += count;
				}
			}
			return n;
		}

		void Notice(Law::Case& c, const std::string& a_how)
		{
			c.stage = Law::Stage::kSuspect;
			c.suspicion += 40.0f;
			c.nextQuestion = 0.0f;
			Util::Notify(a_how);
			spdlog::info("Hot goods noticed: case {}", c.id);
		}

		void Goods(float a_now)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			RE::Actor* guard = nullptr;
			bool       looked = false;
			for (auto& c : Law::Get().cases) {
				if (!Hot(c, a_now) || c.hold != Law::Get().hold) {
					continue;
				}
				auto last = g_spotted.find(c.id);
				if ((last != g_spotted.end() && a_now - last->second < 1.0f) || Util::Roll(0, 99) >= 3 || Carried(c) == 0) {
					continue;
				}
				if (!looked) {
					looked = true;
					guard = Util::NearestGuard(player, 600.0f);
				}
				bool picked = false;
				if (guard && !player->IsSneaking() && guard->HasLineOfSight(player, picked)) {
					g_spotted[c.id] = a_now;
					Notice(c, fmt::format("{} eyes your pack. That's hot property you're carrying.", Util::NameOf(guard)));
				}
			}
		}

		// selling: count the hot things as the shop opens, and again as it closes
		class Shop : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (a_event && a_event->menuName == RE::BarterMenu::MENU_NAME) {
					const bool opening = a_event->opening;
					SKSE::GetTaskInterface()->AddTask([opening] {
						const float now = Util::Days();
						if (opening) {
							g_before.clear();
							for (const auto& c : Law::Get().cases) {
								if (Hot(c, now)) {
									g_before[c.id] = Carried(c);
								}
							}
							return;
						}
						for (auto& c : Law::Get().cases) {
							const auto had = g_before.find(c.id);
							if (had != g_before.end() && Carried(c) < had->second && Util::Roll(0, 99) < 35) {
								Notice(c, "Word travels. The merchant has mentioned what you sold.");
							}
						}
						g_before.clear();
					});
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		// ------------------------------------------------------------ blackmail
		void Blackmail(float a_now, float a_tick)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			std::erase_if(Law::Get().blackmail, [&](Law::Blackmail& b) {
				auto* a = Util::ActorByID(b.actor);
				if (!a || a->IsDead()) {
					return a != nullptr;  // (gone for now is not gone for good)
				}
				if (a_now < b.due || !a->Is3DLoaded() || a->IsInCombat() || a->IsPlayerTeammate() ||
					a->GetPosition().GetDistance(player->GetPosition()) > 2500.0f || a->IsHostileToActor(player)) {
					return false;
				}
				if (g_blackmail && !a->IsInFaction(g_blackmail)) {
					a->AddToFaction(g_blackmail, 0);
					Util::Notify(fmt::format("{} wants a word with you about what they saw.", Util::NameOf(a)));
				}
				if (g_payTopic) {
					g_payTopic->fullName = fmt::format("Here's another {} gold.", b.gold).c_str();
				}
				// they come to you; once they're close, they speak up (now and then, not over and over)
				auto& since = g_approached[b.actor];
				since += a_tick;
				if (a->GetPosition().GetDistance(player->GetPosition()) > 220.0f) {
					Util::Papyrus(a, "PathToReference", RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(player), 0.5f));
				} else if (since > 60.0f || !b.asked) {
					auto* ui = RE::UI::GetSingleton();
					if (ui && !ui->GameIsPaused() && !ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) && !player->IsInCombat()) {
						b.asked = 1;
						since = 0.0f;
						a->ActivateRef(player, 0, nullptr, 1, false);
					}
				}
				return false;
			});
		}
	}

	void OnDataLoaded()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		g_blackmail = dh->LookupForm<RE::TESFaction>(EspIds::kBlackmailFaction, EspIds::kPlugin);
		g_captive = dh->LookupForm<RE::TESFaction>(EspIds::kCaptiveFaction, EspIds::kPlugin);
		g_payTopic = dh->LookupForm<RE::TESTopic>(EspIds::kTopicBmpay, EspIds::kPlugin);
		static Shop shop;
		if (auto* ui = RE::UI::GetSingleton()) {
			ui->AddEventSink<RE::MenuOpenCloseEvent>(&shop);
		}
	}

	void Update(float a_now, float a_tick)
	{
		Road(a_tick);
		LieLow(a_now);
		Goods(a_now);
		Blackmail(a_now, a_tick);
	}

	void Revert()
	{
		g_walks.clear();
		g_spotted.clear();
		g_before.clear();
		g_approached.clear();
		g_last = -1.0f;
		g_low = 0.0f;
		g_said = false;
	}

	bool Fleeing(RE::FormID a_captive)
	{
		const auto it = g_walks.find(a_captive);
		return it != g_walks.end() && it->second.fled >= 0.0f;
	}

	void Paid(RE::Actor* a_who, RE::FormID a_hold, std::int32_t a_gold, Law::Kind a_kind)
	{
		auto& list = Law::Get().blackmail;
		if (!a_who || a_who->IsPlayerTeammate() || list.size() >= 8 || Util::Roll(0, 99) >= 25 ||
			std::any_of(list.begin(), list.end(), [&](const Law::Blackmail& b) { return b.actor == a_who->GetFormID(); })) {
			return;
		}
		Law::Blackmail b;
		b.actor = a_who->GetFormID();
		b.hold = a_hold;
		b.gold = (std::max)(50, a_gold * 2);
		b.kind = a_kind;
		b.due = Util::Days() + 2.0f + Util::Roll(0, 200) / 100.0f;
		list.push_back(b);
		spdlog::info("{} may want more later", Util::NameOf(a_who));
	}

	void Answer(RE::Actor* a_who, bool a_pay)
	{
		if (!a_who) {
			return;
		}
		auto&      list = Law::Get().blackmail;
		const auto it = std::find_if(list.begin(), list.end(), [&](const Law::Blackmail& b) { return b.actor == a_who->GetFormID(); });
		if (it == list.end()) {
			return;
		}
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* gold = RE::TESForm::LookupByID<RE::TESBoundObject>(0xF);
		if (a_pay && player->GetGoldAmount() < it->gold) {
			Util::Notify("You don't have that much. They'll ask again.");
			return;
		}
		const auto b = *it;
		list.erase(it);
		if (g_blackmail) {
			a_who->RemoveFromFaction(g_blackmail);
		}
		if (a_pay) {
			player->RemoveItem(gold, b.gold, RE::ITEM_REMOVE_REASON::kRemove, nullptr, a_who);
			Util::Notify(fmt::format("{} takes it. That's the last you'll hear of it.", Util::NameOf(a_who)));
		} else {
			Law::Report(b.hold, (std::max)(25, b.gold / 2), b.kind, Law::LooksNow(), 0, true);
			Util::Notify(fmt::format("{} goes straight to the guards.", Util::NameOf(a_who)));
		}
	}
}
