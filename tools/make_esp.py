#!/usr/bin/env python3
# Hush Money - pay off the witness before they tell the guards, in Skyrim Special Edition.
# Copyright (C) 2026 evodube. GPL-3.0 (LICENSE.txt).

"""Generates Sneakthief.esp (ESL-flagged, master Skyrim.esm only, no scripts: Sneakthief.dll does the work), its SEQ file
and src/EspIds.h.

Records:
  QUST  HM_Quest           start-game-enabled, holds the dialogue (priority 90: its topics at the top of the list)
  GLOB  HM_Price           the hush price of the witness you're looking at / talking to (the DLL sets it)
  FACT  HM_WitnessFaction  the DLL puts each witness in it while they're waiting to be paid (hidden)
  EFSH  HM_WitnessGlowFXS  the glow on a witness: the game's Detect Life shader (LifeDetected) in Turn Undead gold
  DIAL/INFO/DLBR
        HM_Pay     "Here's 50 gold. You didn't see anything."   (the DLL writes the price into the topic)
        HM_Broke   "I don't have 50 gold."                       (shown instead of Pay when you're short)
        HM_Refuse  "I'm not paying you anything."                (they go straight to the guards)
        HM_Bounty  "I'd like to pay my bounty. (92 gold)"        (any hold guard: pay and walk free, see Fines.cpp)
Every NPC line has a silent voice file for each of the game's people voice types (tools/make_voices.py), so its
subtitle stays up long enough to read.

Usage: python3 tools/make_esp.py <Skyrim Data folder with Skyrim.esm>
"""
import os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from esmread import ESM, subs

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLUGIN = "Sneakthief.esp"
QUEST_EDID = "HM_Quest"   # (<= 10 characters and topics <= 9: nothing is cut from the voice file names)
M = 0x01000000            # one master (Skyrim.esm): our records are 01xxxxxx in the file

# ---- Skyrim.esm
PLAYER_REF = 0x00000014
GOLD = 0x0000000F                 # Gold001
PLAYER_FACTION = 0x00000DB1
GUARD_FACTION = 0x00086EEE        # IsGuardFaction (every hold guard)
HIGH_POLY_NOTE = 0x00097788      # STAT HighPolyNote: what's held up to the screen when a paper is read
LIFE_DETECTED = 0x00000146        # EFSH LifeDetected (Detect Life's glow)
GOLD_GRADIENT = "Effects\\Gradients\\GradTurnMagic.dds"   # Turn Undead's golden palette

# ---- our FormIDs (stable: voice files are named after the INFO ids, so never renumber; add new ones at the end)
IDS = {"Quest": 0x800, "Price": 0x801, "Faction": 0x802, "Glow": 0x803, "GuardBounty": 0x804,
       "Interview": 0x805, "TurnIn": 0x806, "Sack": 0x807, "NoHead": 0x808, "NoHeadAA": 0x809, "NoHeadKhajiitAA": 0x80A,
       "NoHeadArgonianAA": 0x80B, "Scrap": 0x80C, "Bundle": 0x80D, "Poster": 0x80E,
       "CanTell": 0x84A, "Letter": 0x84B,
       "LetterAssault": 0x84C, "LetterGrave": 0x84D, "LetterMurder": 0x84E,
       "CourierFaction": 0x8BB, "CaptiveFaction": 0x8BC, "YieldFaction": 0x8BD, "BlackmailFaction": 0x8BE,
       "CanStand": 0x8BF, "TrialStage": 0x907, "TrialNames": 0x908, "CanHire": 0x909, "CanHear": 0x90A,
       "TrialFaction": 0x90B, "PayrollFaction": 0x90C, "AskFaction": 0x84F, "AskStage": 0x880, "NameCount": 0x881, "AskKind": 0x899}
TOPICS = [  # key, editor ID, kind, player's line (the DLL rewrites Pay's and Broke's with the price)
    ("greet", "HM_Stop", "hello", None),   # what a guard says as their questioning opens
    ("pay", "HM_Pay", "top", "Here's the gold. You didn't see anything."),
    ("broke", "HM_Broke", "top", "I don't have that much on me."),
    ("refuse", "HM_Refuse", "top", "I'm not paying you anything."),
    ("bounty", "HM_Bounty", "top", "I'd like to pay my bounty."),   # any hold guard, when you have one with their hold
    ("charm", "HM_Charm", "top", "Come on. There's no need to bring the guards into this. (Persuade)"),
    ("threat", "HM_Threat", "top", "Say one word and you'll regret it. (Intimidate)"),
    ("news", "HM_News", "top", "Any news of crimes around here?"),
    ("bounts", "HM_Bounts", "top", "Any bounties going?"),
    ("turnin", "HM_TurnIn", "top", "I've brought in your bounty."),
    ("ask", "HM_Ask", "top", "Did you see anything strange lately?"),
    ("tell", "HM_Tell", "top", "I saw who did it. Search them."),
    ("ledger", "HM_Ledger", "top", "What do you have on me?"),
    ("qdeny", "HM_Qdeny", "top", 'I had nothing to do with it.'),
    ("qblame", "HM_Qblame", "top", "It wasn't me. I saw who did it."),
    ("qbribe", "HM_Qbribe", "top", 'Perhaps some gold clears this up.'),
    ("qconfess", "HM_Qconfess", "top", 'All right. It was me.'),
    ("qwalk", "HM_Qwalk", "top", "I've nothing to say to you."),
    ("qnever", "HM_Qnever", "top", 'Never mind.'),
    ("qserve", "HM_Qserve", "top", "I'll serve my time."),
    ("qwork", "HM_Qwork", "top", "Put me to work, then."),
    ("qnamea", "HM_Qnamea", "top", 'It was them.'),
    ("qnameb", "HM_Qnameb", "top", 'It was them.'),
    ("qnamec", "HM_Qnamec", "top", 'It was them.'),
    ("qnamed", "HM_Qnamed", "top", 'It was them.'),
    ("qnamee", "HM_Qnamee", "top", 'It was them.'),
    ("cbuy", "HM_Cbuy", "top", "I'll give you 1000 gold for that dispatch."),
    ("cthreat", "HM_Cthreat", "top", "Hand over the dispatch, or else. (Intimidate)"),
    ("qtie", "HM_Qtie", "top", "Hold still. I'm tying your hands."),   # someone who has thrown down their weapon
    ("qend", "HM_Qend", "top", "It ends here. (Kill them)"),
    ("bmpay", "HM_Bmpay", "top", "Here's more gold."),   # someone you paid once, back for more (the DLL writes the sum)
    ("bmno", "HM_Bmno", "top", "You've had all you're getting."),
    ("hire", "HM_Hire", "top", "I could use a friend in the watch. (500 gold a week)"),
    ("fix", "HM_Fix", "top", "Make a problem disappear. (750 gold)"),
    ("stand", "HM_Stand", "top", "I'll answer for the charges. (Stand trial)"),
    ("qhear", "HM_Qhear", "top", "I demand a hearing before the Jarl."),
    ("qtinnocent", "HM_Qtinnocent", "top", "I'm innocent."),
    ("qtpay", "HM_Qtpay", "top", "I'll pay a settlement."),   # the DLL writes the sum
    ("qtcall", "HM_Qtcall", "top", "I call a witness."),
    ("qtconfess", "HM_Qtconfess", "top", "I confess."),
    *[(f"qtname{c}", f"HM_Qtname{c}", "top", "I call them.") for c in "abcde"],   # the DLL writes the names
    ("qtnever", "HM_Qtnever", "top", "No one. Forget it."),
]
_COURT = ("hire", "fix", "stand", "qhear", "qtinnocent", "qtpay", "qtcall", "qtconfess",
          "qtnamea", "qtnameb", "qtnamec", "qtnamed", "qtnamee", "qtnever")
