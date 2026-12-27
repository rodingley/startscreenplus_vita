#!/usr/bin/env python3
"""The notification panel's filling, checked on Sony's own code (run by hand: it needs
Python's unicorn, "pip install unicorn").

Sony's UpdateList and its row's time are run as they are in a firmware's SceShell, with
the bytes src/notify_panel.cpp changes and its own hooks round them, compiled from that
file as the plugin's are. Only PAF underneath (the list, its rows, texts) is a simple
stand-in, and the notifications' table is made up: they arrive, are updated in place,
deleted, seen from elsewhere, or come with an older time, thousands of times over.

Each time, the rows must be the table's own: the events that are new and came since the
lock began, in the table's order (the home screen's panel's), as they are now; and the
event a tap reads for a row the one that row shows. The time on a row must be what
Sony's words say for its age, in the place it was given. An icon's look must be the
home screen's panel's: the highlight, or none on a notification's own picture.

And the lines of each kind of row Sony's classes make must stand where Sony's own code
puts them on the home screen's panel, the title sliding when it is too long.

A tap must open what Sony's own row for that event opens, for every type of event there
is, each row made and tapped by Sony's code; a finger's row stays the one it landed on when
a notification comes; Sony's list is untouched until the music panel is there, and stays
Sony's without it; and a touch counts for our panels only where libpaf's own code would
give it to them, with Sony's dialogs open over and behind them.

One that comes in must slide in, picture by picture, over libpaf's own list and animations: no
row on screen jumps, the frame grows round them, the scroll bar shows in no picture unless
there are more than fit, and it ends at the top, whether the list was
there, scrolled, held, still running from a flick, peeling, or several came at once.

  test_filling.py FIRMWARES [--vitasdk DIR] [--rounds N] [VERSION...]
"""
import glob, importlib.util, os, random, re, struct, subprocess, sys, tempfile, time

from unicorn import *
from unicorn.arm_const import *

TRACE = "--trace" in sys.argv
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
OURS, HEAP, STACK, FAKE = 0x91000000, 0x84000000, 0x88000000, 0x8A000000
T0 = 63900000000000000                              # a tick: some day in 2025
WORDS = {0x93D80BE7: "1 Minute Ago", 0xA6D44F10: "%1 Minutes Ago", 0x0989E4AB: "1 Hour Ago", 0x3A2A7190: "%1 Hours Ago"}


def build(sdk, out):
    """src/notify_panel.cpp as in the plugin (functions kept apart, to be called one by one),
    at an address of its own; what it uses from elsewhere left to stand-ins."""
    tool = lambda n: os.path.join(sdk, "bin", "arm-vita-eabi-" + n)
    obj, elf, stubs = (os.path.join(out, n) for n in ("n.o", "n.elf", "s.S"))
    flags = ("-O2 -fno-rtti -fno-exceptions -fno-unwind-tables -fno-builtin -fshort-wchar -fno-threadsafe-statics "
             "-fno-sized-deallocation -Wno-template-body -D__declspec(x)= -fno-inline -fno-ipa-cp -fno-ipa-sra -fno-ipa-icf").split()
    third = os.path.join(ROOT, "third_party")
    subprocess.check_call([tool("g++"), *flags, "-DSSM_VERSION=\"t\"", "-I" + third + "/paf/include", "-I" + ROOT + "/src",
                           "-c", ROOT + "/src/notify_panel.cpp", "-o", obj])
    none = subprocess.check_output([tool("nm"), "-u", obj], text=True).split()[1::2]
    with open(stubs, "w") as f:
        f.write(".syntax unified\n.thumb\n.text\n")
        for n in none:
            if not n.startswith("__aeabi"):
                f.write(".global %s\n.thumb_func\n%s: bx lr\nnop\n" % (n, n))
    subprocess.check_call([tool("gcc"), "-nostartfiles", "-nostdlib", "-Wl,-Ttext=0x%X" % OURS, "-Wl,--no-warnings", obj, stubs, "-lgcc", "-o", elf],
                          stderr=subprocess.DEVNULL)
    syms = {}
    for line in subprocess.check_output([tool("nm"), "-C", elf], text=True).splitlines():
        if len(line.split(None, 2)) < 3: continue
        a, _t, n = line.split(None, 2)
        syms.setdefault(re.sub(r"\(anonymous namespace\)::|\(.*", "", n), int(a, 16))
    return open(elf, "rb").read(), syms


