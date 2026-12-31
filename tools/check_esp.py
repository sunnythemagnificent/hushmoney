#!/usr/bin/env python3
"""Checks Sneakthief.esp against the code without the game: ids the DLL looks up exist and are the right kind of record,
every link between our own records leads somewhere, and the start-up (SEQ) file names our start-up quests.

Usage: python3 tools/check_esp.py
"""
import os, re, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from esmread import ESM, subs

esm = ESM(os.path.join(ROOT, "Sneakthief.esp"))
records, problems = {}, []
for kind, tag, off, size, flags, formid, path in esm.walk():
    if kind == "R" and tag != "TES4":
        if formid in records:
            problems.append(f"two records share {formid:08X}")
        records[formid] = (tag, subs(esm.payload(off)))

# links: subrecords that are one FormID, per record type
LINKS = {"INFO": ("PNAM", "TCLT"), "DIAL": ("BNAM", "QNAM"), "DLBR": ("QNAM", "SNAM"), "ARMO": ("MODL",),
         "QUST": ("ALFR", "ALCO", "QSTI"), "BOOK": (), "ARMA": ()}
for formid, (tag, fields) in records.items():
    for name, data in fields:
        refs = []
        if name in LINKS.get(tag, ()) and len(data) == 4:
            refs.append(struct.unpack("<I", data)[0])
        if name == "CTDA":
            refs += [struct.unpack_from("<I", data, at)[0] for at in (12, 4)]  # first parameter; a global to compare with
        for ref in refs:
            if ref >> 24 == 1 and ref not in records:
                problems.append(f"{tag} {formid:08X} {name} points at {ref:08X}, which isn't there")

# a book or paper with no Inventory Art crashes the game when it's read
for formid, (tag, fields) in records.items():
    if tag == "BOOK" and dict(fields).get("INAM") != struct.pack("<I", 0x00097788):
        problems.append(f"BOOK {formid:08X} has no Inventory Art (HighPolyNote)")

# what the DLL looks up
WANT = {"Quest": "QUST", "BountyQuests": "QUST", "CourierQuest": "QUST", "WitnessQuest": "QUST", "CulpritQuest": "QUST",
        "Price": "GLOB", "GuardBounty": "GLOB", "AskStage": "GLOB", "NameCount": "GLOB", "AskKind": "GLOB",
        "Interview": "GLOB", "TurnIn": "GLOB", "CanTell": "GLOB",
        "WitnessFaction": "FACT", "AskFaction": "FACT", "CourierFaction": "FACT", "CaptiveFaction": "FACT", "YieldFaction": "FACT", "BlackmailFaction": "FACT", "TrialFaction": "FACT", "PayrollFaction": "FACT",
    "CanStand": "GLOB", "TrialStage": "GLOB", "TrialNames": "GLOB", "CanHire": "GLOB", "CanHear": "GLOB", "Glow": "EFSH",
        "Sack": "MISC", "Scrap": "MISC", "Bundle": "MISC", "NoHead": "ARMO", "Poster": "ACTI", "Letter": "BOOK",
        "Notices": "BOOK", "Topic": "DIAL", "Info": "INFO"}
header = open(os.path.join(ROOT, "src", "EspIds.h")).read().split("// Skyrim.esm")[0]
checked = 0
for name, value in re.findall(r"RE::FormID k(\w+)(?:\[\])? = ([^;]+);", header):
    want = WANT.get(name) or ("DIAL" if name.startswith("Topic") else "INFO" if name.startswith("Info") else None)
    if not want:
        problems.append(f"k{name}: don't know what kind of record it should be")
        continue
    for local in re.findall(r"0x[0-9A-F]+", value):
        formid = 0x01000000 | int(local, 16)
        found = records.get(formid, ("nothing",))[0]
        checked += 1
        if found != want:
            problems.append(f"k{name} ({local}) should be {want}, found {found}")

used = set()
for path in os.listdir(os.path.join(ROOT, "src")):
    used |= set(re.findall(r"EspIds::k(\w+)", open(os.path.join(ROOT, "src", path), encoding="utf-8", errors="replace").read()))
declared = set(re.findall(r" k(\w+)(?:\[\])? = ", open(os.path.join(ROOT, "src", "EspIds.h")).read()))
problems += [f"the code uses EspIds::k{n}, which isn't declared" for n in sorted(used - declared)]

seq = open(os.path.join(ROOT, "SEQ", "Sneakthief.seq"), "rb").read()
starts = {f for f, (tag, fields) in records.items()
          if tag == "QUST" and any(n == "DNAM" and struct.unpack_from("<H", d)[0] & 1 for n, d in fields)}
if set(struct.unpack(f"<{len(seq) // 4}I", seq)) != starts:
    problems.append(f"SEQ file doesn't match the start-up quests {[f'{f:08X}' for f in starts]}")

for p in problems:
    print("FAIL", p)
print(f"{len(records)} records, {checked} ids the code looks up: {'OK' if not problems else f'{len(problems)} problem(s)'}")
sys.exit(1 if problems else 0)
