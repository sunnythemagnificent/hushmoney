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
		kMurder
	};
	enum class Stage : std::uint32_t
	{
		kReported,  // a witness told the guards; they're looking
		kSuspect,   // they think it was you
		kWanted,    // the bounty is on
		kClosed
	};

	// what a witness can describe
	struct Looks
	{
		RE::FormID    body = 0;  // armour or clothes worn
		RE::FormID    head = 0;  // hood, helmet or mask
		std::uint32_t faceHidden = 0;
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
	};

	struct Framed  // someone you blamed, sitting in jail
	{
		RE::FormID    actor = 0;
		RE::FormID    home = 0;  // a marker where they stood
		float         until = 0.0f;
		std::uint32_t knows = 0;  // they know it was you
	};

	struct Contract  // a bounty you took
	{
		RE::FormID    target = 0;
		RE::FormID    hold = 0;
		std::uint32_t alive = 0;  // wanted alive (a kill pays half)
		std::int32_t  reward = 0;
		std::uint32_t done = 0;  // 0 open, 1 taken alive, 2 proof of a kill in hand
		std::string   title;
	};

	struct Body  // a killing nobody saw
	{
		RE::FormID actor = 0;
		RE::FormID hold = 0;
		float      x = 0.0f, y = 0.0f, z = 0.0f;
		float      found = 0.0f;  // the day it may be found
		std::string place;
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
	};

	State& Get();
}
