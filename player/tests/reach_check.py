#!/usr/bin/env python3
"""reach_check.py — what the player's threads can reach: gcc writes down who calls whom (-fcallgraph-info).

  - Every function outside the player that a path from the audio thread or from the 1 ms reader leads to must stand on the lists
    below with a reason. No path may lead to malloc or free (SAFETY D5): tests/clang_check.py judges the same of the source; this
    is another compiler's view, and it has the reader, with what each of its keys does (act_deck_key).
  - Each function of the player that prints on such a path has its reason there too.
  - So has each part of the player's state (app_t) that a function on such a path names. The settings are not the reader's: the main loop writes
    them without the deck lock, and the reader has a copy of the two that its keys need (app_rd_settings).
  - Only the main loop asks without the deck lock whether there is a deck (app_has_deck), and it may because only the main loop
    puts one there or takes it away: no other thread's path may lead to that question or to a function that sets the pointer.
  - A save's job (app_save_job) works on a copy, while the main loop goes on with the player: it may name no part of the player's state
    but those on SAVE_TOUCHES.

  reach_check.py WORK              compiles the player (nothing is linked) and compares; run in player/
  reach_check.py --selftest WORK   plants mistakes in a copy, a malloc and a question for the deck among them; each must be found

A function that is new on a path is a finding, also a harmless one: read what it does in musl and in Linux 2.6.31, then list it
with that reason. One that is no longer reached is a finding too, so that the lists stay true. The last line has the lists' sizes,
which verify.sh pins.
What it does not see: a call through a pointer (the functions that make one are listed, and what they are given are roots of
their own). Which keys the reader may act on is held by rdmain_test [8], which counts the allocator's and the prints' calls of
each as it runs too. FINDINGS Addendum 101."""
import collections, glob, os, re, shutil, subprocess, sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import csrc

MP3 = ["src/mp3/%s.c" % n for n in ("bit", "fixed", "frame", "huffman", "layer12", "layer3", "stream", "synth", "timer", "version")]
SAYS = "prints the lines said under the deck lock (app_mx_unlock_say): this thread says none there"
AUDIO = {
    "clock_gettime": "the clock", "getrusage": "its own CPU time, once a second and only while a recording runs",
    "pthread_self": "its own name", "pthread_equal": "compares two names", "pthread_setschedparam": "its priority, once at its start",
    "pthread_mutex_lock": "the deck lock, with priority inheritance", "pthread_mutex_unlock": "the deck lock let go",
    "usleep": "waits a second for a card that does not open, 2 ms after two writes that took nothing", "strerror": "the words of an errno, from a table", "__errno_location": "errno",
    "open": "the sound card opened again", "close": "the sound card closed", "fcntl": "the main card made to wait for room, the digital output never to",
    "fstat": "the opened device's number (the device guard)", "gnu_dev_major": "a device number's parts", "gnu_dev_minor": "a device number's parts",
    "ioctl": "the sound driver and the control driver", "memcpy": "copies", "memmove": "copies", "memset": "fills", "strcmp": "compares",
    "vsnprintf": "a log line into the ring's slot: musl's FILE for it is its own, with no lock",
    "fprintf": SAYS, "fwrite": SAYS, "vfprintf": "app_au_say on another thread; on this one the line goes into the ring",
}
READER = {
    "nanosleep": "waits for its next period when the clock's own wait is refused", "usleep": "a millisecond until the lock is free, at its start", "__errno_location": "errno",
    "getrusage": AUDIO["getrusage"], "pthread_self": "its own name", "pthread_equal": "compares two names",
    "pthread_setschedparam": "its priority, once at its start", "pthread_mutex_trylock": "the deck lock tried, never waited for",
    "pthread_mutex_unlock": "the deck lock let go", "memcpy": "copies", "memset": "fills",
    "getenv": "the sim's trace (a->simu.sim)", "vsnprintf": "app_fprintf's buffer under the lock; for this thread a line is only counted",
    "vfprintf": "app_fprintf on another thread; for this one a line is only counted", "fprintf": SAYS, "fwrite": SAYS,
}
# the functions of the player that print on such a path, and why each may
AUDIO_PRINTS = {"app_au_say": AUDIO["vfprintf"], "app_mx_unlock_say": SAYS}
READER_PRINTS = {"app_rd_step": "the simulator's trace alone (the check source.reader_rules)", "app_fprintf": READER["vfprintf"], "app_mx_unlock_say": SAYS}
PRINTS = {"app_fprintf", "fprintf", "vfprintf", "fwrite"}       # (the others stand on no list: whoever reaches one is told so)
# the parts of the player's state that they name (each stands for all that is in it), and why they may
AUDIO_TOUCHES = {"au": "its own part, with the words that it shares with the main loop", "dk": "the deck and the last key: under the deck lock",
                 "cfg.set.audio_period": "the buffer to open", "cfg.set.audio_periods": "the buffer to open", "cfg.set.audio_rewind": "may a jump take sound back",
                 "cfg.set.audio_tune": "for a line of the log", "ui.have_out": "are there outputs", "ui.out": "the outputs' switches"}
