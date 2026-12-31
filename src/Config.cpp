// Hush Money - pay off the witness before they tell the guards, in Skyrim Special Edition.
// Copyright (C) 2026 evodube. GPL-3.0 (LICENSE.txt).
#include "Config.h"
#include "Rates.h"

namespace Config
{
	namespace
	{
		Settings    g_s;
		std::mutex  g_mtx;
		const char* kPath = "Data\\SKSE\\Plugins\\Sneakthief.ini";

		int  ReadInt(const char* a_sec, const char* a_key, int a_def) { return ::GetPrivateProfileIntA(a_sec, a_key, a_def, kPath); }
		bool ReadBool(const char* a_sec, const char* a_key, bool a_def) { return ReadInt(a_sec, a_key, a_def ? 1 : 0) != 0; }
		void Write(const char* a_sec, const char* a_key, const std::string& a_val) { ::WritePrivateProfileStringA(a_sec, a_key, a_val.c_str(), kPath); }
		void WriteBool(const char* a_sec, const char* a_key, bool a_val) { Write(a_sec, a_key, a_val ? "1" : "0"); }
	}

	void Load()
	{
		std::lock_guard lk(g_mtx);
		const Settings  d;
		g_s.windowSeconds = std::clamp(ReadInt("Hush", "WindowSeconds", d.windowSeconds), 5, 60);
		g_s.pricePercent = std::clamp(ReadInt("Hush", "PricePercent", d.pricePercent), 0, 1000);
		g_s.minimumPrice = std::clamp(ReadInt("Hush", "MinimumPrice", d.minimumPrice), 0, 10000);
		g_s.steal = ReadBool("Crimes", "Steal", d.steal);
		g_s.pickpocket = ReadBool("Crimes", "Pickpocket", d.pickpocket);
		g_s.trespass = ReadBool("Crimes", "Trespass", d.trespass);
		g_s.noJailOnPayFine = ReadBool("Fines", "NoJailOnPayFine", d.noJailOnPayFine);
		g_s.glow = ReadBool("Witnesses", "Glow", d.glow);
		g_s.msgSeen = ReadBool("Messages", "Seen", d.msgSeen);
		g_s.msgWarning = ReadBool("Messages", "Warning", d.msgWarning);
		g_s.msgPaid = ReadBool("Messages", "Paid", d.msgPaid);
		g_s.msgReported = ReadBool("Messages", "Reported", d.msgReported);
		g_s.travel = ReadBool("Law", "Travel", d.travel);
		g_s.investigations = ReadBool("Law", "Investigations", d.investigations);
		g_s.questioning = ReadBool("Law", "Questioning", d.questioning);
		g_s.holdBias = ReadBool("Law", "HoldBias", d.holdBias);
		g_s.punishments = ReadBool("Law", "Punishments", d.punishments);
		g_s.wrongful = ReadBool("Law", "Wrongful", d.wrongful);
		g_s.hunters = ReadBool("Law", "Hunters", d.hunters);
		g_s.announcements = ReadBool("Law", "Announcements", d.announcements);
		g_s.bounties = ReadBool("Law", "Bounties", d.bounties);
		g_s.innkeeperWork = ReadBool("Law", "InnkeeperWork", d.innkeeperWork);
		g_s.talos = ReadBool("Law", "Talos", d.talos);
		char names[1024]{};
		::GetPrivateProfileStringA("Law", "GuardNames", d.guardNames.c_str(), names, sizeof(names), kPath);
		g_s.guardNames = names;
		g_s.townSeconds = std::clamp(ReadInt("Law", "TownSeconds", d.townSeconds), 20, 600);
		g_s.coldPetty = std::clamp(ReadInt("Law", "ColdPetty", d.coldPetty), 1, 60);
		g_s.coldSerious = std::clamp(ReadInt("Law", "ColdSerious", d.coldSerious), 1, 90);
		g_s.coldMurder = std::clamp(ReadInt("Law", "ColdMurder", d.coldMurder), 1, 180);
		g_s.assaultCooldown = std::clamp(ReadInt("Law", "AssaultCooldown", d.assaultCooldown), 1, 60);
		g_s.murderCooldown = std::clamp(ReadInt("Law", "MurderCooldown", d.murderCooldown), 1, 60);
		g_s.victimStatus = ReadBool("Prices", "VictimStatus", d.victimStatus);
		g_s.repeatMurder = ReadBool("Prices", "RepeatMurder", d.repeatMurder);
		g_s.fade = ReadBool("Prices", "Fade", d.fade);
		g_s.fadeMax = std::clamp(ReadInt("Prices", "FadeMax", d.fadeMax), 0, 5000);
		g_s.fadePerDay = std::clamp(ReadInt("Prices", "FadePerDay", d.fadePerDay), 1, 1000);
		g_s.escapeGold = std::clamp(ReadInt("Prices", "EscapeGold", d.escapeGold), 0, 10000);
		for (int h = 0; h < Rates::kHolds; ++h) {
			for (int c = 0; c < Rates::kCrimes; ++c) {
				const auto key = fmt::format("{}_{}", Rates::kHoldNames[h], Rates::kCrimeKeys[c]);
				g_s.prices[h][c] = std::clamp(ReadInt("Prices", key.c_str(), -1), -1, 60000);
			}
		}
		spdlog::info("Settings: {} s to pay, price {}% of the bounty (at least {} gold); steal {}, pickpocket {}, trespass {}; glow {}; no jail on paying a fine {}",
			g_s.windowSeconds, g_s.pricePercent, g_s.minimumPrice, g_s.steal, g_s.pickpocket, g_s.trespass, g_s.glow, g_s.noJailOnPayFine);
	}

