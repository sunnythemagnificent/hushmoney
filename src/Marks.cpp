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
	}

	void Update()
	{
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
	}
}
