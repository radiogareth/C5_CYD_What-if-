#!/usr/bin/env python3
"""converter_app.py - C5CYD Converter: a window for make_ts.py. Turns videos, pictures and test cards into .ts files for the CYD's uSD card.  GPL-3.0

  python converter_app.py                   (Windows:  py converter_app.py)

Needs Python 3.9 or newer and ffmpeg, like make_ts.py. Dropping files on the window also needs:  pip install tkinterdnd2
The ready-made Windows program has all of this inside."""
import json, os, queue, re, shutil, subprocess, sys, tempfile, threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_ts as core
try: from tkinterdnd2 import DND_FILES, TkinterDnD
except ImportError: TkinterDnD = None

APP, VERSION = "C5CYD Converter", "0.1"
WIN = sys.platform == "win32"
HIDE = {"creationflags": 0x08000000} if WIN else {}                  # no black console window for each ffmpeg
BG, CARD, EDGE, FIELD, TEXT, DIM, ACC, GO, BAD = "#111111", "#1d1f21", "#3a3d40", "#0a0a0a", "#eeeeee", "#a5a9ad", "#ffa500", "#1f8a56", "#ff7a5c"
VIDEOS = "*.mp4 *.mov *.mkv *.avi *.m4v *.webm *.mpg *.mpeg *.wmv *.mts *.m2ts *.ts *.3gp *.flv"
PICTURES = " ".join("*" + e for e in core.PICS)
CARD_NAMES = {"bars": "Colour bars", "moving": "Moving test card"}
SPEEDS = {"Quick": "veryfast", "Normal": "medium", "Best picture (slow)": "slow"}
RATES = {"125 kS": 125, "250 kS": 250, "333 kS": 333}
PREVIEW = (480, 270)
MIN_SECONDS = 5

# ---- things without a window in them --------------------------------------------------------------------------------

def tool(name):
    """ffmpeg or ffplay: inside the Windows program, next to this file, or installed"""
    exe = name + (".exe" if WIN else ""); here = getattr(sys, "_MEIPASS", core.HERE)
    for p in (os.path.join(here, "ffmpeg", exe), os.path.join(here, "ffmpeg", "bin", exe), os.path.join(here, exe), os.environ.get("FFMPEG") if name == "ffmpeg" else None, shutil.which(name)):
        if p and os.path.isfile(p): return p
    return None

def settings_file():
    return os.path.join(os.environ.get("APPDATA") or os.path.expanduser("~/.config"), "C5CYD-Converter.json")

def load_settings():
    try:
        with open(settings_file(), encoding="utf-8") as f: d = json.load(f)
        return d if isinstance(d, dict) else {}
    except (OSError, ValueError): return {}

def save_settings(d):
    try:
        os.makedirs(os.path.dirname(settings_file()), exist_ok=True)
        with open(settings_file(), "w", encoding="utf-8") as f: json.dump(d, f, indent=1)
    except OSError: pass                                             # not worth stopping for

def clock(s):
    s = int(s + 0.5); return f"{s//3600}:{s//60%60:02}:{s%60:02}" if s >= 3600 else f"{s//60}:{s%60:02}"

def parse_time(t):
    """'90', '1:30' or '1:02:03' -> seconds; None when it is not a time"""
    t = t.strip()
    if not re.fullmatch(r"\d+(:\d{1,2}){0,2}(\.\d+)?", t): return None
    s = 0.0
    for part in t.split(":"): s = s * 60 + float(part)
    return s

def size_text(n): return f"{n/1e9:.1f} GB" if n >= 1e9 else f"{n/1e6:.1f} MB"

class Item:
    """one line of the list"""
    def __init__(self, src=None, card=None):
        self.src, self.card = src, card
        self.still = bool(src) and src.lower().endswith(core.PICS)
        self.duration, self.sound, self.start, self.length, self.state = 0.0, False, 0.0, None, ""
        self.name = CARD_NAMES[card] if card else os.path.basename(src)
    @property
    def video(self): return not (self.card or self.still)
    def seconds(self, still_seconds):
        """length of the finished file"""
        if not self.video: return still_seconds
        rest = max(0.0, self.duration - self.start)
        return min(self.length, rest) if self.length else rest

