#!/usr/bin/env python3
"""Every make: what is drawn over what on the Peel Background page.

PAF draws a template's parts in its order, the last one on top. So in Sony's
template 0xA3DEB845, on every firmware, the part that wears the picture must
come before those with the camera and the check mark, and the button, with
Sony's frame that is clear inside, after them all. (27 Dec 2026: the picture was
on the button and covered both; the picture made to show the page didn't draw in
this order.)

usage: check_order.py <picture_page.h> <firmware folder>
"""
import glob, os, re, struct, sys

TEMPLATE, GROUP = 0xA3DEB845, 0x539B97DE


def parts(path):
    """The IDs of the parts in the template's group, in order."""
    d = open(path, 'rb').read()
    v = struct.unpack_from('<18I', d, 8)
    tree, ids, names, strs = v[0], v[4], v[10], v[6]
    text = lambda a: d[a:d.index(b'\0', a)].decode()
    found = []

    def walk(at, inside):
        name, n, _, _, nxt, first, _ = struct.unpack_from('<7I', d, tree + at)
        kind, me = text(strs + name), None
        for i in range(n):
            a, t, x = struct.unpack_from('<3I', d, tree + at + 28 + 16 * i)
            if text(strs + a) == 'id':
                me = struct.unpack_from('<I', d, ids + x + 4 if t in (11, 12) else names + x * 4)[0]
        if inside == 2 and not kind.startswith('layout'):
            found.append(me)
        deeper = 1 if kind == 'template' and me == TEMPLATE else 2 if inside == 1 and me == GROUP else 0
        while first != 0xFFFFFFFF:
            first = walk(first, deeper)
        return nxt

    walk(0, 0)
    return found


def looks(text):
    body = re.search(r'kLooks\[\]\s*=\s*\{(.*?)\n\};', text, re.S)[1]
    return {int(i, 16): w for i, w in re.findall(r'\{(0x[0-9A-Fa-f]{8}), WEARS_(\w+)\}', body)}


def wrong(order, look):
    """What is wrong with these looks in this order, or None."""
    if sorted(order) != sorted(look):
        return 'the template has other parts: ' + ' '.join('%08X' % i for i in order)
    at = {look[i]: n for n, i in enumerate(order)}
    if len(at) != len(order):
        return 'two parts wear the same'
    for what in 'CAMERA', 'CHECK':
        if at[what] < at['PICTURE']:
            return 'the picture is drawn over the ' + what.lower()
    if at['FRAME'] < max(at['CAMERA'], at['CHECK']):
        return 'the frame is not on top: taps and the focus glow are under a picture'
    return None


def main():
    look = looks(open(sys.argv[1], encoding='utf-8').read())
    files = sorted(glob.glob(os.path.join(sys.argv[2], '3.*', 'vs0/app/NPXS10015/theme_settings_plugin.rco')))
    if len(files) < 12:
        print('order: only %d firmwares in %s' % (len(files), sys.argv[2]))
        return 1
    bad = 0
    for f in files:
        why = wrong(parts(f), look)
        if why:
            print('order: %s: %s' % (os.path.relpath(f, sys.argv[2]).split(os.sep)[0], why))
            bad = 1
    # What it once let through: the picture on the button.
    swap = {'PICTURE': 'FRAME', 'FRAME': 'PICTURE'}
    if not wrong(parts(files[0]), {i: swap.get(w, w) for i, w in look.items()}):
        print('order: the picture on the button is no longer caught')
        bad = 1
    if not bad:
        print('order: the picture is under the camera and the check mark, the frame over them: %d firmwares' % len(files))
    return bad


if __name__ == '__main__':
    sys.exit(main())
