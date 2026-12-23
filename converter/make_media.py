#!/usr/bin/env python3
"""make_media.py - puts your own pictures in the CYD: a start-up photo and video, and a picture to transmit without a uSD card.  GPL-3.0

  python make_media.py --photo shack.jpg --video clip.mp4 --tx shack.jpg
  python make_media.py --tx shack.jpg --name "My shack"

The result goes to flasher/cyd/media.bin, and the flasher page then sends it along with the player. "make_media.py --remove" takes it out again.
Needs Python 3 and ffmpeg, like make_ts.py."""
import argparse, json, os, struct, subprocess, sys, tempfile
from make_ts import fill, find_ffmpeg, rates

HERE = os.path.dirname(os.path.abspath(__file__)); FLASHER = os.path.join(HERE, "..", "flasher")
SPACE, OFFSET = 0x180000, 0x280000                                   # "media" in partitions.csv
FIT = {"crop": "scale=320:240:force_original_aspect_ratio=increase,crop=320:240",             # fills the screen, loses the sides
       "whole": "scale=320:240:force_original_aspect_ratio=decrease:force_divisible_by=2"}   # all of it, black bars

def run(cmd, src):
    r = subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True)
    if r.returncode: sys.exit(f"ffmpeg could not convert {src}\n" + r.stderr.decode(errors="replace"))
    return r.stdout

def jpegs(ff, src, fit, q, extra=(), fps=None, part=None):
    vf = (f"fps={fps}," if fps else "") + (f"crop={part}," if part else "") + FIT[fit]
    out = run([ff, "-v", "error", "-i", src, *extra, "-an", "-vf", vf, "-pix_fmt", "yuvj420p", "-c:v", "mjpeg", "-huffman", "default", "-q:v", str(q), "-f", "mjpeg", "-"], src)
    return [b"\xff\xd8\xff" + p for p in out.split(b"\xff\xd8\xff")[1:]]

def still_ts(ff, src, sr, seconds):
    """a still picture with a yellow marker marching across it, as a transport stream: silent, with a key frame every 2 seconds.
    The CYD puts the callsign in as the programme name"""
    w, h, f, ts, vid, aud = rates(sr)
    if sr < 250: w, h = 480, 270                                     # a still can be sharper than moving pictures at the same bit rate
    elif sr < 333: w, h = 640, 360
    m = h // 30 * 2                                                  # size of the marker
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "a.ts")
        run([ff, "-v", "error", "-y", "-loop", "1", "-framerate", str(f), "-i", src, "-f", "lavfi", "-i", f"anullsrc=r=24000:cl=mono,atrim=end_sample={int(seconds * 24000 / 1024 - 1) * 1024}", "-f", "lavfi", "-i", f"color=black:size={m}x{m}:rate={f},drawbox=x=2:y=2:w={m-4}:h={m-4}:color=yellow:t=fill",
             "-filter_complex", f"[0:v]scale={w}:{h}:force_original_aspect_ratio=decrease:flags=lanczos,pad={w}:{h}:(ow-iw)/2:(oh-ih)/2,setsar=1[p];"
             f"[p][2:v]overlay=x='mod(t,{seconds})*{w - m}/{seconds}':y={h - m - h//30},format=yuv420p[v]", "-map", "[v]", "-map", "1:a:0", "-t", str(seconds),
             "-c:v", "libx265", "-preset", "slow", "-b:v", str(vid), "-x265-params",
             f"keyint={f*2}:min-keyint={f*2}:scenecut=0:open-gop=0:vbv-maxrate={vid//1000}:vbv-bufsize={vid*7//10000}:repeat-headers=1:log-level=error",
             "-c:a", "aac", "-b:a", str(aud), "-ar", "24000", "-ac", "1", "-f", "mpegts", "-muxrate", str(ts), "-pcr_period", "80" if sr < 250 else "40",
             "-pat_period", "0.2", "-mpegts_service_id", "1", "-metadata", "service_name=PICTURE", "-metadata", "service_provider=PICTURE", out], src)
        fill(out, ts, seconds)
        with open(out, "rb") as g: return g.read()