READER_TOUCHES = {"dk": "the deck, and what a key does to it: under the deck lock", "inp": "its own part: what it has read, its mailbox, its copies",
                  "net.sync": "whom the deck follows, and the others told: under the deck lock", "net.wait": "a deck that waits for the beat: under the deck lock",
                  "rec.jr": "the jog's recorder", "simu.sim": "is this the simulator", "ui.out": "the control device, which it reads and lights"}
# the thread: (its function and those it is given as pointers, what it may reach, who prints there, what calls through a pointer, what of the
# player's state is named there)
THREADS = {
    "the audio thread": (["audio_thread", "mdj_alsa_write_frames", "audio_hp_on"], AUDIO, AUDIO_PRINTS, ["mdj_alsa_settle", "mdj_out_ioctl"], AUDIO_TOUCHES),
    "the 1 ms reader": (["app_reader", "app_rd_dev_step", "app_rd_dev_led", "app_rd_dev_stop", "app_rd_dev_failed", "app_rd_dev_busy",
                         "app_rd_dev_pace", "app_rd_dev_tick"], READER, READER_PRINTS, ["mdj_rd_led_flush", "mdj_rd_loop", "mdj_rd_wait"],
                         READER_TOUCHES),
}

# what a save's job names of the player's state, and why it may
SAVE_TOUCHES = {"sv.now": "the copy that it writes, and what became of it", "sv.job": "its own words: is it to stop, is it done", "sv.locked": "the kernel has locked the stick",
                "usb.stick": "where the stick is mounted, which nobody changes", "usb.stick_fs": "a FAT? Set as it is mounted, which waits for the job",
                "simu.sim": "is this the simulator", "proc.main_th": "is this the main loop itself, for no thread could start"}

# read behind the preprocessor, where no macro hides anything, statement by statement (csrc.py), so that no layout does: a thread's start or
# a job's, and the name of the function it is given; the deck's pointer set, or its address (or that of the struct it is in) handed on, by
# which it can be set
STARTS = re.compile(r'\bmdj_(?:thread|job)_start_\([^;]*?"(\w+)"\)')
SETS_THE_DECK = re.compile(r"(?:->|\.)\s*deck\s*=(?!=)|(?<!&)&[\s(]*(?:\w+\s*\*\s*\)\s*)?\w+[\s)]*->\s*dk\s*(?:\.\s*deck\s*)?[,);]")
GCC = ["gcc", "-O0", "-w", "-std=gnu11", "-fwrapv", "-fno-stack-protector", "-DHAVE_CONFIG_H", "-Isrc/mp3"]

