#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Add missing ammunition rules to the FBI HRT Ballistics penetration.ini.

Why: the mod regularly meets ammunition from the base game and other Workshop
mods.  The handwritten map only covers what was known when the file was
generated.  This helper scans every <Ammo> template, finds the ammunition that
has no exact rule yet, classifies it and writes the missing lines.

Classification order:
  1. the ammunition name (most reliable: 556, 762x39, 12GA, 338LM, JHP, AP...)
  2. the owning firearm's <Params caliberInfoText="..."> value
  3. the firearm category (pistol / smg / rifle / sniper / shotgun / launcher)
  4. the armour penetration value for AP variants

Obscure, fictional and civilian calibers are folded into a handful of
"generic *" groups; lasers, tasers and other high-tech devices use "energy".
40 mm and larger launchers use "launcher" (no bullet penetration).

Usage:
    python tools/classify_ammo.py --dry-run
    python tools/classify_ammo.py --apply
    python tools/classify_ammo.py --config <penetration.ini> --apply

The tool is idempotent: running it twice adds nothing the second time.
"""

import argparse
import collections
import datetime
import glob
import html
import os
import re
import shutil
import sys
import tempfile

# ---------------------------------------------------------------------------
# Caliber groups that may need to be added.  Values are (wall, wood, metal,
# fence, thickmetal, armorsteel, human, limit, break_shots, wall_break), each
# list at most four stages.  "family" selects the AP/JHP family variant.
# ---------------------------------------------------------------------------
NEW_GROUPS = {
    # name: family, wall, wood, metal, fence, thickmetal, armorsteel, human, limit, break_shots, wall_break
    "9x21": ("pistol", (0, 0, 0, 0), (40, 5, 0, 0), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (18, 3, 0), 2, 40, 0),
    ".44MAG": ("pistol", (0, 0, 0, 0), (53, 12, 0, 0), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (25, 9, 0), 2, 30, 0),
    ".32ACP": ("pistol", (0, 0, 0, 0), (25, 5, 0, 0), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (6, 0, 0), 2, 50, 0),
    "7.92x33": ("intermediate", (10, 0, 0, 0), (85, 45, 15, 5), (60, 25, 25, 25), (1, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (50, 22, 6), 4, 16, 0),
    "23x75": ("shotgun", (0, 0, 0, 0), (40, 8, 0, 0), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (28, 10, 0), 3, 40, 0),
    "23x75Bird": ("shotgun", (0, 0, 0, 0), (25, 5, 0, 0), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (18, 0, 0), 2, 80, 0),
    "23x75Buck": ("shotgun", (0, 0, 0, 0), (50, 12, 0, 0), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (28, 10, 0), 3, 36, 0),
    "23x75Slug": ("shotgun", (12, 0, 0, 0), (85, 40, 12, 5), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (38, 17, 4), 4, 3, 0),
    "8.6BLK": ("intermediate", (10, 0, 0, 0), (85, 45, 15, 5), (60, 25, 25, 25), (2, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (75, 50, 30), 4, 14, 0),
    "6.5CM": ("fullpower", (25, 5, 0, 0), (90, 60, 25, 10), (65, 25, 25, 25), (25, 5, 0, 0), (20, 5, 0, 0), (0, 0, 0, 0), (85, 60, 40), 4, 12, 6),
    "6.5Grendel": ("rifle", (15, 0, 0, 0), (85, 45, 15, 5), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (80, 55, 35), 4, 16, 0),
    ".300WM": ("fullpower", (30, 5, 0, 0), (90, 60, 25, 10), (70, 25, 25, 25), (30, 5, 0, 0), (20, 5, 0, 0), (0, 0, 0, 0), (85, 60, 40), 3, 10, 6),
    ".300PRC": ("fullpower", (35, 8, 0, 0), (95, 65, 30, 10), (75, 25, 25, 25), (35, 8, 0, 0), (20, 5, 0, 0), (0, 0, 0, 0), (88, 65, 42), 3, 9, 5),
    ".338LM": ("antimateriel", (55, 15, 0, 0), (100, 90, 60, 30), (95, 30, 25, 25), (55, 15, 0, 0), (20, 5, 0, 0), (0, 0, 0, 0), (80, 55, 30), 3, 8, 3),
    ".338NM": ("antimateriel", (55, 15, 0, 0), (100, 90, 60, 30), (95, 30, 25, 25), (55, 15, 0, 0), (20, 5, 0, 0), (0, 0, 0, 0), (80, 55, 30), 3, 8, 3),
    ".338 AP": ("antimateriel", (70, 25, 5, 0), (100, 90, 60, 30), (95, 50, 25, 25), (70, 25, 5, 0), (20, 5, 0, 0), (0, 0, 0, 0), (85, 60, 35), 4, 6, 2),
    ".408CT": ("antimateriel", (70, 25, 5, 0), (100, 95, 80, 50), (95, 60, 25, 25), (70, 25, 5, 0), (20, 5, 0, 0), (0, 0, 0, 0), (92, 75, 50), 3, 6, 2),
    ".375CT": ("antimateriel", (65, 20, 0, 0), (100, 95, 80, 50), (95, 60, 25, 25), (65, 20, 0, 0), (20, 5, 0, 0), (0, 0, 0, 0), (90, 70, 45), 3, 6, 2),
    ".416Barrett": ("antimateriel", (80, 35, 10, 0), (100, 95, 80, 50), (95, 65, 25, 25), (80, 35, 10, 0), (20, 5, 0, 0), (0, 0, 0, 0), (92, 75, 50), 3, 5, 2),
    "12.7x108": ("antimateriel", (90, 45, 10, 0), (100, 95, 80, 50), (95, 60, 25, 25), (90, 45, 10, 0), (20, 5, 0, 0), (0, 0, 0, 0), (95, 80, 55), 3, 4, 2),
    "14.5x114": ("antimateriel", (100, 60, 25, 0), (100, 95, 80, 50), (95, 70, 35, 25), (100, 60, 25, 0), (20, 5, 0, 0), (0, 0, 0, 0), (95, 80, 55), 3, 4, 2),
    "20mm": ("antimateriel", (100, 70, 40, 10), (100, 95, 80, 50), (95, 75, 40, 25), (100, 70, 40, 10), (20, 5, 0, 0), (0, 0, 0, 0), (95, 80, 55), 3, 3, 2),
    "5.8x42": ("rifle", (10, 0, 0, 0), (85, 45, 15, 5), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (80, 55, 35), 4, 16, 0),
    "7.92x57": ("fullpower", (25, 5, 0, 0), (90, 60, 25, 10), (65, 25, 25, 25), (25, 5, 0, 0), (20, 5, 0, 0), (0, 0, 0, 0), (85, 60, 40), 4, 12, 6),
    "6.8SPC": ("intermediate", (15, 0, 0, 0), (85, 45, 15, 5), (60, 25, 25, 25), (2, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (80, 55, 35), 4, 16, 0),
    "6x35KAC": ("pdw", (5, 0, 0, 0), (70, 25, 5, 0), (65, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (60, 40, 20), 3, 28, 0),
    "4.73x33": ("pdw", (5, 0, 0, 0), (70, 25, 5, 0), (65, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (60, 40, 20), 3, 28, 0),
    "5.8x21": ("pdw", (5, 0, 0, 0), (65, 20, 5, 0), (65, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (55, 35, 15), 3, 30, 0),
    "6.5x25CBJ": ("pdw", (5, 0, 0, 0), (70, 25, 5, 0), (65, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (60, 40, 20), 3, 28, 0),
    ".50Beowulf": ("rifle", (15, 0, 0, 0), (85, 45, 15, 5), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (80, 55, 35), 3, 14, 0),
    "12.7x55": ("antimateriel", (20, 5, 0, 0), (90, 60, 25, 10), (65, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (85, 60, 40), 3, 12, 0),
    "12GAFlechette": ("shotgun", (0, 0, 0, 0), (35, 8, 0, 0), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (30, 12, 0), 3, 60, 0),
    "generic pistol": ("pistol", (0, 0, 0, 0), (40, 5, 0, 0), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (50, 30, 15), 2, 40, 0),
    "large pistol JHP": ("pistol", (0, 0, 0, 0), (100, 80, 50, 20), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (5, 0, 0), 2, 6, 0),
    "large pistol AP": ("pistol", (40, 10, 0, 0), (95, 65, 35, 12), (80, 25, 25, 25), (0, 0, 0, 0), (10, 0, 0, 0), (0, 0, 0, 0), (45, 18, 5), 3, 16, 0),
    "generic pdw": ("pdw", (5, 0, 0, 0), (70, 25, 5, 0), (65, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (60, 40, 20), 3, 28, 0),
    "generic rifle": ("rifle", (10, 0, 0, 0), (85, 45, 15, 5), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (80, 55, 35), 4, 16, 0),
    "generic intermediate": ("intermediate", (10, 0, 0, 0), (85, 45, 15, 5), (60, 25, 25, 25), (2, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (80, 55, 35), 4, 16, 0),
    "generic fullpower": ("fullpower", (25, 5, 0, 0), (90, 60, 25, 10), (65, 25, 25, 25), (25, 5, 0, 0), (20, 5, 0, 0), (0, 0, 0, 0), (85, 60, 40), 4, 12, 6),
    "generic antimateriel": ("antimateriel", (80, 35, 10, 0), (100, 95, 80, 50), (95, 60, 25, 25), (80, 35, 10, 0), (20, 5, 0, 0), (0, 0, 0, 0), (95, 80, 55), 3, 6, 2),
    "generic shotgun": ("shotgun", (0, 0, 0, 0), (30, 5, 0, 0), (60, 25, 25, 25), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (30, 15, 5), 2, 80, 0),
    "energy": ("energy", (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (0,), 1, 0, 0),
    "launcher": ("launcher", (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (0,), 1, 0, 0),
}

WALL_BREAK_REALISTIC = {
    '.50BMG': 4,
    '12.7x108': 4,
    '.338': 12,
    '.338LM': 12,
    '.338NM': 12,
    '.338 AP': 12,
    'antimateriel AP': 12,
    'antimateriel JHP': 12,
    '6.8x51': 24,
    '7.62x51': 24,
    '7.62x54R': 24,
    '.303BRIT': 24,
    '.300WM': 24,
    '7.62x63': 24,
    '6.5CM': 24,
    '7.92x57': 24,
    'generic fullpower': 24,
    'fullpower AP': 24,
    'fullpower JHP': 24,
    '.300PRC': 24,
    '6.8SPC': 60,
    '6mmARC': 60,
    '6.5Grendel': 60,
    '.50Beowulf': 60,
    '12.7x55': 60,
    '8.6BLK': 60,
    '7.62x39': 100,
    '9x39': 100,
    '.300BLK': 100,
    '7.92x33': 100,
    'intermediate AP': 100,
    'intermediate JHP': 100,
    'generic intermediate': 100,
    '5.56x45': 120,
    '5.45x39': 120,
    '5.8x42': 120,
    'generic rifle': 120,
    'rifle AP': 120,
    'rifle JHP': 120,
}
for _name, _wall_break in WALL_BREAK_REALISTIC.items():
    if _name in NEW_GROUPS:
        NEW_GROUPS[_name] = NEW_GROUPS[_name][:-1] + (_wall_break,)

# Existing base group -> family.  Used for AP/JHP variants and generic fallbacks.
FAMILY = {
    "unknown": None,
    ".22LR": "pistol", "9x18": "pistol", "9x19": "pistol", "7.62x25": "pistol",
    ".380ACP": "pistol", ".40SW": "pistol", ".45ACP": "pistol", "10AUTO": "pistol",
    ".357": "pistol", ".50AE": "pistol",
    "4.6x30": "pdw", "5.7x28": "pdw",
    "5.45x39": "rifle", "5.56x45": "rifle", "6mmARC": "rifle",
    "7.62x39": "intermediate", "9x39": "intermediate", ".300BLK": "intermediate",
    "7.62x51": "fullpower", "6.8x51": "fullpower", "7.62x54R": "fullpower",
    ".303BRIT": "fullpower", "7.62x63": "fullpower",
    ".338": "antimateriel", ".50BMG": "antimateriel",
    "12GA": "shotgun", "12GABuck": "shotgun", "12GABird": "shotgun", "12GAslug": "shotgun",
    "40mm": "launcher",
}
for _name, _spec in NEW_GROUPS.items():
    FAMILY[_name] = _spec[0]

FAMILY_AP = {
    "pistol": "pistol AP", "pdw": "pdw AP", "rifle": "rifle AP",
    "intermediate": "intermediate AP", "fullpower": "fullpower AP",
    "antimateriel": "antimateriel AP",
}
FAMILY_JHP = {
    "pistol": "pistol JHP", "pdw": "pdw JHP", "rifle": "rifle JHP",
    "intermediate": "intermediate JHP", "fullpower": "fullpower JHP",
    "antimateriel": "antimateriel JHP",
}

# <Params caliberInfoText="..."> -> group.  Keys are normalized tokens.
TOKEN_MAP = {
    "556x45": "5.56x45", "55645": "5.56x45", "556": "5.56x45", "556gl40": "5.56x45",
    "545x39": "5.45x39", "54539": "5.45x39", "545": "5.45x39",
    "762x51": "7.62x51", "76251": "7.62x51", "76251rwe": "7.62x51", "308win": "7.62x51",
    "762x39": "7.62x39", "76239": "7.62x39", "76239rwe": "7.62x39", "76239gl40": "7.62x39",
    "762x54": "7.62x54R", "76254": "7.62x54R", "76254rwe": "7.62x54R",
    "762x63": "7.62x63", "76263": "7.62x63", "76263rwe": "7.62x63",
    "3006": "7.62x63",
    "919": "9x19", "919rwe": "9x19", "9x19": "9x19", "919subsonic": "9x19",
    "918": "9x18", "9x18": "9x18",
    "921": "9x21", "9x21": "9x21",
    "762x25": "7.62x25", "76225": "7.62x25", "763x25": "7.62x25", "76325": "7.62x25",
    "939": "9x39", "9x39": "9x39", "9x39subsonic": "9x39",
    "45acp": ".45ACP", "45acprwe": ".45ACP",
    "40sw": ".40SW", "380": ".380ACP", "357": ".357", "50ae": ".50AE",
    "10auto": "10AUTO", "22lr": ".22LR", "32acp": ".32ACP",
    "44mag": ".44MAG", "44magnum": ".44MAG",
    "46x30": "4.6x30", "4630": "4.6x30",
    "57x28": "5.7x28", "5728": "5.7x28",
    "68x51": "6.8x51", "6851": "6.8x51",
    "6mmarc": "6mmARC", "6arc": "6mmARC",
    "300blk": ".300BLK", "300blackout": ".300BLK",
    "303": ".303BRIT", "303british": ".303BRIT",
    "338": ".338", "338lm": ".338LM", "338lapua": ".338LM", "338nm": ".338NM",
    "338ap": ".338 AP", "338api": ".338 AP", "338apfsds": "antimateriel AP",
    "50bmg": ".50BMG", "127x99": ".50BMG", "12799": ".50BMG",
    "127x108": "12.7x108", "127108": "12.7x108", "127x108i": "12.7x108",
    "145114": "14.5x114", "145x114": "14.5x114", "145": "14.5x114",
    "86blk": "8.6BLK", "86blackout": "8.6BLK",
    "65cm": "6.5CM", "65creedmoor": "6.5CM",
    "300wm": ".300WM", "300win": ".300WM",
    "58x42": "5.8x42", "5842": "5.8x42", "58x42qlg": "5.8x42",
    "792x57": "7.92x57", "79257": "7.92x57",
    "792x33": "7.92x33", "79233": "7.92x33",
    "58x21": "5.8x21", "5821": "5.8x21",
    "6x35kac": "6x35KAC", "635kac": "6x35KAC",
    "473x33": "4.73x33",
    "65x25cbj": "6.5x25CBJ", "65x25": "6.5x25CBJ",
    "127x42": ".50Beowulf", "12742": ".50Beowulf",
    "127x55": "12.7x55", "12755": "12.7x55",
    "127x33": ".50AE", "12733": ".50AE",
    "20mm": "20mm", "20x102": "20mm", "20x110": "20mm",
    "12gauge": "12GA", "12ga": "12GA", "12g": "12GA", "12grwe": "12GA",
    "4g": "generic shotgun", "8gauge": "generic shotgun", "8ga": "generic shotgun",
    "20ga": "generic shotgun", "16ga": "generic shotgun", "410": "generic shotgun",
    "23x75": "23x75", "23x75mminame": "generic shotgun",
}

# Name patterns, most specific first.
NAME_RULES = [
    # High-tech / launchers / shotguns first: these must not fall into a rifle group.
    (r"LASER|TASER|NEEDLE|PEPPER|PLASMA|RAILGUN|COILGUN|ENERGY|STUN|EMP|TRANQ|REMOTE.?DEVICE|PROPANE|SWORD|FLAME|FLAMER|PROMETHIUM|SHOCK|MAUL|SABRE|SABER|BLADE|ENTRENCH|MELEE|KNIFE|AXE|BATON|SMASH|KUKRI|EXECUTION|NO.?AMMO|NOT.?A.?AMMO|OFFMAP", "energy"),
    (r"GRENADE.?LAUNCHER|LAW|ROCKET|MISSILE|M320|MAAWS|MK3|MK80|MK14\s*GLA|\bGLA\b|OG-?7|PG-?7|FGM|PGL|L2A1|L72|HVM|PROJECTILE|RECOILLESS|AT4", "launcher"),
    (r"84\s*MM|66\s*MM|72\s*MM|83\s*MM|93\s*MM|110\s*MM|43\s*MM|60\s*MM|184\s*MM|25\s*X\s*137|30\s*MM|35\s*MM|12\s*MM\s*HEI|20\s*MM\s*HEI", "launcher"),
    (r"40\s*MM|GL\s*40", "40mm"),
    (r"8\.?6\s*(BLK|BLACKOUT)|86\s*BLK", "8.6BLK"),
    (r"6\.?5\s*(CM|CREEDMOOR)|65\s*CM", "6.5CM"),
    (r"6\.?5\s*(GRENDEL|X38|GRE)", "6.5Grendel"),
    (r"300[\s_-]*(WM|WIN|WINMAG)", ".300WM"),
    (r"MK\s*248|^300\s*FMJ.*MK\s*13", ".300WM"),
    (r"300\s*PRC", ".300PRC"),
    (r"338(?:[\s_]+LAPUA)?[\s_]*APFSDS|338APFSDS", "antimateriel AP"),
    (r"338(?:[\s_]+LAPUA)?[\s_]*API?|338API?", ".338 AP"),
    (r"338\s*(LM|LAPUA)", ".338LM"),
    (r"338\s*(NM|NORMA)", ".338NM"),
    (r"408\s*(CT|CHEYTAC)", ".408CT"),
    (r"375\s*CT", ".375CT"),
    (r"416\s*(BARRETT|BAR)", ".416Barrett"),
    (r"12\.?7\s*X\s*108|127\s*X\s*108|127108", "12.7x108"),
    (r"14\.?5\s*X\s*114|145\s*X\s*114|145114|14\.5\s*MM", "14.5x114"),
    (r"12\.?7\s*X\s*99|127\s*X\s*99|12799|50\s*BMG", ".50BMG"),
    (r"12\.?7\s*X\s*55|127\s*X\s*55|12755", "12.7x55"),
    (r"12\.?7\s*X\s*42|127\s*X\s*42|12742", ".50Beowulf"),
    (r"12\.?7\s*X\s*33|127\s*X\s*33|12733|50\s*AE", ".50AE"),
    (r"5\.?8\s*X\s*42|58\s*X\s*42|5842", "5.8x42"),
    (r"5\.?8\s*X\s*21|58\s*X\s*21|5821", "5.8x21"),
    (r"6\.?8\s*X\s*51|68\s*X\s*51|6851", "6.8x51"),
    (r"6\.?8\s*SPC|68\s*SPC", "6.8SPC"),
    (r"6\s*X\s*35|6X35|635\s*KAC", "6x35KAC"),
    (r"4\.?73\s*X\s*33|473\s*X\s*33", "4.73x33"),
    (r"6\.?5\s*X\s*25|65\s*X\s*25", "6.5x25CBJ"),
    (r"5\.?56\s*X\s*45|556\s*X\s*45|55645|556", "5.56x45"),
    (r"5\.?45\s*X\s*39|545\s*X\s*39|54539|545", "5.45x39"),
    (r"7\.?62\s*X\s*39|762\s*X\s*39|76239", "7.62x39"),
    (r"7\.?62\s*X\s*51|762\s*X\s*51|76251|308\s*WIN", "7.62x51"),
    (r"7\.?62\s*X\s*54|762\s*X\s*54|76254", "7.62x54R"),
    (r"7\.?62\s*X\s*63|762\s*X\s*63|76263|30\s*[-]?\s*06|3006", "7.62x63"),
    (r"7\.?6[23]\s*X\s*25|76[23]\s*X\s*25|76225|76325", "7.62x25"),
    (r"223\s*REM|M855|MK318|MK262", "5.56x45"),
    (r"MP7", "4.6x30"),
    (r"M590|MOSSBERG", "12GA"),
    (r"QBZ|58DVC", "5.8x42"),
    (r"I68|XM1168|XM1169|XM1170", "6.8x51"),
    (r"792\s*X\s*33|792X33|79233", "7.92x33"),
    (r"792\s*X\s*57|792X57", "7.92x57"),
    (r"PS-?12|APM\b", "launcher"),
    (r"(?:^|[^0-9])762R", "7.62x54R"),
    (r"(?:^|[^0-9])762(?:FMJ|AP|JHP|M|X)", "7.62x51"),
    # Compact names: 45FMJM1911, 762FMJM80, 58FMJDBP87, 68X38..., 50APFSDS...
    (r"^45\s*[-]?\s*70|45\s*-\s*70", "generic fullpower"),
    (r"^50\s*BEO|50\s*BEO", ".50Beowulf"),
    (r"^50\s*AE", ".50AE"),
    (r"^50(?:AP|BMG|CAL|FMJ|JHP|_|\b)", ".50BMG"),
    (r"^58(?:FMJ|AP|JHP|DBP|X|\b)", "5.8x42"),
    (r"^68X38|68\s*X\s*38", "6.8SPC"),
    (r"^68(?:FMJ|AP|JHP|HYBRID|SIG|_|\b)", "6.8x51"),
    (r"^762R", "7.62x54R"),
    (r"^762(?:FMJ|AP|JHP|M|X|_|\b)", "7.62x51"),
    (r"^9ULTRA", "generic pistol"),
    (r"^9(?:MM|FMJ|JHP|AP|_|\b)", "9x19"),
    (r"^45(?:FMJ|JHP|AP|ACP|GAP|AUTO|SUPER|COLT|LC|MAG|R|J|F|_|\b)", ".45ACP"),
    (r"^40X46|40X46|^40\s*MM", "40mm"),
    (r"^40(?:FMJ|JHP|SW|S&W|CAL|_|\b)", ".40SW"),
    (r"^82\s*MM|AT4|RECOILLESS", "launcher"),
    (r"9\s*X\s*19|919", "9x19"),
    (r"9\s*X\s*18|918", "9x18"),
    (r"9\s*X\s*39|939", "9x39"),
    (r"9\s*X\s*21|921", "9x21"),
    (r"4\.?6\s*X\s*30|4630", "4.6x30"),
    (r"5\.?7\s*X\s*28|5728", "5.7x28"),
    (r"6\s*MM\s*ARC|6MMARC", "6mmARC"),
    (r"\.?300\s*BLK|300\s*BLACKOUT", ".300BLK"),
    (r"\.?303", ".303BRIT"),
    (r"\.?338", ".338"),
    (r"\.?50\s*BMG|50BMG", ".50BMG"),
    (r"\.?22\s*LR|22LR", ".22LR"),
    (r"\.?380", ".380ACP"),
    (r"\.?40\s*S?W|40SW|40S&W", ".40SW"),
    (r"\.?45\s*ACP|45ACP", ".45ACP"),
    (r"10\s*MM\s*AUTO|10AUTO", "10AUTO"),
    (r"\.?357", ".357"),
    (r"\.?44\s*MAG|44MAG", ".44MAG"),
    (r"765\s*X\s*17|76517", ".32ACP"),
    (r"\.?32\s*ACP|32ACP", ".32ACP"),
    (r"\.?455|455\s*WEBLEY", "generic pistol"),
    (r"\.?50\s*AE|50AE", ".50AE"),
    (r"\.?45\s*LC|45\s*COLT", "generic pistol"),
    (r"\.?454|454\s*CASULL", "generic pistol"),
    (r"\.?500\s*S?W|500\s*SW", "generic pistol"),
    (r"FLE(CHETTE)?(?:_|$)|FLECHETTE", "12GAFlechette"),
    (r"KS-?23|23\s*X\s*75|23MM|23\s*MM", "23x75"),
    (r"(?<![0-9])18[._]?4|TYPE97|QBA221|QBS09", "12GA"),
    (r"12\s*GA|12G(?:AUGE)?|12G", "12GA"),
    (r"20\s*GA|16\s*GA|\.?410|410\s*BORE|KS-?23|23\s*X\s*75|8\s*GA|4\s*GA", "generic shotgun"),
]

CATEGORY_GROUP = {
    "pistol": "generic pistol",
    "smg": "generic pdw",
    "pdw": "generic pdw",
    "rifle": "generic rifle",
    "carbine": "generic rifle",
    "battlerifle": "generic rifle",
    "assaultrifle": "generic rifle",
    "automaticrifle": "generic rifle",
    "sniper": "generic fullpower",
    "dmr": "generic fullpower",
    "designatedmarksmanrifle": "generic fullpower",
    "lmg": "generic fullpower",
    "mmg": "generic fullpower",
    "hmg": "generic antimateriel",
    "shotgun": "generic shotgun",
    "combatshotgun": "generic shotgun",
    "launcher": "launcher",
    "grenadelauncher": "launcher",
}

HP_RE = re.compile(r"(?:JHP|JSP|\bHP\b|HOLLOW|EXPANDING|VMAX|POLY|SOFT\s*POINT|\bSP\b)", re.I)
AP_RE = re.compile(r"(?:APCR|APDS|APFSDS|\bAP\b|API|PENETRATOR|TUNGSTEN|STEEL\s*CORE|\bDU\b)", re.I)
SHOT_SLUG = re.compile(r"SLUG|BARRICADE", re.I)
SHOT_BUCK = re.compile(r"BUCK", re.I)
SHOT_BIRD = re.compile(r"BIRD", re.I)


def norm_token(raw):
    """Normalize a caliberInfoText token to a lookup key."""
    s = (raw or "").strip().lower().replace("@", "")
    s = s.replace("firearm_caliber_", "").replace("caliber_", "")
    s = s.replace("_shortname", "").replace("_iname", "").replace("_name", "")
    for prefix in ("bv_", "odst_", "usaf_", "tztinsurgent_", "dillo_", "tpaf_", "zforces_", "nbcts_", "iov", "firearm_"):
        s = s.replace(prefix, "")
    s = s.replace("rwe", "").replace("subsonic", "")
    s = s.replace("_", "").replace(" ", "").replace("-", "")
    return s


def group_from_name(name):
    upper = name.upper()
    for pattern, group in NAME_RULES:
        if re.search(pattern, upper, re.I):
            if group == "12GA":
                if SHOT_SLUG.search(upper):
                    return "12GAslug"
                if SHOT_BUCK.search(upper):
                    return "12GABuck"
                if SHOT_BIRD.search(upper):
                    return "12GABird"
            return group
    return None


def shotgun_group(name, group, rec):
    """Pick the shotgun load from pellets when the name does not say bird/buck/slug."""
    if group not in ("12GA", "23x75"):
        return group
    upper = name.upper()
    if SHOT_SLUG.search(upper):
        return group + "Slug"
    if SHOT_BUCK.search(upper):
        return group + "Buck"
    if SHOT_BIRD.search(upper):
        return group + "Bird"
    pellets = rec.get("pellets", 1)
    if pellets >= 20:
        return group + "Bird"
    if pellets > 1:
        return group + "Buck"
    return group + "Slug"


def group_from_token(raw):
    key = norm_token(raw)
    if not key:
        return None
    if key in TOKEN_MAP:
        return TOKEN_MAP[key]
    # 556GL40 etc.: the GL40 suffix is an underbarrel launcher, the firearm is 5.56.
    if key.endswith("gl40"):
        return group_from_token(key[:-4])
    # RWE/other suffixes already stripped; try a leading numeric match.
    m = re.match(r"(\d{3,4})x(\d{2,3})$", key)
    if m:
        compact = m.group(1) + m.group(2)
        if compact in TOKEN_MAP:
            return TOKEN_MAP[compact]
    return None


def category_group(category):
    key = (category or "").strip().lower().replace("_", "").replace("-", "")
    return CATEGORY_GROUP.get(key)


def family_of(group):
    return FAMILY.get(group)


def variant(name, base, ap):
    if base in (".338 AP", "antimateriel AP", "12GAFlechette"):
        return base
    family = family_of(base)
    upper = name.upper()
    if family in (None, "shotgun", "launcher", "energy"):
        return base
    if base in (".357", ".44MAG", ".50AE"):
        if HP_RE.search(upper):
            return "large pistol JHP"
        if AP_RE.search(upper) and ap >= 50:
            return "large pistol AP"
        return base
    if HP_RE.search(upper):
        return FAMILY_JHP.get(family, base)
    if AP_RE.search(upper) and ap >= 50:
        return FAMILY_AP.get(family, base)
    return base


def canonical_group(name, rec):
    """Return (group, reason)."""
    # 1. ammunition name
    g = group_from_name(name)
    if g:
        return shotgun_group(name, g, rec), "name"
    # 2. owning firearm caliberInfoText
    counts = rec.get("calibers") or {}
    if counts:
        # Most common token, preferring a token that maps to a known group.
        tokens = sorted(counts.items(), key=lambda kv: (-kv[1], kv[0]))
        for raw, _n in tokens:
            g = group_from_token(raw)
            if g and g != "unknown":
                g = shotgun_group(name, g, rec)
                return g, "firearm:" + raw
    # 3. category
    g = category_group(rec.get("category"))
    if g:
        return g, "category:" + rec.get("category", "")
    # 4. fallback
    return "generic rifle", "fallback"


def parse_block_attrs(tag):
    return dict(re.findall(r'([A-Za-z_][\w:.-]*)\s*=\s*"([^"]*)"', tag))


def num(value, default=0.0):
    try:
        return float(re.search(r"-?\d+(?:\.\d+)?", value).group())
    except Exception:
        return default


def scan_inputs(scan_dirs):
    firearms = {}
    binds = collections.defaultdict(set)
    ammo = {}
    files = []
    seen = set()
    for base in scan_dirs:
        for path in glob.glob(os.path.join(base, "**", "*.xml"), recursive=True):
            path = os.path.abspath(path)
            if path in seen:
                continue
            seen.add(path)
            files.append(path)
    for path in files:
        try:
            text = open(path, encoding="utf-8", errors="ignore").read()
        except Exception:
            continue
        # Firearm + its <Params> and <ModifiableParams>
        for m in re.finditer(r"<Firearm\b([^>]*)>(.*?)</Firearm>", text, re.S):
            a = parse_block_attrs(m.group(1))
            name = html.unescape(a.get("name", ""))
            if not name:
                continue
            body = m.group(2)
            params = re.search(r"<Params\b([^>]*)>", body)
            mod = re.search(r"<ModifiableParams\b([^>]*)>", body)
            pa = parse_block_attrs(params.group(1)) if params else {}
            ma = parse_block_attrs(mod.group(1)) if mod else {}
            firearms[name] = {
                "category": a.get("category", ""),
                "caliber": pa.get("caliberInfoText", ""),
                "pellets": int(num(ma.get("numPellets", "1"), 1)),
                "file": os.path.basename(path),
            }
        # <Bind eqp="..."><to name="..."/></Bind>
        for m in re.finditer(r"<Bind\b([^>]*)>(.*?)</Bind>", text, re.S):
            a = parse_block_attrs(m.group(1))
            eqp = html.unescape(a.get("eqp", ""))
            if not eqp:
                continue
            for t in re.finditer(r"<to\b([^>]*)>", m.group(2)):
                ta = parse_block_attrs(t.group(1))
                n = html.unescape(ta.get("name", ""))
                if n:
                    binds[eqp].add(n)
        # <Ammo name="...">
        for m in re.finditer(r"<Ammo\b([^>]*)>(.*?)</Ammo>", text, re.S):
            a = parse_block_attrs(m.group(1))
            name = html.unescape(a.get("name", ""))
            if not name:
                continue
            body = m.group(2)
            params = re.search(r"<Params\b([^>]*)>", body)
            pa = parse_block_attrs(params.group(1)) if params else {}
            dmg = re.search(r"<Damage\b([^>]*)>", body)
            ap = re.search(r"<ArmorPenetration\b([^>]*)>", body)
            rec = ammo.setdefault(name, {
                "name": name, "calibers": collections.Counter(), "category": "",
                "damage": 0.0, "ap": 0.0, "silenced": False, "pellets": 1,
                "pellets_from_ammo": False, "file": os.path.basename(path),
            })
            if pa.get("silenced", "0") not in ("", "0"):
                rec["silenced"] = True
            if pa.get("numPellets"):
                rec["pellets"] = int(num(pa.get("numPellets"), 1))
                rec["pellets_from_ammo"] = True
            if dmg:
                rec["damage"] = max(rec["damage"], num(parse_block_attrs(dmg.group(1)).get("start", "0")))
            if ap:
                rec["ap"] = max(rec["ap"], num(parse_block_attrs(ap.group(1)).get("start", "0")))
        # Some mods declare an ammo template as a self-closing tag: <Ammo name="..."/>
        for m in re.finditer(r"<Ammo\b([^>]*)/>", text):
            a = parse_block_attrs(m.group(1))
            name = html.unescape(a.get("name", ""))
            if not name:
                continue
            ammo.setdefault(name, {
                "name": name, "calibers": collections.Counter(), "category": "",
                "damage": 0.0, "ap": 0.0, "silenced": False, "pellets": 1,
                "pellets_from_ammo": False, "file": os.path.basename(path),
            })
    # Ammo -> firearms through Bind
    for eqp, names in binds.items():
        f = firearms.get(eqp)
        if not f:
            continue
        for n in names:
            if n not in ammo:
                continue
            rec = ammo[n]
            if f["caliber"]:
                rec["calibers"][f["caliber"]] += 1
            if not rec["category"]:
                rec["category"] = f["category"]
            if not rec.get("pellets_from_ammo"):
                rec["pellets"] = max(rec["pellets"], f["pellets"])
    return firearms, binds, ammo, files


def parse_config(path):
    """Return groups, existing ammo name->group, lines and where the exact ammo block ends."""
    lines = open(path, encoding="utf-8", newline="").read().splitlines(True)
    groups = set()
    existing = {}
    section = None
    ammo_end = None
    for i, line in enumerate(lines):
        s = line.strip()
        if s.startswith("[caliber.") and s.endswith("]"):
            groups.add(s[9:-1])
            section = "caliber"
        elif s.startswith("[") and s.endswith("]"):
            section = s[1:-1]
        elif section == "ammo":
            if s.startswith("; --- fallback"):
                if ammo_end is None:
                    ammo_end = i
            elif "=" in s and not s.startswith(";"):
                key, value = s.split("=", 1)
                existing[key.strip()] = value.strip()
    if ammo_end is None:
        # End of the [ammo] section (next section or EOF).
        for i, line in enumerate(lines):
            if i > 0 and line.strip().startswith("[") and line.strip().endswith("]") and not line.strip().startswith("[ammo]"):
                if any(l.strip().startswith("[ammo]") for l in lines[:i]):
                    ammo_end = i
                    break
        if ammo_end is None:
            ammo_end = len(lines)
    return groups, existing, lines, ammo_end


def material_line(key, values):
    return key + "=" + ",".join(str(v) for v in values)


def group_section(name, spec):
    family, wall, wood, metal, fence, thick, armor, human, limit, break_shots, wall_break = spec
    out = ["[caliber.%s]" % name]
    out.append(material_line("wall", wall))
    out.append(material_line("wood", wood))
    out.append(material_line("metal", metal))
    out.append(material_line("fence", fence))
    out.append(material_line("thickmetal", thick))
    out.append(material_line("armorsteel", armor))
    out.append(material_line("human", human))
    out.append("limit=%d" % limit)
    out.append("break_shots=%d" % break_shots)
    out.append("wall_break=%d" % wall_break)
    out.append("")
    return out


# ---------------------------------------------------------------------------
# Steam Workshop location.
#
# A Steam library looks like:
#   <library>\steamapps\common\DoorKickers2
#   <library>\steamapps\workshop\content\1239080
# The 1239080 folder is the Door Kickers 2 app id.  The tool accepts any of
# these as --workshop:
#   <library>
#   <library>\steamapps
#   <library>\steamapps\workshop
#   <library>\steamapps\workshop\content
#   <library>\steamapps\workshop\content\1239080
# Without --workshop it derives the path from --game, then falls back to
# libraryfolders.vdf and the Steam registry, so a game on another drive/library
# still finds its Workshop content.
# ---------------------------------------------------------------------------
DK2_APP_ID = "1239080"


def _abspath(path):
    return os.path.abspath(os.path.expandvars(os.path.expanduser(path)))


def read_app_id(game_dir):
    path = os.path.join(game_dir, "steam_appid.txt")
    try:
        text = open(path, encoding="utf-8", errors="ignore").read().strip()
        if text.isdigit():
            return text
    except OSError:
        pass
    return DK2_APP_ID


def steam_libraries_from_vdf(steamapps):
    """Return the library roots listed in steamapps\\libraryfolders.vdf."""
    path = os.path.join(steamapps, "libraryfolders.vdf")
    try:
        text = open(path, encoding="utf-8", errors="ignore").read()
    except OSError:
        return []
    libraries = []
    for match in re.finditer(r'"path"\s+"([^"]+)"', text):
        value = match.group(1).replace("\\\\", "\\")
        if os.path.isdir(value):
            libraries.append(value)
    return libraries


def registry_steam_roots():
    """Best-effort Steam install roots from the Windows registry."""
    if os.name != "nt":
        return []
    try:
        import winreg
    except ImportError:
        return []
    roots = []
    keys = [
        (winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam", "SteamPath"),
        (winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\WOW6432Node\Valve\Steam", "InstallPath"),
        (winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\Valve\Steam", "InstallPath"),
    ]
    for hive, key, value_name in keys:
        try:
            with winreg.OpenKey(hive, key) as key_handle:
                value = winreg.QueryValueEx(key_handle, value_name)[0]
                value = os.path.expandvars(value)
                if os.path.isdir(value):
                    roots.append(value)
        except OSError:
            pass
    return roots


def workshop_candidates(base, app_id):
    """Possible Workshop folders below one user-supplied path, most specific first."""
    base = _abspath(base)
    return [
        (base, "exact path"),
        (os.path.join(base, app_id), "app id appended"),
        (os.path.join(base, "content", app_id), "content/app id"),
        (os.path.join(base, "workshop", "content", app_id), "workshop/content/app id"),
        (os.path.join(base, "steamapps", "workshop", "content", app_id), "steamapps/workshop/content/app id"),
    ]


def resolve_workshop(game_dir, explicit, app_id):
    """Return (path, source) or (None, reason)."""
    if explicit:
        for candidate, source in workshop_candidates(explicit, app_id):
            if os.path.isdir(candidate) and os.path.basename(os.path.normpath(candidate)) == app_id:
                return candidate, source
        # A custom folder (for example a copy of the content) is still a valid scan root.
        custom = _abspath(explicit)
        if os.path.isdir(custom):
            return custom, "custom scan root (no app id suffix)"
        return None, "explicit path does not exist: " + custom

    game_dir = _abspath(game_dir)
    steamapps = os.path.dirname(os.path.dirname(game_dir))
    candidates = []
    if os.path.basename(steamapps).lower() == "steamapps":
        candidates.append((os.path.join(steamapps, "workshop", "content", app_id), "game path"))
        for library in steam_libraries_from_vdf(steamapps):
            candidates.append((os.path.join(library, "steamapps", "workshop", "content", app_id),
                               "libraryfolders.vdf"))
    for root in registry_steam_roots():
        candidates.append((os.path.join(root, "steamapps", "workshop", "content", app_id), "Steam registry"))
        for library in steam_libraries_from_vdf(os.path.join(root, "steamapps")):
            candidates.append((os.path.join(library, "steamapps", "workshop", "content", app_id),
                               "registry libraryfolders.vdf"))
    for candidate, source in candidates:
        if os.path.isdir(candidate):
            return candidate, source
    return None, "not found next to the game or in any Steam library"


def main():
    ap = argparse.ArgumentParser(description="Add missing ammo rules to penetration.ini")
    ap.add_argument("--config", default=os.path.join(
        os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "defaults", "penetration.ini"))
    ap.add_argument("--game", default=r"E:\SteamLibrary\steamapps\common\DoorKickers2")
    ap.add_argument("--workshop", default="",
                    help="Workshop path: library root, steamapps, workshop, content, or ...\\1239080")
    ap.add_argument("--appid", default="", help="Steam app id (default: read steam_appid.txt, else 1239080)")
    ap.add_argument("--no-workshop", action="store_true", help="skip Workshop content")
    ap.add_argument("--apply", action="store_true", help="write the config (default: dry run)")
    ap.add_argument("--dry-run", action="store_true", help="report only; never write")
    ap.add_argument("--report", default="", help="write a report file")
    ap.add_argument("--backup-dir", default="", help="where to put the .bak file")
    args = ap.parse_args()
    if args.dry_run:
        args.apply = False

    app_id = (args.appid or "").strip() or read_app_id(args.game)
    if args.no_workshop:
        workshop = None
        workshop_source = "skipped (--no-workshop)"
    else:
        workshop, workshop_source = resolve_workshop(args.game, args.workshop, app_id)
        if workshop is None:
            if args.workshop:
                raise SystemExit("workshop folder not found: " + workshop_source)
            print("warning: workshop folder not found: " + workshop_source)
            workshop_source = "not found; scanning game + mods only"

    scan_dirs = [os.path.join(args.game, "data", "equipment")]
    if os.path.isdir(os.path.join(args.game, "mods")):
        scan_dirs.append(os.path.join(args.game, "mods"))
    if workshop and os.path.isdir(workshop):
        scan_dirs.append(workshop)

    groups, existing, lines, ammo_end = parse_config(args.config)
    firearms, binds, ammo, files = scan_inputs(scan_dirs)
    missing = {n: r for n, r in ammo.items() if n not in existing}
    # Drop names that cannot be an INI key.
    missing = {n: r for n, r in missing.items()
               if n and not any(ch in n for ch in "=[];#\r\n") and n.strip() == n}

    mappings = {}
    reasons = collections.Counter()
    unresolved = []
    for name, rec in missing.items():
        base, reason = canonical_group(name, rec)
        final = variant(name, base, rec.get("ap", 0.0))
        # If the final group is missing but the base is a known specific group, add its section.
        if final not in groups and final in NEW_GROUPS:
            # added later
            pass
        if final not in groups and final not in NEW_GROUPS:
            # Variant family missing or unknown base: fall back to the generic family.
            fam = family_of(base)
            fallback = "generic " + fam if fam in ("pistol", "pdw", "rifle", "intermediate", "fullpower", "antimateriel") else "generic rifle"
            if fallback not in groups and fallback not in NEW_GROUPS:
                fallback = "generic rifle"
            final = fallback
            reasons["fallback"] += 1
        else:
            reasons[reason] += 1
        mappings[name] = final
        if reason == "fallback":
            unresolved.append(name)

    corrections = {}
    for name, rec in ammo.items():
        if name not in existing:
            continue
        current = existing[name]
        base, reason = canonical_group(name, rec)
        if reason == "fallback":
            continue
        final = variant(name, base, rec.get("ap", 0.0))
        if final not in groups and final not in NEW_GROUPS:
            fam = family_of(base)
            final = "generic " + fam if fam in (
                "pistol", "pdw", "rifle", "intermediate", "fullpower", "antimateriel") else "generic rifle"
        same_shotgun = ((current.startswith("12GA") and final.startswith("12GA")) or
                        (current.startswith("23x75") and final.startswith("23x75")))
        if not (current.startswith("generic ") or same_shotgun or
                (current.startswith("12GA") and final.startswith("23x75"))):
            continue
        if final != current and (final in groups or final in NEW_GROUPS):
            corrections[name] = final

    new_groups = sorted({g for g in list(mappings.values()) + list(corrections.values())
                         if g not in groups and g in NEW_GROUPS})
    # Only add groups actually used.
    used_new = [g for g in new_groups]
    # Build report.
    by_group = collections.Counter(mappings.values())
    report = []
    report.append("FBI HRT Ballistics - ammo classifier")
    report.append("config: %s" % args.config)
    report.append("game: %s" % _abspath(args.game))
    report.append("workshop: %s (%s)" % (workshop or "not used", workshop_source))
    report.append("app id: %s" % app_id)
    report.append("scanned: %d XML files, %d firearms, %d ammo" % (len(files), len(firearms), len(ammo)))
    report.append("existing exact rules: %d" % len(existing))
    report.append("missing ammo: %d" % len(missing))
    report.append("corrected generic rules: %d" % len(corrections))
    report.append("new caliber groups: %d" % len(used_new))
    report.append("")
    report.append("new groups: " + ", ".join(used_new))
    report.append("")
    report.append("mapped ammunition by group:")
    for g, n in by_group.most_common():
        report.append("  %4d  %s" % (n, g))
    report.append("")
    report.append("classification source counts:")
    for r, n in reasons.most_common():
        report.append("  %4d  %s" % (n, r))
    if unresolved:
        report.append("")
        report.append("unresolved (mapped to generic rifle), %d:" % len(unresolved))
        for n in sorted(unresolved)[:200]:
            report.append("  " + n)
    report_text = "\n".join(report) + "\n"

    if args.report:
        open(args.report, "w", encoding="utf-8", newline="\n").write(report_text)
    print(report_text)

    if not args.apply:
        print("dry run: no files changed (pass --apply to write)")
        return 0

    if not missing and not corrections:
        print("nothing to add or correct")
        return 0

    # Backup.
    backup_dir = args.backup_dir or os.path.join(tempfile.gettempdir(), "fhb_ammo_backups")
    os.makedirs(backup_dir, exist_ok=True)
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    backup = os.path.join(backup_dir, "penetration-%s.ini" % stamp)
    shutil.copy2(args.config, backup)

    # Insert exact ammo rules before the fallback block.
    nl = "\r\n" if lines and lines[0].endswith("\r\n") else "\n"
    new_lines = [name + "=" + mappings[name] + nl for name in sorted(mappings, key=str.lower)]
    out = list(lines)
    if corrections:
        section = None
        for i, line in enumerate(out):
            s = line.strip()
            if s.startswith("[") and s.endswith("]"):
                section = s[1:-1]
            elif section == "ammo" and "=" in s and not s.startswith(";"):
                key = s.split("=", 1)[0].strip()
                if key in corrections:
                    out[i] = key + "=" + corrections[key] + nl
    insert_at = ammo_end
    # Keep one blank line before the fallback comments.
    if insert_at > 0 and out[insert_at - 1].strip() == "":
        insert_at -= 1
    out[insert_at:insert_at] = new_lines
    # Append new group sections.
    if used_new:
        if out and out[-1].strip() != "":
            out.append(nl)
        for g in used_new:
            out.extend([line + nl for line in group_section(g, NEW_GROUPS[g])])
    with open(args.config, "w", encoding="utf-8", newline="") as f:
        f.writelines(out)
    print("wrote %d ammo rules and %d groups; backup %s" % (len(new_lines), len(used_new), backup))
    return 0


if __name__ == "__main__":
    sys.exit(main())