	void Save()
	{
		std::lock_guard lk(g_mtx);
		Write("Hush", "WindowSeconds", std::to_string(g_s.windowSeconds));
		Write("Hush", "PricePercent", std::to_string(g_s.pricePercent));
		Write("Hush", "MinimumPrice", std::to_string(g_s.minimumPrice));
		WriteBool("Crimes", "Steal", g_s.steal);
		WriteBool("Crimes", "Pickpocket", g_s.pickpocket);
		WriteBool("Crimes", "Trespass", g_s.trespass);
		WriteBool("Fines", "NoJailOnPayFine", g_s.noJailOnPayFine);
		WriteBool("Witnesses", "Glow", g_s.glow);
		WriteBool("Messages", "Seen", g_s.msgSeen);
		WriteBool("Messages", "Warning", g_s.msgWarning);
		WriteBool("Messages", "Paid", g_s.msgPaid);
		WriteBool("Messages", "Reported", g_s.msgReported);
		WriteBool("Law", "Travel", g_s.travel);
		WriteBool("Law", "Investigations", g_s.investigations);
		WriteBool("Law", "Questioning", g_s.questioning);
		WriteBool("Law", "HoldBias", g_s.holdBias);
		WriteBool("Law", "Punishments", g_s.punishments);
		WriteBool("Law", "Wrongful", g_s.wrongful);
		WriteBool("Law", "Hunters", g_s.hunters);
		WriteBool("Law", "Announcements", g_s.announcements);
		WriteBool("Law", "Bounties", g_s.bounties);
		WriteBool("Law", "InnkeeperWork", g_s.innkeeperWork);
		WriteBool("Law", "Talos", g_s.talos);
		Write("Law", "TownSeconds", std::to_string(g_s.townSeconds));
		Write("Law", "ColdPetty", std::to_string(g_s.coldPetty));
		Write("Law", "ColdSerious", std::to_string(g_s.coldSerious));
		Write("Law", "ColdMurder", std::to_string(g_s.coldMurder));
		Write("Law", "AssaultCooldown", std::to_string(g_s.assaultCooldown));
		Write("Law", "MurderCooldown", std::to_string(g_s.murderCooldown));
		WriteBool("Prices", "VictimStatus", g_s.victimStatus);
		WriteBool("Prices", "RepeatMurder", g_s.repeatMurder);
		WriteBool("Prices", "Fade", g_s.fade);
		Write("Prices", "FadeMax", std::to_string(g_s.fadeMax));
		Write("Prices", "FadePerDay", std::to_string(g_s.fadePerDay));
		Write("Prices", "EscapeGold", std::to_string(g_s.escapeGold));
		for (int h = 0; h < Rates::kHolds; ++h) {
			for (int c = 0; c < Rates::kCrimes; ++c) {
				const auto key = fmt::format("{}_{}", Rates::kHoldNames[h], Rates::kCrimeKeys[c]);
				Write("Prices", key.c_str(), std::to_string(g_s.prices[h][c]));
			}
		}
	}

	const Settings& Get() { return g_s; }
	Settings&       Edit() { return g_s; }
}
