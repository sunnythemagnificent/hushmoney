// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
#include "Names.h"

#include "Util.h"

namespace Names
{
	namespace
	{
		constexpr RE::FormID kArgonian = 0x13740, kBreton = 0x13741, kDarkElf = 0x13742, kHighElf = 0x13743, kImperial = 0x13744,
							 kKhajiit = 0x13745, kNord = 0x13746, kOrc = 0x13747, kRedguard = 0x13748, kWoodElf = 0x13749;

		struct First
		{
			const char* name;
			RE::FormID  race;
			bool        female;
		};
		constexpr First kFirst[] = {
			{ "Skarn", kNord, false }, { "Hakon", kNord, false }, { "Gorm", kNord, false }, { "Torvald", kNord, false },
			{ "Bjarni", kNord, false }, { "Ulric", kNord, false }, { "Rolf", kNord, false }, { "Sten", kNord, false },
			{ "Brenna", kNord, true }, { "Ulfa", kNord, true }, { "Ysra", kNord, true }, { "Sigrid", kNord, true },
			{ "Frida", kNord, true }, { "Runa", kNord, true }, { "Hilde", kNord, true },
			{ "Caius", kImperial, false }, { "Lucan", kImperial, false }, { "Varro", kImperial, false }, { "Decimus", kImperial, false },
			{ "Mirela", kImperial, true }, { "Livia", kImperial, true }, { "Sabine", kImperial, true },
			{ "Tyrus", kBreton, false }, { "Emeric", kBreton, false }, { "Perrin", kBreton, false }, { "Elyn", kBreton, true },
			{ "Corinne", kBreton, true }, { "Maelis", kBreton, true },
			{ "Kazim", kRedguard, false }, { "Rashad", kRedguard, false }, { "Tariq", kRedguard, false }, { "Nadira", kRedguard, true },
			{ "Saadi", kRedguard, true },
			{ "Dravyn", kDarkElf, false }, { "Vedran", kDarkElf, false }, { "Ilmeni", kDarkElf, true }, { "Nilsa", kDarkElf, true },
			{ "Velas", kDarkElf, false },
			{ "Faldir", kWoodElf, false }, { "Gaelin", kWoodElf, false }, { "Nimriel", kWoodElf, true },
			{ "Ancarion", kHighElf, false }, { "Calindil", kHighElf, false }, { "Elanwe", kHighElf, true },
			{ "Ja-Rel", kArgonian, false }, { "Deek-Tul", kArgonian, false }, { "Teeba-Ra", kArgonian, true }, { "Haj-Kal", kArgonian, false },
			{ "Keeza", kArgonian, true },
			{ "Dro'vash", kKhajiit, false }, { "J'zargo-Ra", kKhajiit, false }, { "Ra'kheran", kKhajiit, false },
			{ "Shazra", kKhajiit, true }, { "Ahjiri", kKhajiit, true },
			{ "Mogak", kOrc, false }, { "Ghorbash", kOrc, false }, { "Urzog", kOrc, false }, { "Shagra", kOrc, true },
			{ "Bolga", kOrc, true },
		};

		const char* const kThiefKnown[] = { "Quick-Fingered", "Light-Footed", "Magpie", "Purse-Cutter", "Sticky-Handed", "Shadow",
			"Lockbreaker", "Fox", "Silver-Tongued", "Pocket-Rat", "Night Owl", "Sly", "Gold-Hungry", "Cat-Footed", "Whisper",
			"Coin-Clipper", "Weasel", "Nimble", "Rook", "Unseen" };
		const char* const kBrawlerKnown[] = { "Bonebreaker", "Brute", "Skull-Cracker", "Hot-Headed", "Iron-Fisted", "Bully", "Ox",
			"Tooth-Taker", "Short-Tempered", "Mauler", "Jawbreaker", "Bear", "Thumper", "Rowdy", "Wild" };
		const char* const kKillerKnown[] = { "Bloodthirsty", "Butcher", "Throat-Cutter", "Merciless", "Gravemaker", "Red-Handed",
			"Wolf", "Cruel", "Headsman", "Widowmaker", "Reaper", "Black-Hearted", "Ripper", "Silent Blade", "Grim" };

		template <std::size_t N>
		const char* One(const char* const (&a_list)[N])
		{
			return a_list[Util::Roll(0, static_cast<int>(N) - 1)];
		}
	}

	std::string Make(int a_sort)
	{
		const char* first = kFirst[Util::Roll(0, static_cast<int>(std::size(kFirst)) - 1)].name;
		const char* known = a_sort == kThief ? One(kThiefKnown) : a_sort == kBrawler ? One(kBrawlerKnown) :
		                    a_sort == kKiller || a_sort == kSerial ? One(kKillerKnown) : "Stranger";
		return fmt::format("{} the {}", first, known);
	}

	Who Of(const std::string& a_name)
	{
		const auto first = a_name.substr(0, a_name.find(' '));
		for (const auto& f : kFirst) {
			if (first == f.name) {
				return { f.race, f.female };
			}
		}
		return {};
	}
}
