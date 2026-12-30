// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// An hour after a murder reaches the guards, a courier stands at the scene getting their orders, with a journal quest
// pointing at them. Three hours later they set out by road toward a neighbouring hold, and the marker goes with them:
// place by place while they're far off, walking when you're close. Kill them, buy the dispatch or scare it out of them
// before they arrive, and the other holds never hear.
#include "Courier.h"

#include "EspIds.h"
#include "Law.h"
#include "Util.h"

namespace Courier
{
	namespace
	{
		enum State : std::uint32_t
		{
			kNotSent,
			kWaiting,  // at the scene, can be stopped
			kRiding,   // on the road
			kDone
		};

		constexpr float         kHour = 1.0f / 24.0f;
		constexpr std::int32_t  kPrice = 1000;
		RE::TESQuest*           g_quest = nullptr;
		std::uint32_t           g_shown = 0;  // the case whose quest is in the journal (not saved: shown again after a load)
		float                   g_walk = 0.0f;

		void OnQuest(const char* a_fn, RE::BSScript::IFunctionArguments* a_args)
		{
			if (g_quest) {
				Util::Method(static_cast<RE::VMTypeID>(RE::TESQuest::FORMTYPE), g_quest, "Quest", a_fn, a_args);
			}
		}

		void CloseQuest(bool a_stopped)
		{
			if (!g_quest) {
				return;
			}
			if (a_stopped) {
				OnQuest("SetObjectiveCompleted", RE::MakeFunctionArguments(std::int32_t{ 10 }, true));
				OnQuest("CompleteQuest", RE::MakeFunctionArguments());
			} else {
				OnQuest("SetObjectiveFailed", RE::MakeFunctionArguments(std::int32_t{ 10 }, true));
				OnQuest("Stop", RE::MakeFunctionArguments());
			}
			g_shown = 0;
		}

		void Remove(Law::Case& c)
		{
			if (auto* a = Util::ActorByID(c.courier); a && !a->IsDead()) {
				a->Disable();
				a->SetDelete(true);
			}
			c.courier = 0;
		}

		struct Road
		{
			RE::FormID                hold;
			const char*               to;
			std::vector<const char*> stops;  // places with map markers, in order; ones that aren't found are skipped
		};

		const Road* RoadFrom(RE::FormID a_hold)
		{
			static const std::vector<Road> roads{
				{ 0x000267EA, "Falkreath", { "Whiterun Stables", "Riverwood", "Helgen", "Falkreath" } },
				{ 0x00028170, "Whiterun", { "Falkreath", "Helgen", "Riverwood", "Whiterun Stables" } },
				{ 0x00029DB0, "Morthal", { "Solitude", "Dragon Bridge", "Morthal" } },
				{ 0x0002816D, "Solitude", { "Morthal", "Dragon Bridge", "Solitude" } },
				{ 0x0002816C, "Whiterun", { "Markarth", "Old Hroldan Inn", "Rorikstead", "Whiterun Stables" } },
				{ 0x0002816B, "Windhelm", { "Riften", "Shor's Stone", "Kynesgrove", "Windhelm" } },
				{ 0x000267E3, "Riften", { "Windhelm", "Kynesgrove", "Shor's Stone", "Riften" } },
				{ 0x0002816E, "Windhelm", { "Dawnstar", "Nightgate Inn", "Windhelm" } },
				{ 0x0002816F, "Windhelm", { "Winterhold", "Windhelm" } },
			};
			const auto it = std::find_if(roads.begin(), roads.end(), [a_hold](const Road& r) { return r.hold == a_hold; });
			return it != roads.end() ? &*it : nullptr;
		}

		std::vector<RE::TESObjectREFR*> Stops(const Road& a_road)
		{
			std::vector<RE::TESObjectREFR*> out;
			for (const char* name : a_road.stops) {
				for (auto* l : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocation>()) {
					const char* n = l ? l->GetName() : nullptr;
					if (!n || std::string_view(n) != name) {
						continue;
					}
					if (auto* marker = l->worldLocMarker.get().get()) {
						out.push_back(marker);
						break;
					}
				}
			}
			return out;
		}

		void Objective(const std::string& a_text)
		{
			if (!g_quest) {
				return;
			}
			for (auto* o : g_quest->objectives) {
				if (o && o->index == 10) {
					o->displayText = a_text.c_str();
				}
			}
		}

		std::string Task(const Law::Case& c)
		{
			const auto* road = RoadFrom(c.hold);
			return c.courierState == kRiding && road ?
				fmt::format("Stop the courier on the road to {}", road->to) :
				fmt::format("Stop the courier before {} warns the other holds", Law::HoldName(c.hold));
		}

		RE::TESNPC* Base()  // an ordinary, killable traveller
		{
			for (const char* wanted : { "Courier", "Hunter", "Farmer" }) {
				for (auto* npc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
					const char* n = npc ? npc->GetName() : nullptr;
					if (n && !npc->IsEssential() && !npc->IsProtected() && std::string_view(n) == wanted) {
						return npc;
					}
				}
			}
			return nullptr;
		}

