#!/usr/bin/env python3
"""Every make: our round goes on SceShell's loop only where that is safe.

Registering as soon as ScePaf had loaded stopped the Vita at boot. PAF's list of
such calls hangs itself on a list of timers that only its Framework makes, which
SceShell's main does later. Sony's own setup of the start screen puts a call of
its own on that list, on the same thread, so just after it ours can go on too.

1. That setup does so on every firmware, and nothing in it goes round the call.
2. main.cpp registers in one place, once, and comes there only from the hook,
   after Sony's setup has run, and from mainThread, after its wait of 5 s.

usage: check_first_round.py <main.cpp> <tools folder> <firmware folder>
"""
import glob, os, re, struct, sys

LIB, NID = 0x3C1965CD, 0x6735B503  # MainThreadCallList::Register
CALL = 0x2DC                       # its place in the setup, in all of them


def halves(t, i):
    return struct.unpack_from('<HH', t, i)


def blx(t, i):
    """Where a BLX goes, from the start of the segment."""
    a, b = halves(t, i)
    if a & 0xF800 != 0xF000 or b & 0xD001 != 0xC000:
        return None
    s, j1, j2 = a >> 10 & 1, b >> 13 & 1, b >> 11 & 1
    off = (a & 0x3FF) << 12 | (b & 0x7FE) << 1 | (1 ^ j1 ^ s) << 23 | (1 ^ j2 ^ s) << 22
    return (i + 4 + off - (s << 24)) & ~3


def jump(t, i):
    """Where a branch goes, or None."""
    a, b = halves(t, i)
    if a & 0xF000 == 0xD000 and a & 0xF00 < 0xE00:
        return i + 4 + (((a & 0xFF) ^ 0x80) - 0x80) * 2
    if a & 0xF800 == 0xE000:
        return i + 4 + (((a & 0x7FF) ^ 0x400) - 0x400) * 2
    if a & 0xF500 == 0xB100:
        return i + 4 + ((a >> 3 & 0x1F) | (a >> 9 & 1) << 5) * 2
    if a & 0xF800 == 0xF000 and b & 0xD000 in (0x8000, 0x9000) and (b & 0x1000 or a >> 6 & 0xF < 14):
        s, j1, j2 = a >> 10 & 1, b >> 13 & 1, b >> 11 & 1
        if b & 0x1000:
            off = (a & 0x3FF) << 12 | (b & 0x7FF) << 1 | (1 ^ j1 ^ s) << 23 | (1 ^ j2 ^ s) << 22
            return i + 4 + off - (s << 24)
        return i + 4 + ((a & 0x3F) << 12 | (b & 0x7FF) << 1 | j1 << 18 | j2 << 19) - (s << 20)
    return None


def stub(m):
    d, base = m.data, m.loads[0][1]
    top, end = struct.unpack_from('<2I', d, m.mi + 0x2C)
    while top < end:
        size, _, _, n = struct.unpack_from('<4H', d, base + top)
        lib, _, x, y, z = struct.unpack_from('<5I', d, base + top + (0x10 if size == 0x34 else 0x0C))
        nids, entries = (y, z) if size == 0x34 else (x, y)
        for i in range(n if lib == LIB else 0):
            if struct.unpack_from('<I', d, m._off(nids + 4 * i))[0] == NID:
                return struct.unpack_from('<I', d, m._off(entries + 4 * i))[0] - m.loads[0][2]
        top += size
    return None


def body(text, start):
    at = text.find(start)
    return text[at:text.index('\n}\n', at)] if at >= 0 else ''


def ours(text):
    text, bad = re.sub(r'//[^\n]*', '', text), []
    once, hook, thread = body(text, 'void startTick() {'), body(text, '\nuint32_t lockInitHook('), body(text, '\nint mainThread(')
    if len(re.findall(r'\bPAF_REGISTER\b.*\btick\b', text)) != 1 or 'PAF_REGISTER' not in once:
        bad.append('tick is registered in more than one place')
    if not re.search(r'if \([^;]*__atomic_exchange_n\(&g_tickAsked, true,[^;]*return;[^}]*PAF_REGISTER', once, re.S):
        bad.append('tick can be registered twice')
    if len(re.findall(r'\bstartTick\(\);', text)) != 2:
        bad.append('startTick is called from elsewhere too')
    if not 0 < hook.find('cur->old)(a, b, c, d)') < hook.find('startTick();'):
        bad.append("the start screen's hook doesn't register after Sony's setup")
    if not 0 < thread.find('sceKernelDelayThread(5 * 1000 * 1000);') < thread.find('startTick();'):
        bad.append('mainThread registers without its wait')
    return bad


def main():
    sys.path.insert(0, sys.argv[2])
    import check_firmwares as c
    text = open(sys.argv[1], encoding='utf-8').read()
    bad = ours(text)
    setups = {int(n, 16): int(o, 16) for n, o in re.findall(r'\{(0x[0-9A-F]{8}), (0x[0-9A-F]+)\},\s*// 3\.', text)}
    fws = sorted(glob.glob(os.path.join(sys.argv[3], '3.*', 'vs0')))
    if len(fws) < 12:
        bad.append('only %d firmwares' % len(fws))
    for vs0 in fws:
        fw = os.path.dirname(vs0)
        m = c.module_elf(fw, 'SceShell')
        t, at = m.text(), setups.get(m.nid)
        if at is None or blx(t, at + CALL) != stub(m):
            bad.append("%s: Sony's setup doesn't register there" % os.path.basename(fw))
            continue
        i = at
        while i < at + CALL:
            to = jump(t, i)
            if to is not None and not at <= to <= at + CALL:
                bad.append('%s: 0x%X in the setup goes round it' % (os.path.basename(fw), i))
            i += 4 if halves(t, i)[0] >> 11 >= 0x1D else 2
    for b in bad:
        print('first round: ' + b)
    if not bad:
        print("first round: on SceShell's loop once, after Sony's own on %d firmwares" % len(fws))
    return bool(bad)


if __name__ == '__main__':
    sys.exit(main())
