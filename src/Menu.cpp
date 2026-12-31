// Hush Money - pay off the witness before they tell the guards, in Skyrim Special Edition.
// Copyright (C) 2026 evodube. GPL-3.0 (LICENSE.txt).
//
// SKSE Menu Framework: "Hush Money" with two pages.
//   Witnesses - everyone waiting to be paid right now: the crime, their price, the bounty they'd report, seconds left
//   Settings  - the time to pay, the price, the crimes covered, the glow, the messages; saved to Sneakthief.ini
#include "Menu.h"
#include "Config.h"
#include "Hush.h"
#include "Rates.h"

#define _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING
#include "SKSEMenuFramework.h"

namespace Menu
{
	namespace
	{
		namespace UI = ImGuiMCP;

		void Hint(const char* a_text)
		{
			UI::TextDisabled("%s", a_text);
			UI::Spacing();
		}

		void __stdcall WitnessesPage()
		{
			const auto st = Hush::Snapshot();
			if (!st.ready) {
				Hint("Load a game to see who's watching.");
				return;
			}
			if (st.witnesses.empty()) {
				UI::Text("Nobody is waiting to be paid.");
				Hint("Caught stealing, pickpocketing or trespassing? The witness glows gold.");
				Hint("Talk to them and pay before they reach a guard.");
				return;
			}
			// one short line each: UIHOLD draws these pages as its own rows, where a table's columns don't line up
			for (const auto& w : st.witnesses) {
				const auto left = w.talking ? std::string("talking to you") : fmt::format("{:.0f} s left", std::ceil(w.secondsLeft));
				UI::Text("%s", fmt::format("{}: {}, {} gold, {}", w.name, w.crime, w.price, left).c_str());
			}
			Hint("Pay any one witness and they all keep quiet.");
			Hint("Talking to one stops every clock.");
		}

		void __stdcall PricesPage()
		{
			auto&      v = Config::Edit();
			static int hold = 0;
			bool       c = false;

			UI::SliderInt("Hold", &hold, 0, Rates::kHolds - 1, Rates::kHoldNames[hold]);
			hold = std::clamp(hold, 0, Rates::kHolds - 1);
			Hint("The prices below are for this hold.");
			for (int i = 0; i < Rates::kCrimes; ++i) {
				int price = Rates::Price(hold, i);
				const int top = i == 4 ? 300 : i == 0 ? 10000 : 3000;
				if (UI::SliderInt(Rates::kCrimeNames[i], &price, i == 0 ? 100 : 0, top)) {
					v.prices[hold][i] = price;
					c = true;
				}
			}
			if (UI::Button("Put this hold back to the usual prices")) {
				for (auto& price : v.prices[hold]) {
					price = -1;
				}
				c = true;
			}

			UI::SeparatorText("Every hold");
			c |= UI::SliderInt("Usual price for breaking out", &v.escapeGold, 0, 3000);
			c |= UI::Checkbox("Who you hurt changes the price", &v.victimStatus);
			Hint("Jarls cost 4x, guards and the rich 2x, beggars and the poor half.");
			c |= UI::Checkbox("Each killing after the first costs more", &v.repeatMurder);
			c |= UI::Checkbox("Small bounties fade", &v.fade);
			c |= UI::SliderInt("Fades if no more than (gold)", &v.fadeMax, 0, 1000);
			c |= UI::SliderInt("Gold forgotten a day", &v.fadePerDay, 1, 200);

			if (c) {
				Config::Save();
				Rates::Apply();
			}
		}

		void __stdcall LedgerPage()
		{
			if (!Hush::Snapshot().ready) {
				Hint("Load a game to see the ledger.");
				return;
			}
			UI::Text("%s", Rates::Ledger().c_str());
		}

