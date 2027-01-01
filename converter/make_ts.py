#!/usr/bin/env python3
"""make_ts.py - turns videos, pictures and test cards into .ts files for the C5CYD player's uSD card.  GPL-3.0
There is a windowed version too: converter_app.py.
The video, sound and bit-rate settings are those of the C5CAST panel (H.265 + AAC, DVB-S2 QPSK 3/4 with pilots).

Needs Python 3 and ffmpeg (Windows:  winget install Gyan.FFmpeg   /  Pi or Linux:  sudo apt install ffmpeg).

  python make_ts.py                                      asks what it needs
  python make_ts.py --call MYCALL holiday.mp4 shack.jpg
  python make_ts.py --call MYCALL --card bars --card moving
  python make_ts.py --call MYCALL --sr 125 --seconds 20 *.jpg
"""
import argparse, functools, glob, os, re, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
HIDE = {"creationflags": 0x08000000} if sys.platform == "win32" else {}     # no black console window behind converter_app.py
PICS = (".jpg", ".jpeg", ".png", ".bmp", ".gif", ".webp", ".tif", ".tiff")
CARDS = {"bars": "smptebars=size={w}x{h}:rate={f}", "moving": "testsrc2=size={w}x{h}:rate={f}"}

def find_ffmpeg():
    for p in (os.environ.get("FFMPEG"), os.path.join(HERE, "ffmpeg.exe"), os.path.join(HERE, "ffmpeg", "bin", "ffmpeg.exe"), shutil.which("ffmpeg")):
        if p and os.path.isfile(p): return p
    sys.exit("ffmpeg was not found. Windows: winget install Gyan.FFmpeg    Pi / Linux: sudo apt install ffmpeg")

def font():
    for f in ("C:/Windows/Fonts/arial.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
              "/System/Library/Fonts/Supplemental/Arial.ttf"):
        if os.path.isfile(f): return f.replace(":", "\\:")
    return None

def rates(sr):
    """symbol rate in kS -> width, height, frames/s, TS bit rate, video bit rate, sound bit rate (as c5cast.py)"""
    w, h, f = (640, 360, 25) if sr >= 333 else (480, 270, 15) if sr >= 250 else (320, 180, 10)
    ts = int(int(sr * 1000 * 48128 / 33282) * (0.80 if sr >= 333 else 1.0))
    return w, h, f, ts, int(ts * 0.82) - 16000, 16000

def fill(path, ts, seconds):
    """ffmpeg can end a still picture a little early: fill the file up, so that its length in time is right when it is repeated"""
    short = round(seconds * ts / 1504) - os.path.getsize(path) // 188
    if short > 0:
        with open(path, "ab") as f: f.write((b"\x47\x1f\xff\x10" + b"\xff" * 184) * short)

@functools.lru_cache(maxsize=64)
def text_area(ff, text, size):
    """where the letters land when drawtext is told x=50, y=50: left, top, width, height in pixels; None if it cannot be measured"""
    r = subprocess.run([ff, "-hide_banner", "-nostats", "-f", "lavfi", "-i", f"color=black:size={size * len(text) + 100}x{size * 2 + 100}", "-frames:v", "1",
                        "-vf", f"drawtext=fontfile='{font()}':text='{text}':x=50:y=50:fontsize={size}:fontcolor=white,format=gray,bbox", "-f", "null", "-"],
                       capture_output=True, stdin=subprocess.DEVNULL, **HIDE).stderr.decode(errors="replace")
    m = re.search(r"x1:(\d+) x2:(\d+) y1:(\d+) y2:(\d+)", r)
    if not m: return None
    x1, x2, y1, y2 = map(int, m.groups()); return x1, y1, x2 - x1 + 1, y2 - y1 + 1