		void Show(Law::Case& c, RE::Actor* a)
		{
			if (!g_quest) {
				return;
			}
			g_quest->Stop();
			g_quest->Reset();
			// an earlier dispatch may have completed this quest, and the journal would go on calling it completed
			if (g_quest->data.flags.all(RE::QuestFlag::kCompleted)) {
				spdlog::info("Courier quest was still marked completed from before: cleared");
				g_quest->data.flags.reset(RE::QuestFlag::kCompleted);
			}
			bool result = false;
			g_quest->EnsureQuestStarted(result, true);
			g_quest->ForceRefIntoAlias(0, a);
			Objective(Task(c));
			OnQuest("SetCurrentStageID", RE::MakeFunctionArguments(std::int32_t{ 10 }));
			OnQuest("SetObjectiveDisplayed", RE::MakeFunctionArguments(std::int32_t{ 10 }, true, true));
			OnQuest("SetActive", RE::MakeFunctionArguments(true));
			g_shown = c.id;
			spdlog::info("Courier quest for case {}: started {}, running {}", c.id, result, g_quest->IsRunning());
		}

		void Send(Law::Case& c, float a_now)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* marker = c.marker ? RE::TESForm::LookupByID<RE::TESObjectREFR>(c.marker) : nullptr;
			if (!marker) {  // the scene's marker is gone: they start from the hold's town
				if (const auto* road = RoadFrom(c.hold)) {
					const auto stops = Stops(*road);
					marker = stops.empty() ? nullptr : stops.front();
				}
			}
			auto* base = marker ? Base() : nullptr;
			auto  ref = base ? player->PlaceObjectAtMe(base, true) : nullptr;
			auto* a = ref ? ref->As<RE::Actor>() : nullptr;
			if (!a) {
				spdlog::warn("No courier for case {} (marker {}, base {}): word goes by itself", c.id, marker != nullptr, base != nullptr);
				c.courierState = kRiding;
				c.courierDue = a_now + 6.0f * kHour;
				return;
			}
			a->MoveTo(marker);
			a->SetDisplayName("Courier", true);
			a->AsActorValueOwner()->SetActorValue(RE::ActorValue::kAggression, 0.0f);
			c.courier = a->GetFormID();
			c.courierState = kWaiting;
			c.courierDue = a_now + 3.0f * kHour;
			Show(c, a);
			Util::Notify(fmt::format("A courier is being sent to warn the other holds about the {}. You have about three hours.", Law::Headline(c)));
		}

		float LegTime(const Law::Case& c) { return (c.hold == 0x00029DB0 ? 1.5f : 2.0f) * kHour; }  // Solitude's riders are quickest

		void Leave(Law::Case& c, float a_now)
		{
			c.courierState = kRiding;
			c.courierLeg = 0;
			c.courierDue = a_now;  // the first leg starts at once
			const auto* road = RoadFrom(c.hold);
			Util::Notify(fmt::format("The courier has set out for {}.", road ? road->to : "the other holds"));
			Objective(Task(c));
			OnQuest("SetObjectiveDisplayed", RE::MakeFunctionArguments(std::int32_t{ 10 }, true, true));
		}

		void Arrive(Law::Case& c)
		{
			Remove(c);
			CloseQuest(false);
			c.courierState = kDone;
			c.spread = 1;
			Util::Notify(fmt::format("Word of the {} has reached the other holds.", Law::Headline(c)));
		}