		void __stdcall SettingsPage()
		{
			auto& v = Config::Edit();
			bool  c = false;

			// UIHOLD fills these pages two to a row and splits long text over several rows: keep related options in pairs,
			// short labels, and each hint short enough for one line
			UI::SeparatorText("Paying witnesses");
			c |= UI::SliderInt("Seconds to pay", &v.windowSeconds, 5, 60);
			c |= UI::SliderInt("Price (% of bounty)", &v.pricePercent, 0, 1000);
			c |= UI::SliderInt("Lowest price (gold)", &v.minimumPrice, 0, 1000);
			c |= UI::Checkbox("Gold glow on witnesses", &v.glow);
			Hint("Talking to a witness stops the clock. 200% is twice the bounty.");

			UI::SeparatorText("Crimes they'll take money for");
			c |= UI::Checkbox("Stealing", &v.steal);
			c |= UI::Checkbox("Pickpocketing", &v.pickpocket);
			c |= UI::Checkbox("Trespassing", &v.trespass);
			Hint("A pickpocket's mark can be paid. Owners and guards can't.");
			Hint("Assault and murder witnesses cost more and often refuse.");

			UI::SeparatorText("Paying a fine");
			c |= UI::Checkbox("Pay and walk free (no jail)", &v.noJailOnPayFine);
			Hint("Pay a guard and stay where you are instead of going to jail.");

			UI::SeparatorText("Messages");
			c |= UI::Checkbox("Someone saw you", &v.msgSeen);
			c |= UI::Checkbox("About to tell the guards", &v.msgWarning);
			c |= UI::Checkbox("Witness paid off", &v.msgPaid);
			c |= UI::Checkbox("Guards were told", &v.msgReported);

			UI::SeparatorText("Law (switch off to find a problem)");
			c |= UI::Checkbox("Witnesses walk to guards", &v.travel);
			c |= UI::Checkbox("Investigations", &v.investigations);
			c |= UI::Checkbox("Guards question you", &v.questioning);
			c |= UI::Checkbox("Hold and race differences", &v.holdBias);
			c |= UI::Checkbox("Sentence choices", &v.punishments);
			c |= UI::Checkbox("Wrongful accusations", &v.wrongful);
			c |= UI::Checkbox("Bounty hunters", &v.hunters);
			c |= UI::Checkbox("Crime notices", &v.announcements);
			c |= UI::Checkbox("Bounties on criminals", &v.bounties);
			c |= UI::Checkbox("Innkeeper bounties", &v.innkeeperWork);
			c |= UI::Checkbox("Arrest for Talos worship", &v.talos);
			c |= UI::SliderInt("Seconds to reach town", &v.townSeconds, 20, 600);
			c |= UI::SliderInt("Assault bounty gap (days)", &v.assaultCooldown, 1, 30);
			c |= UI::SliderInt("Murder bounty gap (days)", &v.murderCooldown, 1, 30);

			UI::SeparatorText("Days until a case goes cold");
			c |= UI::SliderInt("Petty crime", &v.coldPetty, 1, 60);
			c |= UI::SliderInt("Serious crime", &v.coldSerious, 1, 90);
			c |= UI::SliderInt("Murder", &v.coldMurder, 1, 180);

			if (c) {
				Config::Save();
			}
			UI::Spacing();
			Hint("Changes are saved as you make them.");
		}
	}

	void Register()
	{
		if (!SKSEMenuFramework::IsInstalled()) {
			spdlog::info("SKSE Menu Framework not installed: settings are in Sneakthief.ini");
			return;
		}
		SKSEMenuFramework::SetSection("Sneakthief");
		SKSEMenuFramework::AddSectionItem("Witnesses", WitnessesPage);
		SKSEMenuFramework::AddSectionItem("Settings", SettingsPage);
		SKSEMenuFramework::AddSectionItem("Prices", PricesPage);
		SKSEMenuFramework::AddSectionItem("Crime ledger", LedgerPage);
		spdlog::info("Pages added to SKSE Menu Framework");
	}
}
