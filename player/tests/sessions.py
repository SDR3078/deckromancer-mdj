#!/usr/bin/env python3
"""sessions.py — two players play every scripted session, and what comes of it is compared: the sound, the log, the pictures, the exit code.

  sessions.py WORK OLD NEW [--jobs N]     two programs of the player, for this computer or for the unit (those run under qemu-arm). Names each
                                          session that is not the same, and keeps what both said below WORK
  sessions.py --selftest WORK PLAYER      a player beside itself, and beside itself with one setting changed

For a clean-up that should change nothing. Every tests/testdata/sim_*.txt is played with the synthetic track and from a synthetic stick, as each of
the three kinds of unit, 426 sessions. It shows that nothing went badly wrong, never that all is right: of 60 mistakes planted in release A64's
player it noticed 10. Not compared are the times and the memory in the log, which differ from run to run. The exit code is 1 when a session differs,
or was not played.
FINDINGS Addendum 108 §3."""
import concurrent.futures, os, re, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "testdata")
TRACK = [os.path.join(DATA, f) for f in ("synth_caseD_lame.mp3", "synth_caseD.DAT", "synth_caseD.EXT")]
UNITS = ("0x0d", "0x05", "0x01")                                 # an MDJ-900 with its ring of lights, one with an LCD, an MDJ-1000 (src/common/mdj_jogring.h)
NOT_THESE = ("prolink", "twoaddr", "claim", "cpu")               # these want network ports, a second address or an hour
SHOWN = {"MDJ_SIM_TRACE": "1", "MDJ_SIM_RDTRACE": "1", "MDJ_SIM_FPS": "5", "LC_ALL": "C"}
DIFFERS_BY_ITSELF = re.compile(r"(?:rss|peak|locked|counted) \d+ kB|\d+\.\d\d s on the main loop|(?:opened )?in \d+\.\d\d s|went on \d+ time|copy to the panel.*"
                               r"|\d+ us\b|\d+\.\d ms")


def scripts():
    names = [m.group(1) for m in (re.fullmatch(r"sim_(\w+)\.txt", f) for f in os.listdir(DATA)) if m]
    return [f"sim_{n}.txt" for n in sorted(names) if n not in NOT_THESE]


def for_the_unit(player):
    with open(player, "rb") as f:
        return f.read(20)[18:20] == b"\x28\x00"                  # (an ELF file for an ARM processor)


def played(player, script, stick, unit, folder):
    """what this player makes of a session: {"exit code", "sound", "log", "pictures"}"""
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    if stick:
        shutil.copytree(stick, os.path.join(folder, "stick"))    # (a copy of its own: the player writes on it)
        source = ["--stick", "stick"]
    else:
        source = ["--stick", "none", "--track", *TRACK]
    command = (["qemu-arm-static"] if for_the_unit(player) else []) + [player, "--sim", "sound.raw", os.path.join(DATA, script), "--shots", "."]
    try:
        r = subprocess.run(command + ["--unit", unit] + source, cwd=folder, env={**os.environ, **SHOWN}, stdout=subprocess.DEVNULL,
                           stderr=subprocess.PIPE, timeout=300)
        code, log = r.returncode, r.stderr.decode("utf-8", "replace")
    except subprocess.TimeoutExpired:
        code, log = "none in five minutes", ""
    log = DIFFERS_BY_ITSELF.sub("#", log)
    with open(os.path.join(folder, "log.txt"), "w", encoding="utf-8") as f:
        f.write(log)
    pictures = {f: content(folder, f) for f in sorted(os.listdir(folder)) if f.endswith(".ppm")}
    return {"exit code": code, "sound": content(folder, "sound.raw"), "log": log, "pictures": pictures}


def content(folder, name):
    path = os.path.join(folder, name)
    if not os.path.exists(path):
        return None
    with open(path, "rb") as f:
        return f.read()


def compared(work, players, sessions, jobs):
    """the sessions that are not the same with both players, or that one of them does not play at all, each in a line that says so"""
    stick = os.path.join(work, "stick")
    if not os.path.isdir(stick):
        subprocess.run([sys.executable, "-I", "-B", os.path.join(HERE, "synth_stick.py"), stick, "--long", "120"], check=True, stdout=subprocess.DEVNULL)

    def one(session):
        script, source, unit = session
        folders = [os.path.join(work, f"{script[4:-4]}.{source}.{unit}", side) for side in ("old", "new")]
        old, new = (played(p, script, stick if source == "stick" else None, unit, f) for p, f in zip(players, folders))
        different = [what for what in old if old[what] != new[what]]
        if not old["sound"] or not new["sound"]:
            return f"{script}, {source}, unit {unit}: not played, no sound from {'the old player' if not old['sound'] else 'the new one'} (exit code " \
                   f"{old['exit code'] if not old['sound'] else new['exit code']})"
        if not different:
            shutil.rmtree(os.path.dirname(folders[0]))
        return f"{script}, {source}, unit {unit}: not the same {', '.join(different)}" if different else ""

    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        return [line for line in pool.map(one, sessions) if line]


def all_sessions():
    return [(script, source, unit) for script in scripts() for source in ("track", "stick") for unit in UNITS]


def selftest(work, player):
    """a short session with the player beside itself, and beside itself with MASTER TEMPO on"""
    os.makedirs(work, exist_ok=True)
    settings, other = os.path.join(work, "settings.txt"), os.path.join(work, "other_player")
    with open(settings, "w") as f:
        f.write("master_tempo=1\n")
    with open(other, "w") as f:
        f.write(f"#!/bin/sh\nexec '{player}' \"$@\" --settings '{settings}'\n")
    os.chmod(other, 0o755)
    one = [("sim_session.txt", "track", "0x0d")]
    same, different, none = (compared(work, players, one, 1) for players in ((player, player), (player, other), ("/bin/false", "/bin/false")))
    good = not same and len(different) == 1 and "sound" in different[0] and "pictures" in different[0] and "not played" in " ".join(none)
    print("\n".join(same + different + none))
    print("SESSIONS SELFTEST " + ("PASSED: the same beside itself, another sound and other pictures with one setting changed; a program that plays "
                                  "nothing is told" if good else "FAILED"))
    return 0 if good else 1


def main(arguments):
    if len(arguments) == 3 and arguments[0] == "--selftest":
        return selftest(*map(os.path.abspath, arguments[1:]))
    jobs = 2
    if arguments[-2:-1] == ["--jobs"]:
        jobs = max(1, int(arguments[-1]))
        arguments = arguments[:-2]
    if len(arguments) != 3 or any(a.startswith("-") for a in arguments):
        print(__doc__)
        return 64
    work, *players = map(os.path.abspath, arguments)
    os.makedirs(work, exist_ok=True)
    different = compared(work, players, all_sessions(), jobs)
    print("\n".join("  " + line for line in different))
    print(f"{len(all_sessions())} sessions, {len(different)} not the same" + (f": both logs of each are below {work}" if different else ""))
    return 1 if different else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