def manifest(add):                                                   # tell the flasher page whether there is a media.bin
    m = os.path.join(FLASHER, "manifest-cyd.json")
    with open(m) as f: j = json.load(f)
    b = j["builds"][0]; b["parts"] = [p for p in b["parts"] if p["path"] != "cyd/media.bin"] + ([{"path": "cyd/media.bin", "offset": OFFSET}] if add else [])
    with open(m, "w") as f: json.dump(j, f, indent=2)

def main():
    ap = argparse.ArgumentParser(description="Put your own pictures in the CYD")
    ap.add_argument("--photo", help="shown for 5 seconds at start-up"); ap.add_argument("--video", help="shown after the photo, without sound")
    ap.add_argument("--tx", help="picture to transmit, made for 125, 250 and 333 kS"); ap.add_argument("--name", default="Picture", help="its name in the CYD's file list")
    ap.add_argument("--photo-fit", choices=FIT, default="crop"); ap.add_argument("--photo-part", metavar="W:H:X:Y", help="use only this part of the photo, in its own pixels")
    ap.add_argument("--fit", choices=FIT, default="whole", help="video: whole picture with black bars, or crop to fill the screen (default whole)")
    ap.add_argument("--seconds", type=float, default=8, help="longest video (default 8)"); ap.add_argument("--fps", type=int, default=12, choices=range(1, 31), metavar="1-30")
    ap.add_argument("--remove", action="store_true", help="take media.bin out of the flasher")
    a = ap.parse_args(); out = os.path.join(FLASHER, "cyd", "media.bin")
    if a.remove:
        if os.path.isfile(out): os.remove(out)
        manifest(False); print("media.bin is no longer in the flasher"); return
    if not (a.photo or a.video or a.tx): ap.error("give --photo, --video, --tx or several of them")
    for f in (a.photo, a.video, a.tx):
        if f and not os.path.isfile(f): sys.exit(f"not found: {f}")
    if not 0 < len(a.name.encode()) <= 30: sys.exit("The name must be 1 to 30 characters")
    ff = find_ffmpeg()
    photo = jpegs(ff, a.photo, a.photo_fit, 3, ("-frames:v", "1"), part=a.photo_part)[0] if a.photo else b""
    tx = [(sr, still_ts(ff, a.tx, sr, 8)) for sr in (250, 125, 333)] if a.tx else []
    for q in range(3, 32):                                           # the best video quality that fits
        v = jpegs(ff, a.video, a.fit, q, ("-t", str(a.seconds)), a.fps) if a.video else []
        index_at = 36 + 3 * 52; at = index_at + (len(v) + 1) * 4; photo_at = at; at += len(photo); table, places = b"", []
        for sr, t in tx: table += struct.pack("<40sIII", f"{a.name} {sr} kS".encode(), sr * 1000, at, len(t)); at += len(t)
        for f in v: places.append(at); at += len(f)
        places.append(at)
        if at <= SPACE: break
    else: sys.exit("Too long: use fewer --seconds or a lower --fps")
    data = struct.pack("<8s7I", b"C5MEDIA1", at, photo_at, len(photo), a.fps, len(v), index_at, len(tx)) + table.ljust(3 * 52, b"\0") + struct.pack(f"<{len(places)}I", *places)
    data += photo + b"".join(t for _, t in tx) + b"".join(v); assert len(data) == at
    with open(out, "wb") as f: f.write(data)
    manifest(True)
    print(f"media.bin: photo {len(photo)//1024} KB, pictures to transmit {sum(len(t) for _, t in tx)//1024} KB, video {len(v)} frames at quality {q}. {at//1024} of {SPACE//1024} KB used")

if __name__ == "__main__": main()