def probe(ff, item):
    """fills in length and sound; raises ValueError if it cannot be used"""
    if item.card: return item
    r = subprocess.run([ff, "-hide_banner", "-i", item.src], capture_output=True, stdin=subprocess.DEVNULL, **HIDE).stderr.decode(errors="replace")
    if "Video:" not in r: raise ValueError("there is no picture in it, or ffmpeg cannot read it")
    if item.still: return item
    m = re.search(r"Duration: (\d+):(\d+):([\d.]+)", r)
    if not m: raise ValueError("its length is unknown")
    item.duration = int(m[1]) * 3600 + int(m[2]) * 60 + float(m[3]); item.sound = "Audio:" in r
    return item

def frame(ff, item, sr, call, fill, at):
    """one picture as it will be transmitted, as a PNG that fits the preview"""
    w, h, f = core.rates(sr)[:3]; cmd = [ff, "-v", "error"]
    if item.card: cmd += ["-f", "lavfi", "-i", core.CARDS[item.card].format(w=w, h=h, f=f)]
    else: cmd += (["-ss", f"{at:.2f}"] if item.video else []) + ["-i", item.src]
    vf = core.picture_filter(w, h, call, fill) + f",scale={PREVIEW[0]}:{PREVIEW[1]}"
    r = subprocess.run(cmd + ["-map", "0:v:0", "-frames:v", "1", "-vf", vf, "-c:v", "png", "-f", "image2pipe", "-"], capture_output=True, stdin=subprocess.DEVNULL, **HIDE)
    return r.stdout

def output_names(items, folder, sr):
    """a different name for every line, also when two sources have the same name"""
    used, out = set(), []
    for i in items:
        base = f"testcard_{i.card}" if i.card else core.clean_name(i.src) or "clip"; name, n = f"{base}_{sr}.ts", 2
        while name.lower() in used: name, n = f"{base}-{n}_{sr}.ts", n + 1
        used.add(name.lower()); out.append(os.path.join(folder, name))
    return out

class Cancelled(Exception): pass

class Encoder:
    """makes one file at a time; cancel() may come from another thread"""
    def __init__(self, ff): self.ff, self.proc, self.stop = ff, None, False
    def cancel(self):
        self.stop = True; p = self.proc
        if p and p.poll() is None: p.kill()
    def run(self, item, out, call, sr, still_seconds, preset, fill, show_call, progress):
        """writes to a .part file first, so a half-made file never looks finished to the CYD"""
        total = item.seconds(still_seconds); part = out + ".part"
        limit = total if not item.video or item.length else None
        cmd = core.command(self.ff, item.src, part, call, sr, item.card, item.still, item.sound, item.start, limit, preset, fill, show_call, ("-nostats", "-progress", "pipe:1"))
        try:
            with tempfile.TemporaryFile() as err:
                if self.stop: raise Cancelled
                self.proc = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=err, text=True, **HIDE)
                if self.stop: self.proc.kill()
                for line in self.proc.stdout:
                    m = re.match(r"out_time_us=(\d+)", line)
                    if m and total: progress(min(1.0, int(m[1]) / 1e6 / total))
                code = self.proc.wait(); self.proc.stdout.close(); err.seek(0); why = err.read().decode(errors="replace").strip()
            if self.stop: raise Cancelled
            if code or not os.path.isfile(part) or os.path.getsize(part) < 188 * 100: raise RuntimeError(why[-600:] or "ffmpeg stopped without saying why")
            if not item.video: core.fill(part, core.rates(sr)[3], total)
            os.replace(part, out); return os.path.getsize(out)
        finally:
            self.proc = None
            if os.path.isfile(part):
                try: os.remove(part)
                except OSError: pass

def drive_info(folder):
    """Windows: (is a removable drive, file system name); elsewhere (False, "")"""
    if not WIN: return False, ""
    import ctypes
    root = os.path.splitdrive(os.path.abspath(folder))[0] + "\\"; fs = ctypes.create_unicode_buffer(64); k = ctypes.windll.kernel32
    if not k.GetVolumeInformationW(ctypes.c_wchar_p(root), None, 0, None, None, None, fs, 64): return False, ""
    return k.GetDriveTypeW(ctypes.c_wchar_p(root)) == 2, fs.value

