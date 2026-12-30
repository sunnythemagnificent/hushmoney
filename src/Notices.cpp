// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// Each bounty has one of three quests of ours, with the target and its last known place forced into its aliases, so it
// shows in the journal with a map marker. Near a Missives board (a container from a Missives plugin) up to two bounties
// are posted as notes inside it, as Missives does its own; taking the note takes the bounty.
#include "Notices.h"
#include "Config.h"
#include "Contracts.h"
#include "EspIds.h"
#include "Law.h"
#include "Util.h"

namespace Notices
{
	namespace
	{
		RE::TESQuest*      g_quests[EspIds::kBountySlots]{};
		RE::TESObjectBOOK* g_books[EspIds::kBountySlots * 2]{};
		float              g_scan = 0.0f;

		RE::TESQuest* Quest(const Law::Contract& c)
		{
			return c.slot >= 1 && c.slot <= EspIds::kBountySlots ? g_quests[c.slot - 1] : nullptr;
		}

		RE::TESObjectBOOK* Book(const Law::Contract& c)
		{
			return c.slot >= 1 && c.slot <= EspIds::kBountySlots ? g_books[(c.slot - 1) * 2 + (c.alive ? 0 : 1)] : nullptr;
		}

		void OnQuest(RE::TESQuest* q, const char* a_fn, RE::BSScript::IFunctionArguments* a_args)
		{
			Util::Method(static_cast<RE::VMTypeID>(RE::TESQuest::FORMTYPE), q, "Quest", a_fn, a_args);
		}

		void Objective(RE::TESQuest* q, int a_index, bool a_done)
		{
			if (a_done) {
				OnQuest(q, "SetObjectiveCompleted", RE::MakeFunctionArguments(std::int32_t{ a_index }, true));
			} else {
				OnQuest(q, "SetObjectiveDisplayed", RE::MakeFunctionArguments(std::int32_t{ a_index }, true, true));
			}
		}

		const char* PlaceOf(const Law::Contract& c)
		{
			auto* l = c.place ? RE::TESForm::LookupByID<RE::BGSLocation>(c.place) : nullptr;
			return l && l->GetName() && *l->GetName() ? l->GetName() : "the wilds";
		}

		// names and objective text aren't saved with the game: put them on again as needed
		void Text(const Law::Contract& c)
		{
			auto* q = Quest(c);
			if (auto* book = Book(c)) {
				book->fullName = fmt::format("Bounty: {}", c.title).c_str();
			}
			if (!q) {
				return;
			}
			// the journal doesn't wrap a long title, so leave off the hold there (the objective keeps it)
			q->fullName = fmt::format("Bounty: {}", c.title.substr(0, c.title.rfind(" of "))).c_str();
			for (auto* o : q->objectives) {
				if (!o) {
					continue;
				}
				if (o->index == 10) {
					o->displayText = c.alive ? fmt::format("Bring in {} alive. Last seen at {}", c.title, PlaceOf(c)).c_str() :
					                           fmt::format("Bring in {}, or proof of the kill. Last seen at {}", c.title, PlaceOf(c)).c_str();
				} else if (o->index == 20) {
					o->displayText = fmt::format("Collect the {} bounty from a hold guard", c.title).c_str();
				}
			}
		}

		// the journal follows the contract
		void Journal(Law::Contract& c)
		{
			auto* q = Quest(c);
			if (!q || c.done == 4 || !q->IsRunning()) {
				return;
			}
			const std::uint32_t want = c.done == 1 || c.done == 2 ? 20u : 10u;
			if (c.shown == want) {
				return;
			}
			if (c.shown == 0) {
				OnQuest(q, "SetCurrentStageID", RE::MakeFunctionArguments(std::int32_t{ 10 }));
				OnQuest(q, "SetActive", RE::MakeFunctionArguments(true));
			}
			if (want == 20) {
				Objective(q, 10, true);
			} else if (c.shown == 20) {  // a captive who died on the way: back to looking
				OnQuest(q, "SetObjectiveCompleted", RE::MakeFunctionArguments(std::int32_t{ 10 }, false));
				OnQuest(q, "SetObjectiveDisplayed", RE::MakeFunctionArguments(std::int32_t{ 20 }, false, false));
			}
			Objective(q, static_cast<int>(want), false);
			c.shown = want;
		}

