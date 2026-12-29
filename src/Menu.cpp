// Hush Money - pay off the witness before they tell the guards, in Skyrim Special Edition.
// Copyright (C) 2026 evodube. GPL-3.0 (LICENSE.txt).
//
// SKSE Menu Framework: "Hush Money" with two pages.
//   Witnesses - everyone waiting to be paid right now: the crime, their price, the bounty they'd report, seconds left
//   Settings  - the time to pay, the price, the crimes covered, the glow, the messages; saved to HushMoney.ini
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
				Hint("When someone sees you steal, pick a pocket or trespass, they glow gold and wait a few seconds before "
					 "telling the guards. Talk to them in time and pay them off.");
				return;
			}
			if (UI::BeginTable("witnesses", 5, UI::ImGuiTableFlags_RowBg | UI::ImGuiTableFlags_Borders | UI::ImGuiTableFlags_SizingStretchProp)) {
				UI::TableSetupColumn("Witness");
				UI::TableSetupColumn("Saw you");
				UI::TableSetupColumn("Price");
				UI::TableSetupColumn("Bounty");
				UI::TableSetupColumn("Tells the guards");
				UI::TableHeadersRow();
				for (const auto& w : st.witnesses) {
					UI::TableNextRow();
					UI::TableNextColumn();
					UI::Text("%s", w.name.c_str());
					UI::TableNextColumn();
					UI::Text("%s", w.crime.c_str());
					UI::TableNextColumn();
					UI::Text("%d gold", w.price);
					UI::TableNextColumn();
					UI::Text("%d gold", w.bounty);
					UI::TableNextColumn();
					if (w.talking) {
						UI::Text("talking to you");
					} else {
						UI::Text("in %.0f s", std::ceil(w.secondsLeft));
					}
				}
				UI::EndTable();
			}
			Hint("Several witnesses to one crime: pay any one of them and they all keep quiet. Talking to any of them stops all "
				 "their clocks; otherwise the first to run out tells the guards.");
		}

		void __stdcall PricesPage()
		{
			auto&      v = Config::Edit();
			static int hold = 0;
			bool       c = false;

			UI::SliderInt("Hold", &hold, 0, Rates::kHolds - 1, Rates::kHoldNames[hold]);
			hold = std::clamp(hold, 0, Rates::kHolds - 1);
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
			Hint("Jarls cost four times as much, guards and the well-dressed twice, beggars and the poor half.");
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

			UI::SeparatorText("Hush money");
			c |= UI::SliderInt("Seconds to pay", &v.windowSeconds, 5, 60);
			Hint("How long a witness waits before telling the guards. Talking to them stops the clock; walking away "
				 "without paying starts it again.");
			c |= UI::SliderInt("Price: % of the bounty", &v.pricePercent, 0, 1000);
			c |= UI::SliderInt("Price: at least (gold)", &v.minimumPrice, 0, 1000);
			Hint("200% asks twice the bounty they'd report.");

			UI::SeparatorText("Crimes they can be paid to forget");
			c |= UI::Checkbox("Stealing", &v.steal);
			c |= UI::Checkbox("Pickpocketing", &v.pickpocket);
			c |= UI::Checkbox("Trespassing", &v.trespass);
			Hint("Bystanders and pickpocket marks can be paid. Seen by the owner of what you stole or by a guard, switched off, or violent "
				 "(assault, murder): reported at once, as in the game.");

			UI::SeparatorText("Paying a fine");
			c |= UI::Checkbox("Pay and walk free (no jail)", &v.noJailOnPayFine);
			Hint("A guard who catches you with a bounty talks to you first. Paying (in that conversation, or by asking any "
				 "guard) takes the gold and your stolen goods, then lets you go where you stand instead of moving you to the "
				 "jail. Choosing jail (or not being able to pay) still sends you there.");

			UI::SeparatorText("Witnesses");
			c |= UI::Checkbox("Gold glow on everyone who saw you", &v.glow);

			UI::SeparatorText("Messages");
			c |= UI::Checkbox("\"Ysolda saw you steal! Pay her off within 15 seconds...\"", &v.msgSeen);
			c |= UI::Checkbox("\"Ysolda is about to tell the guards!\"", &v.msgWarning);
			c |= UI::Checkbox("\"Ysolda takes the 50 gold. She saw nothing.\"", &v.msgPaid);
			c |= UI::Checkbox("\"Ysolda told the guards. Bounty: 25 gold.\"", &v.msgReported);

			UI::SeparatorText("Crime and law (switch one off to track down a problem)");
			c |= UI::Checkbox("Witnesses walk to a guard", &v.travel);
			c |= UI::Checkbox("Investigations (no instant bounty)", &v.investigations);
			c |= UI::Checkbox("Guards question you", &v.questioning);
			c |= UI::Checkbox("Hold, race, war and Thane differences", &v.holdBias);
			c |= UI::Checkbox("Sentence choices (labour, Guild rescue)", &v.punishments);
			c |= UI::Checkbox("Wrongful accusations", &v.wrongful);
			c |= UI::Checkbox("Bounty hunters", &v.hunters);
			c |= UI::Checkbox("Crime notices", &v.announcements);
			c |= UI::Checkbox("Bounties on criminals", &v.bounties);
			c |= UI::Checkbox("Innkeepers offer bounties when asked about work", &v.innkeeperWork);
			c |= UI::SliderInt("Days between assault bounties", &v.assaultCooldown, 1, 30);
			c |= UI::SliderInt("Days between murder bounties", &v.murderCooldown, 1, 30);
			c |= UI::Checkbox("Arrest for Talos worship", &v.talos);
			c |= UI::SliderInt("Seconds to reach town", &v.townSeconds, 20, 600);
			c |= UI::SliderInt("Cold case, petty (days)", &v.coldPetty, 1, 60);
			c |= UI::SliderInt("Cold case, serious (days)", &v.coldSerious, 1, 90);
			c |= UI::SliderInt("Cold case, murder (days)", &v.coldMurder, 1, 180);

			if (c) {
				Config::Save();
			}
			UI::Spacing();
			Hint("Saved to HushMoney.ini as you change them.");
		}
	}

	void Register()
	{
		if (!SKSEMenuFramework::IsInstalled()) {
			spdlog::info("SKSE Menu Framework not installed: settings are in HushMoney.ini");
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
