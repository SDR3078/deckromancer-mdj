#!/usr/bin/env python3
"""initramfs.py OUT.cpio.gz PROGRAMS TESTDATA ROOTFS — the emulated machine's files, as one archive the kernel unpacks into memory.

PROGRAMS is build.sh's folder, TESTDATA the tree's player/tests/testdata, ROOTFS the unpacked files of Gemini's own firmware: its BusyBox and
its C library run init.sh, as they run our boot scripts on the unit. The archive is written here directly, so no device node has to be made."""
import gzip
import os
import stat
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
COMMANDS = "sh cat cp dmesg echo grep ifconfig mkdir mount reboot rm sync".split()


class Archive:
    """a "newc" cpio archive"""

    def __init__(self):
        self.out = bytearray()
        self.names = set()

    def entry(self, name, mode, data=b"", device=(0, 0)):
        path = name.encode() + b"\0"
        fields = (len(self.names) + 1, mode, 0, 0, 1, 0, len(data), 0, 0, *device, len(path), 0)
        self.out += b"070701" + "".join(f"{field:08x}" for field in fields).encode() + path
        self.out += b"\0" * (-len(self.out) % 4)
        self.out += data
        self.out += b"\0" * (-len(self.out) % 4)
        self.names.add(name)

    def folder(self, name):
        parts = name.split("/")
        for end in range(1, len(parts) + 1):
            path = "/".join(parts[:end])
            if path and path not in self.names:
                self.entry(path, stat.S_IFDIR | 0o755)

    def file(self, name, source, mode=0o644):
        self.folder(os.path.dirname(name))
        with open(source, "rb") as f:
            self.entry(name, stat.S_IFREG | mode, f.read())

    def link(self, name, target):
        self.folder(os.path.dirname(name))
        self.entry(name, stat.S_IFLNK | 0o777, target.encode())

    def device(self, name, major, minor):
        self.folder(os.path.dirname(name))
        self.entry(name, stat.S_IFCHR | 0o666, device=(major, minor))

    def tree(self, name, source):
        for folder, folders, files in os.walk(source):
            folders.sort()
            inside = os.path.relpath(folder, source)
            here = name if inside == "." else f"{name}/{inside}"
            self.folder(here)
            for file in sorted(files):
                path = os.path.join(folder, file)
                self.file(f"{here}/{file}", path, os.stat(path).st_mode & 0o777)

    def write(self, out):
        self.entry("TRAILER!!!", 0)
        with gzip.open(out, "wb", compresslevel=6) as f:
            f.write(bytes(self.out))
        print(f"OLD KERNEL ARCHIVE WRITTEN: {len(self.names)} entries, {len(self.out)} bytes unpacked")


def main(out, programs, testdata, rootfs):
    a = Archive()
    for name in ("proc", "sys", "tmp", "dev"):
        a.folder(name)
    a.device("dev/console", 5, 1)
    a.device("dev/null", 1, 3)
    a.file("bin/busybox", f"{rootfs}/bin/busybox", 0o755)
    for command in COMMANDS:
        a.link(f"bin/{command}", "busybox")
    for library, name in (("ld-2.5.so", "ld-linux.so.3"), ("libc-2.5.so", "libc.so.6")):
        a.file(f"lib/{library}", f"{rootfs}/lib/{library}", 0o755)
        a.link(f"lib/{name}", library)
    a.file("init", f"{HERE}/init.sh", 0o755)
    a.tree("t", programs)
    a.tree("t/tests/testdata", testdata)
    a.write(out)


if __name__ == "__main__":
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    main(*sys.argv[1:])