def folder_note(folder, need):
    """(text, is a problem) about the folder to write to"""
    try: free = shutil.disk_usage(folder).free
    except OSError: return "This folder is not there. Is the card in?", True
    removable, fs = drive_info(folder)
    if removable and fs.upper() != "FAT32": return f"This card is {fs or 'not formatted'}. The CYD needs FAT32.", True
    if need > free: return f"Not enough room: {size_text(free)} free.", True
    if removable and os.path.splitdrive(os.path.abspath(folder))[1] not in ("\\", "/"): return "The CYD only looks in the card's top folder.", True
    return f"{size_text(free)} free", False

# ---- the window -----------------------------------------------------------------------------------------------------

class App:
    def __init__(self, root):
        self.root, self.items, self.jobs, self.enc, self.shown, self.last, self.errors = root, [], queue.Queue(), None, None, None, []
        self.ff, self.play_exe = tool("ffmpeg"), tool("ffplay")
        self.frame_no, self.frame_timer, self.loading, self.closing = 0, None, False, False
        s = load_settings(); get = lambda k, ok, d: s.get(k) if s.get(k) in ok else d
        self.call = tk.StringVar(value=core.clean_call(str(s.get("call", "")))); self.show_call = tk.BooleanVar(value=s.get("show_call", True) is not False)
        self.sr = tk.StringVar(value=get("sr", RATES, "250 kS")); self.speed = tk.StringVar(value=get("speed", SPEEDS, "Normal"))
        self.fit = tk.StringVar(value=get("fit", ("whole", "fill"), "whole")); self.secs = tk.StringVar(value=str(s.get("seconds", 30)))
        home = os.path.expanduser("~"); vids = os.path.join(home, "Videos"); f = s.get("folder")
        self.folder = tk.StringVar(value=f if isinstance(f, str) and f else vids if os.path.isdir(vids) else home)
        self.start, self.length, self.pos = tk.StringVar(), tk.StringVar(), tk.DoubleVar()
        self.build(); self.show(None); self.refresh()
        for v in (self.sr, self.secs, self.folder): v.trace_add("write", lambda *_: self.refresh())
        for v in (self.sr, self.fit, self.show_call, self.call): v.trace_add("write", lambda *_: self.want_frame())
        for v in (self.start, self.length): v.trace_add("write", lambda *_: self.trim_changed())
        root.protocol("WM_DELETE_WINDOW", self.close); root.after(60, self.poll)
        if not self.ff: self.say("ffmpeg was not found. " + ("In PowerShell:  winget install Gyan.FFmpeg   then start this again." if WIN else "Install it with:  sudo apt install ffmpeg"), True)

    def build(self):
        r = self.root; r.title(f"{APP} {VERSION}"); r.configure(bg=BG); st = ttk.Style(r); st.theme_use("clam")
        base = ("Segoe UI" if WIN else "DejaVu Sans", 10); bold = (base[0], 10, "bold")
        r.option_add("*Font", base); r.option_add("*TCombobox*Listbox.background", FIELD); r.option_add("*TCombobox*Listbox.foreground", TEXT)
        st.configure(".", background=BG, foreground=TEXT, fieldbackground=FIELD, bordercolor=EDGE, lightcolor=EDGE, darkcolor=EDGE, troughcolor=FIELD, insertcolor=TEXT, font=base, focuscolor=ACC)
        st.configure("Card.TFrame", background=CARD); st.configure("Card.TLabel", background=CARD); st.configure("Dim.TLabel", foreground=DIM); st.configure("DimCard.TLabel", foreground=DIM, background=CARD)
        st.configure("Head.TLabel", foreground=ACC, font=bold, background=CARD)
        for w in ("TCheckbutton", "TRadiobutton"):
            st.configure(w, background=CARD, indicatorbackground=FIELD, indicatorforeground=ACC); st.map(w, background=[("active", CARD)], foreground=[("disabled", "#666")])
        st.configure("TButton", background="#2b2e31", padding=(12, 6)); st.map("TButton", background=[("disabled", "#1a1b1c"), ("active", "#3a3e42")], foreground=[("disabled", "#666")])
        st.configure("Go.TButton", background=GO, foreground="white", font=bold, padding=(16, 9)); st.map("Go.TButton", background=[("disabled", "#1a1b1c"), ("active", "#26a567")])
        st.map("TEntry", fieldbackground=[("disabled", CARD)], foreground=[("disabled", "#666")]); st.map("TCombobox", fieldbackground=[("readonly", FIELD)], foreground=[("disabled", "#666"), ("readonly", TEXT)], selectbackground=[("readonly", FIELD)], selectforeground=[("readonly", TEXT)])
        st.configure("TCombobox", arrowcolor=TEXT, background="#2b2e31")
        rh = max(26, r.tk.call("font", "metrics", base, "-linespace") + 9)
        st.configure("Treeview", background=FIELD, fieldbackground=FIELD, foreground=TEXT, rowheight=rh); st.configure("Treeview.Heading", background="#2b2e31", foreground=DIM, relief="flat"); st.map("Treeview", background=[("selected", "#5a3b00")], foreground=[("selected", "white")]); st.map("Treeview.Heading", background=[("active", "#2b2e31")])
        st.configure("Horizontal.TProgressbar", background=ACC, troughcolor=FIELD)

        m = ttk.Frame(r, padding=14); m.pack(fill="both", expand=True); m.columnconfigure(0, weight=1); m.rowconfigure(1, weight=1)
        left = ttk.Frame(m); left.grid(row=0, column=0, sticky="nsew", padx=(0, 14))
        self.canvas = tk.Canvas(left, width=PREVIEW[0], height=PREVIEW[1], bg=FIELD, highlightthickness=1, highlightbackground=EDGE); self.canvas.pack()
        self.canvas.bind("<Button-1>", lambda e: None if self.shown else self.browse())
        row = ttk.Frame(left); row.pack(fill="x", pady=(8, 0))
        self.slider = ttk.Scale(row, variable=self.pos, from_=0, to=1, command=lambda v: self.moved()); self.slider.pack(side="left", fill="x", expand=True)
        self.pos_lbl = ttk.Label(row, style="Dim.TLabel", width=16, anchor="e"); self.pos_lbl.pack(side="left")
        row = ttk.Frame(left); row.pack(fill="x", pady=(6, 0)); self.trim = []
        for text, var in (("Start at", self.start), ("Length", self.length)):
            ttk.Label(row, text=text).pack(side="left", padx=(0, 6)); e = ttk.Entry(row, textvariable=var, width=8); e.pack(side="left", padx=(0, 12)); self.trim.append(e)
        b = ttk.Button(row, text="Start here", command=self.start_here); b.pack(side="left"); self.trim.append(b)
        self.trim_lbl = ttk.Label(left, style="Dim.TLabel"); self.trim_lbl.pack(anchor="w", pady=(4, 0))

        c = ttk.Frame(m, style="Card.TFrame", padding=14); c.grid(row=0, column=1, sticky="nsew"); c.columnconfigure(1, weight=1); self.controls = []
        def line(n, text, w, hint=None):
            ttk.Label(c, text=text, style="Card.TLabel").grid(row=n, column=0, sticky="w", pady=4, padx=(0, 12)); w.grid(row=n, column=1, sticky="w", pady=4); self.controls.append(w)
            if hint: ttk.Label(c, text=hint, style="DimCard.TLabel", wraplength=self.px(330)).grid(row=n + 1, column=0, columnspan=2, sticky="w", pady=(0, 6))
        line(0, "Your callsign", ttk.Entry(c, textvariable=self.call, width=14))
        w = ttk.Checkbutton(c, text="Show it in the picture", variable=self.show_call); w.grid(row=1, column=1, sticky="w"); self.controls.append(w)
        line(2, "Symbol rate", ttk.Combobox(c, textvariable=self.sr, values=list(RATES), state="readonly", width=12), "The lowest you will transmit at. A 250 kS file also plays at 333, but not at 125.")
        f = ttk.Frame(c, style="Card.TFrame"); line(4, "Picture shape", f)
        for t, v in (("Whole picture", "whole"), ("Fill the screen", "fill")):
            w = ttk.Radiobutton(f, text=t, value=v, variable=self.fit); w.pack(side="left", padx=(0, 10)); self.controls.append(w)
        self.controls.remove(f)
        f = ttk.Frame(c, style="Card.TFrame"); w = ttk.Entry(f, textvariable=self.secs, width=6); w.pack(side="left"); ttk.Label(f, text="seconds each", style="Card.TLabel").pack(side="left", padx=6)
        line(5, "Pictures and cards", f); self.controls[-1] = w
        line(6, "Conversion", ttk.Combobox(c, textvariable=self.speed, values=list(SPEEDS), state="readonly", width=20))
        ttk.Label(c, text="Save in", style="Card.TLabel").grid(row=7, column=0, sticky="w", pady=(10, 4))
        f = ttk.Frame(c, style="Card.TFrame"); f.grid(row=7, column=1, sticky="ew", pady=(10, 4)); w = ttk.Entry(f, textvariable=self.folder, width=24); w.pack(side="left", fill="x", expand=True); self.controls.append(w)
        w = ttk.Button(f, text="Choose...", command=self.choose_folder); w.pack(side="left", padx=(6, 0)); self.controls.append(w)
        self.folder_lbl = ttk.Label(c, style="DimCard.TLabel", wraplength=self.px(330)); self.folder_lbl.grid(row=8, column=0, columnspan=2, sticky="w")

        f = ttk.Frame(m); f.grid(row=1, column=0, columnspan=2, sticky="nsew", pady=(14, 0)); f.columnconfigure(0, weight=1); f.rowconfigure(1, weight=1)
        row = ttk.Frame(f); row.grid(row=0, column=0, sticky="ew", pady=(0, 6))
        for t, cmd in (("Add files...", self.browse), ("Add colour bars", lambda: self.add_card("bars")), ("Add moving test card", lambda: self.add_card("moving")), ("Remove", self.remove)):
            b = ttk.Button(row, text=t, command=cmd); b.pack(side="left", padx=(0, 8)); self.controls.append(b)
        self.tree = ttk.Treeview(f, columns=("len", "size", "state"), height=6, selectmode="browse"); self.tree.grid(row=1, column=0, sticky="nsew")
        sb = ttk.Scrollbar(f, command=self.tree.yview); sb.grid(row=1, column=1, sticky="ns"); self.tree.configure(yscrollcommand=sb.set)
        for col, t, wd, an in (("#0", "File", 430, "w"), ("len", "Length", 80, "e"), ("size", "Size", 90, "e"), ("state", "", 240, "w")):
            self.tree.heading(col, text=t, anchor=an); self.tree.column(col, width=self.px(wd), anchor=an, stretch=col in ("#0", "state"))
        self.tree.bind("<<TreeviewSelect>>", lambda e: self.show(self.selected())); self.tree.bind("<Delete>", lambda e: self.remove()); self.tree.bind("<Double-1>", lambda e: self.play())

        row = ttk.Frame(m); row.grid(row=2, column=0, columnspan=2, sticky="ew", pady=(12, 0)); row.columnconfigure(0, weight=1)
        self.msg = ttk.Label(row, wraplength=self.px(480)); self.msg.grid(row=0, column=0, sticky="w"); self.bar = ttk.Progressbar(row, maximum=1.0); self.bar.grid(row=1, column=0, sticky="ew", padx=(0, 14), pady=(6, 0))
        self.play_btn = ttk.Button(row, text="Play result", command=self.play); self.open_btn = ttk.Button(row, text="Open folder", command=self.open_folder); self.go = ttk.Button(row, text="Convert", style="Go.TButton", command=self.convert)
        for n, b in enumerate((self.play_btn, self.open_btn, self.go)): b.grid(row=0, column=n + 1, rowspan=2, padx=(0 if not n else 8, 0))
        if TkinterDnD:
            r.drop_target_register(DND_FILES); r.dnd_bind("<<Drop>>", lambda e: self.add(r.tk.splitlist(e.data)))
        r.update_idletasks(); r.minsize(r.winfo_reqwidth(), min(r.winfo_reqheight(), r.winfo_screenheight() - 80))

    def px(self, n): return int(n * max(1.0, self.root.winfo_fpixels("1i") / 96))

    # ---- list
    def selected(self):
        s = self.tree.selection(); return next((i for i in self.items if s and i.row == s[0]), None)
    def browse(self):
        if not self.enc: self.add(filedialog.askopenfilenames(parent=self.root, title="Choose videos and pictures", filetypes=[("Videos and pictures", f"{VIDEOS} {PICTURES}"), ("All files", "*.*")]))
    def add_card(self, card):
        if not any(i.card == card for i in self.items): self.insert(Item(card=card))
    def add(self, paths):
        if not paths or not self.ff or self.enc: return
        if self.loading: self.say("Still reading the last files. Try again in a moment.", True); return
        files = []
        for p in paths:                                              # a dropped folder counts as the files in it
            files += [os.path.join(p, n) for n in sorted(os.listdir(p)) if "*" + os.path.splitext(n)[1].lower() in f"{VIDEOS} {PICTURES}".split()] if os.path.isdir(p) else [p]
        if not files: self.say("There are no videos or pictures in that folder.", True); return
        self.loading = True; self.say("Reading..."); self.refresh()
        def work():
            bad = []
            for p in files:
                try: self.jobs.put(("add", probe(self.ff, Item(p))))
                except (ValueError, OSError) as e: bad.append(f"{os.path.basename(p)}: {e}")
            self.jobs.put(("added", bad))
        threading.Thread(target=work, daemon=True).start()
    def insert(self, item):
        item.row = self.tree.insert("", "end", text=item.name); self.items.append(item); self.tree.selection_set(item.row); self.tree.see(item.row); self.refresh()
    def remove(self):
        i = self.selected()
        if not i or self.enc: return
        n = self.items.index(i); self.items.remove(i); self.tree.delete(i.row)
        if self.items: self.tree.selection_set(self.items[min(n, len(self.items) - 1)].row)
        else: self.show(None)
        self.refresh()

    # ---- preview and trimming
    def show(self, item):
        self.shown = None                                            # the boxes below must not write into the last item
        self.start.set(clock(item.start) if item and item.video else ""); self.length.set(clock(item.length) if item and item.length else ""); self.pos.set(item.start if item else 0)
        self.shown = item; self.slider.configure(to=max(0.1, item.duration - 0.2) if item and item.video else 1); self.trim_state()
        if item: self.want_frame(1)
        else:
            self.frame_no += 1; self.canvas.delete("all"); self.photo = None
            self.canvas.create_text(PREVIEW[0] // 2, PREVIEW[1] // 2, fill=DIM, justify="center", text="Drop videos and pictures here\nor click to choose them" if TkinterDnD else "Click to choose videos and pictures")
        self.trim_changed()
    def trim_state(self):
        on = bool(self.shown and self.shown.video and not self.enc)
        for w in self.trim + [self.slider]: w.state(["!disabled" if on else "disabled"])
    def start_here(self): self.start.set(clock(self.pos.get()))
    def moved(self): self.pos_text(); self.want_frame()
    def pos_text(self):
        i = self.shown; self.pos_lbl.configure(text=f"{clock(self.pos.get())} / {clock(i.duration)}" if i and i.video else "")
    def trim_changed(self):
        i = self.shown; text = ""; bad = False; self.pos_text()
        if i and i.video:
            s, l = parse_time(self.start.get() or "0"), parse_time(self.length.get()) if self.length.get().strip() else 0
            i.bad = s is None or l is None or i.duration - s < 1 or (0 < l < 1)
            if not i.bad and (s, l or None) != (i.start, i.length): i.start, i.length, i.state = s, l or None, ""
            bad = i.bad; text = "Use times such as 45 or 1:30, inside the video." if bad else "Leave the length empty to go on to the end."
        self.trim_lbl.configure(text=text, foreground=BAD if bad else DIM); self.refresh()
    def want_frame(self, wait=250):
        if self.frame_timer: self.root.after_cancel(self.frame_timer)
        self.frame_timer = self.root.after(wait, self.get_frame)
    def get_frame(self):
        self.frame_timer = None; i = self.shown
        if not i or not self.ff: return
        self.frame_no += 1; n = self.frame_no; a = (self.ff, i, RATES[self.sr.get()], core.clean_call(self.call.get()) if self.show_call.get() else None, self.fit.get() == "fill", self.pos.get())
        threading.Thread(target=lambda: self.jobs.put(("frame", n, frame(*a))), daemon=True).start()

    # ---- numbers and buttons
    def still_seconds(self):
        t = self.secs.get().strip(); return int(t) if t.isdigit() and MIN_SECONDS <= int(t) <= 3600 else None
    def refresh(self):
        sr, secs = RATES[self.sr.get()], self.still_seconds(); need = 0
        for i in self.items:
            s = i.seconds(secs or 0); size = s * core.rates(sr)[3] / 8; need += size
            self.tree.item(i.row, values=(clock(s), size_text(size), i.state))
        note, bad = folder_note(self.folder.get(), need) if self.folder.get().strip() else ("Choose a folder.", True)
        if self.items: note += f"    These files: {size_text(need)}, {clock(sum(i.seconds(secs or 0) for i in self.items))}"
        self.folder_lbl.configure(text=note, foreground=BAD if bad else DIM)
        busy = bool(self.enc)
        for w in self.controls: w.state(["disabled" if busy else "!disabled"])
        self.go.configure(text="Cancel" if busy else "Convert"); self.go.state(["!disabled" if busy or (self.items and self.ff and not self.loading) else "disabled"])
        self.play_btn.state(["!disabled" if self.last and not busy else "disabled"])
    def say(self, text, bad=False): self.msg.configure(text=text, foreground=BAD if bad else TEXT)
    def choose_folder(self):
        d = filedialog.askdirectory(parent=self.root, title="Where to save the files", initialdir=self.folder.get())
        if d: self.folder.set(os.path.normpath(d))
    def launch(self, path):
        if WIN: os.startfile(path)
        else: subprocess.Popen(["open" if sys.platform == "darwin" else "xdg-open", path], stderr=subprocess.DEVNULL)
    def open_folder(self):
        if os.path.isdir(self.folder.get()): self.launch(self.folder.get())
    def play(self):
        i = self.selected(); f = getattr(i, "out", None) if i else None; f = f if f and i.state.startswith("Done") else self.last
        if self.enc or not f: return
        if not os.path.isfile(f): self.say("That file is not there any more.", True); return
        if self.play_exe: subprocess.Popen([self.play_exe, "-v", "error", "-autoexit", "-window_title", os.path.basename(f), "-x", "960", "-y", "540", f], stdin=subprocess.DEVNULL, **HIDE)
        else: self.launch(f)

    # ---- converting
    def convert(self):
        if self.enc: self.enc.cancel(); self.say("Stopping..."); return
        call, secs, folder = core.clean_call(self.call.get()), self.still_seconds(), self.folder.get().strip()
        wrong = next((i for i in self.items if getattr(i, "bad", False)), None)
        if not call: self.say("Type your callsign first. It goes out as the programme name.", True); return
        if not secs: self.say(f"Pictures and cards need a length from {MIN_SECONDS} to 3600 seconds.", True); return
        if wrong: self.say(f"Check the start and length of {wrong.name}.", True); return
        if not os.path.isdir(folder): self.say("The folder to save in is not there. Is the card in?", True); return
        sr = RATES[self.sr.get()]; items = list(self.items); outs = output_names(items, folder, sr)
        clash = next((i for i, o in zip(items, outs) if i.src and os.path.exists(o) and os.path.samefile(i.src, o)), None)
        if clash: self.say(f"{clash.name} would be written over itself. Choose another folder.", True); return
        there = [os.path.basename(o) for o in outs if os.path.exists(o)]
        if there and not messagebox.askokcancel(APP, "Replace the file that is already there?\n\n" + "\n".join(there[:8]) + ("\n..." if len(there) > 8 else ""), parent=self.root): return
        self.call.set(call); self.keep(); self.errors = []
        for i in items: i.state = "Waiting"
        a = (call, sr, secs, SPEEDS[self.speed.get()], self.fit.get() == "fill", self.show_call.get()); self.enc = enc = Encoder(self.ff)
        weight = [max(1, i.seconds(secs)) for i in items]; self.bar["value"] = 0; self.trim_state(); self.refresh()
        def work():
            done = 0
            for n, (i, o) in enumerate(zip(items, outs)):
                before = sum(weight[:n])
                self.jobs.put(("state", i, "Converting", before / sum(weight)))
                try: size = enc.run(i, o, *a, lambda p: self.jobs.put(("state", i, f"Converting {p:.0%}", (before + p * weight[n]) / sum(weight))))
                except Cancelled: self.jobs.put(("cancelled",)); return
                except (OSError, RuntimeError) as e: self.jobs.put(("failed", i, str(e)))
                else: done += 1; self.jobs.put(("made", i, o, size))
            self.jobs.put(("end", done, len(items)))
        self.say("Converting..."); threading.Thread(target=work, daemon=True).start()
    def finish(self):
        self.enc = None; self.trim_state(); self.refresh()
    def keep(self):
        save_settings({"call": core.clean_call(self.call.get()), "show_call": self.show_call.get(), "sr": self.sr.get(), "speed": self.speed.get(), "fit": self.fit.get(), "seconds": self.still_seconds() or 30, "folder": self.folder.get()})

    def poll(self):
        """results of the background work; only this thread touches the window"""
        try:
            while True:
                j = self.jobs.get_nowait(); k = j[0]
                if k == "add": self.insert(j[1])
                elif k == "added":
                    self.loading = False; self.say("Cannot use " + "; ".join(j[1][:3]) + (f" and {len(j[1]) - 3} more" if len(j[1]) > 3 else "") if j[1] else "", bool(j[1])); self.refresh()
                elif k == "frame":
                    if j[1] == self.frame_no and self.shown:
                        self.canvas.delete("all")
                        try: self.photo = tk.PhotoImage(data=j[2]); self.canvas.create_image(1, 1, image=self.photo, anchor="nw")
                        except tk.TclError: self.canvas.create_text(PREVIEW[0] // 2, PREVIEW[1] // 2, fill=DIM, text="No picture at this point")
                elif k == "state": j[1].state = j[2]; self.bar["value"] = j[3]; self.tree.set(j[1].row, "state", j[2])
                elif k == "made": j[1].state, j[1].out, self.last = f"Done: {os.path.basename(j[2])}", j[2], j[2]; self.tree.set(j[1].row, "state", j[1].state); self.tree.set(j[1].row, "size", size_text(j[3]))
                elif k == "failed": j[1].state = "Failed"; self.errors.append(f"{j[1].name}: {j[2]}"); self.tree.set(j[1].row, "state", "Failed")
                elif k == "cancelled":
                    for i in self.items: i.state = i.state if i.state.startswith("Done") else ""
                    self.bar["value"] = 0; self.finish(); self.say("Stopped. Files that were finished are kept.")
                elif k == "end":
                    self.bar["value"] = 1; self.finish(); n, of = j[1], j[2]
                    if self.errors: self.say(f"{n} of {of} files made. {self.errors[0][:300]}", True)
                    else: self.say(f"{'File' if n == 1 else f'All {n} files'} ready. " + ("Eject the card, then put it in the CYD." if drive_info(self.folder.get())[0] else "Copy to the top folder of the uSD card."))
        except queue.Empty: pass
        if self.closing and not self.enc: self.root.destroy(); return
        self.root.after(60, self.poll)
    def close(self):
        self.keep()
        if self.enc:                                                 # let the half-made file be tidied away first
            if messagebox.askokcancel(APP, "Stop converting and close?", parent=self.root): self.closing = True; self.enc and self.enc.cancel()
        else: self.root.destroy()

def check():
    """converter_app.py --check: used when the Windows program is built. Opens the window, makes a short file, and fails if any part is missing"""
    root = TkinterDnD.Tk(); app = App(root); root.update(); item = Item(card="bars")
    assert app.ff and app.play_exe, "ffmpeg or ffplay is missing"
    assert core.font(), "no font for the callsign"
    assert frame(app.ff, item, 250, "MYCALL", False, 0).startswith(b"\x89PNG"), "no preview"
    with tempfile.TemporaryDirectory() as d:
        n = Encoder(app.ff).run(item, os.path.join(d, "t.ts"), "MYCALL", 250, 5, "veryfast", False, True, lambda p: None)
        assert n >= round(5 * core.rates(250)[3] / 1504) * 188, f"wrong size: {n}"
    root.destroy()

def main():
    if "--check" in sys.argv: check(); return
    if WIN:
        import ctypes
        try: ctypes.windll.shcore.SetProcessDpiAwareness(1)          # sharp text on scaled screens
        except (AttributeError, OSError): pass
    root = TkinterDnD.Tk() if TkinterDnD else tk.Tk()
    app = App(root)
    if len(sys.argv) > 1: root.after(200, lambda: app.add(sys.argv[1:]))
    root.mainloop()

if __name__ == "__main__": main()
