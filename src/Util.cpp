// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
#include "Util.h"

#include "UIHOLDMenuAPI.h"

#include <chrono>
#include <deque>
#include <thread>

namespace Util
{
	namespace
	{
		constexpr RE::FormID kGuardFaction = 0x086EEE;  // IsGuardFaction
		constexpr RE::FormID kActorTypeNPC = 0x013794;

		class BoxCallback : public RE::IMessageBoxCallback
		{
		public:
			explicit BoxCallback(std::function<void(int)> a_then) :
				then(std::move(a_then)) {}

			void Run(std::uint8_t a_button) override
			{
				spdlog::info("Message box answered: choice {}", a_button);
				if (then) {
					SKSE::GetTaskInterface()->AddTask([f = then, b = static_cast<int>(a_button)] { f(b); });
				}
			}

			std::function<void(int)> then;
		};

		// one popup of ours: drawn by UIHOLD when it's there, the game's own message box when not
		struct Box
		{
			std::string              text;
			std::vector<std::string> buttons;
			std::function<void(int)> then;
			std::string              title;
			int                      onClose = 0;
			int                      tries = 0;
			std::uintptr_t           serial = 0;
		};

		std::deque<std::shared_ptr<Box>> g_waiting;  // UIHOLD shows one at a time, so the rest queue
		std::shared_ptr<Box>             g_up;
		std::uintptr_t                   g_serial = 0;

		const UIHOLDMenuAPI::API1* Kit()
		{
			static const auto* api = UIHOLDMenuAPI::Get();  // first asked for long after every plugin loaded
			return api && api->IsReady() ? api : nullptr;
		}

		void Vanilla(const Box& a_box)
		{
			spdlog::info("Popup \"{}\" shown as the game's message box", a_box.title);
			RE::BSString               body(a_box.text.c_str());
			RE::BSTArray<RE::BSString> buttons;
			for (const auto& b : a_box.buttons) {
				buttons.push_back(RE::BSString(b.c_str()));
			}
			RE::BSTSmartPointer<RE::IMessageBoxCallback> callback(new BoxCallback(a_box.then));
			RE::MessageBoxMenu::Create(body, callback, 0, 10, 0, buttons);
		}

		void Answer(const char* a_id, std::int32_t a_tab, const char*, void* a_user);

		bool Show(Box& a_box)
		{
			const auto* kit = Kit();
			if (!kit) {
				return false;
			}
			// the speaker is already the screen's title
			std::string_view body = a_box.text;
			if (const auto lead = a_box.title + ": "; body.starts_with(lead)) {
				body.remove_prefix(lead.size());
			}
			const auto screen = kit->Begin("Sneakthief", a_box.title.c_str());
			kit->AddText(screen, std::string(body).c_str());
			if (a_box.buttons.size() > 1) {  // a single button is what Close already does
				for (std::size_t i = 0; i < a_box.buttons.size(); ++i) {
					kit->AddRow(screen, std::to_string(i).c_str(), a_box.buttons[i].c_str(), "", "");
				}
			}
			a_box.serial = ++g_serial;
			return kit->Open(screen, "", &Answer, reinterpret_cast<void*>(a_box.serial));
		}

		void Next()
		{
			while (!g_up && !g_waiting.empty()) {
				auto box = g_waiting.front();
				g_waiting.pop_front();
				if (Show(*box)) {
					g_up = box;
				} else {
					Vanilla(*box);
				}
			}
		}

		void Answered(std::uintptr_t a_serial, const std::string& a_id, std::int32_t a_tab)
		{
			if (!g_up || g_up->serial != a_serial) {
				return;  // from before a load
			}
			spdlog::info("Popup \"{}\" answered: id \"{}\", tab {}", g_up->title, a_id, a_tab);
			const auto box = g_up;
			if (a_tab < 0 || a_id == "~replaced") {  // UIHOLD never got to show it
				// another screen is often still letting go of the keys (a board just closed): try again shortly
				if (box->tries++ < 8) {
					Later(250, [box] {
						if (g_up == box && !Show(*box)) {
							g_up = nullptr;
							Vanilla(*box);
							Next();
						}
					});
					return;
				}
				g_up = nullptr;
				Vanilla(*box);
				Next();
				return;
			}
			int choice = box->onClose;
			if (a_id.empty()) {
				// closed: ask again if it has to be answered, or if a container (a notice board) opened over it
				auto* ui = RE::UI::GetSingleton();
				if (choice == kAskAgain || (ui && ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME))) {
					if (!Show(*box)) {
						g_up = nullptr;
						Vanilla(*box);
						Next();
					}
					return;
				}
			} else {
				choice = std::atoi(a_id.c_str());
			}
			g_up = nullptr;
			if (box->then) {
				box->then(choice);
			}
			Next();
		}

		void Answer(const char* a_id, std::int32_t a_tab, const char*, void* a_user)
		{
			const auto serial = reinterpret_cast<std::uintptr_t>(a_user);
			SKSE::GetTaskInterface()->AddTask([serial, id = std::string(a_id), a_tab] { Answered(serial, id, a_tab); });
		}

