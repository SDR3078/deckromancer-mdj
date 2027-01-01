#!/usr/bin/env python3
"""pictures.py: the five pictures of docs/MANUAL.md, made from the picture book of the player's screens (player/tests/screens).

    python3 -I -B tools/manual/pictures.py TREE --write    made, and written to TREE/docs/images/manual/
    python3 -I -B tools/manual/pictures.py TREE --check    whether those that are there are these, pixel for pixel, and the manual shows
                                                           all of them and no other (verify.sh, the check docs.manual)

The picture book holds the screens as the player draws them, on sticks with invented names, each approved by Sander or waiting for his word
(player/tests/screens/approved.txt). Nothing is drawn anew here: a screen, or a part of one, is enlarged a whole number of times without
smoothing. Around the deck come the numbers of the manual's table.

It stops, and writes nothing, when a screen is not in the book, or its file is not the one that was approved (approved.txt has its sha256).

It needs Pillow (setup.sh installs 12.3.0; another version may draw the numbers' digits otherwise).
Exit 0: done, or all are right. 1: one of the points above, or a picture is another. 2: used wrongly."""
import hashlib
import os
import re
import sys

from PIL import Image, ImageDraw, ImageFont

FOLDER = "docs/images/manual"
WHOLE = (0, 0, 480, 272)

# The deck with the numbers around it: number, side, the point it points at (the screen's own pixels).
DECK = "slip"
NUMBERS = [
    (1, "left", 3, 14),
    (2, "top", 353, 5),
    (3, "top", 430, 3),
    (4, "right", 474, 39),
    (5, "left", 3, 52),
    (6, "right", 474, 100),
    (7, "left", 3, 155),
    (8, "right", 474, 180),
    (9, "left", 3, 212),
    (10, "bottom", 168, 233),
    (11, "left", 3, 252),
    (12, "right", 432, 219),
    (13, "right", 472, 247),
    (14, "bottom", 276, 267),
]

# The others: the file, how many times enlarged, and the parts it shows, one above the other: the screen, and left, top, right, bottom in it.
HOT_CUE_ROW = (244, 232, 480, 260)
OTHERS = [
    ("screen_browser.png", 2, [("usb_tracks", WHOLE)]),
    ("screen_folders.png", 2, [("usb_playlists", (0, 0, 480, 76))]),
    ("screen_plain.png", 2, [("plain_half", WHOLE)]),
    ("screen_hotcues.png", 3, [("playing", HOT_CUE_ROW), ("hot_cues_eh", HOT_CUE_ROW)]),
]

ZOOM = 2
MARGIN = 44
GAP = 12                  # between two parts in one picture
RED = (200, 30, 90)
PAPER = (244, 244, 246)


class Book:
    """the approved screens"""

    def __init__(self, tree):
        self.folder = os.path.join(tree, "player", "tests", "screens")
        self.approved = {}
        with open(os.path.join(self.folder, "approved.txt"), encoding="utf-8") as lines:
            for line in lines:
                if line.strip() and not line.startswith("#"):
                    name, mark = line.split()[:2]
                    self.approved[name] = mark

    def screen(self, name):
        path = os.path.join(self.folder, name + ".png")
        if name not in self.approved or not os.path.exists(path):
            sys.exit("pictures.py: the picture book has no screen called %s" % name)
        with open(path, "rb") as file:
            mark = hashlib.sha256(file.read()).hexdigest()
        if mark != self.approved[name]:
            sys.exit("pictures.py: %s is not the picture that was approved" % path)
        return Image.open(path).convert("RGB")


def enlarged(picture, times):
    return picture.resize((picture.width * times, picture.height * times), Image.NEAREST)


def one_above_the_other(parts):
    if len(parts) == 1:
        return parts[0]
    width = max(part.width for part in parts)
    height = sum(part.height for part in parts) + GAP * (len(parts) - 1)
    picture = Image.new("RGB", (width, height), PAPER)
    y = 0
    for part in parts:
        picture.paste(part, (0, y))
        y += part.height + GAP
    return picture


def with_numbers(screen):
    picture = Image.new("RGB", (screen.width + 2 * MARGIN, screen.height + 2 * MARGIN), PAPER)
    picture.paste(screen, (MARGIN, MARGIN))
    draw = ImageDraw.Draw(picture)
    font = ImageFont.load_default(size=19)
    for number, side, x, y in NUMBERS:
        point_x = MARGIN + x * ZOOM
        point_y = MARGIN + y * ZOOM
        disc_x = {"left": 20, "right": picture.width - 20}.get(side, point_x)
        disc_y = {"top": 20, "bottom": picture.height - 20}.get(side, point_y)
        draw.line((disc_x, disc_y, point_x, point_y), fill=RED, width=2)
        draw.ellipse((point_x - 3, point_y - 3, point_x + 3, point_y + 3), fill=RED)
        draw.ellipse((disc_x - 15, disc_y - 15, disc_x + 15, disc_y + 15), fill=RED)
        draw.text((disc_x, disc_y), str(number), fill="white", font=font, anchor="mm")
    return picture


def small_file(picture):
    """with a table of its colours: exact where it has 256 at most, as every screen has"""
    colours = picture.getcolors(256)
    if colours:
        return picture.quantize(colors=len(colours), dither=Image.Dither.NONE)
    return picture.quantize(colors=256, dither=Image.Dither.NONE)


def made_from(book):
    """{file name: its picture}"""
    made = {"screen_deck.png": with_numbers(enlarged(book.screen(DECK), ZOOM))}
    for name, times, parts in OTHERS:
        made[name] = one_above_the_other([enlarged(book.screen(screen).crop(box), times) for screen, box in parts])
    return {name: small_file(picture) for name, picture in made.items()}


def differences(tree, made):
    """what is not as it should be: a picture in the folder or in the manual"""
    folder = os.path.join(tree, FOLDER)
    wrong = []
    for name, picture in made.items():
        path = os.path.join(folder, name)
        if not os.path.exists(path):
            wrong.append("%s/%s: not there" % (FOLDER, name))
            continue
        there = Image.open(path).convert("RGB")
        if there.size != picture.size or there.tobytes() != picture.convert("RGB").tobytes():
            wrong.append("%s/%s: not the approved screen; make it again (--write)" % (FOLDER, name))
    wrong += ["%s/%s: no picture that is made here" % (FOLDER, name) for name in sorted(os.listdir(folder)) if name not in made]
    with open(os.path.join(tree, "docs", "MANUAL.md"), encoding="utf-8") as file:
        shown = re.findall(r"!\[[^\]]*\]\(([^)]+)\)", file.read())
    expected = ["images/manual/" + name for name in made]
    if sorted(shown) != sorted(expected):
        wrong.append("docs/MANUAL.md shows %s, and not each of %s once" % (", ".join(shown) or "none", ", ".join(expected)))
    return wrong


def main():
    if len(sys.argv) != 3 or sys.argv[1].startswith("-") or sys.argv[2] not in ("--write", "--check"):
        print(__doc__)
        return 2
    tree = sys.argv[1]
    made = made_from(Book(tree))
    if sys.argv[2] == "--write":
        os.makedirs(os.path.join(tree, FOLDER), exist_ok=True)
        for name, picture in made.items():
            picture.save(os.path.join(tree, FOLDER, name), optimize=True)
            print("%s %d x %d" % (name, picture.width, picture.height))
        return 0
    wrong = differences(tree, made)
    if wrong:
        print("\n".join(wrong))
        return 1
    print("PICTURES RIGHT: %d" % len(made))
    return 0


if __name__ == "__main__":
    sys.exit(main())