		void Delete(RE::FormID a_ref)
		{
			if (auto* ref = a_ref ? RE::TESForm::LookupByID<RE::TESObjectREFR>(a_ref) : nullptr) {
				ref->Disable();
				ref->SetDelete(true);
			}
		}

		void TakeDown(const Law::Contract& c)  // a notice nobody took
		{
			auto* board = c.board ? RE::TESForm::LookupByID<RE::TESObjectREFR>(c.board) : nullptr;
			if (auto* book = Book(c); board && book) {
				board->RemoveItem(book, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			}
			// whoever (or whatever stand-in) the bounty was on
			Delete(c.target);
			if (auto* q = Quest(c)) {
				q->Stop();
			}
			Contracts::Disband(c, true);
		}

		void Pin(Law::Contract& c, RE::TESObjectREFR* a_board)
		{
			auto* q = Quest(c);
			auto* book = Book(c);
			if (!q || !book) {
				return;
			}
			auto note = a_board->PlaceObjectAtMe(book, true);
			if (!note) {
				return;
			}
			c.note = note->GetFormID();
			c.board = a_board->GetFormID();
			q->ForceRefIntoAlias(1, note.get());
			spdlog::info("Posting \"{}\" on board {:08X}", c.title, a_board->GetFormID());
			Util::Method(static_cast<RE::VMTypeID>(RE::TESObjectREFR::FORMTYPE), a_board, "ObjectReference", "AddItem",
				RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(note.get()), std::int32_t{ 1 }, true));
			// boards have been seen to stay empty after that: if so, take the note the long way round, through your own
			// pockets, which keeps the text the quest gave it
			Util::Later(1500, [board = a_board->GetFormID(), id = book->GetFormID(), paper = note->GetFormID()] {
				auto* b = RE::TESForm::LookupByID<RE::TESObjectREFR>(board);
				auto* n = RE::TESForm::LookupByID<RE::TESObjectBOOK>(id);
				auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(paper);
				if (!b || !n) {
					return;
				}
				auto* player = RE::PlayerCharacter::GetSingleton();
				const auto there = [&] { return b->GetInventoryCounts()[n]; };
				if (there() > 0) {
					spdlog::info("Board {:08X} holds the notice", board);
					return;
				}
				// already in your pockets means you have the bounty: leave it
				if (!ref || ref->IsDisabled() || ref->IsMarkedForDeletion() || player->GetInventoryCounts()[n] > 0) {
					return;
				}
				player->PickUpObject(ref, 1, false, false);
				if (player->GetInventoryCounts()[n] > 0) {
					player->RemoveItem(n, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, nullptr, b);
				}
				spdlog::info("Board {:08X}: notice put in the second way, {} there now", board, there());
			});
		}

		std::vector<RE::TESObjectREFR*> Boards()
		{
			std::vector<RE::TESObjectREFR*> out;
			auto*                           player = RE::PlayerCharacter::GetSingleton();
			if (auto* tes = RE::TES::GetSingleton()) {
				tes->ForEachReferenceInRange(player, 5000.0f, [&](RE::TESObjectREFR* ref) {
					auto* base = ref ? ref->GetBaseObject() : nullptr;
					if (base && base->Is(RE::FormType::Container)) {
						auto*       file = base->GetFile(0);
						const char* name = base->GetName();
						auto*       container = base->As<RE::TESObjectCONT>();
						const char* model = container ? container->GetModel() : nullptr;
						std::string mesh = model ? model : "";
						std::transform(mesh.begin(), mesh.end(), mesh.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
						const bool board = (name && std::string_view(name).find("Board") != std::string_view::npos) ||
						                   mesh.find("missiveboard") != std::string::npos;
						if (file && board && std::string_view(file->GetFilename()).find("Missives") != std::string_view::npos && !ref->IsDisabled()) {
							out.push_back(ref);
						}
					}
					return RE::BSContainer::ForEachResult::kContinue;
				});
			}
			return out;
		}
	}

