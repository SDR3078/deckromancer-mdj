# The old kernel: the player's tests on a machine like the unit

The unit has one ARM926 processor and a Linux kernel of 2009 (2.6.31), whose clock runs 2.34 % slow. The other tests run on
today's kernels, on several processors, with a right clock. Here 24 of them run on one emulated ARM926 under Debian's 2.6.32, and
that kernel's clock is made as slow as the unit's. So what the player asks of an old kernel is really asked of one: threads and
real-time priorities on a single processor, locks, sleeps, sockets, files and the clock.

It is run by hand, in about 14 minutes, when something changes that asks the kernel for something. It is no part of a run of
`verify.sh`, which has no such kernel; `verify.sh` only builds and packs it, and tries the judge (the checks `oldkernel.programs`,
`oldkernel.archive` and `oldkernel.judge`), so that it fits the tests of the day. FINDINGS Addendum 101.

| file | what it is |
|---|---|
| `tests.txt` | the programs, how each is built, and the line that says it passed |
| `clockreal_test.c` | the player's true time (`player/src/common/mdj_tclk.h`) on a clock that really runs slow |
| `slowclock.c` | makes the emulated kernel's clock that slow, the kernel's own way (`adjtimex`) |
| `build.sh`, `initramfs.py`, `init.sh`, `run.sh` | build the programs, pack them, run them in the machine, start it |
| `judge.py` | says from the machine's log whether each run on the list passed; `--selftest` tries it on right and spoiled logs |

## Run it
It needs `qemu-system-arm`, `setup.sh`'s toolchain, the unpacked files of Gemini's firmware (`firmware/extract_rootfs.sh` unpacks them:
BusyBox and the C library are taken from there) and the old kernel.

```bash
./build.sh TREE OUT                                                  # the programs, about a minute
python3 -I -B initramfs.py OUT.cpio.gz OUT TREE/player/tests/testdata ROOTFS
./run.sh vmlinuz-2.6.32-5-versatile OUT.cpio.gz LOG                  # 0: every program passed
```

**The kernel** is `boot/vmlinuz-2.6.32-5-versatile` out of `linux-image-2.6.32-5-versatile` 2.6.32-48squeeze6 (armel), from Debian's
archive of old releases: 1,248,624 bytes, sha256 `1af9b9649bccce019f16d9177be3d3c344585368ea60055d3407c07e30b208d2`. It is not in this tree.

## What it cannot show
- Four tests are left out, because here they fail for what this machine is and not for what the player does (tried on 2026-12-22):
  - `plnet_test` and `beatwait_test`: where a kernel only sleeps in steps of 10 ms the beat thread does not ask for its real-time
    priority, as it would have to spin for a whole step. Those tests want it granted. They run with it on one processor of a machine
    whose timers are fine in `verify.sh`'s check `threads.one_cpu`, and so do the loads with a master to follow.
  - `rdmain_test`: one of its checks reads a line back sooner than this kernel's next step. It is in `threads.one_cpu` too.
  - `linkhold_test`: it wants a load over the network to take longer than it does here, and a stick with a size.
- Its kernel sleeps in steps of 10 ms; the unit's has fine timers. How well a beat keeps its moment is not measured here.
- It has none of the unit's own parts: no sound chip, no panel, no buttons, no USB stick.
- It has a floating-point unit, which the unit has not. `verify.sh` looks for such instructions in the images itself.