TOPIC_ID = {"pay": 0x811, "broke": 0x812, "refuse": 0x813, "bounty": 0x814,
            "charm": 0x815, "threat": 0x816, "news": 0x817, "bounts": 0x818, "turnin": 0x819, "ask": 0x81A, "tell": 0x81B,
            "ledger": 0x85B, "qserve": 0x85C, "qwork": 0x85D, "qdeny": 0x850, "qblame": 0x851, "qbribe": 0x852, "qconfess": 0x853, "qwalk": 0x854, "qnever": 0x855, "qnamea": 0x856, "qnameb": 0x857, "qnamec": 0x858, "qnamed": 0x859, "qnamee": 0x85A, "greet": 0x89A, "cbuy": 0x8F0, "cthreat": 0x8F1, "qtie": 0x8F7, "qend": 0x8F8, "bmpay": 0x900, "bmno": 0x901}  # (0x810: HM_Hello, dropped)
BRANCH_ID = {"pay": 0x821, "broke": 0x822, "refuse": 0x823, "bounty": 0x824,
             "charm": 0x825, "threat": 0x826, "news": 0x827, "bounts": 0x828, "turnin": 0x829, "ask": 0x82A, "tell": 0x82B,
             "ledger": 0x86B, "qserve": 0x86C, "qwork": 0x86D, "qdeny": 0x860, "qblame": 0x861, "qbribe": 0x862, "qconfess": 0x863, "qwalk": 0x864, "qnever": 0x865, "qnamea": 0x866, "qnameb": 0x867, "qnamec": 0x868, "qnamed": 0x869, "qnamee": 0x86A, "cbuy": 0x8F2, "cthreat": 0x8F3, "qtie": 0x8F9, "qend": 0x8FA, "bmpay": 0x902, "bmno": 0x903}
TOPIC_ID.update({k: 0x910 + i for i, k in enumerate(_COURT)})   # only ever add at the end of _COURT
BRANCH_ID.update({k: 0x930 + i for i, k in enumerate(_COURT)})

