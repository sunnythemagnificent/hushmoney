// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// A glow is easy to miss (and killings never had one), so every witness also gets a journal objective with a quest
// marker on them until they're paid, dead, or have told a guard.
#include "Marks.h"

#include "EspIds.h"
#include "Hush.h"
#include "Law.h"
#include "Util.h"

namespace Marks
{
	namespace
	{
		constexpr std::size_t  kSlots = 6;
		RE::TESQuest*          g_quest = nullptr;
		RE::FormID             g_slot[kSlots] = {};

		void OnQuest(const char* a_fn, RE::BSScript::IFunctionArguments* a_args)
		{
			Util::Method(static_cast<RE::VMTypeID>(RE::TESQuest::FORMTYPE), g_quest, "Quest", a_fn, a_args);
		}

		std::int32_t Index(std::size_t a_slot) { return 10 + static_cast<std::int32_t>(a_slot); }

		std::vector<RE::FormID> Wanted()
		{
			auto ids = Hush::Waiting();
			for (const auto& p : Law::Get().pending) {
				for (const auto id : p.witnesses) {
					if (id && std::find(ids.begin(), ids.end(), id) == ids.end()) {
						ids.push_back(id);
					}
				}
			}
			std::erase_if(ids, [](RE::FormID id) {
				auto* a = Util::ActorByID(id);
				return !a || a->IsDead();
			});
			return ids;
		}

		// ------------------------------------------------- clearing your name
		RE::TESQuest*  g_culprit = nullptr;
		std::int32_t   g_step = 0;  // the objective showing

		void OnCulprit(const char* a_fn, RE::BSScript::IFunctionArguments* a_args)
		{
			Util::Method(static_cast<RE::VMTypeID>(RE::TESQuest::FORMTYPE), g_culprit, "Quest", a_fn, a_args);
		}

		void Culprit()
		{
			if (!g_culprit) {
				return;
			}
			const Law::Case* open = nullptr;
			for (const auto& c : Law::Get().cases) {
				if (c.innocent && c.stage != Law::Stage::kClosed && c.stage != Law::Stage::kCold) {
					open = &c;
					break;
				}
			}
			auto* a = open ? Util::ActorByID(open->culprit) : nullptr;
			if (!a) {
				if (g_culprit->IsRunning()) {
					g_culprit->Stop();
				}
				g_step = 0;
				return;
			}
			const std::int32_t step = open->clues >= 2 ? 30 : open->clues == 1 ? 20 : 10;
			if (step == g_step && g_culprit->IsRunning()) {
				return;
			}
			if (!g_culprit->IsRunning()) {
				g_culprit->Reset();
				bool result = false;
				g_culprit->EnsureQuestStarted(result, true);
				OnCulprit("SetCurrentStageID", RE::MakeFunctionArguments(std::int32_t{ 10 }));
				OnCulprit("SetActive", RE::MakeFunctionArguments(true));
				g_step = 0;
			}
			g_culprit->ForceRefIntoAlias(0, a);
			const std::string name = Util::NameOf(a);
			auto*             home = a->GetActorRuntimeData().editorLocation;
			const char*       place = home && home->GetName() && *home->GetName() ? home->GetName() : "a camp in the wilds";
			for (auto* o : g_culprit->objectives) {
				if (!o) {
					continue;
				}
				if (o->index == 20) {
					o->displayText = fmt::format("Ask where {} went", name).c_str();
				} else if (o->index == 30) {
					o->displayText = fmt::format("Hunt down {} at {}", name, place).c_str();
				}
			}
			for (std::int32_t done = 10; done < step; done += 10) {
				if (g_step == done) {
					OnCulprit("SetObjectiveCompleted", RE::MakeFunctionArguments(std::int32_t{ done }, true));
				}
			}
			OnCulprit("SetObjectiveDisplayed", RE::MakeFunctionArguments(std::int32_t{ step }, true, false));
			g_step = step;
		}

		void Put(std::size_t a_slot, RE::Actor* a)
		{
			g_slot[a_slot] = a->GetFormID();
			g_quest->ForceRefIntoAlias(static_cast<std::uint32_t>(a_slot), a);
			const char* name = a->GetDisplayFullName();
			for (auto* o : g_quest->objectives) {
				if (o && o->index == Index(a_slot)) {
					o->displayText = fmt::format("Witness: {}", name && *name ? name : "a stranger").c_str();
				}
			}
			OnQuest("SetObjectiveDisplayed", RE::MakeFunctionArguments(Index(a_slot), true, true));
		}
	}

	void OnDataLoaded()
	{
		g_quest = RE::TESDataHandler::GetSingleton()->LookupForm<RE::TESQuest>(EspIds::kWitnessQuest, EspIds::kPlugin);
		g_culprit = RE::TESDataHandler::GetSingleton()->LookupForm<RE::TESQuest>(EspIds::kCulpritQuest, EspIds::kPlugin);
	}

	void Update()
	{
		Culprit();
		if (!g_quest) {
			return;
		}
		const auto wanted = Wanted();
		if (wanted.empty()) {
			if (g_quest->IsRunning()) {
				g_quest->Stop();
			}
			std::fill(std::begin(g_slot), std::end(g_slot), 0);
			return;
		}
		const bool fresh = std::all_of(std::begin(g_slot), std::end(g_slot), [](RE::FormID id) { return id == 0; });
		if (fresh || !g_quest->IsRunning()) {
			std::fill(std::begin(g_slot), std::end(g_slot), 0);
			g_quest->Stop();
			g_quest->Reset();
			bool result = false;
			g_quest->EnsureQuestStarted(result, true);
			OnQuest("SetCurrentStageID", RE::MakeFunctionArguments(std::int32_t{ 10 }));
			OnQuest("SetActive", RE::MakeFunctionArguments(true));
			spdlog::info("Witness markers: started {}, {} to show", result, wanted.size());
		}
		// whoever stopped being a witness loses their marker
		for (std::size_t i = 0; i < kSlots; ++i) {
			if (g_slot[i] && std::find(wanted.begin(), wanted.end(), g_slot[i]) == wanted.end()) {
				g_slot[i] = 0;
				OnQuest("SetObjectiveDisplayed", RE::MakeFunctionArguments(Index(i), false, false));
			}
		}
		for (const auto id : wanted) {
			if (std::find(std::begin(g_slot), std::end(g_slot), id) != std::end(g_slot)) {
				continue;
			}
			const auto free = std::find(std::begin(g_slot), std::end(g_slot), 0u);
			if (free == std::end(g_slot)) {
				break;
			}
			Put(static_cast<std::size_t>(free - std::begin(g_slot)), Util::ActorByID(id));
		}
	}

	void Revert()
	{
		std::fill(std::begin(g_slot), std::end(g_slot), 0);
		g_step = 0;
	}
}