	void OnDataLoaded()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		for (int i = 0; i < EspIds::kBountySlots; ++i) {
			g_quests[i] = dh->LookupForm<RE::TESQuest>(EspIds::kBountyQuests[i], EspIds::kPlugin);
		}
		// notices look like the game's own notes
		RE::TESObjectBOOK* like = nullptr;
		for (auto* book : dh->GetFormArray<RE::TESObjectBOOK>()) {
			const char* model = book ? book->GetModel() : nullptr;
			std::string lower = model ? model : "";
			std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
			if (lower.find("note") != std::string::npos && book->data.type.underlying() == 255) {
				like = book;
				break;
			}
		}
		for (int i = 0; i < EspIds::kBountySlots * 2; ++i) {
			g_books[i] = dh->LookupForm<RE::TESObjectBOOK>(EspIds::kNotices[i], EspIds::kPlugin);
			if (g_books[i] && like) {
				g_books[i]->SetModel(like->GetModel());
				g_books[i]->inventoryModel = like->inventoryModel;
			}
		}
	}

	void Pinup(RE::TESObjectREFR* a_board)
	{
		auto& s = Law::Get();
		if (!a_board || !Config::Get().bounties) {
			return;
		}
		const auto hold = s.hold ? s.hold : RE::FormID{ 0x000267EA };
		const auto posted = [&] {
			return std::count_if(s.contracts.begin(), s.contracts.end(),
				[hold](const Law::Contract& c) { return c.done == 4 && c.hold == hold; });
		};
		// an empty board gets its bounties now, not at the next day's round
		if (posted() == 0) {
			for (int n = 0; n < 2 && FreeSlot() != 0; ++n) {
				Contracts::Post(hold, false);
			}
			if (FreeSlot() != 0) {
				Contracts::Post(hold, true);
			}
		}
		// Missives clears its boards when it brings in new notes, taking ours with them: put back whatever is missing
		auto       inside = a_board->GetInventoryCounts();
		auto*      player = RE::PlayerCharacter::GetSingleton();
		for (auto& c : s.contracts) {
			auto* book = c.done == 4 ? Book(c) : nullptr;
			if (!book || inside[book] > 0 || player->GetInventoryCounts()[book] > 0) {
				continue;
			}
			Delete(c.note);
			c.note = 0;
			Text(c);
			Pin(c, a_board);
		}
		spdlog::info("Board {:08X} opened: {} bounty notice(s) for it", a_board->GetFormID(), posted());
	}

