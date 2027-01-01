// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
#include "Renown.h"

#include "Law.h"

#include <charconv>

namespace Renown
{
	namespace
	{
		constexpr const char* kUs = "Sneakthief";

		struct Hold
		{
			RE::FormID  faction;
			const char* name;  // Reputation's name for it
		};
		constexpr Hold kHolds[] = { { 0x000267EA, "Whiterun" }, { 0x000267E3, "Eastmarch" }, { 0x00029DB0, "Haafingar" },
			{ 0x0002816B, "Rift" }, { 0x0002816C, "Reach" }, { 0x0002816D, "Hjaalmarch" }, { 0x0002816E, "Pale" },
			{ 0x0002816F, "Winterhold" }, { 0x00028170, "Falkreath" } };

		bool  g_present = false;
		int   g_standing[std::size(kHolds)]{};
		float g_wait = 5.0f;  // seconds to the next question

		int IndexOf(RE::FormID a_hold)
		{
			for (std::size_t i = 0; i < std::size(kHolds); ++i) {
				if (kHolds[i].faction == a_hold) {
					return static_cast<int>(i);
				}
			}
			return -1;
		}

		void Send(const char* a_event, const std::string& a_text, float a_number)
		{
			if (auto* source = SKSE::GetModCallbackEventSource()) {
				SKSE::ModCallbackEvent event{ a_event, a_text.c_str(), a_number, nullptr };
				source->SendEvent(&event);
			}
		}

		// "hold|fame|standing|infamy|fame level|standing level|..."
		void Heard(const std::string& a_line)
		{
			std::vector<std::string_view> part;
			std::string_view              rest = a_line;
			for (;;) {
				const auto bar = rest.find('|');
				part.push_back(rest.substr(0, bar));
				if (bar == std::string_view::npos) {
					break;
				}
				rest.remove_prefix(bar + 1);
			}
			if (part.size() < 6) {
				return;
			}
			int level = 0;
			std::from_chars(part[5].data(), part[5].data() + part[5].size(), level);
			for (std::size_t i = 0; i < std::size(kHolds); ++i) {
				if (part[0] == kHolds[i].name) {
					g_standing[i] = std::clamp(level, -2, 2);
				}
			}
		}

		class Ears : public RE::BSTEventSink<SKSE::ModCallbackEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
			{
				if (a_event && std::string_view(a_event->eventName.c_str()) == "Reputation_Hold") {
					std::string line = a_event->strArg.c_str();
					SKSE::GetTaskInterface()->AddTask([line] { Heard(line); });
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	void OnDataLoaded()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		g_present = dh && (dh->LookupLoadedModByName("Reputation.esp") || dh->LookupLoadedLightModByName("Reputation.esp"));
		if (!g_present) {
			return;
		}
		static Ears ears;
		if (auto* source = SKSE::GetModCallbackEventSource()) {
			source->AddEventSink(&ears);
		}
		spdlog::info("Reputation found: verdicts and hand-ins are told to it, and standing is read back");
	}

	void Update(float a_tick)
	{
		if (g_present && (g_wait -= a_tick) <= 0.0f) {
			g_wait = 60.0f;
			Send("Reputation_Ask", kUs, 0.0f);
		}
	}

	void Revert()
	{
		std::fill(std::begin(g_standing), std::end(g_standing), 0);
		g_wait = 5.0f;
	}

	void Deed(RE::FormID a_hold, const std::string& a_reason, int a_points)
	{
		const int i = IndexOf(a_hold);
		// a hold of some other mod's: only "where you are" can be said, so only while you're there
		if (!g_present || (i < 0 && a_hold != Law::Get().hold)) {
			return;
		}
		Send("Reputation_AddDeed", fmt::format("{}|{}", i < 0 ? "" : kHolds[i].name, a_reason), static_cast<float>(a_points));
		spdlog::info("Told Reputation: {} ({})", a_reason, a_points);
		g_wait = (std::min)(g_wait, 5.0f);  // it may have changed how they see you
	}

	int Standing(RE::FormID a_hold)
	{
		const int i = IndexOf(a_hold);
		return g_present && i >= 0 ? g_standing[i] : 0;
	}

	float Bias(RE::FormID a_hold) { return 1.0f - 0.1f * static_cast<float>(Standing(a_hold)); }
}
