#!/usr/bin/env python3
"""gate_shell.py — reads the commands of a shell script: every word that stands where a command begins, wherever it is on its line,
and what it stands under. tools/gate_checks.py sees the checks of verify.sh with it, so that none can stand where it is not seen.

    for c in commands(text): c.word, c.at, c.line, c.after, c.under

  after    what made it a command: "\\n", ";", "&&", "||", "|", "&", "(", ")", "{", "!", or the word before it (then, do, else ...)
  under    the open constructs around it, the outermost first, each (kind, words): ("if", CONDITION), ("else", CONDITION),
           ("for", "NAME in WORDS"), ("while", CONDITION), ("case", WORD), ("function", NAME), ("{", ""), ("(", "")

Words in quotes, comments and here-documents hold no command. It is no whole shell: a script that `bash -n` accepts is read right
as far as verify.sh goes (tools/test_gate.py plants the shapes it has to know)."""
import collections, re

Command = collections.namedtuple("Command", "word at line after under")

# --- where a word ends ------------------------------------------------------------------------------------------------

def quoted_end(text, at):
    """the place after the double-quoted word that begins at `at`; a $( ) inside it may hold quotes of its own"""
    at += 1
    while text[at] != '"':
        if text[at] == "\\": at += 2
        elif text.startswith("$(", at): at = substitution_end(text, at)
        else: at += 1
    return at + 1

def substitution_end(text, at):
    """the place after the $( ... ), or the ( ... ), that begins at `at`"""
    at = text.index("(", at) + 1
    depth = 1
    while depth:
        c = text[at]
        if c == "\\": at += 2
        elif c == '"': at = quoted_end(text, at)
        elif c == "'": at = text.index("'", at + 1) + 1
        else:
            depth += (c == "(") - (c == ")")
            at += 1
    return at

def braces_end(text, at):
    """the place after the ${ ... } that begins at `at`"""
    at += 2
    while text[at] != "}":
        if text[at] == "\\": at += 2
        elif text[at] == '"': at = quoted_end(text, at)
        elif text.startswith("${", at): at = braces_end(text, at)
        elif text.startswith("$(", at): at = substitution_end(text, at)
        else: at += 1
    return at + 1

def word_end(text, at):
    while at < len(text) and text[at] not in " \t\n;&|()<>":
        if text[at] == "\\": at += 2
        elif text[at] == '"': at = quoted_end(text, at)
        elif text[at] == "'": at = text.index("'", at + 1) + 1
        elif text[at] == "`": at = text.index("`", at + 1) + 1
        elif text.startswith("${", at): at = braces_end(text, at)
        elif text.startswith("$(", at): at = substitution_end(text, at)
        elif text[at] == "=" and text[at + 1:at + 2] == "(": at = substitution_end(text, at)          # (a list: NAME=( ... ))
        else: at += 1
    return at

# --- the commands -----------------------------------------------------------------------------------------------------

HERE_DOCUMENT = re.compile(r"<<(-?)[ \t]*(['\"\\]?)(\w+)['\"]?")
FUNCTION = re.compile(r"(\w+)[ \t]*\(\)\s*\{")
ASSIGNED = re.compile(r"\w+(?:\[[^\]]*\])?\+?=")
OPERATOR = re.compile(r";;&?|;&|;|&&|\|\||\|&?|&")
REDIRECTED = re.compile(r"&>>?|<<<|[<>][<>&|]?")
BLANKS = re.compile(r"(?:[ \t]|\\\n)*")
GO_ON = ("!", "time", "do", "then", "else", "elif", "if", "while", "until", "{")               # behind these a command begins again

def after_here_documents(text, at, waiting):
    """the place behind the texts of the here-documents that the line before `at` announced"""
    for word, tabs in waiting:
        while at < len(text):
            end = text.find("\n", at)
            end = len(text) if end < 0 else end
            line = text[at:end]
            at = min(end + 1, len(text))
            if (line.lstrip("\t") if tabs else line) == word: break
    return at

