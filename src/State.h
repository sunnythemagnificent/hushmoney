// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// Everything the law remembers, saved in the co-save. Used on the game's main thread only.
#pragma once

namespace Law
{
	enum class Kind : std::uint32_t
	{
		kSteal,
		kPickpocket,
		kTrespass,
		kAssault,
		kMurder,
		kGrave  // disturbing the dead (Falkreath)
	};
	enum class Stage : std::uint32_t
	{
		kReported,  // a witness told the guards; they're looking
		kSuspect,   // they think it was you
		kWanted,    // the bounty is on
		kClosed,
		kCold,           // a murder gone cold: new evidence reopens it
		kInvestigating   // guards are asking around the scene
	};

	// what a witness can describe
	struct Looks
	{
		RE::FormID    body = 0;  // armour or clothes worn
		RE::FormID    head = 0;  // hood, helmet or mask
		std::uint32_t faceHidden = 0;
		RE::FormID    race = 0;  // only magic changes these
		std::uint32_t female = 0;
		RE::FormID    weapon = 0;  // drawn weapon or readied spell
	};

	struct Case
	{
		std::uint32_t id = 0;
		RE::FormID    hold = 0;  // the crime faction
		Kind          kind = Kind::kSteal;
		Stage         stage = Stage::kReported;
		float         day = 0.0f;  // when it was reported
		float         suspicion = 0.0f;
		float         nextQuestion = 0.0f;
		std::int32_t  bounty = 0;  // held back until you're wanted
		Looks         looks;
		RE::FormID    owner = 0;  // who the taken things belong to
		float         x = 0.0f, y = 0.0f, z = 0.0f;
		RE::FormID    cell = 0;
		std::string   place;
		std::uint32_t innocent = 0;  // you didn't do it: there is a real culprit to find
		std::uint32_t clues = 0;     // how much you've found out about the culprit
		RE::FormID    culprit = 0;
		std::uint32_t spread = 0;      // word has reached other holds
		float         verdict = 0.0f;  // when the guards finish looking into who you blamed
		RE::FormID    accused = 0;
		RE::FormID    marker = 0;      // at the scene
		RE::FormID    taken[3] = {};   // the victim's things
		float         lastLook = 0.0f;  // a cold case: when it was last checked against you
		RE::FormID    courier = 0;      // a murder's dispatch rider
		std::uint32_t courierState = 0;
		float         courierDue = 0.0f;
		std::uint32_t courierLeg = 0;  // the next stop on their road
		std::uint32_t victims = 1;     // killings in one spree are one case
		std::uint32_t serial = 0;      // killed on two earlier occasions in this hold
	};

	struct Framed  // someone you blamed, sitting in jail
	{
		RE::FormID    actor = 0;
		RE::FormID    home = 0;  // a marker where they stood
		float         until = 0.0f;
		std::uint32_t knows = 0;  // they know it was you
		Kind          kind = Kind::kSteal;  // what you put on them
	};

	struct Contract  // a bounty you took
	{
		RE::FormID    target = 0;
		RE::FormID    hold = 0;
		std::uint32_t alive = 0;  // wanted alive (a kill pays half)
		std::int32_t  reward = 0;
		std::uint32_t done = 0;  // 0 open, 1 taken alive, 2 proof in hand, 3 sack on the body, 4 posted, not taken
		std::string   title;
		std::uint32_t slot = 0;     // its journal quest, 1-3 (0: none)
		RE::FormID    note = 0;     // the paper on the board
		RE::FormID    board = 0;
		RE::FormID    place = 0;    // where they were last seen
		float         posted = 0.0f;
		std::uint32_t shown = 0;    // the objective last put in the journal
		std::vector<RE::FormID> gang;  // who is with them
	};

	struct Body  // a killing nobody saw
	{
		RE::FormID actor = 0;
		RE::FormID hold = 0;
		float      x = 0.0f, y = 0.0f, z = 0.0f;
		float      found = 0.0f;  // the day it may be found
		std::string place;
		RE::FormID carried[3] = {};  // what they had on them worth knowing again
	};

	struct Poster
	{
		RE::FormID ref = 0, hold = 0, cell = 0;
	};

	struct Theft  // taken with nobody looking: the owner may miss it later
	{
		RE::FormID  owner = 0, hold = 0;
		std::int32_t value = 0;
		float       due = 0.0f, x = 0.0f, y = 0.0f, z = 0.0f;
		RE::FormID  cell = 0;
		std::string place;
	};

	struct Pending  // an attack or killing seen by townsfolk, not yet told to a guard
	{
		RE::FormID   hold = 0;
		Kind         kind = Kind::kAssault;
		std::int32_t gold = 0;
		float        left = 0.0f;  // real seconds
		Looks        looks;
		RE::FormID   witnesses[4] = {};
		std::uint32_t known = 0;  // a witness knows you by name
	};

	struct Plant  // something from a case, slipped into someone's pocket
	{
		RE::FormID    actor = 0;
		std::uint32_t caseId = 0;
		RE::FormID    item = 0;
	};

	struct Grudge  // someone you got jailed, saving up
	{
		RE::FormID actor = 0;
		RE::FormID hold = 0;
		float      due = 0.0f;
		Kind       kind = Kind::kSteal;
	};

	struct Blackmail  // a paid witness who'll be back
	{
		RE::FormID    actor = 0;
		RE::FormID    hold = 0;
		std::int32_t  gold = 0;
		Kind          kind = Kind::kSteal;
		float         due = 0.0f;
		std::uint32_t asked = 0;
	};

	struct State
	{
		std::vector<Case>     cases;
		std::vector<Framed>   framed;
		std::vector<Contract> contracts;
		std::vector<Body>     bodies;
		std::uint32_t         nextId = 1;
		float                 nextHunter = 0.0f;
		float                 nextAccusation = 0.0f;
		std::uint32_t         laboring = 0;
		std::int32_t          guildFee = 0;  // owed to the Guild in gold, taken on release
		std::vector<Poster>   posters;
		std::vector<Theft>    thefts;
		std::vector<Pending>  pending;
		std::vector<std::pair<RE::FormID, std::uint32_t>> convictions;  // per hold
		RE::FormID            hold = 0;     // the hold you were last in
		RE::FormID            scrap = 0;    // a clue lying about
		RE::FormID            oddCell = 0;  // where someone saw you acting oddly, and when
		float                 oddDay = -10.0f;
		float                 nextNotice = 0.0f;
		RE::FormID            heimskrSpot = 0;  // where he preaches
		std::vector<Plant>    plants;
		std::vector<Grudge>   grudges;
		std::vector<Blackmail> blackmail;
		RE::FormID            payroll = 0;  // a guard you pay, their hold, and until which day
		RE::FormID            payrollHold = 0;
		float                 payrollUntil = 0.0f;
		std::uint32_t         payrollTold = 0;  // the last case they warned you about
		std::vector<std::pair<RE::FormID, std::uint32_t>> murders;  // per hold
		std::vector<std::pair<RE::FormID, std::uint32_t>> sprees;  // separate occasions of murder, per hold
		float                 faded = 0.0f;  // the day small bounties last wore down
		std::vector<std::string> thieves;    // wanted thieves you can take on
		std::string           violentName;   // someone worse, now and then
		std::uint32_t         violent = 0;   // 0 none, 1 assault, 2 murder
		float                 violentUntil = 0.0f, violentRoll = 0.0f, nextAssault = 0.0f, nextMurder = 0.0f;
	};

	State& Get();
}
