// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// An hour after a murder reaches the guards, a courier stands at the scene getting their orders, with a journal quest
// pointing at them. Three hours later they ride out, and word arrives a few hours after that. Kill them, buy the
// dispatch or scare it out of them before they leave, and the other holds never hear.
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
			kRiding,   // gone: word is on its way
			kDone
		};

		constexpr float         kHour = 1.0f / 24.0f;
		constexpr std::int32_t  kPrice = 1000;
		RE::TESQuest*           g_quest = nullptr;
		std::uint32_t           g_shown = 0;  // the case whose quest is in the journal (not saved: shown again after a load)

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
			bool result = false;
			g_quest->EnsureQuestStarted(result, true);
			g_quest->ForceRefIntoAlias(0, a);
			for (auto* o : g_quest->objectives) {
				if (o && o->index == 10) {
					o->displayText = fmt::format("Stop the courier before {} warns the other holds", Law::HoldName(c.hold)).c_str();
				}
			}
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

		void Leave(Law::Case& c, float a_now)
		{
			Remove(c);
			CloseQuest(false);
			c.courierState = kRiding;
			c.courierDue = a_now + (c.hold == 0x00029DB0 ? 2.0f : 4.0f) * kHour;  // Solitude's riders are quickest
			Util::Notify("The courier has ridden out.");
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
						if (c.id != a_case || c.courierState != kWaiting || (i != 0 && i != 1)) {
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
							Leave(c, Util::Days());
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
						auto* a = c.courierState == kWaiting && c.courier == id ? Util::ActorByID(id) : nullptr;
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
		bool  waiting = std::any_of(cases.begin(), cases.end(), [](const Law::Case& c) { return c.courierState == kWaiting; });
		for (auto& c : cases) {
			if (c.kind != Law::Kind::kMurder || c.innocent || c.courierState == kDone) {
				continue;
			}
			if (c.stage == Law::Stage::kClosed || c.stage == Law::Stage::kCold) {
				Drop(c);
			} else if (c.courierState == kNotSent) {
				if (c.spread) {
					c.courierState = kDone;
				} else if (!waiting && a_now - c.day > kHour) {  // one courier on the road at a time
					Send(c, a_now);
					waiting = c.courierState == kWaiting;
				}
			} else if (c.courierState == kWaiting) {
				auto* a = Util::ActorByID(c.courier);
				if (a && a->IsDead()) {
					c.courier = 0;
					Stopped(c, "The courier won't be delivering anything now.");
					continue;
				}
				// not in front of your eyes, unless you've kept them waiting far too long
				const bool watched = a && a->Is3DLoaded() &&
					a->GetPosition().GetDistance(RE::PlayerCharacter::GetSingleton()->GetPosition()) < 2000.0f;
				if (a_now >= c.courierDue && (!watched || a_now >= c.courierDue + 2.0f * kHour)) {
					Leave(c, a_now);
				} else if (a && g_shown != c.id) {
					Show(c, a);
				}
			} else if (a_now >= c.courierDue) {
				c.courierState = kDone;
				c.spread = 1;
				Util::Notify(fmt::format("Word of the {} has reached the other holds.", Law::Headline(c)));
			}
		}
	}

	void Drop(Law::Case& c)
	{
		if (c.courierState == kWaiting) {
			Remove(c);
			CloseQuest(false);
		}
		c.courierState = kDone;
	}

	void Revert()
	{
		g_shown = 0;
	}
}
