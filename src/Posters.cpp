// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
//
// While you're wanted, a poster goes up on a wall near a guard or an innkeeper you're near: your own hold at once,
// other holds only when word has got there. They come down when the case closes. The wall is found with a ray.
#include "Posters.h"
#include "Config.h"
#include "EspIds.h"
#include "Law.h"
#include "Util.h"

namespace Posters
{
	namespace
	{
		constexpr RE::FormID kInnkeeper = 0x0005091B;
		constexpr std::size_t kMost = 8;

		RE::TESObjectACTI* g_poster = nullptr;

		bool Wanted(RE::FormID a_hold)
		{
			const auto& cases = Law::Get().cases;
			return std::any_of(cases.begin(), cases.end(),
				[a_hold](const Law::Case& c) { return c.stage == Law::Stage::kWanted && (c.hold == a_hold || c.spread); });
		}

		void Ref(RE::TESObjectREFR* a_ref, const char* a_fn, RE::BSScript::IFunctionArguments* a_args)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (policy) {
				const auto handle = policy->GetHandleForObject(static_cast<RE::VMTypeID>(RE::TESObjectREFR::FORMTYPE), a_ref);
				RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
				vm->DispatchMethodCall(handle, "ObjectReference", a_fn, a_args, cb);
			}
		}

		// the nearest upright wall around someone: where on it, and which way it faces
		bool Wall(RE::Actor* a_by, RE::NiPoint3& a_at, float& a_heading)
		{
			auto* cell = a_by->GetParentCell();
			auto* world = cell ? cell->GetbhkWorld() : nullptr;
			if (!world) {
				return false;
			}
			const float  scale = RE::bhkWorld::GetWorldScale();
			RE::NiPoint3 from = a_by->GetPosition();
			from.z += 110.0f;
			RE::CFilter filter;
			a_by->GetCollisionFilterInfo(filter);
			float best = 2.0f;
			for (int i = 0; i < 12; ++i) {
				const float  angle = i * 0.5236f;
				RE::NiPoint3 to = from;
				to.x += 600.0f * std::sin(angle);
				to.y += 600.0f * std::cos(angle);
				RE::bhkPickData pick;
				pick.rayInput.from = RE::hkVector4(RE::NiPoint3{ from.x * scale, from.y * scale, from.z * scale });
				pick.rayInput.to = RE::hkVector4(RE::NiPoint3{ to.x * scale, to.y * scale, to.z * scale });
				pick.rayInput.filterInfo.filter = (filter.filter & 0xFFFF0000) | static_cast<std::uint32_t>(RE::COL_LAYER::kLOS);
				{
					RE::BSReadLockGuard lock(world->worldLock);
					world->PickObject(pick);
				}
				const auto& out = pick.rayOutput;
				if (!out.HasHit() || out.hitFraction >= best || out.hitFraction < 0.1f ||
					out.rootCollidable->GetCollisionLayer() != RE::COL_LAYER::kStatic) {
					continue;
				}
				const float nx = out.normal.quad.m128_f32[0], ny = out.normal.quad.m128_f32[1], nz = out.normal.quad.m128_f32[2];
				if (std::fabs(nz) > 0.3f) {
					continue;
				}
				best = out.hitFraction;
				a_at = from + (to - from) * out.hitFraction;
				a_at.x += nx * 3.0f;
				a_at.y += ny * 3.0f;
				a_heading = std::atan2(nx, ny) * 57.29578f;
			}
			return best <= 1.0f;
		}

		void Remove(const Law::Poster& p)
		{
			if (auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(p.ref)) {
				ref->Disable();
				ref->SetDelete(true);
			}
		}

		void Read(RE::FormID a_hold)
		{
			auto*       player = RE::PlayerCharacter::GetSingleton();
			std::string text;
			int         shown = 0;
			for (const auto& c : Law::Get().cases) {
				if (c.stage == Law::Stage::kWanted && (c.hold == a_hold || c.spread) && shown < 3) {
					text += fmt::format("WANTED\n{}\nfor {} ({}).\nSeen as {}.\n\n", Util::NameOf(player), Law::Headline(c),
						Law::HoldName(c.hold), Law::Describe(c.looks));
					++shown;
				}
			}
			Util::Ask(text.empty() ? "An old notice, too faded to read." : text, { "Close" }, [](int) {});
		}

		class ReadSink : public RE::BSTEventSink<RE::TESActivateEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_event, RE::BSTEventSource<RE::TESActivateEvent>*) override
			{
				if (a_event && a_event->objectActivated && a_event->actionRef && a_event->actionRef->IsPlayerRef() && g_poster &&
					a_event->objectActivated->GetBaseObject() == g_poster) {
					const auto id = a_event->objectActivated->GetFormID();
					SKSE::GetTaskInterface()->AddTask([id] {
						for (const auto& p : Law::Get().posters) {
							if (p.ref == id) {
								Read(p.hold);
								return;
							}
						}
					});
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void OnDataLoaded()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		g_poster = dh->LookupForm<RE::TESObjectACTI>(EspIds::kPoster, EspIds::kPlugin);
		if (!g_poster) {
			return;
		}
		// the poster borrows the model of a note already in the game
		for (auto* book : dh->GetFormArray<RE::TESObjectBOOK>()) {
			const char* model = book ? book->GetModel() : nullptr;
			std::string lower = model ? model : "";
			std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
			if (lower.find("note") != std::string::npos) {
				g_poster->SetModel(model);
				if (auto* scrap = dh->LookupForm<RE::TESObjectMISC>(EspIds::kScrap, EspIds::kPlugin)) {
					scrap->SetModel(model);
				}
				spdlog::info("Posters and scraps use {}", model);
				break;
			}
		}
		static ReadSink sink;
		RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESActivateEvent>(&sink);
	}

	void Update(float)
	{
		auto& s = Law::Get();
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!g_poster) {
			return;
		}
		const bool on = Config::Get().announcements;
		std::erase_if(s.posters, [on](const Law::Poster& p) {
			if (on && Wanted(p.hold)) {
				return false;
			}
			Remove(p);
			return true;
		});
		auto* cell = player->GetParentCell();
		if (!on || !cell || !s.hold || !Wanted(s.hold) || s.posters.size() >= kMost ||
			std::any_of(s.posters.begin(), s.posters.end(), [cell](const Law::Poster& p) { return p.cell == cell->GetFormID(); })) {
			return;
		}
		auto* inn = RE::TESForm::LookupByID<RE::TESFaction>(kInnkeeper);
		for (auto* a : Util::Nearby(1500.0f)) {
			if (!Util::IsGuard(a) && !(inn && a->IsInFaction(inn))) {
				continue;
			}
			RE::NiPoint3 at;
			float        heading = 0.0f;
			if (a->GetParentCell() != cell || !Wall(a, at, heading)) {
				continue;
			}
			auto ref = a->PlaceObjectAtMe(g_poster, true);
			if (!ref) {
				return;
			}
			// flat paper stood up against the wall, facing out
			Ref(ref.get(), "SetMotionType", RE::MakeFunctionArguments(std::int32_t{ 4 }, true));
			Ref(ref.get(), "SetPosition", RE::MakeFunctionArguments(static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z)));
			Ref(ref.get(), "SetAngle", RE::MakeFunctionArguments(90.0f, 0.0f, static_cast<float>(heading)));
			s.posters.push_back({ ref->GetFormID(), s.hold, cell->GetFormID() });
			Util::Notify("A wanted poster with your name on it has gone up nearby.");
			return;
		}
	}
}