class Vita:
    def __init__(self, shell, cf, elf, syms, patches):
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A9) if hasattr(uc, "ctl_set_cpu_model") else None
        uc.reg_write(UC_ARM_REG_C1_C0_2, uc.reg_read(UC_ARM_REG_C1_C0_2) | 0xF << 20)
        uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
        self.syms, self.calls = syms, {}
        s = self.elf = cf.VitaElf(shell)
        for p in s.loads:
            uc.mem_map(p[2], (p[5] + 0xFFF) & ~0xFFF)
            uc.mem_write(p[2], shell[p[1]:p[1] + p[4]])
        self.shell = s.loads[0][2]
        for at, size in ((HEAP, 0x2000000), (STACK, 0x100000), (FAKE, 0x10000)):
            uc.mem_map(at, size)
        uc.mem_map(OURS, 0x200000)
        ph, n = struct.unpack_from("<I", elf, 0x1C)[0], struct.unpack_from("<H", elf, 0x2C)[0]
        for i in range(n):
            t, off, va, _pa, fs, _ms = struct.unpack_from("<6I", elf, ph + 32 * i)
            if t == 1: uc.mem_write(va, elf[off:off + fs])
        self.heap, self.fakes, self.names = HEAP + 0x1000, FAKE + 0x4000, {}
        self.imports(s, shell)
        self.log = []
        uc.hook_add(UC_HOOK_CODE, self.step, begin=FAKE, end=FAKE + 0xFFFF)
        for lo, hi in self.spans: uc.hook_add(UC_HOOK_CODE, self.step, begin=lo, end=hi)

    # -- memory --
    def w(self, at, *v): self.uc.mem_write(at, struct.pack("<%dI" % len(v), *(x & 0xFFFFFFFF for x in v)))
    def r(self, at, n=1):
        v = struct.unpack("<%dI" % n, self.uc.mem_read(at, 4 * n)); return v[0] if n == 1 else v
    def q(self, at): return struct.unpack("<Q", self.uc.mem_read(at, 8))[0]
    def new(self, size):
        at = self.heap; self.heap += (size + 31) & ~15
        assert self.heap < HEAP + 0x2000000
        self.uc.mem_write(at, bytes(size + 8)); return at
    def text(self, at):
        out = b""
        while not out.endswith(b"\0"): out += self.uc.mem_read(at + len(out), 1)
        return out[:-1].decode()
    def wide(self, at):
        out = []
        while not out or out[-1]: out.append(struct.unpack("<H", self.uc.mem_read(at + 2 * len(out), 2))[0])
        return "".join(map(chr, out[:-1]))
    def put(self, s, wide=False):
        b = s.encode("utf-16-le" if wide else "utf-8") + b"\0\0"; at = self.new(len(b)); self.uc.mem_write(at, b); return at

    # -- stand-ins --
    def fake(self, name, fn):
        """an address (Thumb) that runs fn(args) -> r0, or a jump (pc, r0..r3, lr)"""
        at = self.fakes; self.fakes += 4
        self.uc.mem_write(at, b"\x70\x47\x00\xbf"); self.calls[at] = (name, fn, True); return at | 1
    def imports(self, s, shell):
        """every function SceShell imports, by NID: its stub becomes a return, with a stand-in where one is given"""
        self.by_nid, stubs = {}, []
        o_top, o_end = struct.unpack_from("<2I", shell, s.mi + 0x2C); seg0 = s.loads[0][1]; o = o_top
        while o < o_end:
            size, _v, _f, nf = struct.unpack_from("<4H", shell, seg0 + o)
            if size not in (0x34, 0x24): break
            at = seg0 + o + (0x10 if size == 0x34 else 0x0C)
            _lib, _name, *rest = struct.unpack_from("<%dI" % (5 if size == 0x34 else 4), shell, at); nids, ents = rest[-2:]
            for i in range(nf):
                nid, ent = (struct.unpack_from("<I", shell, s._off(x + 4 * i))[0] for x in (nids, ents))
                self.by_nid[nid] = ent; stubs.append(ent)
                self.uc.mem_write(ent, struct.pack("<I", 0xE12FFF1E)); self.calls[ent] = ("nid %08X" % nid, None, False)
            o += size
        self.spans = [(min(stubs), max(stubs) + 15)]
    def nf(self, name, fn):
        """a function of PAF's the plugin looks up itself"""
        at = self.syms["g_nf"]
        while self.text(self.r(at)) != name: at += 16
        self.w(at + 12, self.fake(name, fn))
    def sony(self, nid, name, fn):
        ent = self.by_nid.get(nid)
        if ent: self.calls[ent] = (name, fn, False)
    def ours(self, name, fn):
        at = self.syms.get(name)
        if at:
            at &= ~1; self.calls[at] = (name, fn, True); self.uc.hook_add(UC_HOOK_CODE, self.step, begin=at, end=at)
    def instead(self, name, fn):
        """one of the plugin's own functions not run: fn in its place"""
        self.uc.mem_write(self.syms[name] & ~1, b"\x70\x47"); self.ours(name, fn)
    def step(self, uc, at, size, _):
        c = self.calls.get(at)
        if not c: return
        name, fn, _thumb = c
        if fn is None: raise RuntimeError("no stand-in for %s (from 0x%X)" % (name, uc.reg_read(UC_ARM_REG_LR)))
        a = [uc.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        if TRACE: print(name, [hex(x) for x in a], "from 0x%X" % uc.reg_read(UC_ARM_REG_LR))
        v = fn(*a[:fn.__code__.co_argcount - hasattr(fn, "__self__")])
        if isinstance(v, tuple) and v and v[0] == "jump":
            _j, pc, args, lr = v
            for i, x in enumerate(args): uc.reg_write(UC_ARM_REG_R0 + i, x)
            uc.reg_write(UC_ARM_REG_LR, lr); uc.reg_write(UC_ARM_REG_PC, pc)
        elif isinstance(v, tuple): uc.reg_write(UC_ARM_REG_R0, v[0] & 0xFFFFFFFF); uc.reg_write(UC_ARM_REG_R1, v[1] & 0xFFFFFFFF)
        elif v is not None: uc.reg_write(UC_ARM_REG_R0, v & 0xFFFFFFFF)
    def stack(self, i): return self.r(self.uc.reg_read(UC_ARM_REG_SP) + 4 * i)
    def call(self, at, *args):
        uc = self.uc; end = FAKE + 0x100
        for i, x in enumerate(args): uc.reg_write(UC_ARM_REG_R0 + i, x & 0xFFFFFFFF)
        uc.reg_write(UC_ARM_REG_SP, STACK + 0xF0000); uc.reg_write(UC_ARM_REG_LR, end | 1)
        uc.emu_start(at | 1, end, count=50000000)
        assert uc.reg_read(UC_ARM_REG_PC) & ~1 == end, "stopped at 0x%X" % uc.reg_read(UC_ARM_REG_PC)
        return uc.reg_read(UC_ARM_REG_R0)


class Panel(Vita):
    """The start screen's list in Sony's hands and ours, over a stand-in PAF."""
    def __init__(self, shell, cf, elf, syms, patches, fw, plain=False):
        super().__init__(shell, cf, elf, syms, patches)
        self.fw, self.plain, self.freed, self.lock = fw, plain, set(), T0
        self.now = T0
        S = self.sony; G = lambda n: self.syms[n]
        length = lambda a: len(self.text(a)) if a else 0
        paf = self.fake("vtable", lambda: 1)
        self.vt = FAKE + 0x1000                         # every widget's and text's: any slot answers
        for i in range(0x200 // 4): self.w(self.vt + 4 * i, paf)
        self.w(self.vt + 0xF8, self.fake("GetDrawObj", self.drawobj))
        self.w(self.vt + 0x28, self.fake("SetPos", self.setpos)); self.w(self.vt + 0x2C, self.fake("SetSize", self.setsize))
        self.w(self.vt + 0x170, self.fake("AddDrawObj", self.adddraw))
        self.pos, self.words, self.rows, self.items, self.attrs, self.laid, self.stale = {}, {}, {}, {}, {}, set(), set()
        obj_new = lambda n: self.new(n)
        S(0xF5A2AA0C, "strlen", length); S(0x5CD08A47, "strcmp", lambda a, b: (self.text(a) > self.text(b)) - (self.text(a) < self.text(b)))
        S(0xFC5CD359, "new", obj_new); S(0x1B77082E, "delete", lambda a: 0)
        self.memcpy = lambda d, s, n: self.uc.mem_write(d, bytes(self.uc.mem_read(s, n))) or d
        S(0x2C5B6F9C, "memcpy", self.memcpy)
        for n in (0x75ECC54E, 0xE148AF94): S(n, "memset", lambda d, c, n: self.uc.mem_write(d, bytes([c & 255]) * n) or d)
        S(0xBED4F3D0, "wcslen", lambda a: len(self.wide(a)) if a else 0)
        S(0x13833CAE, "wcschr", self.wcschr)
        S(0x900114B8, "ParseSQLiteDateTime", self.parse); S(0x08943D3E, "ConvertDateTimeToRtcTick", self.tick)
        S(0x2DBDFC13, "~DateTime", lambda a: a)
        S(0x9D304F4A, "FindChild", self.child); S(0x7D86A619, "ListView::TypeName", lambda: FAKE + 0x3000)
        S(0x57D78B6F, "GetCellNum", lambda l, s: len(self.cells)); S(0xCBA27AAC, "DeleteCell", self.delcell); S(0x82515E71, "InsertCell", self.inscell)
        S(0x6DB38377, "GetCurrentNetworkTick", self.clock)
        S(0xF72FC59E, "Framework", lambda: FAKE + 0x3000); S(0x85A057E3, "GetCommonString", lambda f, i: self.strings[self.r(i + 0xC)])
        S(0xF67F76D0, "swprintf", self.swprintf)
        for n in (0x2E2A1124, 0xF408D743): S(n, "TypeName", lambda: FAKE + 0x3000)
        S(0xF201F98D, "TextObj", lambda o, s: self.w(o, self.vt) or o)
        S(0xAE415C90, "SetString", self.setwords)
        for n in (0x2C21F568, 0xC67B9EFB): S(n, "text attribute", lambda o: 0)
        for n in (0x983F37A1, 0x70FB2F76): S(n, "layout attribute", self.attribute)
        S(0x959210C3, "layout attribute (float)", lambda o, a: self.attribute(o, a, self.s0())); S(0xC62A7A6E, "style attribute (float)", lambda o, a: self.attribute(o, "font" if a == 1 else -a, self.s0()))
        S(0xA1B995E7, "GetLineCount", self.linecount); S(0x8707622C, "GetLineInfo", self.lineinfo)
        S(0x98518319, "PlaneObj", lambda o, s: self.w(o, self.vt) or o)
        for n, k in ((0x69F9535E, "PlaneObj type"), (0x14F2FA80, "SetScaleMode"), (0x9FAF51CF, "Release")): S(n, k, lambda: 0)
        S(0x38FFFE8E, "GetTexture", lambda out: self.w(out, 0) or out); S(0x19CEFDA7, "GetString", lambda: self.datefmt and self.put("", True))
        S(0x5F05DE68, "ID2IDHash", lambda: 1)
        both = lambda o, t: self.w(o, self.put(t), len(t.encode()), 0, self.put(t, True), len(t), 0) or o
        S(0x5DF278C9, "String(wchar_t*)", lambda o, t: both(o, self.wide(t))); S(0x5AB8BCDE, "String(string)", lambda o, t: both(o, self.text(self.r(t))))
        S(0x9C4ABDBE, "String(wstring)", lambda o, t: both(o, self.wide(self.r(t)))); S(0x96777934, "~String", lambda o: o)
        S(0xC4936D3E, "GetWString", lambda out, o: self.w(out, *self.r(o + 12, 2)) or out)
        S(0x23A39B05, "Utf8ToUtf16", lambda a, out: self.w(out, self.put(self.text(self.r(a)), True), len(self.text(self.r(a)))) or 0)
        S(0x909913D9, "ConvertUtcToLocalTime", lambda a, b: self.uc.mem_write(b, bytes(self.uc.mem_read(a, 8))) or 0)
        S(0x6EC994D7, "ConvertRtcTickToDateTime", lambda d, t: self.uc.mem_write(d, bytes(self.uc.mem_read(t, 8))) or d)
        S(0xD8B77FA4, "GetDateFormat", lambda: self.datefmt); S(0xF8D1975F, "format a date", lambda t, o, n, f: self.uc.mem_write(o, (self.wide(f) + "\0").encode("utf-16-le")) or 0)
        S(0x628E343E, "AppIconSimple::TypeName", lambda: FAKE + 0x3000); S(0xF1530118, "an icon's look", self.look)
        for n in (0x06BD5A37, 0xFF5BC957): S(n, "fade in", lambda t: t)
        S(0x9B9A9406, "anything in it not laid out yet", lambda w: 0)
        self.strings = {k: self.put(v, True) for k, v in WORDS.items()}
        self.datefmt = self.new(12); self.w(self.datefmt, self.put("%d/%m/%Y", True), 8)
        # the plugin's own
        for n, f in (("sceClibMemset", lambda d, c, n: self.uc.mem_write(d, bytes([c & 255]) * n) or d),
                     ("sceClibMemcpy", self.memcpy), ("memset", lambda d, c, n: self.uc.mem_write(d, bytes([c & 255]) * n) or d), ("memcpy", self.memcpy),
                     ("sceKernelGetProcessTimeWide", lambda: (self.now & 0xFFFFFFFF, self.now >> 32)),
                     ("sceClibSnprintf", self.snprintf), ("logLine", self.logline)):
            self.ours(n, f)
        self.w(G("g_pafText"), FAKE); self.w(G("g_pafTextSize"), 0x10000)
        self.w(G("g_shellText"), self.shell); self.w(G("g_shellTextSize"), self.elf.loads[0][5])
        table = {"Widget::FindChild": self.child, "ListView::GetCellNum": lambda l, s: len(self.cells), "ListView::GetListItem": lambda l, s, i: self.cells[i]["row"] if i < len(self.cells) else 0,
                 "ListView::InsertCell": self.inscell, "ListView::DeleteCell": self.delcell, "TextObj::SetStyleAttribute (v4)": lambda o: 0,
                 "DateTime::ParseSQLiteDateTime": self.parse, "DateTime::ConvertDateTimeToRtcTick": self.tick, "rtc::GetCurrentNetworkTick": self.clock,
                 "TextObj::SetLayoutAttribute (v2)": lambda o, a, v: self.attribute(o, a, struct.unpack("<2f", self.uc.mem_read(v, 8))), "TextObj::SetLayoutAttribute (bool)": self.attribute,
                 "ListView::GetCellSizeDefault": lambda out: self.uc.mem_write(out, struct.pack("<4f", 694, 76, 0, 0)) and 0,
                 "ScrollViewBase::GetViewFocus": lambda out: self.uc.mem_write(out, struct.pack("<2f", 0, self.f(G("g_baseFocus")) - self.scroll)) and 0,
                 "Framework::Instance": lambda: FAKE + 0x3000, "Framework::GetEnvironmentInstance": lambda f: self.env,
                 "Plugin::Find": self.plugin, "Plugin::GetInterface": self.interface,
                 "TextObj::GetBounds": self.bounds, "TextObj::GetLength": lambda o, n: self.w(n, len(self.words.get(o, ""))) or 0, "TextObj::GetLineCount": self.linecount}
        self.scroll, self.env, self.touched = 0, 0, []
        at = G("g_nf"); nothing = self.fake("nothing", lambda: 0)
        change = lambda n: self.fake(n, lambda w, v: self.touched.append((n, w)) or 0)   # what changes Sony's list
        while self.r(at) and OURS <= self.r(at) < OURS + 0x200000:
            name = self.text(self.r(at)); self.w(at + 12, self.fake(name, table[name]) if name in table else change(name) if self.changes(name) else nothing); at += 16
        # the start screen, its list and the hooks
        self.cells = []
        self.group, self.frame, self.list, self.obj = self.widget(), self.widget(), self.widget(), self.new(0x100)
        self.w(self.obj + 0x1C, self.group); self.w(self.obj + 0x68, T0 & 0xFFFFFFFF, T0 >> 32)
        self.w(G("g_obj"), self.obj); self.w(G("g_list"), self.list)
        self.uc.mem_write(G("g_ready"), b"\0" if plain else b"\1")
        self.uc.mem_write(G("g_fillOn"), b"\1")
        for ref, old in (("g_updateRef", self.shell + fw[1] | 1), ("g_timeRef", self.shell + fw[4] | 1), ("g_iconRef", self.shell + fw[5] | 1), ("g_laidRef", self.shell + fw[6] | 1), ("g_createRef", self.fake("Create", self.create))):
            h = self.new(16); self.w(h, 0, 0, old); self.w(G(ref), h)
        self.made = self.fake("created", self.created)
        for col, at, size, now in patches: self.uc.mem_write(self.shell + fw[1 + col] + at, now[:size])
        for i in range(4): self.w(FAKE + 0x3000 + 4 * i, 0)

    @staticmethod
    def changes(name): return bool(re.search(r"::(Set|Template|\((move|view|scroll bar))", name))
    def plugin(self, name): return FAKE + 0x3800 + 4 * PLUGINS.index(self.text(name))
    def interface(self, p, n):
        """a plugin's functions: Sony's, each noted down instead of run"""
        assert n == 1
        if not hasattr(self, "tables"):
            self.tables, self.opened, code = {}, [], bytes(self.uc.mem_read(self.shell, 0x100000))
            def slot(plugin, at, push, say):
                fn = code.index(bytes((push, 0xB5)), 0x2000 + 0x8000 * len(self.tables)) & ~1
                while fn & 1 or code[fn:fn + 2] != bytes((push, 0xB5)): fn += 1
                t = self.tables[FAKE + 0x3800 + 4 * PLUGINS.index(plugin)] = self.new(0x80); self.w(t + at, self.shell + fn | 1)
                self.uc.mem_write(self.shell + fn + 2, b"\x30\xBD" if push == 0x30 else b"\x70\xBD" if push == 0x70 else b"\x10\xBD")
                self.calls[self.shell + fn] = (plugin, lambda a, b, c: self.opened.append(say(a, b)) or 0, True)
                self.uc.hook_add(UC_HOOK_CODE, self.step, begin=self.shell + fn, end=self.shell + fn)
            slot("download_plugin", 0x18, 0x30, lambda a, b: ("a download", a, b))
            slot("livearea_plugin", 0x2C, 0x70, lambda a, b: ("a LiveArea", self.text(a), self.text(b) if b else None))
            slot("applauncher_plugin", 0x10, 0x10, lambda a, b: ("an icon", self.text(self.r(a)), b))
        return self.tables[p]

    # -- texts, laid out by a stand-in for PAF's other thread: letters half as wide as high, capitals
    #    0.8 of the size and 1.4 of 25 over a line's middle (as measured on the Vita). The object
    #    itself is as big as its words only once PAF has updated it, later (libpaf 0x86060) --
    def s0(self): return struct.unpack("<f", struct.pack("<I", self.uc.reg_read(UC_ARM_REG_S0)))[0]
    def f(self, at, n=1): v = struct.unpack("<%df" % n, self.uc.mem_read(at, 4 * n)); return v[0] if n == 1 else v
    def setpos(self, o, v):
        self.pos[o] = self.f(v, 2); self.uc.mem_write(o + 8, bytes(self.uc.mem_read(v, 8))); return 0
    def setsize(self, o, v):
        self.attribute(o, 6, self.f(v, 2)); return 0    # not its own size: PAF's update sets that
    def attribute(self, o, a, v):
        have = self.attrs.setdefault(o, {})
        if a == 7: have[a] = v; return 0                # what is seen of it: nothing to lay out
        if have.get(a) == v: return 0
        have[a] = v; self.laid.discard(o)
        return 1
    def setwords(self, o, s):
        self.words[o] = self.wide(self.r(s)); self.laid.discard(o); return 0
    def lines(self, o):
        have = self.attrs.get(o, {}); font = have.get("font", 25.0); return self.words.get(o, "").split("\n")[:have.get(3) or 99], font, have.get(5) or font * 1.2
    def lay(self, row):
        """those of a row's texts that wait for it laid out"""
        for o in row:
            if o not in self.laid: self.laid.add(o); self.stale.add(o)
    def update(self, row):
        """their objects as big as their words; True if any wasn't"""
        new = [o for o in row if o in self.stale and o in self.laid]
        for o in new:
            t, font, pitch = self.lines(o); have = self.attrs.get(o, {}); w, h = have.get(6, (0, 0)); self.stale.discard(o)
            self.uc.mem_write(o + 0x18, struct.pack("<2f", w, len(t) * pitch if have.get(10) else h))
        return bool(new)
    def bounds(self, o, b):
        if o not in self.laid: return 0x80AF0001
        t, font, pitch = self.lines(o); self.uc.mem_write(b, struct.pack("<2f", max(map(len, t)) * font / 2, len(t) * pitch)); return 0
    def linecount(self, o, n):
        if o not in self.laid: return 0x80AF0001
        self.w(n, len(self.lines(o)[0]) if self.words[o] else 0); return 0
    def line(self, o, i):
        """a line's top, its capitals' and its baseline, from the top of the box it is laid out in"""
        t, font, pitch = self.lines(o); have = self.attrs.get(o, {}); box = len(t) * pitch if have.get(10) else have.get(6, (0, 0))[1]
        top = (box - len(t) * pitch) / 2 + i * pitch; caps = pitch / 2 - 1.4 * font / 25 - 0.4 * font
        return top, caps, caps + 0.8 * font
    def lineinfo(self, o, i, at):
        assert o in self.laid; top, caps, base = self.line(o, i); self.uc.mem_write(at + 8, struct.pack("<6f", 0, top, 9, 9, caps, base)); return 0
    def caps(self, o, i=0):
        """where a line's capitals start and end, down from the row's top"""
        top, caps, base = self.line(o, i); at = -self.f(o + 0xC) - self.f(o + 0x1C) / 2 + top; return at + caps, at + base
    def edges(self, o): x, w = self.f(o + 8), self.f(o + 0x18); return x - w / 2, x + w / 2

    def look(self, icon, how):
        self.looks[icon] = how; plane = self.r(icon + 0x27C); self.w(plane + 0x34, 0x20 if how == 0 else 0); return 0
    def widget(self):
        w = self.new(0x300); self.w(w, self.vt); return w
    def wcschr(self, s, c):
        i = self.wide(s).find(chr(c & 0xFFFF)); return s + 2 * i if i >= 0 else 0
    def parse(self, d, s):
        t = self.text(s); self.uc.mem_write(d, struct.pack("<Q", int(t[1:] or 0))); return d
    def tick(self, d): return self.r(d), self.r(d + 4)
    def clock(self, p): self.uc.mem_write(p, struct.pack("<Q", self.now)); return 0
    def child(self, w, i):
        h = self.r(i + 0xC) if self.r(i + 0xC) else self.r(i + 12)
        if w == self.group: return self.frame if h == 0x162D2A4E else self.list
        if w == self.frame: return self.list
        return self.items.get((w, "drawer"), 0) if h == 0x0CB08F6A else 0
    def drawobj(self, d, i): return self.items.get((d, i), 0)
    def adddraw(self, d, p, i): self.items[(d, i)] = self.r(p); self.w(self.r(p + 4) + 4, 2); return 0
    def delcell(self, l, s, i, n):
        del self.cells[i:i + n]; return 0
    def inscell(self, l, s, i, n):
        self.cells[i:i] = [{"row": 0} for _ in range(n)]; return 0
    def fmt(self, f, args):
        i = iter(args)
        def one(m):
            v = next(i); k = m.group(3)
            if k == "s": return self.text(v)[:int(m.group(2)[1:]) if m.group(2) else None]
            if k == "d": return str(v - (1 << 32) if v >> 31 else v)
            return (("%" + m.group(1) + k) % v) if k in "Xx" else str(v)
        return re.sub(r"%([-0-9]*)(\.\d+)?([dsuXx])", one, f).replace("%%", "%")
    def varargs(self, first, n=40):
        regs = [self.uc.reg_read(UC_ARM_REG_R0 + i) for i in range(first, 4)]
        return regs + [self.stack(i) for i in range(n)]
    def logline(self, f): self.log.append(self.fmt(self.text(f), self.varargs(1))); return 0
    def snprintf(self, d, n, f):
        t = self.fmt(self.text(f), self.varargs(3)).encode()[:n - 1]; self.uc.mem_write(d, t + b"\0"); return len(t)
    def swprintf(self, d, n, f):
        t = self.wide(f)
        if "%llu" in t:
            sp = self.uc.reg_read(UC_ARM_REG_SP); t = t.replace("%llu", str(self.q(sp)))
        self.uc.mem_write(d, (t + "\0").encode("utf-16-le")); return len(t)

    # -- a row made: Sony's Create up to its item asking for its time --
    def create(self, factory, param):
        seg_cell = self.r(param, 3); row, item, drawer = self.widget(), self.new(0x200), self.widget()
        data = self.r(self.obj + 0x40); ev = self.r(data + 8 * seg_cell[2])
        self.uc.mem_write(item + 8, bytes(self.uc.mem_read(ev, 0x100)))   # as Sony's copy of the list's event (0x23D71C)
        self.items[(row, "drawer")] = drawer
        self.rows[row] = (item, drawer, self.texts[ev])
        self.back = (row, self.uc.reg_read(UC_ARM_REG_LR))
        return ("jump", self.syms["rowTimeHook"] | 1, (item, drawer, 0, 0), self.made)
    def created(self):
        row, lr = self.back; self.uc.reg_write(UC_ARM_REG_LR, lr); return ("jump", lr, (row, 0, 0, 0), lr)
    def layout(self, shown):
        """the rows in view made, the others let go"""
        for i, c in enumerate(self.cells):
            if i in shown and not c["row"]:
                p = self.new(16); self.w(p, self.list, 0, i, self.list)
                c["row"] = self.call(self.syms["rowCreateHook"], 0, p, 0, 0)
            elif i not in shown: c["row"] = 0

    # -- the table --
    def give(self, table):
        """the job's array: references to events, handed to the hooked UpdateList"""
        self.texts = getattr(self, "texts", {})
        arr = self.new(8 * len(table) + 8); deleter = self.__dict__.setdefault("deleter", self.fake("event let go", lambda e: self.freed.add(e) or 0))
        empty = self.__dict__.setdefault("empty", self.put(""))
        for i, e in enumerate(table):
            ev = self.new(0x100)
            for at in (0x00, 0x0C, 0x30, 0x44, 0x50, 0x5C, 0x68, 0x74, 0x80, 0x8C, 0x98, 0xA4, 0xB0, 0xBC, 0xCC, 0xD8, 0xE4): self.w(ev + at, empty)
            self.w(ev, self.put(e["app"]), len(e["app"])); self.w(ev + 0xC, self.put(e["item"]), len(e["item"]))
            t = "T%d" % e["at"] if e["at"] else ""; self.w(ev + 0xE4, self.put(t), len(t))
            self.w(ev + 0x18, e["id"], 0); self.uc.mem_write(ev + 0x2C, bytes([e["new"]])); self.w(ev + 0x40, e["icon"]); self.w(ev + 0xF8, e["hash"])
            self.w(ev + 0x20, e.get("type", 0x102), 0); self.w(ev + 0xFC, e.get("mark", 0))
            for at, t in ((0xB0, e.get("title", e["text"])), (0xBC, e.get("under", ""))): self.w(ev + at, self.put(t), len(t.encode()))
            ctl = self.new(16); self.w(ctl, ev, 1, 1, deleter); self.w(arr + 8 * i, ev, ctl); self.texts[ev] = (e["id"], e["hash"], e["text"])
        vec = self.new(12); self.w(vec, arr, len(table), len(table))
        self.call(self.syms["updateListHook"], self.obj, vec)
        for i in range(len(table)):                     # the job lets its references go
            ctl = self.r(arr + 8 * i + 4); n = self.r(ctl + 4) - 1; self.w(ctl + 4, n)
            if not n: self.freed.add(self.r(arr + 8 * i))
    def listed(self):
        data, n = self.r(self.obj + 0x40, 2)
        evs = [self.r(data + 8 * i) for i in range(n)]
        assert not self.freed & set(evs), "the list holds an event already let go"
        return [self.texts[e] for e in evs]


def due(table): return [(e["id"], e["hash"], e["text"]) for e in table if e["new"] == 1 and e["at"] >= T0]


def run(panel, rounds, seed):
    """made-up days of notifications; returns (fills, rows that showed something else, first of them)"""
    rnd = random.Random(seed); table, nid, wrong, first, now = [], 1, 0, None, T0
    for k in range(rounds):
        for _ in range(rnd.choice((1, 1, 1, 2, 3, 8))):
            now += rnd.randrange(1, 90) * 1000000; kind = rnd.random()
            fresh = lambda at: dict(id=nid, hash=rnd.getrandbits(31), app="APP%05d" % rnd.randrange(12), item="g%d" % rnd.randrange(3), at=at, new=1, icon=0, text="text %d" % nid)
            if kind < 0.45 or not table:
                e = fresh(now if rnd.random() < 0.85 else now - rnd.randrange(0, 4000) * 1000000); nid += 1
                table = [x for x in table if (x["app"], x["item"]) != (e["app"], e["item"])] + [e]
            else:
                e = rnd.choice(table)
                if kind < 0.60: e.update(text=e["text"] + "+", hash=e["hash"] + 1)            # words only
                elif kind < 0.70: e.update(text=e["text"] + "t", hash=e["hash"] + 1, at=now, new=1)
                elif kind < 0.75: e.update(icon=e["icon"] + 1, hash=e["hash"] + 1)
                elif kind < 0.88: table.remove(e)
                elif kind < 0.97: e.update(new=0, hash=e["hash"] + 1)
                else:
                    for x in table: x.update(new=0, hash=x["hash"] + 1)                       # the home panel closed
        table = sorted(table, key=lambda x: (-x["at"], -x["id"]))[:64]
        panel.now = now; panel.give(table)
        want = due(table); top = rnd.randrange(0, max(1, len(want) - 2)); panel.layout(range(top, top + 4))
        have = panel.listed(); bad = have != want or len(panel.cells) != len(want)
        for i, c in enumerate(panel.cells):
            if c["row"] and (i >= len(want) or panel.rows[c["row"]][2][::2] != want[i][::2]): bad = True   # what it says; its count may be older
        if bad: wrong += 1; first = first or k
        if not panel.plain:
            shows = [panel.call(panel.syms["showsItsEvent"], i) & 255 for i in range(len(panel.cells))]    # what a row is made again by
            assert (len(shows) == len(want) and all(shows)) != bad, (k, shows, want)
            panel.last = "%d events in the table, %d new since the lock and shown" % (len(table), len(want))
    return wrong, first


def twice(panel):
    """Sony writes a new one twice: the same words again leave its row alone, others make it again"""
    e = lambda i, **k: dict(dict(id=600 + i, hash=i, app="APP%d" % i, item="t", at=T0 + i, new=1, icon=0, text="t%d" % i), **k)
    def fill(t): panel.log = []; panel.now += 1000000; panel.give(t); panel.layout(range(4)); return [c["row"] for c in panel.cells]
    panel.give([]); fill([e(1)]); was = fill([e(2), e(1)])
    assert fill([e(2, hash=90), e(1)]) == was, panel.log
    assert fill([e(2, hash=90), e(1)]) == was and not panel.log, panel.log                      # and not asked again
    now = fill([e(2, hash=91, text="other"), e(1)]); assert now[0] != was[0] and now[1] == was[1], panel.log
    new = fill([e(2, hash=92, text="other", icon=7), e(1)]); assert new[0] != now[0] and new[1] == now[1], panel.log      # a new picture: Sony's own list does it
    was = fill([e(2, hash=93, text="other", icon=7, type=0x80), e(1)]); assert fill([e(2, hash=94, text="other", icon=7, type=0x80), e(1)]) == was, panel.log         # every kind
    assert fill([e(2, hash=95, text="other", icon=7, type=0x80, mark=3), e(1)])[0] != was[0], panel.log
    panel.give([])


def icons(panel):
    """an icon's look, as its picture comes: Sony's number for it (0 the highlight, 2 a square, 3 flat)"""
    panel.looks, panel.log, planes = {}, [], {}
    def one(item, hook=True):
        icon, plane = panel.widget(), panel.new(0x40); panel.w(plane, panel.vt); panel.w(icon + 0x27C, plane); planes[item] = plane
        panel.call(panel.syms["iconLookHook"] if hook else panel.shell + panel.fw[5], item, icon, 0, 0); return panel.looks[icon]
    e = dict(id=8888, hash=5, app="APP", item="t", at=T0 + 1, new=1, icon=0, text="t")
    panel.now = T0 + 1; panel.give([]); panel.give([dict(e, id=8887, item="p", at=T0 + 2, icon=900), e]); panel.layout(range(4))
    own, app = (panel.rows[c["row"]][0] for c in panel.cells)
    home, other = panel.new(0x200), panel.new(0x200); panel.w(home + 0x118, 1)
    got = [one(app), one(own), one(home), one(other), one(app, False)]
    assert got == [0, 2, 0, 3, 3], got                  # ours twice, the home panel's row, a row that isn't ours, Sony's alone
    lit = lambda item: panel.r(planes[item] + 0x34) & 0x20
    assert panel.r(app + 0x118) == 0 and not panel.log and lit(home) and not lit(own) and not lit(other), (panel.log, planes)


def times(panel):
    """the words on a row for each age, as made and as kept up to date"""
    e = dict(id=9999, hash=5, app="APP", item="t", at=T0 + 1, new=1, icon=0, text="t"); M = 60000000
    panel.now = T0 + 1; panel.give([]); panel.give([e]); panel.layout(range(4)); out = []
    row = panel.cells[0]["row"]; item, drawer, _ = panel.rows[row]; obj = panel.items[(drawer, 2)]
    for m, want in ((0, "1 Minute Ago"), (1, "1 Minute Ago"), (2, "2 Minutes Ago"), (59, "59 Minutes Ago"), (60, "1 Hour Ago"), (119, "1 Hour Ago"),
                    (120, "2 Hours Ago"), (1439, "23 Hours Ago"), (1440, None)):
        panel.now = T0 + 1 + m * M + 5
        panel.call(panel.syms["keepTimes"])
        got = panel.words[obj]; out.append(got)
        assert got == want or (want is None and "/" in got), (m, got, want)
        assert panel.r(item + 0x118) == 0, "the item's mode isn't given back"
    x, y = panel.pos[obj]; assert abs(x - 131.156) < 0.01 and y == -80, (x, y)
    return out


# Every kind of row Sony's classes make that can be new (so shown on the start screen): its class (their
# order in SceShell), what the event says, and how it stands.
SYSTEM, DOWNLOAD, APP, TWO, MIX = range(5)
LONG = "You have earned a trophy that has a really long name of its own"
ROWS = (
    ("one line",                       APP,      dict(title="A test notification")),
    ("one line, too long",             APP,      dict(title=LONG)),
    ("one line, its own picture",      APP,      dict(title="A test notification", icon=900)),
    ("a title of two lines",           APP,      dict(title="The first line\nThe second line")),
    ("two lines (a trophy)",           TWO,      dict(type=0xA00, title="You have earned a trophy.", under="Mole Hill", icon=900)),
    ("two lines, both too long",       TWO,      dict(type=0xA00, title=LONG, under=LONG + ", and longer than that")),
    ("two lines, the second of two",   TWO,      dict(type=0xA00, title="You have earned a trophy.", under="Mole\nHill")),
    ("two lines, a title of two",      TWO,      dict(type=0xA00, title="You have\nearned a trophy.", under="Mole Hill")),
    ("two lines (progress finished)",  SYSTEM,   dict(type=0x80, title="Copied", under="12 of 12 files")),
    ("two lines (Near)",               MIX,      dict(title="Near", under="New goods")),
    ("two lines, the yellow mark",     DOWNLOAD, dict(type=0x07, title="1001 Spikes", under="Installed", mark=1)),
    ("two lines, long, yellow mark",   DOWNLOAD, dict(type=0x07, title=LONG, under=LONG + ", and longer than that", mark=1)),
)


def kinds(panel, hooked=True):
    """each kind of row, its texts made by Sony's own class and moved by ours, beside the same row made by
    the same code for the home screen's panel: the lines must stand as high, and start as far in"""
    panel.hooked, panel.jumps = hooked, []; uc = panel.uc; want = struct.pack("<I", panel.shell + panel.fw[4] | 1); seg = bytes(uc.mem_read(panel.shell, 0x560000))
    tables = [panel.shell + i - 0x34 for i in range(0, len(seg), 4) if seg[i:i + 4] == want]
    assert len(tables) == 5, tables
    half, out = 370 / 2 / (64 / 90), []
    left, right, time_right = -half + 85, half - 91, half - 24
    def kept(item):
        """what the plugin keeps of a row's words (RowWords, by its place in g_made)"""
        i = next(i for i in range(64) if panel.r(panel.syms["g_made"] + 88 * i + 4) == item); return panel.syms["g_words"] + 76 * i
    def make(item, drawer, text, mode):
        """what Sony's class does as a row is made: the words, the line under them, the mark"""
        vt = panel.r(item); s = panel.new(16); panel.w(s, panel.put(text), len(text)); title = panel.new(0x58); panel.w(title, panel.vt); panel.items[(drawer, 0)] = title
        panel.w(item + 0x118, mode); panel.attribute(title, 10, 1)
        panel.call(panel.r(vt + 0x30), item, drawer, s)
        if panel.r(vt + 0x3C): panel.call(panel.r(vt + 0x3C), item, drawer)
        panel.call(panel.r(vt + 0x2C), item, drawer)
        if mode: panel.call(panel.r(vt + 0x34), item, drawer)
    def laidout(item, drawer, late=()):
        row = [(i, panel.items[(drawer, i)]) for i in range(3) if (drawer, i) in panel.items]
        new = panel.update([o for _, o in row])         # those left the time before
        panel.lay([o for _, o in row])
        if not (panel.update([o for i, o in row if i not in late]) or new): return False
        panel.call(panel.syms["laidOutHook"] if panel.hooked else panel.shell + panel.fw[6], 0, drawer, 0x100008, item)       # Sony's own listener, through ours
        return True
    def heights(name, drawer, hdrawer, when):
        """the capitals of each text as high as on the home screen's panel; ours"""
        places = []
        for i in range(3):
            o, s = (panel.items.get((d, i), 0) for d in (drawer, hdrawer))
            if not o: continue
            a, b = panel.caps(o), panel.caps(s); places.append(a); two = panel.items.get((drawer, 1), 0)
            assert abs(a[0] - b[0]) <= (1.01 if not two and i == 0 else 0.01), "%s: text %d's capitals %.2f to %.2f down, %.2f to %.2f on the home screen's panel (%s)" % ((name, i) + a + b + (when,))
        return places
    for k, (name, cls, e) in enumerate(ROWS):
        # PAF updates all of a row's texts at once, or, seen as rows come while the start screen peels, some
        # or all of them only after our tick has seen them laid out.
        for minutes, late in ((0, ()), (11, (0, 1, 2)), (11, (1, 2)), (11, (0,))):
            e = dict(dict(id=7000 + k, hash=5, app="APP", item="t", at=T0 + 1, new=1, icon=0, text=name, under=""), **e)
            panel.now = T0 + 1 + minutes * 60000000; panel.w(panel.syms["g_timesAt"], 0, 0); panel.give([]); panel.give([e]); panel.layout(range(4)); panel.log = []
            item, drawer, _ = panel.rows[panel.cells[0]["row"]]; panel.w(item, tables[cls]); make(item, drawer, e["title"], 0)
            home, hdrawer = panel.new(0x200), panel.widget(); uc.mem_write(home, bytes(uc.mem_read(item, 0x200))); make(home, hdrawer, e["title"], 1); laidout(home, hdrawer)
            seen, slid, drawn, jumps, shown = set(), ([], []), None, [], False
            texts = [i for i in range(3) if (drawer, i) in panel.items]; at = lambda: [tuple(round(v, 1) for v in panel.f(panel.items[(drawer, i)] + 8, 2)) for i in texts]
            for tick in range(900):
                panel.now += 16667
                if tick == 300: panel.now += 120000000; panel.call(panel.syms["keepTimes"])   # the time wider, as they slide
                panel.call(panel.syms["lookForWords"])
                if tick > 4: seen.add(panel.attrs[panel.items[(drawer, 0)]][7][0])
                for i in range(2 if e["under"] else 1): slid[i].append(panel.attrs[panel.items[(drawer, i)]][7][0])
                if drawn and drawn != at(): jumps.append((tick, drawn, at()))                  # where Sony showed them, and where our next tick has them
                shown |= laidout(item, drawer, late); drawn = at() if shown and all(panel.items[(drawer, i)] in panel.laid for i in texts) else None
            panel.jumps.append((name, minutes, late, jumps)) if jumps else None
            for t, at in zip((e["title"], e["under"]), slid):
                if len(t) > 60: assert at[340] > at[299] + 30 > 100, (name, "starts again when the time changes", at[290:345:9])
            panel.call(panel.syms["lookForWords"])
            heights(name, drawer, hdrawer, "updated late: %s" % (late,))
            if e["under"]:                              # other words in it, of another height, and back
                title, text = panel.items[(drawer, 0)], panel.words[panel.items[(drawer, 0)]]
                for words in (text + "\nmore", text):
                    panel.words[title] = words; panel.laid.discard(title)
                    for _ in range(4): panel.call(panel.syms["lookForWords"]); laidout(item, drawer, late)
                    panel.call(panel.syms["lookForWords"])
            assert panel.words[panel.items[(drawer, 2)]] == ("13 Minutes Ago" if minutes else "2 Minutes Ago"), panel.words[panel.items[(drawer, 2)]]
            assert panel.r(item + 0x118) == 0, name + ": the item's mode isn't given back"
            ours, sony = ([panel.items.get((d, i), 0) for i in range(4)] for d in (drawer, hdrawer))
            assert bool(ours[3]) == bool(sony[3]) == bool(e.get("mark")) and bool(ours[1]) == bool(sony[1]) == bool(e["under"]), (name, ours, sony)
            shift = 30 if ours[3] else 0; places = heights(name, drawer, hdrawer, "its words changed, updated late: %s" % (late,))
            for i, (o, s) in enumerate(zip(ours[:3], sony[:3])):
                if not o: continue
                n = len(panel.lines(o)[0]); assert n == len(panel.lines(s)[0]) and panel.words[o] == panel.words[s] or i == 2, (name, i, panel.words[o], panel.words[s])
            title = panel.edges(ours[0]); assert abs(title[0] - left - shift) < 0.01 and abs(title[1] - right) < 0.01, (name, title)
            assert abs(panel.edges(sony[0])[0] - (-383 + 85 + shift)) < 0.01, panel.edges(sony[0])
            time_left = time_right - len(panel.words[ours[2]]) * panel.attrs[ours[2]].get("font", 25) / 2
            if ours[1]:
                deep = 5 if cls == SYSTEM else 0            # Sony's own second line there, on the home screen's panel
                a, b = panel.edges(ours[1]); assert abs(a - left - deep) < 0.01 and b <= min(right, time_left - 12) + 0.01, (name, a, b, time_left)
                assert abs(panel.edges(sony[1])[0] - (-383 + 85 + deep)) < 0.01, (name, panel.edges(sony[1]))
                assert panel.call(panel.syms["placeFn"], item) == panel.r(panel.r(item) + 0x38) and panel.r(kept(item) + 44, 2) == tuple(ours[:2]) and not panel.log, panel.log   # by Sony's own function
            if ours[3]:
                y = -panel.f(ours[3] + 0xC); assert abs(y - sum(places[0]) / 2) <= 1 and y == -panel.f(sony[3] + 0xC), (name, y, places)
            have = panel.attrs[ours[0]]; assert not have.get(13) and not have.get(15) and have[10]
            long = len(e["title"]) * 12.5 > title[1] - title[0] and "\n" not in e["title"]
            assert (len(seen) > 300) == long, (name, "slides" if len(seen) > 1 else "stands still")
        if e["under"] and not ours[3]:                  # its time gone: the second line as wide as the title
            panel.words[ours[2]] = ""; made = panel.syms["g_made"]
            while panel.r(made + 4) != item: made += 88                                  # a MadeRow
            panel.w(made + 24, 0, 0)
            for _ in range(9): panel.call(panel.syms["lookForWords"]); panel.lay(ours[:3]); panel.update(ours[:3])
            assert abs(panel.edges(ours[1])[1] - right) < 0.01 and panel.f(kept(item) + 72) == 0 and not panel.log, (name, panel.f(kept(item) + 72), panel.log)
        out.append("%s: %s" % (name, ", ".join("%.1f to %.1f" % p for p in places)))
    panel.give([dict(e, at=0)]); assert not panel.cells, "an event without a time shown"
    return out


LAUNCH = (0xC9C77E21, 0x003C634F)                                 # sceAppMgrLaunchAppByName, sceAppMgrLaunchAppByUri
PLUGINS = ("download_plugin", "livearea_plugin", "applauncher_plugin")
CLASSES = "copies", "downloads", "others", "two lines", "trophies"
# The types Sony's own code gives an event (all of them put in the table by SceShell alone: 3.65's calls
# of sceLsdbInsertNewEvent and sceLsdbUpdateNewEvents), by who sends it, and those in a Vita's own table.
SENT = {"others": (0x102,                                        # sceNotificationUtilSendNotification (0x1C1C04, 0x41AAEE)
                   0x100,                                        # any other app's, a message, the Vita's own (what an event is made with)
                   0x400, 0x401,                                 # a friend online, a friend request (0x3C63AC, 0x3C5E86)
                   0x900, 0x901, 0x905, 0x906, 0x907),           # a LiveArea refreshed, activities (0x1B5184, 0x1B5FA8, 0x1B59AA ...)
        "copies": (0x40, 0x80),                                  # sceNotificationUtilProgressBegin, ...Finish (0x1C213E, 0x1C2848)
        "downloads": (1, 2, 3, 4, 5, 6, 7, 8, 0x50, 0x52)}       # download_plugin only (0x124DE2, 0x126C2E)


def taps(panel):
    """what a tap opens: Sony's row for every type of event and every action, made and tapped by Sony's own
    code, beside what ours takes the same event for; and ours all the way for one of each kind"""
    uc = panel.uc; seg = bytes(uc.mem_read(panel.shell, 0x560000)); S = panel.sony
    maker = [m.start() for m in re.finditer(re.escape(bytes.fromhex("2DE9F04F81B0D1F800909246D9F804005FF000080028")), seg)]
    want = struct.pack("<I", panel.shell + panel.fw[4] | 1)
    tables = [panel.shell + i - 0x34 for i in range(0, len(seg), 4) if seg[i:i + 4] == want]
    assert len(maker) == 1 and len(tables) == 5, (maker, tables)
    panel.interface(FAKE + 0x3800, 1)
    S(0x004D98CC, "Plugin::Find", panel.plugin); S(0x1DF2C6FD, "Plugin::GetInterface", panel.interface)
    for n in (0xB98D49AD, 0x3BCCE98B): S(n, "made", lambda o: o)
    name = lambda m, t, x: panel.opened.append(("an app", m, panel.text(t), panel.text(x))) or 0
    uri = lambda m, x: panel.opened.append(("an address", m, panel.text(x))) or 0
    for ent, (n, fn, _t) in list(panel.calls.items()):
        if n == "nid %08X" % LAUNCH[0]: panel.calls[ent] = ("launch", name, False)
        if n == "nid %08X" % LAUNCH[1]: panel.calls[ent] = ("launch", uri, False)
    panel.ours("sceAppMgrLaunchAppByName", name); panel.ours("sceAppMgrLaunchAppByUri", uri)
    panel.ours("sceClibStrnlen", lambda a, n: min(len(uc.mem_read(a, n).split(b"\0")[0]), n))
    panel.instead("unlockAndLaunch", lambda: 1); panel.instead("unlockTapped", lambda: 0); panel.instead("outputWarm", lambda: 1)
    panel.instead("markSeen", lambda: 0)
    panel.now = T0 + 5; panel.give([]); panel.give([dict(id=4321, hash=5, app="ABCD00001", item="t", at=T0 + 1, new=1, icon=0, text="t")]); panel.layout(range(4))
    ev = panel.r(panel.r(panel.obj + 0x40)); G = panel.syms; ref = panel.new(16); panel.w(ref, ev, ref); panel.w(G["g_pressed"], *panel.r(ev + 0x18, 2), 0)
    title, arg, empty = panel.put("PCSB00684"), panel.put("mode=x&arg=1"), panel.put("")
    def event(kind, action, words=True):
        panel.w(ev + 0x20, kind, 0); panel.w(ev + 0x28, action); panel.w(ev + 0xC8, 0x20000); panel.w(ev + 0xCC, title, 9)
        panel.w(ev + 0xD8, *((arg, 12) if words else (empty, 0)))
    kinds, same, opened = {}, 0, {}
    known = sorted({t for ts in SENT.values() for t in ts} - set(range(0x200))) + [0xA00]
    for kind in list(range(0x200)) + known:
        event(kind, 2); item = panel.call(panel.shell + maker[0], 0, ref, 1); cls = CLASSES[tables.index(panel.r(item))]
        assert panel.r(item + 0x20 + 8) == kind and panel.r(item + 0x18 + 8) == 4321
        kinds.setdefault(cls, []).append(kind)
        for action in range(14):
            event(kind, action); uc.mem_write(item + 8, bytes(uc.mem_read(ev, 0x100))); panel.opened = []
            panel.call(panel.r(panel.r(item) + 0x10), item); sony = panel.opened
            does = panel.call(G["tapAction"], ev)
            assert bool(does) == bool(sony) and (not does or does == action), "type 0x%X, action %d: Sony's %s, ours %d" % (kind, action, sony, does)
            same += 1
            if kind not in (1, 2, 6, 7, 8, 0x40, 0x4F, 0x50, 0x51, 0x52, 0x53, 0x80, 0xFF, 0x100, 0x102, 0x1FF, 0xA00) + tuple(known): continue
            for words in (True, False):
                event(kind, action, words); uc.mem_write(item + 8, bytes(uc.mem_read(ev, 0x100))); panel.opened = []
                panel.call(panel.r(panel.r(item) + 0x10), item); sony = panel.opened; panel.opened = []
                panel.now += 10000000; panel.call(G["tapRow"]); panel.call(G["launchTapped"])
                if action == 11 and not words: continue      # an address with nothing in it: ours leaves it
                assert panel.opened == sony, ("type 0x%X, action %d" % (kind, action), "Sony's", sony, "ours", panel.opened)
                for o in sony: opened[o[0]] = opened.get(o[0], 0) + 1
    for cls, ts in SENT.items(): assert all(t in kinds[cls] for t in ts), (cls, kinds)
    assert min(kinds["others"]) == 0x100 and kinds["copies"] == list(range(0x40, 0x50)) + list(range(0x80, 0x90))
    event(0x102, 2); assert panel.call(G["tapAction"], ev) == 2
    return "%d types and actions, %s" % (same, ", ".join("%s %d times" % x for x in sorted(opened.items())))


def press(panel):
    """a finger lands on a row, a notification comes, it lifts: the row it landed on opens"""
    G, uc = panel.syms, panel.uc; e = lambda i: dict(id=100 + i, hash=i, app="APP%d" % i, item="t", at=T0 + i, new=1, icon=0, text="t%d" % i)
    touch = [None]
    def peek(port, data, n):
        uc.mem_write(data, bytes(0x90))
        if touch[0]: uc.mem_write(data + 12, struct.pack("<I", 1)); uc.mem_write(data + 18, struct.pack("<2h", 2 * touch[0][0], 2 * touch[0][1]))
        return 1
    panel.ours("sceTouchPeek", peek); lit, went = [0], []
    panel.instead("lightRow", lambda r: lit.__setitem__(0, r) or 0); panel.instead("tapRow", lambda: went.append(1) or 0)
    index = lambda: next((i for i, c in enumerate(panel.cells) if c["row"] and c["row"] == lit[0]), -1)
    def tick(at): touch[0] = at; panel.call(G["driveList"]); return index()
    def table(ids): panel.now += 1000000; panel.give([e(i) for i in sorted(ids, reverse=True)]); panel.layout(range(len(panel.cells))); panel.call(G["sizeOurs"])
    top = 74; mid = lambda row: (200, top + 70 * row + 34)
    panel.w(G["g_frame"], panel.frame); panel.give([]); table((1, 2, 3)); assert tick(None) == -1
    assert tick(mid(1)) == 1 and tick(mid(1)) == 1                         # on row 1, notification 2
    table((1, 2, 3, 4)); assert tick(mid(1)) == 2, index()                 # one came: it is row 2 now, and still the lit one
    assert panel.call(G["pressedRow"]) == 2 and not went; tick(None); assert len(went) == 1
    assert tick(mid(0)) == 0; table((1, 2, 3)); assert tick(mid(0)) == -1  # its notification went: nothing is pressed
    assert panel.call(G["pressedRow"]) == 0xFFFFFFFF; tick(None)
    table((1, 2, 3, 4)); y = top + 70 + 3; assert tick((200, y)) == 1; panel.scroll = 8
    assert tick((200, y - 8)) == 1, index(); tick(None); panel.scroll = 0  # the list followed the finger a little: the same row
    assert tick((200, top - 4)) == -1; tick(None)                          # on the glass, no row
    went.clear(); tick(mid(1)); panel.env = lay(panel, panel.list, [(5, 0, 0)], (9, 0))   # a dialog came up under the finger: it isn't ours
    assert tick(mid(1)) == -1; tick(None); assert not went; tick(mid(1)); tick(None); assert not went
    panel.env = 0


def lay(m, ours, modals, mine):
    """a widget of ours and Sony's modal ones, as PAF keeps them in its Environment, each (its scene's order,
    that scene's own order, mode), the front ones first; the ones PAF picks are the front one of each mode"""
    def put(w, order):
        scene = m.new(0x300); m.w(w + 0x16C, scene); m.w(scene + 0x284, order[0]); m.uc.mem_write(scene + 0x18C, bytes([order[1]])); return w
    put(ours, mine); env, arr, picked = m.new(0x2E00), m.new(0x20 * (len(modals) + 1)), [0, 0]
    for i, (a, b, mode) in enumerate(modals):
        w = put(m.new(0x300), (a, b)); m.uc.mem_write(w + 0x194, b"\x10"); m.uc.mem_write(w + 0x1A0, struct.pack("<f", 1))  # shown
        m.w(arr + 0x20 * i, w, mode)
        if not picked[0]: picked[mode] = picked[mode] or w
    m.w(env + 0xEC, picked[1], picked[0], picked[0] or picked[1]); m.w(env + 0xFC, arr, len(modals)); return env


class Paf(Vita):
    """libpaf's own code for who gets a touch (0x13D43A)"""
    def __init__(self, lib):
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB); uc.reg_write(UC_ARM_REG_C1_C0_2, uc.reg_read(UC_ARM_REG_C1_C0_2) | 0xF << 20); uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
        ph = struct.unpack_from("<I", lib, 0x1C)[0]
        for i in range(2):
            _t, off, va, _pa, fs, ms = struct.unpack_from("<6I", lib, ph + 32 * i)
            if i == 0: self.base = va
            lo = va & ~0xFFF; uc.mem_map(lo, (va + ms - lo + 0xFFF) & ~0xFFF); uc.mem_write(va, lib[off:off + fs])
        for at, size in ((HEAP, 0x2000000), (STACK, 0x100000), (FAKE, 0x1000)): uc.mem_map(at, size)
        self.heap = HEAP + 0x1000
        assert bytes(uc.mem_read(self.base + 0x13D43A, 6)).hex() == "2de9f04f97b0"
    def takes(self, env, ours):
        """True when a modal widget takes a press on ours"""
        ev = self.new(0x40); self.w(ev, 0, 0x21, 0); self.w(env + 0xBBC, ours); uc = self.uc
        uc.reg_write(UC_ARM_REG_R0, env); uc.reg_write(UC_ARM_REG_R1, ev); uc.reg_write(UC_ARM_REG_SP, STACK + 0xF0000); uc.reg_write(UC_ARM_REG_LR, FAKE + 1)
        ends = [self.base + x for x in (0x13D558, 0x13D70A, 0x13D7FE)]; stop = []
        h = uc.hook_add(UC_HOOK_CODE, lambda u, at, n, _: stop.append(at) or u.emu_stop() if at in ends else None)
        uc.emu_start(self.base + 0x13D43A | 1, FAKE, count=100000); uc.hook_del(h)
        assert stop, hex(uc.reg_read(UC_ARM_REG_PC)); return stop[0] != ends[2]


def screens(panel, lib):
    """a touch on our list with Sony's dialogs open over it, behind it, or none: ours and libpaf's say the same"""
    paf, rnd, n = Paf(lib), random.Random(7), [0, 0]
    def one(modals, mine):
        panel.env = lay(panel, panel.list, modals, mine); have = bool(panel.call(panel.syms["sonyScreenOver"], panel.list) & 0xFF)
        ours = paf.new(0x300); env = lay(paf, ours, modals, mine)
        assert have == paf.takes(env, ours), (modals, mine, have); n[have] += 1; return have
    for modals, want in (([], False), ([(1, 0, 0)], True), ([(9, 0, 0)], False), ([(5, 3, 0)], True), ([(1, 0, 1)], True), ([(9, 0, 1)], False)):
        assert one(modals, (5, 3)) == want, (modals, want)
    for _ in range(400):
        modals = [(rnd.randrange(8), rnd.randrange(4), rnd.randrange(2)) for _ in range(rnd.randrange(4))]
        one(sorted(modals, key=lambda m: (m[0], -m[1])), (rnd.randrange(8), rnd.randrange(4)))
    # one that has gone since PAF picked it is never read
    env = panel.env = lay(panel, panel.list, [(1, 0, 0)], (5, 3)); panel.w(env + 0xF0, 0xDEAD0000); assert not panel.call(panel.syms["sonyScreenOver"], panel.list) & 0xFF
    panel.env = 0; return "%d with one of Sony's screens over it, %d without" % (n[1], n[0])


class PafList(Paf):
    """libpaf's own ListView, made by its constructor, with its rows, moves and animations; only what
    it asks of the rest of PAF (scroll bar pictures, the buttons' focus, exit handlers) left out"""
    def __init__(self, lib):
        super().__init__(lib); T = lib[struct.unpack_from("<I", lib, struct.unpack_from("<I", lib, 0x1C)[0] + 4)[0]:]; mi = struct.unpack_from("<I", lib, 24)[0] & 0x3FFFFFFF
        a, e = struct.unpack_from("<2I", T, mi + 0x2C)
        while a < e:                                    # every function it imports: a return of 0
            size, _v, _f, nf = struct.unpack_from("<4H", T, a); at = a + (0x10 if size == 0x34 else 0xC)
            _nids, ents = struct.unpack_from("<%dI" % (5 if size == 0x34 else 4), T, at)[-2:]
            for i in range(nf): self.uc.mem_write(struct.unpack_from("<I", T, ents - self.base + 4 * i)[0], struct.pack("<2I", 0xE3A00000, 0xE12FFF1E))
            a += size
        for at, fn in ((0x4FBD8, self.new), (0x53778, lambda p: 0), (0x53664, lambda g: 1 - (self.r(g) & 1)), (0x534D4, lambda: 0), (0x536AA, lambda g: self.w(g, 1)),
                       (0x119306, lambda: 0), (0x11588A, lambda: 0), (0x138D24, lambda: 0), (0xF73AE, lambda: 0)): self.on(self.base + at, fn)
        a = self.new(64); self.w(self.base + 0x313D00, a, 1, 10); self.w(a, a)             # its lists of lists, not empty
        self.param, self.items, make = self.new(16), [], self.new(64); self.w(self.param, 1); fac, nop = self.new(16), self.at(FAKE + 0x200, lambda: 0)
        self.w(fac, make); self.w(make, nop, nop, self.at(FAKE + 0x208, lambda: self.items.pop()), nop, nop, nop)
        self.paf(0x47A28, f=1000 / 60); self.paf(0x47A68, f=1.0)
        root, self.frame, self.list = self.new(0x300), self.new(0x300), self.new(0x4E8)
        for w in (root, self.frame): self.paf(0x14FA44, w, 0, self.param)
        self.paf(0xF6CB2, self.list, root, self.param); self.w(self.list + 0x164, self.new(0x400))
        self.paf(0xFA04A, self.list, fac); self.paf(0xF7AD0, self.list, self.v4(80, 80)); self.paf(0xF925E, self.list, 0, 1)
        self.paf(0xF97F2, self.list, 0, self.v4(382, 70)); self.paf(0xF9B78, self.list, 0, 2); self.paf(0x11F0B2, self.list, self.v4(0, 0, 0, -2)); self.size(self.list, 382, 68)
        self.mover = self.r(self.list + 0x290); self.bar, blank = self.new(0x300), self.new(0x300)      # its scroll bar, by PAF's own rule for it (0x11748E)
        for i in range(0, 0x300, 4): self.w(blank + i, nop)
        self.w(self.bar, blank); self.w(self.list + 0x298, self.bar)
        s = lambda i: struct.unpack("<f", struct.pack("<I", self.uc.reg_read(UC_ARM_REG_S0 + i)))[0]
        self.on(self.base + 0x11748E, lambda: self.show(s(1) > s(2)))
    def show(self, on): self.uc.mem_write(self.bar + 0x196, bytes([0x80 if on else 0]))
    def shown(self): return self.uc.mem_read(self.bar + 0x196, 1)[0] >> 7
    def moved(self):
        """whether its layout pass has anything to do (asked once a picture)"""
        at = self.r(self.list + 0x214) + 0xC; v = self.uc.mem_read(at, 1)[0] & 1; self.uc.mem_write(at, b"\0"); return v
    def f(self, at, n=1): v = struct.unpack("<%df" % n, self.uc.mem_read(at, 4 * n)); return v[0] if n == 1 else v
    def v4(self, *v): at = self.new(32) + 15 & ~15; self.uc.mem_write(at, struct.pack("<4f", *(v + (0,) * 4)[:4])); return at
    def at(self, at, fn): self.on(at, fn); return at | 1
    def on(self, at, fn):
        def step(u, *_):
            v = fn(*[u.reg_read(UC_ARM_REG_R0 + i) for i in range(fn.__code__.co_argcount - hasattr(fn, "__self__"))])
            if v is not None: u.reg_write(UC_ARM_REG_R0, v & 0xFFFFFFFF)
        self.uc.mem_write(at, b"\x70\x47"); self.uc.hook_add(UC_HOOK_CODE, step, begin=at, end=at)
    def paf(self, at, *args, f=0.0):
        uc = self.uc; sp = STACK + 0xF0000
        for i, x in enumerate(args[:4]): uc.reg_write(UC_ARM_REG_R0 + i, x & 0xFFFFFFFF)
        self.w(sp, *(tuple(args[4:]) + (0,) * 4)[:4]); uc.reg_write(UC_ARM_REG_S0, struct.unpack("<I", struct.pack("<f", f))[0])
        uc.reg_write(UC_ARM_REG_SP, sp); uc.reg_write(UC_ARM_REG_LR, FAKE | 1); uc.emu_start(self.base + at | 1, FAKE, count=20000000)
        assert uc.reg_read(UC_ARM_REG_PC) == FAKE, hex(uc.reg_read(UC_ARM_REG_PC)); return uc.reg_read(UC_ARM_REG_R0)
    def timer(self, ms, curve, param=None):
        t = self.new(28); self.paf(0x47A76, t); self.paf(0x4845E, t, curve, 0, 0, self.v4(param) if param else 0, f=ms); return t
    def size(self, w, x, y, timer=0): self.paf(0x14EB60, w, self.v4(x, y), timer, 0x10004)
    def move(self, y, timer=0, keep=1, end=1): self.paf(0x1181E6, self.list, self.v4(0, y), timer, keep, end)
    def focus(self, at=0x118298): o = self.new(16); self.paf(at, o, self.list); return self.f(o + 4)
    def insert(self, i, n):
        while len(self.items) < 24:                     # rows are made inside it, so they are ready before
            w = self.new(0x300); self.paf(0xF2A3C, w, 0, self.param); self.size(w, 382, 70); self.items.append(w)
        self.paf(0xF80B6, self.list, 0, i, n)
    def picture(self):
        """a picture's animations: the frame's size, the list's move; True while one runs"""
        ran = False
        for w, kind in ((self.frame, 0x10004), (self.mover, 0x10000)):
            q = self.paf(0x14B3F4, w, kind); l = q and self.r(q + 4) and self.paf(0x4CBB4, self.r(q + 4))
            if l and self.r(l + 4) and self.r(self.r(l + 4) + 0x10) & 0xF000 not in (0x2000, 0x3000): self.paf(0x4C6F2, l, w, 0); ran = True
        return ran


class Arrivals:
    """our code and Sony's UpdateList over libpaf's own list, picture by picture"""
    def __init__(self, shell, cf, elf, syms, patches, fw, lib):
        self.m = m = Panel(shell, cf, elf, syms, patches, fw); self.l = l = PafList(lib); G = m.syms; uc = m.uc
        self.touch, self.peel, self.table, self.k, self.timers, self.sonys = None, 0, [], 0, {}, 0
        ins, dele = m.inscell, m.delcell
        def insert(w, s, i, n): ins(w, s, i, n); l.insert(i, n); return 0
        def delete(w, s, i, n): dele(w, s, i, n); l.paf(0xF8984, l.list, 0, i, n); return 0
        for nid, fn in ((0x82515E71, insert), (0xCBA27AAC, delete)): m.sony(nid, "a list's cells", fn)
        def new(n): assert n == 28; return m.new(n)
        def end(t): assert m.r(t, 7) == (0,) * 7; m.w(t, 0x7AF7AF); return t               # what gives it its vtable
        def init(t, curve, repeat, r3): p = m.stack(0); assert m.r(t) == 0x7AF7AF and not repeat and not r3; self.timers[t] = (m.s0(), curve, m.f(p) if p else None); return 0
        def timer(t): return l.timer(*self.timers.pop(t)) if t else 0
        def move(w, v, t, keep): assert w == m.list; l.move(m.f(v + 4), timer(t), keep & 0xFF, m.stack(0) & 0xFF); return 0
        rows, bar = m.widget(), m.widget(); m.w(m.list + 0x290, rows); m.w(m.list + 0x298, bar)    # what carries the rows, and the scroll bar
        put = lambda out, y: (uc.mem_write(rows + 0x28, struct.pack("<2f", *l.f(l.mover + 0x28, 2))), uc.mem_write(bar + 0x196, bytes(l.uc.mem_read(l.bar + 0x196, 1))), uc.mem_write(out, struct.pack("<2f", 0, y))) and 0
        def pos(w, v, t, kind):
            assert not t and kind == 0x10000
            if w == rows: l.paf(0x14EDEE, l.mover, l.v4(*m.f(v, 2)), 0, kind)
            else: uc.mem_write(w + 0x28, struct.pack("<2f", *m.f(v, 2)))
            return 0
        def size(w, v, t, kind):
            x, y = m.f(v, 2); assert kind == 0x10004; r = {m.frame: l.frame, m.list: l.list}.get(w)
            if r: l.size(r, x, y, timer(t))
            if not r or w == m.list or not t: uc.mem_write(w + 0x48, struct.pack("<2f", x, y))
            return 0
        for name, fn in (("ListView::InsertCell", insert), ("ListView::DeleteCell", delete), ("ListView::BlockSync", lambda w: l.paf(0xFA23C, l.list) and 0), ("ListView::UnblockSync", lambda w: l.paf(0xFA248, l.list) and 0),
                         ("ScrollViewBase::BlockUpdateViewPort", lambda w: l.paf(0x11833C, l.list) and 0), ("ScrollViewBase::UnblockUpdateViewPort", lambda w: l.paf(0x118348, l.list) and 0),
                         ("ListView::OnPartsLayoutUpdated", lambda w, d: l.paf(0xFB93E, l.list, d) and 0), ("ScrollViewBase::GetViewFocus", lambda o, w: put(o, l.focus())), ("ScrollViewBase::GetViewFocusTarget", lambda o, w: put(o, l.focus(0x1182EA))),
                         ("ScrollViewBase::(move the view focus)", move), ("Widget::SetSize", size), ("Widget::SetPos", pos), ("::operator new", new), ("Timer::~Timer", end), ("Timer::InitTimer", init)): m.nf(name, fn)
        def peek(port, d, n):
            uc.mem_write(d, bytes(0x90)); t = self.touch
            if t: uc.mem_write(d + 12, struct.pack("<I", 1)); uc.mem_write(d + 18, struct.pack("<2h", 2 * t[0], 2 * t[1]))
            return 1
        m.ours("sceTouchPeek", peek); m.ours("peelMoving", lambda: self.peel); m.ours("lockScreenOff", lambda: 0)
        for n in ("lightRow", "tapRow", "warmOutput", "lookForWords", "walkRows", "layout"): m.instead(n, lambda: 0)
        def sonysize(cb, w):                            # Sony's own sizing (0x23FAA2): every row, at once
            self.sonys += 1; n = len(m.cells); l.size(l.frame, 374, 70 * n + 2); uc.mem_write(m.frame + 0x48, struct.pack("<2f", 374, 70 * n + 2)); return 0
        h = m.new(16); m.w(h, 0, 0, m.fake("Sony's sizing", sonysize)); m.w(G["g_sizeRef"], h); self.cb = m.new(16); m.w(self.cb + 12, 1)
        m.w(G["g_frame"], m.frame); m.uc.mem_write(G["g_cellW"], struct.pack("<f", 382)); m.give([]); self.play(3)
    def scrolled(self): return -self.l.f(self.l.list + 0x4C) / 2 - self.l.focus()
    def height(self): return self.l.f(self.l.frame + 0x4C)
    def places(self): s = self.scrolled(); return {e["id"]: 70 * i - s for i, e in enumerate(self.table)}
    def come(self, n=1, change=(), gone=0, again=None):
        m = self.m; self.table = self.table[gone:]
        if again is not None: self.k += 1; e = self.table.pop(again); e.update(at=T0 + self.k, hash=e["hash"] + 1000); self.table.insert(0, e)
        for i in change: self.table[i]["hash"] += 1000
        for _ in range(n): self.k += 1; self.table.insert(0, dict(id=100 + self.k, hash=self.k, app="APP%d" % self.k, item="t", at=T0 + self.k, new=1, icon=0, text="t%d" % self.k))
        m.now += 1000; m.give(self.table); m.layout(range(len(m.cells))); assert len(m.cells) > 3 or not self.l.shown(), "the scroll bar shows as one comes in"
    def play(self, n):
        """n pictures, as PAF goes: our tick, the animations, the list's layout pass"""
        out = []
        for _ in range(n):
            m = self.m; m.now += 16667; m.call(m.syms["notifyTick"], 1, 0); self.l.picture()
            m.uc.mem_write(m.frame + 0x48, bytes(self.l.uc.mem_read(self.l.frame + 0x48, 8))); m.w(self.cb + 12, self.l.moved()); m.call(m.syms["sizeFrameHook"], self.cb, m.list, 0, 0)
            m.uc.mem_write(m.frame + 0x48, bytes(self.l.uc.mem_read(self.l.frame + 0x48, 8))); m.layout(range(len(m.cells)))
            assert self.l.shown() == (len(m.cells) > 3), "the scroll bar %s with %d rows" % ("shown" if self.l.shown() else "hidden", len(m.cells))
            assert not self.timers, "a timer nobody took"; out.append((self.places(), self.height()))
        return out
    def smooth(self, pictures, before, most=14, but=(), under=0):
        """no row that stays jumps from one picture to the next, nor does the frame, and it holds them all"""
        last, high = before
        for k, (rows, h) in enumerate(pictures):
            for e in rows:
                if e in last and e not in but and -70 < last[e] < 208: assert abs(rows[e] - last[e]) < most, ("a row jumps", k, e, last[e], rows[e])
            assert abs(h - high) < most, ("the frame jumps", k, high, h)
            if len(rows) > len(before[0]): assert min(208, max(rows.values()) + 68) + 3 <= h + under, ("a row under the frame", k, h, rows)
            last, high = rows, h
    def now(self): return self.places(), self.height()


def arrivals(make):
    """one coming in: at the top, scrolled, a finger down, a flick, a peel, several at once, others changed with it"""
    full = 212; mid = lambda row: (200, 74 + 70 * row + 34); a = make()
    def ends(a, n, h=full): assert abs(a.scrolled()) < 0.05 and abs(a.height() - h) < 0.05 and len(a.m.cells) == n, (a.scrolled(), a.height(), len(a.m.cells))
    a.come(); assert a.play(1)[0][1] == 72; ends(a, 1, 72)                                      # the first: there at once (Sony's own frame opens)
    for n in range(2, 8):                                                                       # one at a time, at the top
        was = a.now(); a.come(); assert abs(a.places()[100 + n - 1] - was[0][100 + n - 1]) < 0.01, "a row moved before the slide"
        p = a.play(45); a.smooth(p, was); ends(a, n, min(full, 70 * n + 2)); assert 20 < sum(abs(x[0][100 + n]) > 0.05 for x in p) < 36, "0.57 s"
    was = a.now(); a.come(3); p = a.play(60); a.smooth(p, was, 40); ends(a, 10)                 # three at once
    was = a.now(); a.come(1, change=range(10)); p = a.play(45); a.smooth(p, was); ends(a, 11)   # every row on screen made again with it
    was = a.now(); a.come(); p = a.play(8); a.smooth(p, was); half = a.now(); assert 5 < a.scrolled() < 60; a.come(); p = a.play(60); a.smooth(p, half); ends(a, 13)  # a second one as the first slides
    for px in (70, 100, 400, 702):                                                              # scrolled
        a.l.move(-104 - px); a.play(20); assert abs(a.scrolled() - px) < 0.05, a.scrolled()      # it stays where a finger left it
        was = a.now(); a.come(); assert abs(a.scrolled() - px - 70) < 0.05; p = a.play(75); a.smooth(p, was, 60); ends(a, len(a.table))
    a.l.move(-104 - 100); a.play(3); was = a.now(); a.touch = mid(1); a.play(2); a.come(); p = a.play(60)    # a finger holds the list
    a.smooth(p, was, 0.01); assert abs(a.scrolled() - 170) < 0.05; a.touch = None; p = a.play(70); a.smooth(p, was, 40); ends(a, len(a.table))
    for px, i, stay in ((0, 1, 0), (100, 1, 2), (100, 2, 1), (100, 5, 1)):                       # one that is there comes again: it goes to the top
        a.l.move(-104 - px); a.play(20); a.touch = mid(1); a.play(2); e, y = a.table[stay]["id"], 70 * stay - px; a.come(0, again=i)
        for rows, _h in a.play(9): assert abs(rows[e] - y) < 0.05, (px, i, rows[e], y)
        a.touch = None; a.play(70); ends(a, len(a.table))
    a.touch = (700, 300); a.play(2); was = a.now(); a.come(); p = a.play(45); a.smooth(p, was); ends(a, len(a.table)); a.touch = None; a.play(2)   # one elsewhere on the screen
    a.touch = mid(1); a.play(2); a.l.move(-104 - 30); a.play(1); a.touch = None; at, was = a.scrolled(), a.now()   # a flick: PAF moves it on, picture by picture
    for k in range(16):
        if k == 4: a.come(); at += 70
        at += 16 - k; a.l.move(-104 - at, end=0); p = a.play(1); a.smooth(p, was, 17); was = a.now(); assert abs(a.scrolled() - at) < 0.05, "the flick is left to run"
    p = a.play(80); a.smooth(p, was, 40); ends(a, len(a.table))
    a.peel = 1; a.come(); p = a.play(1); ends(a, len(a.table)); a.play(3); ends(a, len(a.table)); a.peel = 0                               # a peel: in place at once
    b = make(); b.come(); b.play(1); b.peel = 1; b.come(); assert b.play(1)[0][1] == 142; ends(b, 2, 142); b.peel = 0
    was = b.now(); b.come(4); b.smooth(b.play(60), was, 40, under=33); ends(b, 6)     # four at once onto two: they outrun the frame, by 32 at most
    was = b.now(); b.come(0, gone=4); p = b.play(60); ends(b, 2, 142)                                    # some go: the frame shrinks, at the top
    b.come(0, gone=2); b.play(3); assert not b.m.cells and b.height() == 0; b.come(); b.play(1); ends(b, 1, 72)
    for _ in range(2):                                                                          # PAF's layout pass first, then our tick
        was = b.now(); b.come(); b.m.call(b.m.syms["sizeFrameHook"], b.cb, b.m.list, 0, 0); b.smooth(b.play(45), was)
    ends(b, 3); was = b.now(); e = [b.table[2]["id"]]; b.come(0, again=2); b.smooth(b.play(45), was, 14, e); ends(b, 3); assert not b.timers          # and with rows that all fit
    b.l.show(True); b.play(2); b.l.move(-104.001); b.l.show(True); b.play(2); assert b.l.focus() == -104                                       # a bar left with rows that fit goes
    b.come(5); b.play(60); b.l.move(-104 - 70); b.play(20); was = b.now(); b.come(0, gone=1); p = b.play(40); b.smooth(p, was); assert abs(b.scrolled()) < 0.05   # the one above goes: nothing moves
    b.l.move(-104 - 70); b.play(5); b.come(0, change=(1,)); b.play(20); assert abs(b.scrolled() - 70) < 0.05                                # only words change: it stays
    # and Sony's own way, PAF alone: more rows than fit, the new one stays above
    s = PafList(b.lib); s.insert(0, 3); s.size(s.list, 382, 208); s.move(-104)
    for _ in range(3): s.insert(0, 1); s.paf(0xFB93E, s.list, 1); [s.picture() for _ in range(60)]
    return "Sony's own list ends %d px down" % round(-104 - s.focus())


def opening(panel):
    """a new start screen: Sony's list as Sony made it until the music panel is there, ours after, and Sony's again without it"""
    G, uc = panel.syms, panel.uc; flag = lambda n: uc.mem_read(G[n], 1)[0]; on = [1]; released = []
    panel.ours("settingsNotifications", lambda: on[0]); panel.ours("taiInjectRelease", lambda i: released.append(i) or 0)
    lock, group, theme = panel.new(0x100), panel.group, panel.new(0x400); sonys = lambda: [bytes(uc.mem_read(w, 0x300)) for w in (group, panel.frame, panel.list, lock)]
    panel.w(lock + 0x1C, group); panel.w(lock + 0x34, theme)
    def start(hooked, shown=1):
        panel.cells = []; on[0] = shown; panel.touched, panel.log = [], []; released.clear(); uc.mem_write(G["g_hooked"], bytes([hooked])); uc.mem_write(G["g_capOn"], bytes([hooked])); uc.mem_write(G["g_ready"], b"\0")
        panel.w(G["g_capUid"], *range(1, 7)); before = sonys()
        panel.call(G["notifyScreen"], lock, 0); return before == sonys()
    assert start(1) and not panel.touched and not flag("g_ready") and not released, panel.touched     # nothing of Sony's changed yet
    panel.call(G["notifyOpen"], 0)                                                                    # the music panel didn't open
    assert not panel.touched and not flag("g_ready") and not flag("g_hooked") and released == [1, 2, 3, 4, 5, 6] and "Sony's own list" in panel.log[-1], panel.log
    assert start(1); panel.call(G["notifyOpen"], 1); assert flag("g_ready") and panel.touched and not released, panel.log
    assert start(0) and not panel.touched; panel.call(G["notifyOpen"], 1); assert not panel.touched and not flag("g_ready")   # our hooks aren't in: Sony's
    for hooked in (0, 1):                                                                             # off in Settings, with them or without: hidden, no more
        start(hooked, 0); panel.call(G["notifyOpen"], 1)
        assert panel.touched == [("Widget::SetScale", group)] and not flag("g_ready") and "off in Settings" in panel.log[-1], (hooked, panel.touched, panel.log)


def main():
    a = [x for x in sys.argv[1:] if x != "--trace"]
    def opt(n, d):
        if n in a: i = a.index(n); v = a[i + 1]; del a[i:i + 2]; return v
        return d
    sdk, rounds = opt("--vitasdk", os.environ.get("VITASDK", "/usr/local/vitasdk")), int(opt("--rounds", "300"))
    if not a: sys.exit(__doc__)
    spec = importlib.util.spec_from_file_location("cf", os.path.join(a[0], "tools", "check_firmwares.py")); cf = importlib.util.module_from_spec(spec); spec.loader.exec_module(cf)
    src = open(os.path.join(ROOT, "src", "notify_panel.cpp")).read()
    rows = {int(m[0], 16): [int(x, 16) for x in m] for m in re.findall(r"\{(0x\w+), (0x\w+), (0x\w+), (0x\w+), (0x\w+), (0x\w+), (0x\w+)\}", src.split("kNotifyFw[] =")[1].split("};")[0])}
    hexes = lambda s: bytes(int(x, 16) for x in re.findall(r"0x\w+", s))
    patches = [(int(c), int(at, 16), int(n), hexes(now)) for c, at, n, now in re.findall(
        r"\{(\d), (0x\w+), (\d), \{[^}]*\}, \{([^}]*)\}\}", src.split("kCapPatch[] =")[1].split("\n};")[0])]
    good = True
    with tempfile.TemporaryDirectory() as tmp:
        elf, syms = build(sdk, tmp)
        checked = False
        for v in a[1:] or sorted(os.path.basename(p) for p in glob.glob(os.path.join(a[0], "3.??"))):
            shell = open(os.path.join(a[0], v, "vs0", "vsh", "shell", "shell.elf"), "rb").read(); fw = rows[cf.VitaElf(shell).nid]
            start = time.time()
            wrong = alone = 0
            for seed in range((rounds + 299) // 300):   # each a start screen of its own
                p = Panel(shell, cf, elf, syms, patches, fw); wrong += run(p, 300, seed)[0]
                alone += run(Panel(shell, cf, elf, syms, patches, fw, plain=True), 300, seed)[0]
            twice(p); said = times(p); icons(p); lines = kinds(p); assert not p.jumps, ("words Sony showed in one place were moved a picture later", p.jumps[:4])
            if not checked: checked = True; q = Panel(shell, cf, elf, syms, patches, fw); kinds(q, False); assert len(q.jumps) == 4 * len(ROWS), "this check doesn't see the jump Sony's step alone gives"
            q = Panel(shell, cf, elf, syms, patches, fw); press(q)
            lib = open(os.path.join(a[0], v, "vs0", "sys", "external", "libpaf.elf"), "rb").read(); touches = screens(q, lib); opening(q)
            def make(): t = Arrivals(shell, cf, elf, syms, patches, fw, lib); t.lib = lib; return t
            came = arrivals(make)
            tapped = taps(Panel(shell, cf, elf, syms, patches, fw))
            ok = not wrong; good &= ok
            print("%s %s: %d fills, %d with a row that isn't the table's (%d with Sony's code alone); times, icons, %d kinds of row, taps, presses, dialogs, opening and ones coming in ok; %.0f s" % (
                "ok  " if ok else "MISS", v, (rounds + 299) // 300 * 300, wrong, alone, len(lines), time.time() - start))
        print("taps: " + tapped); print("touches: " + touches); print("one coming in: ours ends at the top; " + came)
        print("e.g. " + p.last); print("times: " + ", ".join(said))
        print("capitals, down a row of 90 (title, second line, time):\n  " + "\n  ".join(lines))
    print("filling: " + ("the same events, in the same order, as the table's" if good else "FAILED"))
    sys.exit(0 if good else 1)


if __name__ == "__main__":
    main()