# INFOs: key, topic, flags, the NPC's line, emotion (type, value), seconds of silence for its voice file
#   emotion: 0 Neutral 1 Anger 2 Disgust 3 Fear 4 Sad 5 Happy 6 Surprise
RANDOM, RANDOM_END, GOODBYE = 0x0002, 0x0020, 0x0001
ACCUSATIONS = [  # Law::Kind's order
    "Stop right there. Goods have gone missing, and I think you know where.",
    "Stop right there. Someone's had their pocket picked, and I think it was you.",
    "Hold it. You were seen somewhere you had no right to be.",
    "Hold it. Someone's been attacked, and you fit the story.",
    "Stop right there. There's been a murder, and I think you had a hand in it.",
    "Hold it. Someone has been disturbing the dead. Was it you?",
]
INFOS = [
    *[(f"Stop{i + 1}", "greet", 0, line, (1, 50), 3.5) for i, line in enumerate(ACCUSATIONS)],
    ("CourierHello", "greet", 0, "Urgent business, friend. This dispatch has to reach the other holds.", (0, 50), 3.5),
    ("Arrest1", "greet", 0, "You're under arrest. So how will you pay for it?", (1, 40), 3.0),
    ("Yield1", "greet", 0, "Enough! Enough. I yield.", (3, 60), 2.6),
    ("Blackmail1", "greet", 0, "I've been thinking about what I saw. Keeping quiet costs more than that.", (5, 30), 3.6),
    ("Pay1", "pay", RANDOM | GOODBYE, "See what? I didn't see a thing.", (5, 30), 2.4),
    ("Pay2", "pay", RANDOM | RANDOM_END | GOODBYE, "Pleasure doing business. Our secret.", (5, 40), 2.6),
    ("Broke1", "broke", GOODBYE, "Then the guards will be glad to hear about it.", (1, 40), 3.0),
    ("Refuse1", "refuse", GOODBYE, "Suit yourself. I'm telling the guards.", (1, 50), 2.6),
    ("Bounty1", "bounty", GOODBYE, "Your debt's paid. Now stay out of trouble.", (0, 50), 2.6),
    ("Charm1", "charm", GOODBYE, "Hm. Let me think about that.", (0, 50), 2.4),
    ("Threat1", "threat", GOODBYE, "Is that so?", (3, 50), 2.0),
    ("News1", "news", GOODBYE, "Here's what's been posted.", (0, 50), 2.4),
    ("Bounts1", "bounts", GOODBYE, "Take a look.", (0, 50), 2.0),
    ("TurnIn1", "turnin", GOODBYE, "Good work. Here's what it's worth.", (5, 40), 2.6),
    ("Ask1", "ask", GOODBYE, "Let me think.", (0, 50), 2.0),
    ("Tell1", "tell", GOODBYE, "Did you now? Show me.", (0, 50), 2.2),
    ("Ledger1", "ledger", GOODBYE, "Let me check the ledger.", (0, 40), 2.0),
    ("Qdeny1", "qdeny", GOODBYE, "We'll see about that.", (1, 40), 2.0),
    ("Qblame1", "qblame", 0, 'Oh? Who, then?', (0, 40), 2.0),
    ("Qbribe1", "qbribe", GOODBYE, 'Hm. Is that so.', (0, 40), 2.0),
    ("Qconfess1", "qconfess", GOODBYE, "Then you'll answer for it.", (1, 40), 2.0),
    ("Qwalk1", "qwalk", GOODBYE, "Don't go far.", (1, 40), 2.0),
    ("Qnever1", "qnever", 0, 'Then answer me.', (0, 40), 2.0),
    ("Qserve1", "qserve", GOODBYE, "Then let's go.", (0, 40), 2.0),
    ("Qwork1", "qwork", GOODBYE, "There's plenty of it. Move.", (0, 40), 2.0),
    ("Qnamea1", "qnamea", GOODBYE, "We'll look into it.", (0, 40), 2.0),
    ("Qnameb1", "qnameb", GOODBYE, "We'll look into it.", (0, 40), 2.0),
    ("Qnamec1", "qnamec", GOODBYE, "We'll look into it.", (0, 40), 2.0),
    ("Qnamed1", "qnamed", GOODBYE, "We'll look into it.", (0, 40), 2.0),
    ("Qnamee1", "qnamee", GOODBYE, "We'll look into it.", (0, 40), 2.0),
    ("Cbuy1", "cbuy", GOODBYE, "That's a lot of coin. Let me think.", (0, 50), 2.6),
    ("Cthreat1", "cthreat", GOODBYE, "Are you threatening me?", (3, 50), 2.0),
    ("Qtie1", "qtie", GOODBYE, "All right. I'll walk.", (4, 50), 2.4),
    ("Qend1", "qend", GOODBYE, "No! Wait!", (3, 80), 1.6),
    ("Bmpay1", "bmpay", GOODBYE, "Pleasure. You won't hear from me again.", (5, 40), 2.6),
    ("Bmno1", "bmno", GOODBYE, "Then the guards will hear all of it.", (1, 50), 2.6),
    ("Hire1", "hire", GOODBYE, "A friend. I like the sound of that.", (5, 40), 2.4),
    ("Fix1", "fix", GOODBYE, "I'll see what goes missing.", (0, 40), 2.0),
    ("Stand1", "stand", 0, "Very well. Speak, and I will judge.", (0, 50), 2.6),
    ("Qhear1", "qhear", GOODBYE, "Then the Jarl can decide. Move.", (1, 30), 2.4),
    ("Qtinnocent1", "qtinnocent", GOODBYE, "I have heard enough.", (0, 50), 2.0),
    ("Qtpay1", "qtpay", GOODBYE, "Gold speaks too.", (0, 40), 2.0),
    ("Qtcall1", "qtcall", 0, "Then name them.", (0, 40), 1.6),
    ("Qtconfess1", "qtconfess", GOODBYE, "At least you are honest.", (0, 50), 2.0),
    ("Qtnamea1", "qtnamea", 0, "Let them speak.", (0, 40), 1.6),
    ("Qtnameb1", "qtnameb", 0, "Let them speak.", (0, 40), 1.6),
    ("Qtnamec1", "qtnamec", 0, "Let them speak.", (0, 40), 1.6),
    ("Qtnamed1", "qtnamed", 0, "Let them speak.", (0, 40), 1.6),
    ("Qtnamee1", "qtnamee", 0, "Let them speak.", (0, 40), 1.6),
    ("Qtnever1", "qtnever", 0, "Then speak for yourself.", (0, 40), 2.0),
]
INFO_ID = {"Pay1": 0x833, "Pay2": 0x834, "Broke1": 0x835, "Refuse1": 0x836, "Bounty1": 0x837,
           "Charm1": 0x838, "Threat1": 0x839, "News1": 0x83A, "Bounts1": 0x83B, "TurnIn1": 0x83C, "Ask1": 0x83D, "Tell1": 0x83E,
           "Ledger1": 0x87B, "Qserve1": 0x87C, "Qwork1": 0x87D, "Qdeny1": 0x870, "Qblame1": 0x871, "Qbribe1": 0x872, "Qconfess1": 0x873, "Qwalk1": 0x874, "Qnever1": 0x875, "Qnamea1": 0x876, "Qnameb1": 0x877, "Qnamec1": 0x878, "Qnamed1": 0x879, "Qnamee1": 0x87A,
           **{f"Stop{i + 1}": 0x89B + i for i in range(6)}, "Arrest1": 0x8A1,
           "CourierHello": 0x8F4, "Cbuy1": 0x8F5, "Cthreat1": 0x8F6,
           "Yield1": 0x8FB, "Qtie1": 0x8FC, "Qend1": 0x8FD,
           "Blackmail1": 0x904, "Bmpay1": 0x905, "Bmno1": 0x906}   # (0x830-0x832: the greetings, dropped)


INFO_ID.update({f"{k.capitalize()}1": 0x950 + i for i, k in enumerate(_COURT)})


def fid(local): return M | local


# ================================================================== record writing

def sub(tag, data): return tag.encode() + struct.pack("<H", len(data)) + data
def zstr(s): return s.encode("cp1252") + b"\0"
def u8(v): return struct.pack("<B", v)
def u16(v): return struct.pack("<H", v)
def u32(v): return struct.pack("<I", v)
def i32(v): return struct.pack("<i", v)
def f32(v): return struct.pack("<f", v)

COUNT = 0


def record(tag, formid, payload, flags=0):
    global COUNT
    COUNT += 1
    return tag.encode() + struct.pack("<IIIHHHH", len(payload), flags & ~0x40000, formid, 0, 0, 44, 0) + payload


def group(label, payload, gtype=0):
    global COUNT
    COUNT += 1
    lab = label.encode() if isinstance(label, str) else label
    return b"GRUP" + struct.pack("<I4siHHI", 24 + len(payload), lab, gtype, 0, 0, 0) + payload


# ---- conditions: func(p1) <op> value. op: 0 ==, 1 !=, 2 >, 3 >=, 4 <, 5 <=
GET_ITEM_COUNT, GET_IN_FACTION, GET_GLOBAL = 47, 71, 74
JARL_FACTION = 0x00050920
RUN_ON_SUBJECT, RUN_ON_REFERENCE = 0, 2
EQ, NE, GT, GE, LT, LE = 0, 1, 2, 3, 4, 5


