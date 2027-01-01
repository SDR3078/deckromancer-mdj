#!/usr/bin/env python3
"""screens_pic.py — the pictures of the screens as files and as pixels, for tests/screens.py (FINDINGS Addendum 103).

A picture is 480 x 272 pixels, each one the panel's own 16-bit colour (RGB565), row by row in one list. The simulator writes a PPM;
the approved pictures are PNGs with a colour table, which any viewer opens. Only the standard library is used."""
import struct
import zlib

W, H = 480, 272
PNG_HEAD = b"\x89PNG\r\n\x1a\n"


class BadPicture(Exception):
    """a file that is not a picture of a screen: the reason in words"""


def rgb565(r, g, b):
    """a colour as the panel holds it (mdj_fb.h's mdj_rgb565)"""
    return (r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3


def rgb888(c):
    """the panel's colour as the simulator writes it to a file (app_ppm_write)"""
    return (c >> 11 & 31) << 3, (c >> 5 & 63) << 2, (c & 31) << 3


def read_ppm(path):
    """a shot of the simulator"""
    with open(path, "rb") as f:
        data = f.read()
    head = b"P6\n%d %d\n255\n" % (W, H)
    if not data.startswith(head) or len(data) != len(head) + W * H * 3:
        raise BadPicture("%s is not a %dx%d PPM" % (path, W, H))
    body = data[len(head):]
    return [rgb565(*body[i:i + 3]) for i in range(0, len(body), 3)]


def chunk(kind, body):
    return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))


def png_bytes(pixels, w=W, h=H):
    """a PNG of w x h colours: a colour table and one byte a pixel, or three bytes a pixel past 256 colours"""
    table = sorted(set(pixels))
    if len(table) <= 256:
        place = {c: i for i, c in enumerate(table)}
        rows = [bytes(1) + bytes(place[c] for c in pixels[y * w:y * w + w]) for y in range(h)]
        kind, extra = 3, chunk(b"PLTE", b"".join(bytes(rgb888(c)) for c in table))
    else:
        rows = [bytes(1) + b"".join(bytes(rgb888(c)) for c in pixels[y * w:y * w + w]) for y in range(h)]
        kind, extra = 2, b""
    head = struct.pack(">IIBBBBB", w, h, 8, kind, 0, 0, 0)
    return PNG_HEAD + chunk(b"IHDR", head) + extra + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b"")


def write_png(path, pixels, w=W, h=H):
    with open(path, "wb") as f:
        f.write(png_bytes(pixels, w, h))


def png_chunks(data, path):
    """the chunks of a PNG, each length checked against what is left"""
    if not data.startswith(PNG_HEAD):
        raise BadPicture("%s is not a PNG" % path)
    at = len(PNG_HEAD)
    while at < len(data):
        if len(data) - at < 12:
            raise BadPicture("%s ends inside a chunk" % path)
        size = struct.unpack(">I", data[at:at + 4])[0]
        if size > len(data) - at - 12:
            raise BadPicture("%s has a chunk longer than the file" % path)
        yield data[at + 4:at + 8], data[at + 8:at + 8 + size]
        at += 12 + size


def read_png(path):
    """an approved picture, as png_bytes writes it: a colour table, one byte a pixel, no row filter"""
    with open(path, "rb") as f:
        data = f.read()
    parts = {kind: body for kind, body in png_chunks(data, path)}
    if parts.get(b"IHDR") != struct.pack(">IIBBBBB", W, H, 8, 3, 0, 0, 0) or b"PLTE" not in parts or b"IDAT" not in parts:
        raise BadPicture("%s is not a %dx%d picture with a colour table, as tests/screens.py writes it" % (path, W, H))
    rows = zlib.decompressobj().decompress(parts[b"IDAT"], (W + 1) * H + 1)
    table = [rgb565(*parts[b"PLTE"][i:i + 3]) for i in range(0, len(parts[b"PLTE"]), 3)]
    if len(rows) != (W + 1) * H or any(rows[::W + 1]) or max(rows) >= len(table):
        raise BadPicture("%s: its rows are not as tests/screens.py writes them" % path)
    return [table[i] for y in range(H) for i in rows[y * (W + 1) + 1:(y + 1) * (W + 1)]]


def changed_box(old, new):
    """how many pixels differ, and the box they lie in (left, top, right, bottom, the last two past the end); None: the same"""
    at = [i for i, (a, b) in enumerate(zip(old, new)) if a != b]
    if not at:
        return None
    xs = [i % W for i in at]
    return len(at), min(xs), at[0] // W, max(xs) + 1, at[-1] // W + 1


def side_by_side(old, new):
    """old, new and the difference beside each other: the difference is the new picture made dark, with every changed pixel lit up"""
    gap = 8
    grey, lit = rgb565(96, 96, 96), rgb565(255, 0, 200)
    out = []
    for y in range(H):
        a, b = old[y * W:y * W + W], new[y * W:y * W + W]
        diff = [lit if p != q else q >> 2 & 0x39E7 for p, q in zip(a, b)]
        out += a + [grey] * gap + b + [grey] * gap + diff
    return out, 3 * W + 2 * gap, H