def call_graph(work, folder="."):
    """({function: what it calls}, the player's own functions, those that call through a pointer), or the compiler's words"""
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    for c in ["src/mdj_player.c"] + MP3:
        r = subprocess.run(GCC + ["-fcallgraph-info", "-c", "-o", os.path.join(work, os.path.basename(c)[:-2] + ".o"), c], cwd=folder,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if r.returncode: raise SystemExit(f"  FAIL  {c} does not compile\n{r.stdout[-1500:]}")
    short = lambda n: re.sub(r"\.(constprop|isra|part|cold).*", "", n.split(":")[-1])
    calls, own, by_pointer = collections.defaultdict(set), set(), set()
    for f in glob.glob(os.path.join(work, "*.ci")):
        with open(f, encoding="utf-8", errors="replace") as h: lines = h.read().split("\n")
        for l in lines:
            m = re.match(r'edge: \{ sourcename: "([^"]+)" targetname: "([^"]+)"', l)
            if m and short(m.group(2)) == "__indirect_call": by_pointer.add(short(m.group(1)))
            elif m: calls[short(m.group(1))].add(short(m.group(2)))
            m = re.match(r'node: \{ title: "([^"]+)"(.*)', l)
            if m and "ellipse" not in m.group(2): own.add(short(m.group(1)))
    return calls, own, by_pointer

def reached(roots, calls):
    """{function: the one that calls it}, by the shortest way from the roots"""
    way, left = {r: None for r in roots}, collections.deque(roots)
    while left:
        a = left.popleft()
        for b in sorted(calls.get(a, ())):
            if b not in way: way[b] = a; left.append(b)
    return way

def source(folder):
    """the player as the preprocessor hands it to the compiler: one text, its macros written out, its comments gone"""
    r = subprocess.run(GCC + ["-E", "-P", "src/mdj_player.c"], cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors="replace")
    if r.returncode: raise SystemExit(f"  FAIL  the player does not go through the preprocessor\n{r.stderr[-1500:]}")
    return r.stdout

def parts_of_the_state(text):
    """the names of the structs that app_t is made of, from its own declaration"""
    end = text.index("} app_t;")
    depth, at = 1, end
    while depth: at -= 1; depth += {"}": 1, "{": -1}.get(text[at], 0)
    parts, depth = [], 0
    for m in re.finditer(r"\{|\}\s*(\w*)", text[at + 1:end]):
        depth += 1 if m[0] == "{" else -1
        if not depth and m[1]: parts.append(m[1])
    return parts

def touched(way, own, statements, parts):
    """{what of the player's state is named, down to its third name: a function on this way that names it}, through any pointer to that state"""
    pointers = collections.defaultdict(set)         # (of each function its own, and under "" those of the whole file)
    for s in statements: pointers[s.function or ""] |= set(re.findall(r"\bapp_t\s*\*\s*(?:const\s+)?(\w+)", s.text))
    out = {}
    for s in statements:
        if s.function not in way or s.function not in own: continue
        through = "|".join([rf"\b{p}" for p in pointers[s.function] | pointers[""]] + [r"\(app_t\s*\*\s*\)\s*\w+\s*\)"])
        for m in re.finditer(rf"(?:{through})\s*->\s*((?:{'|'.join(parts)})\b(?:\s*\.\s*\w+){{0,2}})", s.text): out[re.sub(r"\s", "", m[1])] = s.function
    return out

def stands_for(listed, name):
    return (name + ".").startswith(listed + ".")

def way_to(name, way):
    """NAME <- its caller <- ... <- the root"""
    path = [name]
    while way[path[-1]]: path.append(way[path[-1]])
    return " <- ".join(path)

def for_the_main_loop(calls, own, statements):
    """(what is wrong, the threads, the main loop's own functions): no thread leads to the question for the deck, or to who sets its pointer"""
    threads = sorted({name for s in statements for name in STARTS.findall(s.text)})
    setting = {s.function for s in statements if SETS_THE_DECK.search(s.text)}
    main_loops = sorted(setting | {"app_has_deck"})
    wrong = [f"{name} is not in the source any more" for name in threads + ["app_has_deck"] if name not in own]
    if not setting or not threads: wrong.append("no thread's start, or no function that sets the deck's pointer: are the words for them still right (STARTS, SETS_THE_DECK)?")
    for thread in threads:
        roots = next((roots for roots, *_rest in THREADS.values() if thread in roots), [thread])
        way = reached(roots, calls)
        wrong += [f"{thread}, a thread of its own, leads to {name}, which is the main loop's: {way_to(name, way)}" for name in main_loops if name in way]
    return wrong, threads, main_loops

def findings(work, folder="."):
    """(what is wrong, the sizes of the lists in the words that verify.sh pins)"""
    calls, own, by_pointer = call_graph(work, folder)
    text = source(folder)
    statements, parts = csrc.statements(text, "the player behind the preprocessor"), parts_of_the_state(text)
    wrong = []
    for thread, (roots, allowed, prints, pointers, touches) in THREADS.items():
        way = reached(roots, calls)
        wrong += [f"{thread}: {r} is not in the source any more" for r in roots if r not in own]
        wrong += [f"{thread} reaches {f}: {way_to(f, way)}" for f in sorted(n for n in way if n not in own and n not in allowed)]
        wrong += [f"{thread} no longer reaches {f}: take it off its list" for f in sorted(allowed) if f not in way]
        printing = {n for n in way if n in own and calls[n] & PRINTS}
        wrong += [f"{thread} prints in {f}: {way_to(f, way)}" for f in sorted(printing - set(prints))]
        wrong += [f"{thread} no longer prints in {f}: take it off its list" for f in sorted(set(prints) - printing)]
        through = sorted(n for n in way if n in by_pointer)
        if through != sorted(pointers): wrong.append(f"{thread} calls through a pointer in {through}, listed are {sorted(pointers)}")
        names = touched(way, own, statements, parts)
        wrong += [f"{thread} touches {n} of the player's state: {way_to(f, way)}" for n, f in sorted(names.items()) if not any(stands_for(t, n) for t in touches)]
        wrong += [f"{thread} no longer touches {t} of the player's state: take it off its list" for t in touches if not any(stands_for(t, n) for n in names)]
    way = reached(["app_save_job"], calls)
    names = touched(way, own, statements, parts)
    wrong += [f"a save's job touches {n} of the player's state: {way_to(f, way)}" for n, f in sorted(names.items()) if not any(stands_for(t, n) for t in SAVE_TOUCHES)]
    wrong += [f"a save's job no longer touches {t} of the player's state: take it off its list" for t in SAVE_TOUCHES if not any(stands_for(t, n) for n in names)]
    # a callback of the reader's that is new must become a root
    named = csrc.Source(os.path.join(folder, "src")).functions("app_rd_dev_")
    wrong += [f"the 1 ms reader: {f} is a callback that is not on the list" for f in sorted(named - set(THREADS["the 1 ms reader"][0]))]
    more, threads, main_loops = for_the_main_loop(calls, own, statements)
    pointers = sum(len(through) for _roots, _allowed, _prints, through, _touches in THREADS.values())
    prints = len(AUDIO_PRINTS) + len(READER_PRINTS)
    return wrong + more, (f"{len(AUDIO)} functions allowed to the audio thread, {len(READER)} to the 1 ms reader, {pointers} that call through a pointer, "
                          f"{prints} that print; {len(AUDIO_TOUCHES)} and {len(READER_TOUCHES)} parts of the player's state, {len(SAVE_TOUCHES)} to a save's job; "
                          f"{len(threads)} threads, none leads to {', '.join(main_loops)}, which are the main loop's")

# (what is planted, the function that gets it as its first statement ("": a function of its own), the code, words of the finding)
PLANTS = [
    ("a malloc in a function that the render calls", "mdj_stut_loop", "free(malloc(4));", "reaches malloc"),
    ("a print on the audio thread", "audio_thread", 'puts("planted");', "reaches puts"),
    ("a malloc in a key of the reader's", "act_deck_key", "free(malloc(4));", "reaches malloc"),
    ("a name copied where a hot cue is pressed", "app_hot_press", 'free(strdup("planted"));', "reaches strdup"),
    ("a message on the screen by a key of the reader's", "app_cue_press", 'app_toast(a, "PLANTED");', "reaches clock_gettime"),
    ("a line said by a key of the reader's", "app_play_press", 'fprintf(stderr, "planted\\n");', "prints in app_play_press"),
    ("a line said by a loop", "mdj_loop_in", 'fprintf(stderr, "planted %d\\n", 1);', "prints in mdj_loop_in"),
    ("a line printed in the reader's loop", "mdj_rd_loop", 'printf("planted %d", 1);', "reaches printf"),
    ("a line said as the reader begins", "app_reader", 'fprintf(stderr, "planted %d\\n", 1);', "prints in app_reader"),
    ("a file opened by the reader's wait", "mdj_rd_wait", '{ extern int creat(const char*,unsigned); creat("x",0); }', "reaches creat"),
    ("a setting read past the reader's copy, by one of its keys", "app_hot_press", "if(a->cfg.set.beatjump) return 0;", "touches cfg.set.beatjump of the player's state: app_hot_press"),
    ("the settings' whole part handed on, by another", "act_auto_loop", "{ void*planted=&a->cfg; (void)planted; }", "touches cfg of the player's state: act_auto_loop"),
    ("... and through the pointer that is there for a signal", "app_cue_press", "if(g_app->cfg.set.hotcue_bank) return;", "touches cfg.set.hotcue_bank of the player's state: app_cue_press"),
    ("the audio thread reads a fifth setting", "app_au_wrote", "if(a->cfg.set.beatjump) return;", "touches cfg.set.beatjump of the player's state: app_au_wrote"),
    ("a new callback of the reader's", "", "static void app_rd_dev_planted(void*ctx){ (void)ctx; }", "app_rd_dev_planted is a callback"),
    ("the track loader's thread asks whether there is a deck", "app_ld_thread", "if(app_has_deck(arg)) return 0;", "app_ld_thread, a thread of its own, leads to app_has_deck"),
    ("the LINK job takes the deck away", "app_link_job", "app_unload(arg);", "app_link_job, a thread of its own, leads to app_unload"),
    ("a save's job takes the deck away", "app_save_job", "((app_t*)arg)->dk.deck=0;", "app_save_job, a thread of its own, leads to app_save_job"),
    ("a save's job reads a setting past its copy", "app_save_settings", "if(a->cfg.set.zoom_i) return;", "touches cfg.set.zoom_i of the player's state: app_save_settings"),
    ("a save's job says itself that a write has failed", "app_save_files", 'app_toast(a, "PLANTED");', "touches ui.toast of the player's state: app_toast"),
    ("the LINK job sets the pointer itself, with blanks in it", "app_link_job", "app_t*planted=arg; planted->dk . deck = 0;", "app_link_job, a thread of its own, leads to app_link_job"),
    ("the same through a macro", "app_link_job", "MDJ_STORE(((app_t*)arg)->dk.deck,0);", "app_link_job, a thread of its own, leads to app_link_job"),
    ("the same through another name for what the pointer is in", "app_link_job", "app_t*planted=arg; memset(&planted->dk,0,sizeof planted->dk);",
     "app_link_job, a thread of its own, leads to app_link_job"),
]

def planted(folder, function, code):
    """a copy of the source in folder, with this in it"""
    shutil.rmtree(folder, ignore_errors=True)
    shutil.copytree("src", os.path.join(folder, "src"))
    source = csrc.Source(os.path.join(folder, "src"))
    if function: csrc.put_first(source, function, code)
    else: source.put("mdj_player.c", source.texts["mdj_player.c"] + "\n" + code + "\n")
    source.save()

def selftest(work):
    bad = 0
    for what, function, code, words in PLANTS:
        folder = os.path.join(work, "planted")
        planted(folder, function, code)
        found = [w for w in findings(os.path.join(work, "graph"), folder)[0] if words in w]
        print(f"  {'ok  ' if found else 'FAIL'}  {what}: {found[0] if found else 'not found'}")
        bad += not found
    print(f"REACH SELFTEST {'FAILED' if bad else 'PASSED'}: {len(PLANTS) - bad} of {len(PLANTS)} planted calls found")
    return 1 if bad else 0

def main(arguments):
    if len(arguments) == 2 and arguments[0] == "--selftest": return selftest(arguments[1])
    if len(arguments) != 1 or arguments[0].startswith("-"): print(__doc__); return 64
    wrong, sizes = findings(arguments[0])
    print("\n".join("  FAIL  " + w for w in wrong))
    print(f"REACH {'WRONG' if wrong else 'RIGHT'}: {sizes}")
    return 1 if wrong else 0

if __name__ == "__main__":
    try: sys.exit(main(sys.argv[1:]))
    except csrc.Unreadable as why: sys.exit(f"  FAIL  {why}")