def ctda(func, op, value, p1=0, run_on=RUN_ON_SUBJECT, ref=0, use_global=False):
    flags = 4 if use_global else 0
    v = u32(value) if use_global else f32(float(value))   # use_global: value is a GLOB's FormID
    return sub("CTDA", u8((op << 5) | flags) + b"\0\0\0" + v + u16(func) + u16(0) +
               u32(p1) + u32(0) + u32(run_on) + u32(ref) + i32(-1))


def witness():   # the speaker is a witness waiting to be paid
    return ctda(GET_IN_FACTION, EQ, 1, fid(IDS["Faction"]))


def gold(op):    # the player's gold <op> the price
    return ctda(GET_ITEM_COUNT, op, fid(IDS["Price"]), GOLD, run_on=RUN_ON_REFERENCE, ref=PLAYER_REF, use_global=True)


def guard():     # the speaker is a hold guard
    return ctda(GET_IN_FACTION, EQ, 1, GUARD_FACTION)


def bounty_gold():  # the player can pay their bounty with the guard's hold (the DLL keeps HM_GuardBounty sky-high without one)
    return ctda(GET_ITEM_COUNT, GE, fid(IDS["GuardBounty"]), GOLD, run_on=RUN_ON_REFERENCE, ref=PLAYER_REF, use_global=True)


def flag(name):   # a global the DLL sets to 1 while the topic applies
    return ctda(GET_GLOBAL, EQ, 1, fid(IDS[name]))


CONDITIONS = {"greet": b"", "charm": witness(), "threat": witness(), "ledger": guard(), "news": guard(), "bounts": guard(), "turnin": guard() + flag("TurnIn"),
              "ask": flag("Interview"), "tell": guard() + flag("CanTell"), "pay": witness() + gold(GE), "broke": witness() + gold(LT), "refuse": witness(), "bounty": guard() + bounty_gold()}


def asked(stage):   # a guard of ours is waiting for an answer
    return guard() + ctda(GET_IN_FACTION, EQ, 1, fid(IDS["AskFaction"])) + ctda(GET_GLOBAL, EQ, stage, fid(IDS["AskStage"]))


for _k in ("qdeny", "qblame", "qbribe", "qconfess", "qwalk"):
    CONDITIONS[_k] = asked(1)
CONDITIONS["qnever"] = asked(2)
CONDITIONS["qserve"] = asked(3)
CONDITIONS["qwork"] = asked(3)
for _i, _k in enumerate(("qnamea", "qnameb", "qnamec", "qnamed", "qnamee")):
    CONDITIONS[_k] = asked(2) + ctda(GET_GLOBAL, GE, _i + 1, fid(IDS["NameCount"]))
for _i in range(len(ACCUSATIONS)):
    CONDITIONS[f"Stop{_i + 1}"] = asked(1) + ctda(GET_GLOBAL, EQ, _i, fid(IDS["AskKind"]))
CONDITIONS["Arrest1"] = asked(3)
CONDITIONS["qhear"] = asked(3) + flag("CanHear")
CONDITIONS["hire"] = guard() + flag("CanHire")
CONDITIONS["fix"] = ctda(GET_IN_FACTION, EQ, 1, fid(IDS["PayrollFaction"]))
CONDITIONS["stand"] = ctda(GET_IN_FACTION, EQ, 1, JARL_FACTION) + flag("CanStand")


def heard(stage):   # the Jarl hearing you
    return ctda(GET_IN_FACTION, EQ, 1, fid(IDS["TrialFaction"])) + ctda(GET_GLOBAL, EQ, stage, fid(IDS["TrialStage"]))


for _k in ("qtinnocent", "qtpay", "qtcall", "qtconfess"):
    CONDITIONS[_k] = heard(1)
CONDITIONS["qtnever"] = heard(2)
for _i, _c in enumerate("abcde"):
    CONDITIONS[f"qtname{_c}"] = heard(2) + ctda(GET_GLOBAL, GE, _i + 1, fid(IDS["TrialNames"]))
for _k in ("Blackmail1", "bmpay", "bmno"):   # the speaker is back for more
    CONDITIONS[_k] = ctda(GET_IN_FACTION, EQ, 1, fid(IDS["BlackmailFaction"]))
for _k in ("Yield1", "qtie", "qend"):   # the speaker has given up and is waiting to hear what happens
    CONDITIONS[_k] = ctda(GET_IN_FACTION, EQ, 1, fid(IDS["YieldFaction"]))
for _k in ("CourierHello", "cbuy", "cthreat"):   # the speaker is the dispatch rider
    CONDITIONS[_k] = ctda(GET_IN_FACTION, EQ, 1, fid(IDS["CourierFaction"]))


# ================================================================== the records

def info(key, flags, line, emo, prev):
    p = sub("EDID", zstr("HM_" + key)) + sub("ENAM", u16(flags) + u16(0)) + sub("PNAM", u32(prev)) + sub("CNAM", u8(0))
    trdt = u32(emo[0]) + u32(emo[1]) + u32(0) + u8(1) + b"\0\0\0" + u32(0) + u8(1) + b"\0\0\0"
    p += sub("TRDT", trdt) + sub("NAM1", zstr(line)) + sub("NAM2", zstr("HM_" + key)) + sub("NAM3", zstr(""))
    topic = next(t for k, t, *_ in INFOS if k == key)
    p += CONDITIONS.get(key) or CONDITIONS[topic]
    return record("INFO", fid(INFO_ID[key]), p)


def dialogue():
    out = b""
    prio = 90.0
    ask_prio = 99.0   # a guard's question goes above everything else they offer
    for k, edid, kind, prompt in TOPICS:
        mine, prev = [], 0
        for key, topic, flags, line, emo, secs in INFOS:
            if topic == k:
                mine.append(info(key, flags, line, emo, prev))
                prev = fid(INFO_ID[key])
        p = sub("EDID", zstr(edid))
        if prompt:
            p += sub("FULL", zstr(prompt))
        p += sub("PNAM", f32(ask_prio if k.startswith("q") else prio))
        if kind == "top":
            p += sub("BNAM", u32(fid(BRANCH_ID[k])))
        p += sub("QNAM", u32(fid(IDS["Quest"])))
        if kind == "hello":
            p += sub("DATA", u8(0) + u8(7) + u16(73)) + sub("SNAM", b"HELO")   # Misc / Hello
        else:
            p += sub("DATA", u8(0) + u8(0) + u16(0)) + sub("SNAM", b"CUST")    # Topic / Custom
        p += sub("TIFC", u32(len(mine)))
        out += record("DIAL", fid(TOPIC_ID[k]), p) + group(u32(fid(TOPIC_ID[k])), b"".join(mine), 7)
        if kind == "top":
            prio -= 0.1   # (the menu lists higher priority first: Pay, Broke, Refuse)
            ask_prio -= 0.1
    return out


