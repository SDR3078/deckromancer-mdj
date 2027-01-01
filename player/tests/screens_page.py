#!/usr/bin/env python3
"""screens_page.py — the page Sander judges the screens on, for tests/screens.py (FINDINGS Addendum 103).

One HTML file with everything in it, for a small screen or a large one: first the screens that changed, old and new beside each other with
the changes in words, then the remarks of whoever made the page, then all other screens under their captions. No script, nothing fetched."""
import base64
import html
from dataclasses import dataclass, field

import screens_pic as pic


@dataclass
class Entry:
    """one screen on the page"""
    name: str
    caption: str
    chapter: str
    old: list                                               # the approved picture, None for a new screen
    new: list
    wrong: list                                             # what the second look found
    where: list = field(default_factory=list)
    words: list = field(default_factory=list)
    number: int = 0
    remark: str = ""
    why: str = ""                                           # what changed on it and why, in plain words


STYLE = """
/* a contact sheet: every picture at the panel's own 480 pixels, two in a row where they fit */
:root { --ground: #e9edf1; --ink: #141a21; --quiet: #54616e; --line: #c3ccd5; --frame: #0a0d12; --flag: #8a5200; --flag-ground: #ffeccc;
  --text: system-ui, sans-serif; --label: ui-monospace, monospace }
@media (prefers-color-scheme: dark) { :root { --ground: #161b21; --ink: #e8edf2; --quiet: #9dabb8; --line: #36414c; --frame: #050709; --flag: #ffbe4d;
  --flag-ground: #3a2a0c; color-scheme: dark } }
* { box-sizing: border-box }
body { margin: 0; background: var(--ground); color: var(--ink); font: 1rem/1.5 var(--text) }
main { max-width: 1052px; margin: 0 auto; display: grid; gap: 2.5rem; padding: 2rem 16px 4rem }
header, section { display: grid; gap: 1rem; min-width: 0 }
h1 { margin: 0; font-size: 1.75rem; line-height: 1.2 }
h2 { margin: 0; font-size: 1.2rem; line-height: 1.3; border-bottom: 1px solid var(--line); padding-bottom: .4rem }
p { margin: 0; max-width: 65ch }
.sheet { display: grid; grid-template-columns: repeat(auto-fill, minmax(min(100%, 480px), 1fr)); gap: 1.75rem 1.5rem }
figure { margin: 0; display: grid; gap: .6rem; align-content: start; min-width: 0 }
.screen { display: block; width: 100%; max-width: 510px; height: auto; background: var(--frame); border: 6px solid var(--frame); border-radius: 6px; image-rendering: pixelated }
figcaption, .remarks li { display: grid; grid-template-columns: 2.2rem 1fr; gap: 0 .3rem }
.number { font: 700 1rem/1.5 var(--label) }
.name { grid-column: 2; font: .78rem/1.5 var(--label); color: var(--quiet) }
.remark { grid-column: 2; margin-top: .4rem; padding: .5rem .7rem; background: var(--flag-ground); color: var(--flag); border-radius: 4px }
.pair { display: grid; grid-template-columns: repeat(auto-fill, minmax(min(100%, 480px), 1fr)); gap: .75rem 1.5rem }
.pair div { display: grid; gap: .3rem; min-width: 0 }
.pair span { font: .78rem/1.4 var(--label); color: var(--quiet) }
ul { margin: 0; padding-left: 1.2rem; max-width: 75ch; display: grid; gap: .35rem }
.remarks { list-style: none; padding: 0 }
.code { font: 700 1.25rem/1.4 var(--label); letter-spacing: .06em }
a { color: inherit; text-underline-offset: 3px }
a:focus-visible { outline: 2px solid var(--flag); outline-offset: 2px }
"""


def read_notes(path):
    """the remarks, or the reasons of the changes: a line "NAME: text" each"""
    notes = {}
    if path:
        with open(path, encoding="utf-8") as f:
            for line in f:
                if line.strip() and not line.startswith("#"):
                    name, text = line.split(":", 1)
                    notes[name.strip()] = text.strip()
    return notes