def loop_head(text, at):
    """the words between a `for` and its `do`, and the place behind the `do`"""
    begin = at = BLANKS.match(text, at).end()
    while text[at] not in ";\n":
        at = substitution_end(text, at) if text.startswith("((", at) else word_end(text, at)
        at = BLANKS.match(text, at).end()
    return re.sub(r"\s*\\\n\s*", " ", text[begin:at]).strip(), re.compile(r"[;\s]*do\b").match(text, at).end()

def opened(word, text, at, end, around):
    """follows the constructs through one word in a command's place; the place to go on from"""
    if word in ("if", "while", "until"): around.append([word, "", end])
    elif word == "elif": around[-1] = ["else", around[-1][1], end]
    elif word in ("then", "do") and around and around[-1][2] is not None:
        kind, before, begin = around[-1]
        condition = text[begin:at].strip().rstrip(";").strip()
        around[-1] = [kind if kind != "else" else "if", f"{condition}, and not: {before}" if kind == "else" else condition, None]
    elif word == "else": around[-1] = ["else", around[-1][1], None]
    elif word in ("for", "select"):
        words, end = loop_head(text, end)
        around.append(["for", words, None])
    elif word == "case":
        head = re.compile(r"\s*(.*?)\s+in\b", re.S).match(text, end)
        around.append(["case", head.group(1), None])
        return head.end()
    elif word == "{": around.append(["{", "", None])
    elif word in ("fi", "done", "esac", "}") and around: around.pop()
    return end

def commands(text, at=0):
    """every command of the text from `at` on, in order"""
    around, waiting, begins, skip, line_at, line = [], [], "\n", False, at, text.count("\n", 0, at) + 1
    while at < len(text):
        c = text[at]
        if c == "\n":
            at = after_here_documents(text, at + 1, waiting)
            waiting, begins = [], "\n"
        elif c in " \t": at += 1
        elif text.startswith("\\\n", at): at += 2
        elif c == "#": at = text.find("\n", at) if "\n" in text[at:at + 100000] else len(text)
        elif c == "<" and text.startswith("<<", at) and not text.startswith("<<<", at):
            m = HERE_DOCUMENT.match(text, at)
            waiting.append((m.group(3), bool(m.group(1))))
            at = m.end()
        elif REDIRECTED.match(text, at): at, skip = REDIRECTED.match(text, at).end(), True
        elif OPERATOR.match(text, at):
            m = OPERATOR.match(text, at)
            at, begins = m.end(), m.group(0)
        elif c == "(":
            around.append(["(", "", None])
            at, begins = at + 1, "("
        elif c == ")":
            pattern = not around or around[-1][0] != "("                         # (the end of a pattern of `case`)
            if not pattern: around.pop()
            at, begins = at + 1, ")" if pattern else ""
        else:
            named = FUNCTION.match(text, at) if begins else None
            if named:
                around.append(["function", named.group(1), None])
                at, begins = named.end(), "{"
                continue
            end = word_end(text, at)
            word = text[at:end]
            if skip: skip = False
            elif begins and not is_pattern(text, end, around):
                if ASSIGNED.match(word): pass                                    # (NAME=VALUE before a command)
                else:
                    line += text.count("\n", line_at, at)
                    line_at = at
                    here = tuple((kind, words) for kind, words, _begin in around)
                    went_on = opened(word, text, at, end, around)
                    if word not in GO_ON + ("for", "select", "case", "fi", "done", "esac", "}"): yield Command(word, at, line, begins, here)
                    begins = word if word in GO_ON or word in ("for", "select") else ")" if word == "case" else ""
                    end = went_on
            at = end

def is_pattern(text, end, around):
    """whether the word that ends here is a pattern of the `case` around it"""
    return bool(around) and around[-1][0] == "case" and re.compile(r"[ \t]*(?:\)|\|(?!\|))").match(text, end) is not None

def arguments(text, command, wanted):
    """the first `wanted` words behind a command, as they stand in the script, and the place behind the last one"""
    at, out = word_end(text, command.at), []
    while len(out) < wanted:
        gap = BLANKS.match(text, at).end()
        end = word_end(text, gap)
        if end == gap: break
        out.append(text[gap:end])
        at = end
    return out, at