def branches():
    out = b""
    for k, edid, kind, prompt in TOPICS:
        if kind == "top":
            p = (sub("EDID", zstr(edid + "B")) + sub("QNAM", u32(fid(IDS["Quest"]))) + sub("TNAM", u32(0)) +
                 sub("DNAM", u32(0x1)) + sub("SNAM", u32(fid(TOPIC_ID[k]))))   # 0x1: top-level
            out += record("DLBR", fid(BRANCH_ID[k]), p)
    return out


def quest():
    # Start Game Enabled 0x1, Allow Repeated Stages 0x8, 0x10 (as the game's own dialogue quests); priority 90; Misc
    p = (sub("EDID", zstr(QUEST_EDID)) + sub("FULL", zstr("Sneakthief")) +
         sub("DNAM", u16(0x0019) + u8(90) + u8(0) + u32(0) + u32(6)) + sub("NEXT", b"") + sub("ANAM", u32(0)))
    return record("QUST", fid(IDS["Quest"]), p)


def ask_faction():   # hidden, like the witnesses': only a flag the dialogue checks
    p = sub("EDID", zstr("HM_AskingFaction")) + sub("DATA", u32(0x1)) + sub("CRVA", b"\0" * 20)
    return record("FACT", fid(IDS["AskFaction"]), p)


def courier_faction():   # hidden too: marks the dispatch rider
    p = sub("EDID", zstr("HM_CourierFaction")) + sub("DATA", u32(0x1)) + sub("CRVA", b"\0" * 20)
    return record("FACT", fid(IDS["CourierFaction"]), p)


def yield_factions():   # hidden. Captive: a friend of yours, so no fight starts again. Yield: the two lines apply
    captive = (sub("EDID", zstr("HM_CaptiveFaction")) + sub("XNAM", u32(PLAYER_FACTION) + i32(0) + u32(3)) +
               sub("DATA", u32(0x1)) + sub("CRVA", b"\0" * 20))
    yielded = sub("EDID", zstr("HM_YieldFaction")) + sub("DATA", u32(0x1)) + sub("CRVA", b"\0" * 20)
    mail = sub("EDID", zstr("HM_BlackmailFaction")) + sub("DATA", u32(0x1)) + sub("CRVA", b"\0" * 20)
    return (record("FACT", fid(IDS["CaptiveFaction"]), captive) + record("FACT", fid(IDS["YieldFaction"]), yielded) +
            record("FACT", fid(IDS["BlackmailFaction"]), mail) +
            b"".join(record("FACT", fid(IDS[k]), sub("EDID", zstr("HM_" + k)) + sub("DATA", u32(0x1)) + sub("CRVA", b"\0" * 20))
                     for k in ("TrialFaction", "PayrollFaction")))


def faction():
    # hidden from the player (0x1), tracks no crime, no relations: only a flag the dialogue checks
    p = sub("EDID", zstr("HM_WitnessFaction")) + sub("DATA", u32(0x1)) + sub("CRVA", b"\0" * 20)
    return record("FACT", fid(IDS["Faction"]), p)


def price_global():
    return record("GLOB", fid(IDS["Price"]), sub("EDID", zstr("HM_Price")) + sub("FNAM", b"s") + sub("FLTV", f32(0)))


def guard_bounty_global():   # the bounty the guard you're facing would take (1e9 when there's none: no topic)
    return record("GLOB", fid(IDS["GuardBounty"]), sub("EDID", zstr("HM_GuardBounty")) + sub("FNAM", b"f") + sub("FLTV", f32(1e9)))


def flag_global(key, edid):
    return record("GLOB", fid(IDS[key]), sub("EDID", zstr(edid)) + sub("FNAM", b"s") + sub("FLTV", f32(0)))


def sack():   # the proof of a kill (the DLL gives it the model of a sack already in the game)
    p = (sub("EDID", zstr("HM_ProofSack")) + sub("OBND", b"\0" * 12) + sub("FULL", zstr("Bounty Sack")) +
         sub("MODL", zstr("Clutter\\Common\\Sack.nif")) + sub("DATA", i32(0) + f32(3)))
    return record("MISC", fid(IDS["Sack"]), p)


def clue_item(key, edid, name, value):   # things to find (the DLL gives them a model already in the game)
    p = (sub("EDID", zstr(edid)) + sub("OBND", b"\0" * 12) + sub("FULL", zstr(name)) +
         sub("MODL", zstr("Clutter\\Common\\Sack.nif")) + sub("DATA", i32(value) + f32(0.1)))
    return record("MISC", fid(IDS[key]), p)


def poster():   # a wanted poster the DLL pins to a wall (model borrowed from a note already in the game)
    p = (sub("EDID", zstr("HM_WantedPoster")) + sub("OBND", b"\0" * 12) + sub("FULL", zstr("Wanted Poster")) +
         sub("MODL", zstr("Clutter\\Common\\Sack.nif")) + sub("PNAM", u32(0)) + sub("FNAM", u16(0)))
    return record("ACTI", fid(IDS["Poster"]), p)


# ---- bounties: three journal quests (one per bounty you can hold) and the notes the DLL posts on a Missives board.
# The DLL starts a quest and forces its aliases; nothing fills by itself and there are no scripts.
BOUNTY_SLOTS = 30   # three taken in each of the nine holds, and a few notices besides
BOUNTY_QUEST = 0x840   # 0x840-0x842
NOTICE = 0x843         # 0x843-0x848: per slot, alive then dead-or-alive


def bounty_id(slot):   # (the first three keep the FormIDs they had; the rest were added after the witness quest)
    if slot >= 6:
        return 0x8A3 + slot - 6   # 0x8A3-0x8BA
    return BOUNTY_QUEST + slot if slot < 3 else 0x890 + slot - 3