def image(pixels, words, w=pic.W, h=pic.H):
    data = base64.b64encode(pic.png_bytes(pixels, w, h)).decode("ascii")
    return '<img class="screen" width="%d" height="%d" alt="%s" src="data:image/png;base64,%s">' % (w, h, html.escape(words, quote=True), data)


def caption(entry):
    remark = '<span class="remark">%s</span>' % html.escape(entry.remark) if entry.remark else ""
    wrong = "".join('<span class="remark">The test reads something wrong here: %s</span>' % html.escape(w) for w in entry.wrong)
    return ('<figcaption><span class="number">%d</span><span>%s</span><span class="name">%s</span>%s%s</figcaption>'
            % (entry.number, html.escape(entry.caption), html.escape(entry.name), remark, wrong))


def single(entry):
    return '<figure id="%s">%s%s</figure>' % (entry.name, image(entry.new, entry.caption), caption(entry))


def changed(entry):
    """old, new and what is different, in words and lit up"""
    if not entry.old:
        return '<figure id="%s">%s%s<p>This screen is new. %s</p></figure>' % (entry.name, image(entry.new, entry.caption), caption(entry), html.escape(entry.why))
    both, w, h = pic.side_by_side(entry.old, entry.new)
    difference = [c for y in range(h) for c in both[y * w + w - pic.W:(y + 1) * w]]
    pictures = "".join('<div><span>%s</span>%s</div>' % (word, image(pixels, word + ": " + entry.caption))
                       for word, pixels in (("as it was", entry.old), ("new", entry.new), ("what is different, lit up", difference)))
    words = "".join("<li>%s</li>" % html.escape(t) for t in ["Different in: " + ", ".join(entry.where)] + entry.words)
    why = "<p><b>%s</b></p>" % html.escape(entry.why) if entry.why else ""
    return '<figure id="%s">%s%s<div class="pair">%s</div><ul>%s</ul></figure>' % (entry.name, caption(entry), why, pictures, words)


def chapters(entries):
    """the pictures under their chapters' titles, in the set's order"""
    out, last = [], None
    for e in entries:
        if e.chapter != last:
            out.append((e.chapter, []))
            last = e.chapter
        out[-1][1].append(e)
    return out


def write(path, entries, notes, code):
    """the page; `code` is made from its pictures, and an approval has to name it (tests/screens.py approve)"""
    for number, e in enumerate(entries, 1):
        e.number, e.remark = number, notes.get(e.name, "")
    new = [e for e in entries if e.old != e.new]
    first = all(e.old is None for e in entries)             # nothing approved yet: all of it is the book, not a change
    question = "They count as right until you say otherwise. If one is wrong, give its number and what you expect there."
    if new and not first:
        question = "%d changed. Look at old and new: which numbers are right, and which are not?" % len(new)
    parts = ["<header><h1>The screens of your MDJ</h1><p>%d pictures, drawn by the player's own program from made-up tracks. Only the colours can look a little "
             "different on the unit's panel.</p><p>%s</p><p>The code of this page is <span class=\"code\">%s</span>. It is made from these pictures. Please name it "
             "in your answer: then your answer counts for these pictures and for no others.</p></header>" % (len(entries), question, code)]
    if new and not first:
        parts.append("<section><h2>Changed</h2>%s</section>" % "".join(changed(e) for e in new))
    marked = [e for e in entries if e.remark]
    if marked:
        rows = "".join('<li><a class="number" href="#%s">%d</a><span>%s</span></li>' % (e.name, e.number, html.escape(e.remark)) for e in marked)
        parts.append('<section><h2>What looked wrong or unclear</h2><ul class="remarks">%s</ul></section>' % rows)
    for title, group in chapters([e for e in entries if first or e not in new]):
        parts.append('<section><h2>%s</h2><div class="sheet">%s</div></section>' % (html.escape(title), "".join(single(e) for e in group)))
    with open(path, "w", encoding="utf-8") as f:
        f.write('<!doctype html>\n<meta charset="utf-8">\n<meta name="viewport" content="width=device-width, initial-scale=1">\n'
                '<title>MDJ Screens</title>\n<style>%s</style>\n<main>\n%s\n</main>\n' % (STYLE, "\n".join(parts)))
