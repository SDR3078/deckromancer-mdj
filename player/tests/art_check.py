#!/usr/bin/env python3
"""art_check.py — generate JPEG variants with Pillow, decode them with art_test (mdj_jpeg.h) and
compare against Pillow's decode. Pass criterion: PSNR >= 38 dB vs Pillow (the integer IDCT and
nearest chroma upsampling differ from libjpeg's fancy upsampling by a few LSB).
usage: art_check.py ART_TEST_BIN WORKDIR"""
import sys, os, subprocess, math
from PIL import Image, ImageDraw
binp, work = sys.argv[1], sys.argv[2]
os.makedirs(work, exist_ok=True)

def make_image(w, h, seed):
    img = Image.new('RGB', (w, h))
    dr = ImageDraw.Draw(img)
    for y in range(h):
        for x in range(w):
            img.putpixel((x, y), (((x*7+seed)%256), ((y*5+seed*3)%256), ((x*y+seed*11)%256)))
    dr.ellipse((w//5, h//5, w*4//5, h*4//5), fill=(240, 60, 30), outline=(255, 255, 255))
    dr.rectangle((w//10, h//2, w//2, h*9//10), fill=(20, 200, 90))
    dr.text((w//8, h//8), "ART %d" % seed, fill=(255, 255, 0))
    return img

def psnr(a, b):
    assert a.size == b.size and a.mode == b.mode, (a.size, b.size, a.mode, b.mode)
    pa, pb = a.tobytes(), b.tobytes()
    se = sum((x-y)*(x-y) for x, y in zip(pa, pb)); n = len(pa)
    if se == 0: return 99.0
    return 10*math.log10(255*255/(se/n))

cases = []
variants = [dict(quality=90, subsampling=0), dict(quality=75, subsampling=1), dict(quality=60, subsampling=2),
            dict(quality=85, subsampling=2, optimize=True), dict(quality=95, subsampling=0, optimize=True)]
sizes = [(80, 80), (240, 240), (77, 51), (8, 8), (1, 1), (130, 97)]
fails = 0; total = 0; worst = 99.0
for (w, h) in sizes:
    for vi, v in enumerate(variants):
        for gray in (False, True):
            img = make_image(w, h, vi+w)
            if gray: img = img.convert('L')
            path = os.path.join(work, f"t_{w}x{h}_v{vi}{'_g' if gray else ''}.jpg")
            kw = dict(v)
            if gray: kw.pop('subsampling', None)
            img.save(path, 'JPEG', **kw)
            # restart interval variant via a re-save with Pillow isn't exposed; covered by the fuzz + the fixed sample below
            out = path + '.ppm'
            r = subprocess.run([binp, 'decode', path, out], capture_output=True, text=True)
            total += 1
            if r.returncode != 0:
                print("FAIL decode", path, r.stderr.strip()); fails += 1; continue
            ref = Image.open(path).convert('RGB'); got = Image.open(out).convert('RGB')
            p = psnr(ref, got); worst = min(worst, p)
            if p < 38.0:
                print(f"FAIL {path}: PSNR {p:.1f} dB"); fails += 1
# progressive must be rejected with -2, not crash
img = make_image(64, 64, 3); pp = os.path.join(work, 'prog.jpg'); img.save(pp, 'JPEG', progressive=True, quality=80)
r = subprocess.run([binp, 'decode', pp, pp+'.ppm'], capture_output=True, text=True); total += 1
if 'decode failed: -2' not in r.stderr: print("FAIL progressive not rejected with -2:", r.stderr.strip()); fails += 1
# restart intervals: write a baseline file with DRI through Pillow's encoder options if available
try:
    img = make_image(96, 64, 9); rp = os.path.join(work, 'rst.jpg'); img.save(rp, 'JPEG', quality=80, restart_marker_blocks=2)
    r = subprocess.run([binp, 'decode', rp, rp+'.ppm'], capture_output=True, text=True); total += 1
    if r.returncode != 0: print("FAIL restart-interval file", r.stderr.strip()); fails += 1
    else:
        p = psnr(Image.open(rp).convert('RGB'), Image.open(rp+'.ppm').convert('RGB')); worst = min(worst, p)
        if p < 38: print(f"FAIL restart-interval PSNR {p:.1f}"); fails += 1
except (TypeError, ValueError, OSError) as e:
    print("note: Pillow has no restart_marker_blocks option here, DRI covered by fuzz only:", e)
# scaling: 240x240 -> 60x60 (exact 4:1 box, so Pillow's BOX resize is the same mean; only RGB565 rounding remains)
img = make_image(240, 240, 5); sp = os.path.join(work, 'scale.jpg'); img.save(sp, 'JPEG', quality=92, subsampling=0)
r = subprocess.run([binp, 'scale', sp, '60', '60', sp+'.ppm'], capture_output=True, text=True); total += 1
if r.returncode != 0: print("FAIL scale", r.stderr.strip()); fails += 1
else:
    ref = Image.open(sp).convert('RGB').resize((60, 60), Image.BOX); got = Image.open(sp+'.ppm').convert('RGB')
    p = psnr(ref, got)
    if p < 38: print(f"FAIL scale PSNR {p:.1f} dB (expected ~40: RGB565 rounding only)"); fails += 1
    else: print(f"scale 240->60: PSNR {p:.1f} dB vs Pillow BOX resize (through RGB565)")
subprocess.run([binp, 'scale', sp, '56', '56', sp+'.56.ppm'], capture_output=True, text=True)   # non-integer ratio sample, for looking at
print(f"art_check: {total} cases, worst PSNR {worst:.1f} dB, {fails} failure(s)")
sys.exit(1 if fails else 0)
