// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
#include "Util.h"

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
				if (then) {
					SKSE::GetTaskInterface()->AddTask([f = then, b = static_cast<int>(a_button)] { f(b); });
				}
			}

			std::function<void(int)> then;
		};

		RE::BSScript::Internal::VirtualMachine* VM() { return RE::BSScript::Internal::VirtualMachine::GetSingleton(); }
	}

	void Notify(const std::string& a_text)
	{
		if (auto* vm = VM()) {
			auto*                                                    args = RE::MakeFunctionArguments(RE::BSFixedString(a_text));
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			vm->DispatchStaticCall("Debug", "Notification", args, cb);
		}
	}

	void Ask(const std::string& a_text, const std::vector<std::string>& a_buttons, std::function<void(int)> a_then)
	{
		RE::BSString             body(a_text.c_str());
		RE::BSTArray<RE::BSString> buttons;
		for (const auto& b : a_buttons) {
			buttons.push_back(RE::BSString(b.c_str()));
		}
		RE::BSTSmartPointer<RE::IMessageBoxCallback> callback(new BoxCallback(std::move(a_then)));
		RE::MessageBoxMenu::Create(body, callback, 0, 10, 0, buttons);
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