def call_label(ff, w, h, call):
    """filters that put the callsign in the top left corner, on a see-through box with round corners that is as long as the callsign"""
    size = h // 12; gap = round(size * 0.45); area = text_area(ff, call, size); room = w - 16 - 2 * gap
    while area and area[2] > room and size > 6:                      # very long: smaller letters, so that it stays inside the picture
        size = max(6, min(size - 1, size * room // area[2])); area = text_area(ff, call, size)
    draw = f"drawtext=fontfile='{font()}':text='{call}':fontsize={size}:fontcolor=white"
    if not area: return f",{draw}:x=8:y=8:box=1:boxcolor=black@0.5:boxborderw={gap}"
    x, y, tw, th = area; bw, bh = (tw + 2 * gap + 1) // 2 * 2, (th + 2 * gap + 1) // 2 * 2; r = round(bh * 0.3)
    edge = f"hypot(max(abs(X-{(bw-1)/2})-{bw/2-r},0),max(abs(Y-{(bh-1)/2})-{bh/2-r},0))"    # distance from the straight part, for smooth corners
    box = f"color=black:size={bw}x{bh}:rate=1:duration=1,format=yuva420p,geq=lum=16:cb=128:cr=128:a='128*clip({r}+0.5-{edge},0,1)'"
    return f"[p];{box}[b];[p][b]overlay=8:8,format=yuv420p,{draw}:x={8 + (bw - tw) // 2 + 50 - x}:y={8 + (bh - th) // 2 + 50 - y}"

def picture_filter(ff, w, h, call, fill=False):
    """fit the picture to the transmitted size: whole picture with black bars, or filling the screen. call: text in the corner, or None"""
    fit = f"force_original_aspect_ratio=increase,crop={w}:{h}" if fill else f"force_original_aspect_ratio=decrease,pad={w}:{h}:(ow-iw)/2:(oh-ih)/2"
    return f"scale={w}:{h}:{fit},setsar=1,format=yuv420p" + (call_label(ff, w, h, call) if call and font() else "")

def command(ff, src, out, call, sr, card=None, still=False, has_sound=False, start=0, limit=None, preset="medium", fill=False, show_call=True, stats=("-stats",)):
    """the ffmpeg command that makes one file. limit: length in seconds, None = to the end of the video"""
    w, h, f, ts, vid, aud = rates(sr)
    cmd = [ff, "-hide_banner", "-loglevel", "error", *stats, "-y"]
    if card: cmd += ["-f", "lavfi", "-i", CARDS[card].format(w=w, h=h, f=f), "-f", "lavfi", "-i", "sine=frequency=1000:sample_rate=24000,volume=0.2"]
    else:
        if still: cmd += ["-loop", "1", "-framerate", str(f)]
        elif start: cmd += ["-ss", f"{start:.3f}"]
        cmd += ["-i", src]
        if not has_sound: cmd += ["-f", "lavfi", "-i", "anullsrc=r=24000:cl=mono"]
    cmd += ["-map", "0:v:0", "-map", "0:a:0" if has_sound else "1:a:0", "-vf", f"fps={f}," + picture_filter(ff, w, h, call if show_call else None, fill)]
    if has_sound: cmd += ["-af", "apad"]                              # sound that ends early must not cut the picture short
    if limit: cmd += ["-t", f"{limit:.3f}"]
    if not (card or still): cmd += ["-shortest"]
    return cmd + ["-c:v", "libx265", "-preset", preset, "-b:v", str(vid), "-x265-params",
            f"keyint={f*2}:open-gop=0:vbv-maxrate={vid//1000}:vbv-bufsize={vid//2000}:repeat-headers=1:log-level=error",
            "-c:a", "aac", "-b:a", str(aud), "-ar", "24000", "-ac", "1",
            "-f", "mpegts", "-muxrate", str(ts), "-pcr_period", "80" if sr < 250 else "40", "-pat_period", "0.2", "-mpegts_service_id", "1",
            "-metadata", f"service_name={call}", "-metadata", f"service_provider={call}", out]

def convert(ff, src, out, call, sr, seconds, card=None, preset="medium"):
    still = not card and src.lower().endswith(PICS); has_sound = False
    if not card and not still:
        info = subprocess.run([ff, "-hide_banner", "-i", src], capture_output=True, stdin=subprocess.DEVNULL).stderr.decode(errors="replace")
        if "Video:" not in info: print(f"  skipped, no picture in it: {src}"); return False
        has_sound = "Audio:" in info
    limit = seconds if card or still else None
    if not font(): print("  note: no font found, so your callsign is only in the programme name, not in the picture")
    cmd = command(ff, src, out, call, sr, card, still, has_sound, limit=limit, preset=preset)
    if subprocess.run(cmd, stdin=subprocess.DEVNULL).returncode or not os.path.isfile(out) or os.path.getsize(out) < 188 * 100:
        print(f"  FAILED: {src or card}"); return False
    if limit: fill(out, rates(sr)[3], limit)
    print(f"  {out}   {os.path.getsize(out)/1e6:.1f} MB, plays at {sr} kS or more"); return True

def clean_call(text): return re.sub(r"[^A-Z0-9/]", "", (text or "").upper())[:40]                 # 40 still fits across the smallest picture
def clean_name(path): return re.sub(r"[^A-Za-z0-9_-]+", "_", os.path.splitext(os.path.basename(path))[0])[:45]

def main():
    ap = argparse.ArgumentParser(description="Make .ts files for the C5CYD player")
    ap.add_argument("files", nargs="*", help="videos and pictures")
    ap.add_argument("--call", help="your callsign (shown in the picture and as the programme name)")
    ap.add_argument("--sr", type=int, choices=(125, 250, 333), help="lowest symbol rate you will use, in kS (default 250)")
    ap.add_argument("--card", action="append", choices=sorted(CARDS), default=[], help="make a test card with a 1 kHz tone")
    ap.add_argument("--seconds", type=int, default=30, help="length of pictures and test cards (default 30)")
    ap.add_argument("--out", default=".", help="folder to write to, for example the uSD card")
    ap.add_argument("--preset", default="medium", help="x265 preset: slower = better picture, faster = less waiting")
    a = ap.parse_args(); asked = False
    if not a.files and not a.card:
        asked = True; print("Files for the C5CYD player\n")
        a.call = a.call or input("Your callsign: ")
        a.sr = a.sr or int(input("Lowest symbol rate you will use, 125, 250 or 333 [250]: ") or 250)
        t = input("Video or picture file (drag it here), or press Enter for the two test cards: ").strip().strip("\"'& ")
        if t: a.files = [t]
        else: a.card = ["bars", "moving"]
        a.out = input("Folder to write to, for example D:\\ for the uSD card [this folder]: ").strip().strip('"') or "."
    call = clean_call(a.call)
    if not call: sys.exit("A callsign is needed: --call MYCALL")
    sr = a.sr or 250
    if sr not in (125, 250, 333): sys.exit("The symbol rate must be 125, 250 or 333")
    if a.seconds < 5: sys.exit("Use at least 5 seconds")
    ff = find_ffmpeg(); os.makedirs(a.out, exist_ok=True); bad = 0
    files = [g for f in a.files for g in (sorted(glob.glob(f)) or [f])]
    for c in a.card: bad += not convert(ff, None, os.path.join(a.out, f"testcard_{c}_{sr}.ts"), call, sr, a.seconds, card=c, preset=a.preset)
    for f in files:
        if not os.path.isfile(f): print(f"  not found: {f}"); bad += 1; continue
        name = clean_name(f)
        print(f); bad += not convert(ff, f, os.path.join(a.out, f"{name}_{sr}.ts"), call, sr, a.seconds, preset=a.preset)
    if asked: input("\nPress Enter to close")
    sys.exit(1 if bad else 0)

if __name__ == "__main__": main()