def notice_id(slot, dead):
    if slot >= 6:
        return 0x8C0 + (slot - 6) * 2 + (1 if dead else 0)   # 0x8C0-0x8EF
    return (NOTICE + slot * 2 if slot < 3 else 0x893 + (slot - 3) * 2) + (1 if dead else 0)


OPTIONAL, ALLOW_REUSE, ALLOW_DEAD, STORE_TEXT, USES_TEXT = 0x2, 0x8, 0x10, 0x100, 0x4000
PROTECTED = 0x400   # only the player can kill them


def bounty_quest(slot):
    p = (sub("EDID", zstr(f"HM_Bounty{slot + 1}")) + sub("FULL", zstr("Bounty")) +
         sub("DNAM", u16(0x0008) + u8(50) + u8(0xFF) + u32(0) + u32(8)) + sub("NEXT", b""))
    p += sub("INDX", u16(10) + u8(0) + u8(0)) + sub("QSDT", u8(0)) + sub("CNAM", zstr(
        "I took up a bounty. Any hold guard will pay when it's done."))
    p += sub("QOBJ", u16(10)) + sub("FNAM", u32(0)) + sub("NNAM", zstr("Bring in <Alias=Target>"))
    p += sub("QSTA", i32(0) + u32(0))   # the marker follows the target
    p += sub("QOBJ", u16(20)) + sub("FNAM", u32(0)) + sub("NNAM", zstr("Collect the reward from a hold guard"))
    p += sub("ANAM", u32(3))

    def ref_alias(index, name, flags):
        return (sub("ALST", u32(index)) + sub("ALID", zstr(name)) + sub("FNAM", u32(flags)) +
                sub("VTCK", u32(0)) + sub("ALED", b""))

    p += ref_alias(0, "Target", OPTIONAL | ALLOW_REUSE | ALLOW_DEAD | STORE_TEXT | PROTECTED)
    p += ref_alias(1, "Note", OPTIONAL | ALLOW_REUSE | STORE_TEXT | USES_TEXT)
    p += sub("ALLS", u32(2)) + sub("ALID", zstr("Place")) + sub("FNAM", u32(OPTIONAL | ALLOW_REUSE | STORE_TEXT)) + sub("ALED", b"")
    return record("QUST", fid(bounty_id(slot)), p)


COURIER_QUEST = 0x849


def courier_quest():   # the marker that leads to a murder's dispatch rider
    p = (sub("EDID", zstr("HM_Courier")) + sub("FULL", zstr("The Dispatch")) +
         sub("DNAM", u16(0x0008) + u8(60) + u8(0xFF) + u32(0) + u32(8)) + sub("NEXT", b""))
    p += sub("INDX", u16(10) + u8(0) + u8(0)) + sub("QSDT", u8(0)) + sub("CNAM", zstr(
        "A courier is about to ride out with word of a killing. If the dispatch never leaves, the other holds won't hear of it."))
    p += sub("QOBJ", u16(10)) + sub("FNAM", u32(0)) + sub("NNAM", zstr("Stop the courier"))
    p += sub("QSTA", i32(0) + u32(0))
    p += sub("ANAM", u32(1))
    p += (sub("ALST", u32(0)) + sub("ALID", zstr("Target")) + sub("FNAM", u32(OPTIONAL | ALLOW_REUSE | ALLOW_DEAD | STORE_TEXT)) +
          sub("VTCK", u32(0)) + sub("ALED", b""))
    return record("QUST", fid(COURIER_QUEST), p)


WITNESS_QUEST = 0x882
WITNESS_SLOTS = 6


def witness_quest():   # a marker over everyone who saw you and hasn't told yet
    p = (sub("EDID", zstr("HM_Witness")) + sub("FULL", zstr("Loose Ends")) +
         sub("DNAM", u16(0x0008) + u8(60) + u8(0xFF) + u32(0) + u32(8)) + sub("NEXT", b""))
    p += sub("INDX", u16(10) + u8(0) + u8(0)) + sub("QSDT", u8(0)) + sub("CNAM", zstr(
        "Someone saw what I did. They're marked until they're paid off, silenced, or have told a guard."))
    for i in range(WITNESS_SLOTS):
        p += sub("QOBJ", u16(10 + i)) + sub("FNAM", u32(0)) + sub("NNAM", zstr("Witness"))
        p += sub("QSTA", i32(i) + u32(0))
    p += sub("ANAM", u32(WITNESS_SLOTS))
    for i in range(WITNESS_SLOTS):
        p += (sub("ALST", u32(i)) + sub("ALID", zstr(f"Witness{i + 1}")) +
              sub("FNAM", u32(OPTIONAL | ALLOW_REUSE | ALLOW_DEAD | STORE_TEXT)) + sub("VTCK", u32(0)) + sub("ALED", b""))
    return record("QUST", fid(WITNESS_QUEST), p)


LETTERS = [   # carried by the blades someone you jailed has hired: one for each kind of lie
    ("Letter", "I sat in a cell for another's thieving, and I know who slipped it on me. Rough them up.\n\n"
               "Half now. The rest when they've been made sorry."),
    ("LetterAssault", "They laid a beating at my door that I never gave. I want them given one they won't forget.\n\n"
                      "Take as many friends as you need."),
    ("LetterGrave", "They named me a robber of the dead. My own kin spit when I pass. Put them in the ground they "
                    "say I dug up.\n\nThe coin is good."),
    ("LetterMurder", "They put a killing on me. A killing! I would have hanged for their work. I have sold all I own "
                     "to pay you.\n\nDo not come back to say they lived."),
]


def letters():
    out = b""
    for key, words in LETTERS:
        text = f"<font face='$HandwrittenFont'>\nYou know the face. {words}</font>"
        p = (sub("EDID", zstr("HM_" + key)) + sub("OBND", b"\0" * 12) + sub("FULL", zstr("A Letter")) +
             sub("MODL", zstr("Clutter\\Common\\Sack.nif")) + sub("DESC", zstr(text)) +
             sub("DATA", u8(0) + u8(255) + u16(0) + i32(-1) + u32(0) + f32(0)) + sub("INAM", u32(HIGH_POLY_NOTE)) + sub("CNAM", zstr("")))
        out += record("BOOK", fid(IDS[key]), p)
    return out


CULPRIT_QUEST = 0x8A2


