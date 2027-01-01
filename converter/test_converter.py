#!/usr/bin/env python3
"""test_converter.py - makes real files with ffmpeg and checks what the CYD player depends on.   python test_converter.py"""
import os, subprocess, tempfile, unittest
import converter_app as app
import make_ts as core

FF = app.tool("ffmpeg")

def stream(path):
    """measured bit rate from the clock in the file, as the player does it, and whether every packet is in place"""
    with open(path, "rb") as f: d = f.read()
    clocks = []
    for n in range(0, len(d), 188):
        p = d[n:n + 188]
        if len(p) != 188 or p[0] != 0x47: return 0, False
        if p[3] & 0x20 and p[4] >= 7 and p[5] & 0x10: clocks.append((n, (int.from_bytes(p[6:10], "big") << 1 | p[10] >> 7) * 300 + ((p[10] & 1) << 8 | p[11])))
    (a, t0), (b, t1) = clocks[0], clocks[-1]
    return (b - a) * 8 * 27e6 / (t1 - t0), True

def make(d, name, video, sound=None):
    p = os.path.join(d, name); cmd = [FF, "-v", "error", "-y", "-f", "lavfi", "-i", video]
    if sound: cmd += ["-f", "lavfi", "-i", sound]
    subprocess.run(cmd + (["-frames:v", "1"] if name.endswith((".jpg", ".png")) else ["-c:v", "libx264", "-preset", "ultrafast"]) + [p], check=True); return p

class Convert(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(); d = cls.d = cls.tmp.name; os.makedirs(os.path.join(d, "it's a dir é"))
        cls.long = make(d, "it's a dir é/my clip.mp4", "testsrc2=size=1280x720:rate=30:duration=12", "sine=duration=12")
        cls.early = make(d, "early.mp4", "testsrc2=size=360x640:rate=25:duration=9", "sine=duration=3")    # upright, sound ends early
        cls.silent = make(d, "silent.mkv", "testsrc2=size=640x480:rate=25:duration=7")
        cls.photo = make(d, "photo.jpg", "testsrc2=size=1600x1200:rate=1"); cls.out = os.path.join(d, "out.ts")
    @classmethod
    def tearDownClass(cls): cls.tmp.cleanup()
    def run_one(self, item, sr=250, fill=False, secs=6):
        app.probe(FF, item); seen = []
        app.Encoder(FF).run(item, self.out, "MYCALL", sr, secs, "ultrafast", fill, True, seen.append)
        rate, ok = stream(self.out); self.assertTrue(ok); want = core.rates(sr)[3]
        self.assertAlmostEqual(rate / want, 1, delta=0.005); self.assertTrue(seen and max(seen) <= 1)
        info = subprocess.run([FF, "-hide_banner", "-i", self.out], capture_output=True).stderr.decode()
        self.assertIn("hevc", info); self.assertIn("aac", info); self.assertIn("%dx%d" % core.rates(sr)[:2], info); self.assertIn("MYCALL", info)
        return os.path.getsize(self.out) * 8 / want
    def test_whole_video(self): self.assertAlmostEqual(self.run_one(app.Item(self.long)), 12, delta=0.6)
    def test_part_of_video(self):
        i = app.Item(self.long); i.start, i.length = 3, 5.0; self.assertAlmostEqual(self.run_one(i, 125), 5, delta=0.6)
    def test_start_to_end(self):
        i = app.Item(self.long); i.start = 4; self.assertAlmostEqual(self.run_one(i, 333, True), 8, delta=0.6)
    def test_sound_ends_early(self): self.assertAlmostEqual(self.run_one(app.Item(self.early)), 9, delta=0.6)
    def test_silent_video(self): self.assertAlmostEqual(self.run_one(app.Item(self.silent)), 7, delta=0.6)
    def test_picture(self):
        for sr in (125, 250, 333): self.assertAlmostEqual(self.run_one(app.Item(self.photo), sr), 6, delta=0.1)
    def test_card(self): self.assertAlmostEqual(self.run_one(app.Item(card="moving")), 6, delta=0.1)
    def test_preview(self):
        for i in (app.Item(self.long), app.Item(self.photo), app.Item(card="bars")): self.assertTrue(app.frame(FF, i, 250, "MYCALL", True, 2).startswith(b"\x89PNG"))
    def bounds(self, colour, sr, call, found):
        """left, top, right, bottom of the matching pixels, with the callsign put on a plain picture"""
        w, h = core.rates(sr)[:2]; cmd = [FF, "-v", "error", "-f", "lavfi", "-i", f"color={colour}:size={w}x{h}", "-frames:v", "1", "-vf", core.picture_filter(FF, w, h, call)]
        raw = subprocess.run(cmd + ["-pix_fmt", "gray", "-f", "rawvideo", "-"], capture_output=True, check=True).stdout; self.assertEqual(len(raw), w * h)
        hit = [(n % w, n // w) for n, v in enumerate(raw) if found(v)]; xs, ys = zip(*hit); return min(xs), min(ys), max(xs), max(ys), raw[8 * w + 8]
    def test_callsign_box(self):
        """clear space on every side of the letters, a length that follows the callsign, and never outside the picture"""
        for sr in (125, 250, 333):
            lengths = []
            for call in ("G1A", "MYCALL", "MYCALL/P", "VP8/MYCALL/MM", "W" * 40):
                with self.subTest(sr=sr, call=call):
                    box = self.bounds("white", sr, call, lambda v: v < 200); text = self.bounds("black", sr, call, lambda v: v > 60)
                    gaps = [text[0] - box[0], text[1] - box[1], box[2] - text[2], box[3] - text[3]]
                    self.assertGreaterEqual(min(gaps), 5); self.assertLessEqual(max(gaps) - min(gaps), 3, gaps)
                    self.assertLess(box[2], core.rates(sr)[0] - 6); self.assertGreater(box[4], 200)     # inside the picture; the corner is cut off
                    lengths.append(box[2])
            self.assertEqual(lengths, sorted(set(lengths)))
    def test_cancel_leaves_nothing(self):
        e = app.Encoder(FF); i = app.probe(FF, app.Item(self.long)); out = os.path.join(self.d, "stopped.ts")
        with self.assertRaises(app.Cancelled): e.run(i, out, "MYCALL", 250, 6, "slow", False, True, lambda p: e.cancel())
        self.assertFalse(os.path.exists(out) or os.path.exists(out + ".part"))
    def test_not_a_video(self):
        p = os.path.join(self.d, "notes.mp4"); open(p, "w").close()
        with self.assertRaises(ValueError): app.probe(FF, app.Item(p))

class Small(unittest.TestCase):
    def test_times(self):
        self.assertEqual([app.parse_time(t) for t in ("45", "1:30", "1:02:03", "2.5", "", "x", "1:2:3:4")], [45, 90, 3723, 2.5, None, None, None])
    def test_names(self):
        n = [os.path.basename(p) for p in app.output_names([app.Item("a/clip.mp4"), app.Item("b/clip.mov"), app.Item(card="bars"), app.Item("x" * 90 + ".mp4")], "", 250)]
        self.assertEqual(n[:3], ["clip_250.ts", "clip-2_250.ts", "testcard_bars_250.ts"]); self.assertEqual(len(set(n)), 4)
        self.assertTrue(all(len(x) < 63 for x in n))                 # longer names are left out by the CYD

if __name__ == "__main__": unittest.main()
