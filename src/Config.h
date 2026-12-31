// Hush Money - pay off the witness before they tell the guards, in Skyrim Special Edition.
// Copyright (C) 2026 evodube. GPL-3.0 (LICENSE.txt).
//
// Settings: Data\SKSE\Plugins\Sneakthief.ini, changed live from the SKSE Menu Framework page and saved as they change.
#pragma once

namespace Config
{
	struct Settings
	{
		// [Hush]
		int  windowSeconds = 15;  // how long a witness waits before telling the guards (talking to them stops the clock)
		int  pricePercent = 200;  // the hush price: this % of the bounty they'd report...
		int  minimumPrice = 25;   // ...and never less than this
		// [Crimes] the crimes a witness can be paid to forget
		bool steal = true;
		bool pickpocket = true;
		bool trespass = true;
		// [Fines]
		bool noJailOnPayFine = true;  // paying a guard: pay, lose the stolen goods, and go free where you stand
		// [Witnesses]
		bool glow = true;  // a gold glow on everyone waiting to be paid
		// [Messages]
		bool msgSeen = true;      // "Ysolda saw you steal! Pay her off within 15 seconds before she tells the guards."
		bool msgWarning = true;   // "Ysolda is about to tell the guards!" (5 seconds left)
		bool msgPaid = true;      // "Ysolda takes the 50 gold. She saw nothing."
		bool msgReported = true;  // "Ysolda told the guards. Bounty: 25 gold."
		// [Law]
		bool travel = true;          // witnesses walk to a guard (off: they report after the countdown)
		int  townSeconds = 90;       // with no guard about, how long they take to reach one
		bool investigations = true;  // a report opens a case instead of putting the bounty on
		bool questioning = true;
		bool holdBias = true;
		bool punishments = true;
		bool wrongful = true;
		bool hunters = true;
		bool announcements = true;
		bool bounties = true;
		bool innkeeperWork = true;  // asking an innkeeper about work or rumours also offers bounties
		bool talos = true;          // the Thalmor arrest you for worshipping Talos
		std::string guardNames = "Blackthorn Guard";  // other mods' guards, by name, commas between
		int  coldPetty = 3;
		int  coldSerious = 5;
		int  coldMurder = 15;
		// [Prices]
		bool victimStatus = true;  // hurting a Jarl, a guard or the well-off costs more; beggars and the poor less
		bool repeatMurder = true;  // each killing after the first in a hold costs more
		bool fade = true;          // small bounties wear away
		int  fadeMax = 200;
		int  fadePerDay = 20;
		int  assaultCooldown = 4;  // [Law] days between assault bounties on offer
		int  murderCooldown = 7;   // ...and between murder bounties
		int  escapeGold = 500;     // added for breaking out of jail
		int  prices[9][7];         // your own price per hold and crime (-1: the game's)

		Settings() { std::fill_n(&prices[0][0], 9 * 7, -1); }
	};

	void            Load();
	void            Save();
	const Settings& Get();
	Settings&       Edit();  // (then Save)
}