def culprit_quest():   # you're accused of something you didn't do: ask around, then hunt them down
    p = (sub("EDID", zstr("HM_Culprit")) + sub("FULL", zstr("Clear My Name")) +
         sub("DNAM", u16(0x0008) + u8(60) + u8(0xFF) + u32(0) + u32(8)) + sub("NEXT", b""))
    p += sub("INDX", u16(10) + u8(0) + u8(0)) + sub("QSDT", u8(0)) + sub("CNAM", zstr(
        "I'm being blamed for something I didn't do. People may have seen who did: I should ask around, and find them. "
        "Bringing them down, or taking back what they stole, clears my name."))
    p += sub("QOBJ", u16(10)) + sub("FNAM", u32(0)) + sub("NNAM", zstr("Ask people who did it"))
    p += sub("QOBJ", u16(20)) + sub("FNAM", u32(0)) + sub("NNAM", zstr("Ask where the stranger went"))
    p += sub("QOBJ", u16(30)) + sub("FNAM", u32(0)) + sub("NNAM", zstr("Hunt down the stranger"))
    p += sub("QSTA", i32(0) + u32(0))   # only once you know where
    p += sub("ANAM", u32(1))
    p += (sub("ALST", u32(0)) + sub("ALID", zstr("Target")) + sub("FNAM", u32(OPTIONAL | ALLOW_REUSE | ALLOW_DEAD | STORE_TEXT | PROTECTED)) +
          sub("VTCK", u32(0)) + sub("ALED", b""))
    return record("QUST", fid(CULPRIT_QUEST), p)


def notice(slot, dead):
    terms = ("Dead or alive. Bring them, or their head, to any hold guard." if dead else
             "Wanted alive, to stand trial. Bring them to any hold guard.\nHalf pay if they die.")
    text = ("<font face='$HandwrittenFont'>\nBOUNTY\n\n<Alias=Target>\nlast seen at <Alias=Place>\n\n" + terms +
            "\n\nTake this notice to accept.</font>")
    p = (sub("EDID", zstr(f"HM_Notice{slot + 1}{'Dead' if dead else 'Alive'}")) + sub("OBND", b"\0" * 12) +
         sub("FULL", zstr("Bounty Notice")) + sub("MODL", zstr("Clutter\\Common\\Sack.nif")) + sub("DESC", zstr(text)) +
         sub("DATA", u8(0) + u8(255) + u16(0) + i32(-1) + u32(0) + f32(0)) + sub("INAM", u32(HIGH_POLY_NOTE)) + sub("CNAM", zstr("")))
    return record("BOOK", fid(notice_id(slot, dead)), p)


# the neck stump left when the head goes in the sack: the game's own decapitation meshes, worn over head and hair
HEADS = "Actors\\Character\\Character Assets\\"
NOHEAD_SLOTS = (1 << 0) | (1 << 20)   # 30 head, 50 decapitated head
HUMAN_RACES = [0x19, 0x131F0, 0x13741, 0x13742, 0x13743, 0x13744, 0x13747, 0x13748, 0x13749, 0x67CD8, 0x88794, 0x8883C,
               0x8883D, 0x88840, 0x88844, 0x88846, 0x88884, 0xA82B9, 0xA82BA]
ADDONS = [("NoHeadAA", 0x13746, HUMAN_RACES + [0x13746], "DecapitatedHeadGoreHumanoidMale_1.nif", "DecapitatedHeadGoreHumanoidFemale_1.nif"),
          ("NoHeadKhajiitAA", 0x13745, [0x13745, 0x88845], "DecapitatedHeadMaleKhajiit_1.nif", "DecapitatedHeadFemaleKhajiit_1.nif"),
          ("NoHeadArgonianAA", 0x13740, [0x13740, 0x8883A], "DecapitatedHeadMaleArgonian_1.nif", "DecapitatedHeadFemaleArgonian_1.nif")]


def headless():
    addons = b""
    for key, race, races, male, female in ADDONS:
        p = (sub("EDID", zstr("HM_" + key)) + sub("BOD2", u32(NOHEAD_SLOTS) + u32(2)) + sub("RNAM", u32(race)) +
             sub("DNAM", bytes.fromhex("0a0a020200004c170000803f")) + sub("MOD2", zstr(HEADS + male)) +
             sub("MOD3", zstr(HEADS + female)))
        p += b"".join(sub("MODL", u32(r)) for r in races)
        addons += record("ARMA", fid(IDS[key]), p)
    p = (sub("EDID", zstr("HM_NoHead")) + sub("OBND", b"\0" * 12) + sub("BOD2", u32(NOHEAD_SLOTS) + u32(2)) +
         sub("RNAM", u32(0x19)) + sub("DESC", zstr("")))
    p += b"".join(sub("MODL", u32(fid(IDS[a[0]]))) for a in ADDONS)
    p += sub("DATA", i32(0) + f32(0)) + sub("DNAM", u32(0))
    return record("ARMO", fid(IDS["NoHead"]), p, flags=0x4), addons   # 0x4: not playable


def glow(vanilla):
    """The game's LifeDetected (Detect Life) shader, with Turn Undead's gold palette."""
    t, fl, d = vanilla
    out = b""
    for tag, v in subs(d):
        if tag == "EDID":
            out += sub("EDID", zstr("HM_WitnessGlowFXS"))
        elif tag == "NAM9":
            out += sub("NAM9", zstr(GOLD_GRADIENT))
        else:
            out += sub(tag, v)
    return record("EFSH", fid(IDS["Glow"]), out, fl)


def load_vanilla(data):
    # without the game's files, the shader is taken back from the plugin built from them before
    if data is None:
        esm, wanted = ESM(os.path.join(ROOT, PLUGIN)), fid(IDS["Glow"])
    else:
        esm, wanted = ESM(os.path.join(data, "Skyrim.esm")), LIFE_DETECTED
    for k, t, off, size, fl, f, p in esm.walk():
        if k == "R" and f == wanted:
            return (t, fl, esm.payload(off))
    sys.exit("LifeDetected (EFSH 00000146) not found in Skyrim.esm")