		RE::BSScript::Internal::VirtualMachine* VM() { return RE::BSScript::Internal::VirtualMachine::GetSingleton(); }
	}

	void Notify(const std::string& a_text)
	{
		spdlog::info("Message: {}", a_text);
		if (auto* vm = VM()) {
			auto*                                                    args = RE::MakeFunctionArguments(RE::BSFixedString(a_text));
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			vm->DispatchStaticCall("Debug", "Notification", args, cb);
		}
	}

	void Later(int a_ms, std::function<void()> a_then)
	{
		std::thread([a_ms, then = std::move(a_then)] {
			std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
			SKSE::GetTaskInterface()->AddTask(then);
		}).detach();
	}

	void Ask(const std::string& a_text, const std::vector<std::string>& a_buttons, std::function<void(int)> a_then,
		const std::string& a_title, int a_onClose)
	{
		spdlog::info("Popup \"{}\": {}", a_title, a_text);
		for (std::size_t i = 0; i < a_buttons.size(); ++i) {
			spdlog::info("  choice {}: {}", i, a_buttons[i]);
		}
		auto box = std::make_shared<Box>();
		box->text = a_text;
		box->buttons = a_buttons;
		box->then = std::move(a_then);
		box->title = a_title;
		box->onClose = a_onClose == kLast ? static_cast<int>(a_buttons.size()) - 1 : a_onClose;
		g_waiting.push_back(std::move(box));
		Next();
	}

	void DropPopups()
	{
		g_waiting.clear();
		g_up = nullptr;
	}

	void Method(RE::VMTypeID a_type, const void* a_object, const char* a_class, const char* a_fn, RE::BSScript::IFunctionArguments* a_args)
	{
		auto* vm = VM();
		auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
		if (!policy || !a_object) {
			return;
		}
		const auto handle = policy->GetHandleForObject(a_type, a_object);
		// most forms have no script on them, and a call on those goes nowhere: give them the base one
		RE::BSTSmartPointer<RE::BSScript::Object> object;
		if (!vm->FindBoundObject(handle, a_class, object) || !object) {
			if (vm->CreateObject(a_class, object) && object) {
				if (auto* bind = vm->GetObjectBindPolicy()) {
					bind->BindObject(object, handle);
				}
			}
		}
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
		if (!object || !vm->DispatchMethodCall(object, a_fn, a_args, cb)) {
			spdlog::warn("Script call {}.{} did not go through", a_class, a_fn);
		}
	}

	void Papyrus(RE::Actor* a_actor, const char* a_fn, RE::BSScript::IFunctionArguments* a_args)
	{
		Method(static_cast<RE::VMTypeID>(RE::Actor::FORMTYPE), a_actor, "Actor", a_fn, a_args);
	}

	int ScriptInt(RE::TESForm* a_form, const char* a_script, const char* a_name)
	{
		auto* vm = VM();
		auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
		if (!policy || !a_form) {
			return 0;
		}
		const auto handle = policy->GetHandleForObject(static_cast<RE::VMTypeID>(a_form->GetFormType()), a_form);
		RE::BSTSmartPointer<RE::BSScript::Object> object;
		if (!vm->FindBoundObject(handle, a_script, object) || !object) {
			return 0;
		}
		auto* var = object->GetProperty(a_name);
		if (!var) {
			var = object->GetVariable(a_name);
		}
		return var && var->IsInt() ? var->GetSInt() : 0;
	}

	int Roll(int a_low, int a_high)
	{
		static std::mt19937 rng{ std::random_device{}() };
		return std::uniform_int_distribution<int>(a_low, (std::max)(a_low, a_high))(rng);
	}

	float Days()
	{
		auto* cal = RE::Calendar::GetSingleton();
		return cal ? cal->GetDaysPassed() : 0.0f;
	}

	std::string NameOf(RE::Actor* a)
	{
		const char* n = a ? a->GetDisplayFullName() : nullptr;
		return n && *n ? n : "Someone";
	}

	bool IsPerson(RE::Actor* a)
	{
		auto* race = a ? a->GetRace() : nullptr;
		auto* npc = RE::TESForm::LookupByID<RE::BGSKeyword>(kActorTypeNPC);
		return race && npc && race->HasKeyword(npc);
	}

	bool IsGuard(RE::Actor* a)
	{
		auto* f = RE::TESForm::LookupByID<RE::TESFaction>(kGuardFaction);
		return a && f && a->IsInFaction(f);
	}

	std::vector<RE::Actor*> Nearby(float a_radius)
	{
		std::vector<RE::Actor*> out;
		auto*                   pl = RE::ProcessLists::GetSingleton();
		auto*                   player = RE::PlayerCharacter::GetSingleton();
		if (!pl || !player) {
			return out;
		}
		for (auto& h : pl->highActorHandles) {
			auto  ptr = h.get();
			auto* a = ptr.get();
			// indoors, only the same room: someone out in the street isn't nearby
			auto* here = player->GetParentCell();
			if (here && here->IsInteriorCell() && a && a->GetParentCell() != here) {
				continue;
			}
			if (a && a != player && !a->IsDead() && a->Is3DLoaded() && a->GetPosition().GetDistance(player->GetPosition()) < a_radius) {
				out.push_back(a);
			}
		}
		return out;
	}

	RE::Actor* NearestGuard(RE::Actor* a_from, float a_radius)
	{
		auto* pl = RE::ProcessLists::GetSingleton();
		if (!pl || !a_from) {
			return nullptr;
		}
		RE::Actor* best = nullptr;
		float      bestDistance = a_radius;
		for (auto& h : pl->highActorHandles) {
			auto  ptr = h.get();
			auto* a = ptr.get();
			if (!a || a == a_from || a->IsDead() || !a->Is3DLoaded() || !IsGuard(a) || a->GetParentCell() == nullptr) {
				continue;
			}
			if (a_from->GetParentCell() && a_from->GetParentCell()->IsInteriorCell() && a->GetParentCell() != a_from->GetParentCell()) {
				continue;
			}
			const float d = a->GetPosition().GetDistance(a_from->GetPosition());
			if (d < bestDistance) {
				best = a;
				bestDistance = d;
			}
		}
		return best;
	}

	bool PlayerIn(RE::FormID a_faction)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* f = RE::TESForm::LookupByID<RE::TESFaction>(a_faction);
		return player && f && player->IsInFaction(f);
	}

	RE::Actor* ActorByID(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr; }
}