	void Unpin(Law::Contract& c)  // taken by word of mouth: the paper comes down
	{
		auto* board = c.board ? RE::TESForm::LookupByID<RE::TESObjectREFR>(c.board) : nullptr;
		if (auto* book = Book(c); board && book) {
			board->RemoveItem(book, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
		}
	}

	int Taken(RE::FormID a_hold)
	{
		const auto& all = Law::Get().contracts;
		return static_cast<int>(std::count_if(all.begin(), all.end(),
			[a_hold](const Law::Contract& c) { return c.done != 4 && c.hold == a_hold; }));
	}

	int FreeSlot()
	{
		for (std::uint32_t slot = 1; slot <= EspIds::kBountySlots; ++slot) {
			const auto& all = Law::Get().contracts;
			if (std::none_of(all.begin(), all.end(), [slot](const Law::Contract& c) { return c.slot == slot; })) {
				return static_cast<int>(slot);
			}
		}
		return 0;
	}

	void Start(Law::Contract& c, RE::TESObjectREFR* a_target, RE::BGSLocation* a_where)
	{
		auto* q = Quest(c);
		c.place = a_where ? a_where->GetFormID() : 0;
		if (!q) {
			return;
		}
		// the slot's last bounty is cleared away first
		q->Stop();
		q->Reset();
		// the slot's last bounty was completed: without this the new one shows as completed in the journal
		q->data.flags.reset(RE::QuestFlag::kCompleted);
		bool result = false;
		q->EnsureQuestStarted(result, true);
		q->ForceRefIntoAlias(0, a_target);
		for (auto* alias : q->aliases) {
			if (alias && alias->aliasID == 2 && a_where) {
				Util::Method(alias->GetVMTypeID(), alias, "LocationAlias", "ForceLocationTo", RE::MakeFunctionArguments(static_cast<RE::BGSLocation*>(a_where)));
			}
		}
		Text(c);
		spdlog::info("Bounty quest {} for {}: started {}, running {}, {} objective(s)", c.slot, c.title, result, q->IsRunning(),
			std::distance(q->objectives.begin(), q->objectives.end()));
	}

	void Point(const Law::Contract& c, RE::TESObjectREFR* a_target)  // the journal marker moves to them
	{
		if (auto* q = Quest(c)) {
			q->ForceRefIntoAlias(0, a_target);
		}
	}

	void Finish(const Law::Contract& c, bool a_paid)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (auto* book = Book(c)) {
			const auto have = player->GetInventoryCounts()[book];
			if (have > 0) {
				player->RemoveItem(book, have, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			}
		}
		if (auto* q = Quest(c); q && a_paid) {
			Objective(q, 20, true);
			OnQuest(q, "CompleteQuest", RE::MakeFunctionArguments());
		}
		Delete(c.note);
	}

	void Update(float a_now)
	{
		auto& s = Law::Get();
		auto* player = RE::PlayerCharacter::GetSingleton();

		// notes taken off the board, and old ones nobody wanted
		std::erase_if(s.contracts, [&](Law::Contract& c) {
			if (c.done != 4) {
				return false;
			}
			auto* book = Book(c);
			if (book && player->GetInventoryCounts()[book] > 0) {
				if (Taken(c.hold) >= kTakenPerHold) {  // the note goes back on the board
					auto* board = c.board ? RE::TESForm::LookupByID<RE::TESObjectREFR>(c.board) : nullptr;
					player->RemoveItem(book, 1, board ? RE::ITEM_REMOVE_REASON::kStoreInContainer : RE::ITEM_REMOVE_REASON::kRemove, nullptr, board);
					Util::Notify("You already have three bounties from this hold. Finish one first.");
					return false;
				}
				c.done = 0;
				Util::Notify(fmt::format("Bounty taken: {}, last seen at {}.", c.title, PlaceOf(c)));
				return false;
			}
			auto* target = Util::ActorByID(c.target);
			if (a_now - c.posted > 4.0f || (target && target->IsDead())) {
				TakeDown(c);
				return true;
			}
			return false;
		});

		for (auto& c : s.contracts) {
			Text(c);
			Journal(c);
		}

		if ((g_scan += 1.0f) < 5.0f) {
			return;
		}
		g_scan = 0.0f;
		if (!s.hold) {
			return;
		}
		const auto boards = Boards();
		if (boards.empty()) {
			return;
		}
		if (a_now >= s.nextNotice) {
			// once a day: up to two thieves, and whatever worse is going; slots are left for guards and innkeepers
			int  thieves = 0;
			bool violent = false;
			for (const auto& c : s.contracts) {
				if (c.done == 4 && c.hold == s.hold) {
					thieves += c.reward == Contracts::kThiefPay ? 1 : 0;
					violent = violent || c.reward != Contracts::kThiefPay;
				}
			}
			const auto room = [] {
				const auto& all = Law::Get().contracts;
				const auto  unclaimed = std::count_if(all.begin(), all.end(), [](const Law::Contract& c) { return c.done == 4; });
				return unclaimed < 6 && EspIds::kBountySlots - static_cast<int>(all.size()) > 2;
			};
			for (int n = thieves; n < 2 && room(); ++n) {
				Contracts::Post(s.hold, false);
			}
			if (!violent && room()) {
				Contracts::Post(s.hold, true);
			}
			// try again shortly if nothing could be made
			const bool any = std::any_of(s.contracts.begin(), s.contracts.end(), [](const Law::Contract& c) { return c.done == 4; });
			s.nextNotice = a_now + (any || FreeSlot() == 0 ? 1.0f : 0.02f);
			spdlog::info("Missives board nearby: {} notice(s) waiting", std::count_if(s.contracts.begin(), s.contracts.end(),
				[](const Law::Contract& c) { return c.done == 4; }));
		}
		for (auto& c : s.contracts) {
			if (c.done == 4 && !c.note && c.hold == s.hold) {
				Pin(c, boards.front());
			}
		}
	}
}