def build(life_detected):
    global COUNT
    COUNT = 0
    armor, addons = headless()
    globs = price_global() + guard_bounty_global() + flag_global("Interview", "HM_Interview") + flag_global("TurnIn", "HM_CanTurnIn") + flag_global("CanTell", "HM_CanTell") + flag_global("AskStage", "HM_AskStage") + flag_global("NameCount", "HM_NameCount") + flag_global("AskKind", "HM_AskKind")
    globs += b"".join(flag_global(k, "HM_" + k) for k in ("CanStand", "TrialStage", "TrialNames", "CanHire", "CanHear"))
    body = (group("GLOB", globs) + group("FACT", faction() + ask_faction() + yield_factions() + courier_faction()) + group("EFSH", glow(life_detected)) + group("MISC", sack() + clue_item("Scrap", "HM_Scrap", "Torn Scrap", 0) +
                                                                          clue_item("Bundle", "HM_Bundle", "Bundle of Stolen Goods", 75)) +
            group("ACTI", poster()) +
            group("BOOK", b"".join(notice(i, d) for i in range(BOUNTY_SLOTS) for d in (False, True)) + letters()) +
            group("ARMA", addons) + group("ARMO", armor) +
            group("DIAL", dialogue()) + group("QUST", quest() + b"".join(bounty_quest(i) for i in range(BOUNTY_SLOTS)) + courier_quest() + witness_quest() + culprit_quest()) + group("DLBR", branches()))
    top_id = max([*IDS.values(), *TOPIC_ID.values(), *BRANCH_ID.values(), *INFO_ID.values(), notice_id(BOUNTY_SLOTS - 1, True), COURIER_QUEST, WITNESS_QUEST, CULPRIT_QUEST])
    hedr = struct.pack("<fiI", 1.70, COUNT, top_id + 1)
    tes4 = (sub("HEDR", hedr) + sub("CNAM", zstr("evodube")) +
            sub("SNAM", zstr("Sneakthief: crime and law, built on Hush Money by evodube")) +
            sub("MAST", zstr("Skyrim.esm")) + sub("DATA", b"\0" * 8))
    return record("TES4", 0, tes4, flags=0x200) + body   # 0x200 = ESL (light plugin)


def voice_lines():
    """(voice file name without folder, seconds) for every NPC line: <quest>_<topic>_<INFO id>_1.wav"""
    edid = {k: e for k, e, *_ in TOPICS}
    return [(f"{QUEST_EDID}_{edid[topic]}_{INFO_ID[key]:08X}_1.wav", secs) for key, topic, _, _, _, secs in INFOS]


def write_ids():
    lines = [
        "// Hush Money - pay off the witness before they tell the guards, in Skyrim Special Edition.",
        "// Copyright (C) 2026 evodube. GPL-3.0 (LICENSE.txt).",
        "#pragma once",
        "// Generated by tools/make_esp.py - keep in sync with Sneakthief.esp.",
        "",
        "namespace EspIds",
        "{",
        f'\tinline constexpr const char* kPlugin = "{PLUGIN}";',
        f"\tinline constexpr RE::FormID kQuest = 0x{IDS['Quest']:X};",
        f"\tinline constexpr RE::FormID kPrice = 0x{IDS['Price']:X};",
        f"\tinline constexpr RE::FormID kWitnessFaction = 0x{IDS['Faction']:X};",
        f"\tinline constexpr RE::FormID kGlow = 0x{IDS['Glow']:X};",
        f"\tinline constexpr RE::FormID kGuardBounty = 0x{IDS['GuardBounty']:X};",
    ]
    for k in ("Interview", "TurnIn", "Sack", "NoHead", "Scrap", "Bundle", "Poster", "CourierFaction", "CaptiveFaction", "YieldFaction", "BlackmailFaction", "CanStand", "TrialStage", "TrialNames", "CanHire", "CanHear", "TrialFaction", "PayrollFaction", "CanTell", "Letter", "AskFaction", "AskStage", "NameCount", "AskKind"):
        lines.append(f"\tinline constexpr RE::FormID k{k} = 0x{IDS[k]:X};")
    for k, edid, *_ in TOPICS:
        lines.append(f"\tinline constexpr RE::FormID kTopic{k.capitalize()} = 0x{TOPIC_ID[k]:X};")
    for k, *_ in INFOS:
        lines.append(f"\tinline constexpr RE::FormID kInfo{k} = 0x{INFO_ID[k]:X};")
    quests = ", ".join(f"0x{bounty_id(i):X}" for i in range(BOUNTY_SLOTS))
    notes = ", ".join(f"0x{notice_id(i, d):X}" for i in range(BOUNTY_SLOTS) for d in (False, True))
    lines.append(f"\tinline constexpr RE::FormID kBountyQuests[] = {{ {quests} }};")
    lines.append(f"\tinline constexpr RE::FormID kNotices[] = {{ {notes} }};  // per slot: alive, dead or alive")
    lines.append(f"\tinline constexpr RE::FormID kCourierQuest = 0x{COURIER_QUEST:X};")
    lines.append(f"\tinline constexpr RE::FormID kWitnessQuest = 0x{WITNESS_QUEST:X};")
    lines.append(f"\tinline constexpr RE::FormID kCulpritQuest = 0x{CULPRIT_QUEST:X};")
    lines.append(f"\tinline constexpr int kBountySlots = {BOUNTY_SLOTS};")
    lines += ["", "\t// Skyrim.esm", f"\tinline constexpr RE::FormID kGold = 0x{GOLD:06X};  // Gold001", f"\tinline constexpr RE::FormID kGuardFaction = 0x{GUARD_FACTION:06X};  // IsGuardFaction", "}", ""]
    open(os.path.join(ROOT, "src", "EspIds.h"), "w", newline="\n").write("\n".join(lines))


def main():
    esp = build(load_vanilla(sys.argv[1] if len(sys.argv) > 1 else None))
    open(os.path.join(ROOT, PLUGIN), "wb").write(esp)
    # start-game-enabled quests with dialogue need a SEQ file
    os.makedirs(os.path.join(ROOT, "SEQ"), exist_ok=True)
    open(os.path.join(ROOT, "SEQ", PLUGIN[:-4] + ".seq"), "wb").write(u32(fid(IDS["Quest"])))
    # the voice lines tools/make_voices.py writes silent files for
    with open(os.path.join(ROOT, "tools", "voice_lines.txt"), "w", newline="\n") as f:
        for name, secs in voice_lines():
            f.write(f"{name} {secs}\n")
    write_ids()
    print(f"wrote {PLUGIN} ({len(esp)} bytes, {COUNT} records and groups), its SEQ file, src/EspIds.h and "
          f"tools/voice_lines.txt")


if __name__ == "__main__":
    main()