		// one step of the journey
		void Ride(Law::Case& c, RE::Actor* a, float a_now)
		{
			const auto* road = RoadFrom(c.hold);
			const auto  stops = road ? Stops(*road) : std::vector<RE::TESObjectREFR*>{};
			const auto  next = static_cast<std::size_t>(c.courierLeg);
			auto*       player = RE::PlayerCharacter::GetSingleton();
			const bool  watched = a && a->Is3DLoaded() && a->GetPosition().GetDistance(player->GetPosition()) < 6000.0f;
			// near you they walk it, and arriving early counts
			const bool  there = a && next < stops.size() && a->GetParentCell() == stops[next]->GetParentCell() &&
				a->GetPosition().GetDistance(stops[next]->GetPosition()) < 500.0f;
			if (!there && a_now < c.courierDue) {
				if (watched && next < stops.size() && a_now - g_walk > 0.005f) {
					g_walk = a_now;
					Util::Papyrus(a, "PathToReference", RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(stops[next]), 1.0f));
				}
				return;
			}
			if (next >= stops.size()) {
				Arrive(c);
				return;
			}
			if (watched && !there) {
				if (a_now < c.courierDue + 2.0f * kHour) {
					if (a_now - g_walk > 0.005f) {
						g_walk = a_now;
						Util::Papyrus(a, "PathToReference", RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(stops[next]), 1.0f));
					}
					return;  // never whisked away in front of you (unless badly stuck)
				}
			}
			if (a && !watched) {
				a->MoveTo(stops[next]);
			}
			spdlog::info("Courier for case {} reaches stop {} of {}", c.id, next + 1, stops.size());
			++c.courierLeg;
			c.courierDue = a_now + LegTime(c);
		}

		void Stopped(Law::Case& c, const std::string& a_how)
		{
			c.courierState = kDone;
			CloseQuest(true);
			Util::Notify(a_how);
		}

		void Meet(std::uint32_t a_case)
		{
			Util::Ask("\"Urgent business, friend. This dispatch has to reach the other holds.\"",
				{ fmt::format("Buy the dispatch ({} gold)", kPrice), "Threaten them (Speech)", "Let them be" },
				[a_case](int i) {
					auto* player = RE::PlayerCharacter::GetSingleton();
					for (auto& c : Law::Get().cases) {
						if (c.id != a_case || (c.courierState != kWaiting && c.courierState != kRiding) || (i != 0 && i != 1)) {
							continue;
						}
						if (i == 0 && player->GetGoldAmount() < kPrice) {
							Util::Notify("You don't have that much.");
							return;
						}
						// a murder is not easily bought off or bullied away
						const int speech = static_cast<int>(player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeech));
						if (Util::Roll(0, 99) < (i == 0 ? 50 : speech / 3)) {
							if (i == 0) {
								player->RemoveItem(RE::TESForm::LookupByID<RE::TESBoundObject>(0xF), kPrice, RE::ITEM_REMOVE_REASON::kRemove,
									nullptr, nullptr);
							}
							Remove(c);
							Stopped(c, "The courier hands over the dispatch and slips away.");
						} else {
							Util::Notify("The courier wants no part of you.");
							if (c.courierState == kWaiting) {
								Leave(c, Util::Days());
							}
						}
						return;
					}
				},
				"Courier");
		}

		class MeetSink : public RE::BSTEventSink<RE::TESActivateEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_event, RE::BSTEventSource<RE::TESActivateEvent>*) override
			{
				if (!a_event || !a_event->objectActivated || !a_event->actionRef || !a_event->actionRef->IsPlayerRef()) {
					return RE::BSEventNotifyControl::kContinue;
				}
				const auto id = a_event->objectActivated->GetFormID();
				SKSE::GetTaskInterface()->AddTask([id] {
					auto* player = RE::PlayerCharacter::GetSingleton();
					for (const auto& c : Law::Get().cases) {
						auto* a = (c.courierState == kWaiting || c.courierState == kRiding) && c.courier == id ? Util::ActorByID(id) : nullptr;
						// not while picking their pocket
						if (a && !a->IsDead() && !player->IsSneaking()) {
							Meet(c.id);
						}
					}
				});
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void OnDataLoaded()
	{
		g_quest = RE::TESDataHandler::GetSingleton()->LookupForm<RE::TESQuest>(EspIds::kCourierQuest, EspIds::kPlugin);
		static MeetSink sink;
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESActivateEvent>(&sink);
	}

	void Update(float a_now)
	{
		auto& cases = Law::Get().cases;
		bool  busy = std::any_of(cases.begin(), cases.end(), [](const Law::Case& c) { return c.courierState == kWaiting || c.courierState == kRiding; });
		for (auto& c : cases) {
			if (c.kind != Law::Kind::kMurder || c.innocent || c.courierState == kDone) {
				continue;
			}
			if (c.stage == Law::Stage::kClosed || c.stage == Law::Stage::kCold) {
				Drop(c);
				continue;
			}
			if (!RoadFrom(c.hold)) {
				c.courierState = kDone;  // not one of the nine holds: nobody to warn
				continue;
			}
			if (c.courierState == kNotSent) {
				if (c.spread) {
					c.courierState = kDone;
				} else if (!busy && a_now - c.day > kHour) {  // one courier on the road at a time
					Send(c, a_now);
					busy = true;
				}
				continue;
			}
			auto* a = c.courier ? Util::ActorByID(c.courier) : nullptr;
			if (a && a->IsDead()) {
				c.courier = 0;
				Stopped(c, "The courier won't be delivering anything now.");
				continue;
			}
			if (a && g_shown != c.id) {
				Show(c, a);
			}
			if (c.courierState == kRiding) {
				Ride(c, a, a_now);
			} else if (a_now >= c.courierDue) {
				Leave(c, a_now);
			}
		}
	}

	void Drop(Law::Case& c)
	{
		if (c.courierState == kWaiting || c.courierState == kRiding) {
			Remove(c);
			CloseQuest(false);
		}
		c.courierState = kDone;
	}

	void Revert()
	{
		g_shown = 0;
		g_walk = 0.0f;
	}
}
