#!/usr/bin/env python3
"""text_order.py — the order of names in the player's lists, worked out without the player, for tests/text_check.py and the picture book's second look
(FINDINGS Addendum 104).

A letter with an accent stands with its plain letter, a capital with its small one, ß as ss, æ as ae, œ as oe, þ as th; ASCII's own order first, then the
punctuation that is left; Greek; the Slavic alphabets; whatever remains by code. Python's copy of Unicode's tables tells
which letter an accented one comes from; what they do not say is written out here by hand. The player's own tables are not read."""
import unicodedata

STANDS_WITH = {"ß": "ss", "æ": "ae", "œ": "oe", "þ": "th", "ĳ": "ij", "ø": "o", "ł": "l", "đ": "d", "ð": "d", "ħ": "h", "ŧ": "t", "ŋ": "n", "ı": "i", "ŀ": "l",
               "ĸ": "k", "ŉ": "n", "ſ": "s", "ς": "σ", "ё": "е", "ѐ": "е", "ѝ": "и", "’": "'", "“": '"', "”": '"', "–": "-", "¿": "?", "¡": "!", "«": '"', "»": '"',
               "´": "'", "¨": '"', "·": ".", "×": "x", "ª": "a", "º": "o", "¹": "1", "²": "2", "³": "3", "µ": "μ", "\u00a0": " "}
# one order for all Cyrillic letters; text_check.py sees to it that it keeps each alphabet's own
CYRILLIC = "абвгґдђѓеєжзѕиіїйјклљмнњопрстћќуўфхцчџшщъыьэюя"


def places(name):
    """a name as the lists compare it: a list of places, one a letter"""
    out = []
    for letter in unicodedata.normalize("NFC", name):
        if "\u0300" <= letter < "\u0370":
            continue                                            # (an accent no letter has here)
        small = letter.lower()[0]                               # (the small İ is an i and a dot)
        for c in STANDS_WITH.get(small, small):
            out.append(place(c))
    return out


def place(c):
    """(its kind, its place among them) of a small letter or a sign"""
    if c in CYRILLIC:
        return 3, CYRILLIC.index(c)
    plain = unicodedata.normalize("NFD", c)[0]
    kind = 0 if plain < "\x7f" else 2 if "α" <= plain <= "ω" else 1 if "\xa0" <= plain < "\u0180" else 4
    return kind, ord(plain)
