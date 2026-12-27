#!/usr/bin/env python3
"""Every make: Sony's list still treats an empty row as test_page_row.cpp has it.

27 Dec 2026: the Peel Background page came up empty on 3.65. Its one row was
filled a tick after the page was made; by then Settings had given it the height
of its empty box, 0, and PAF's list had let go of it for good. No test knew
that: that the row stays until it is filled was assumed. The list in
test_page_row.cpp does as this code of Sony's does, read in 3.65 (and PAF's
0x810F498C run, for the numbers in that test); this holds every firmware's code
against it, all but where its calls go and its constants.

usage: check_row.py <tools folder> <firmware folder>
"""
import glob, hashlib, os, struct, sys

LIB = 0x073F8C68  # ScePafWidget
PAF = [  # NID, bytes, what is read in it, the code
    (0x2BE96F2D, 0x298, 'the first and last row that show; none with no height at all', 'c9124368f4fad07a8e502a1a8d4f2d715308d005'),
    (0x784D93ED, 0x0A8, 'lets go of the rows outside, makes those inside', 'd2a3c16be39ebb400e860cc95c925597223183ae'),
    (0x344C6106, 0x062, 'a new height lays the rows out at once', 'a9691fbfcf81451b309f86c793ba038a7e38a62e'),
    (0xBBFCE8CF, 0x09A, 'the same height as before does nothing', 'ba2afa51e5ceaafcc4b899c88693a75491f08b7f'),
    (0x52DD2529, 0x016, 'a row that was let go of is not there', '470f71cd51ce2ac3a8ab759e65889e298654bd1b'),
]
CORE_AT, CORE_SIZE = 0x137AE, 0x49A  # in 3.65's system_settings_core
CORE_SHA = '6930caf65d4403041cdc53735f2704fc3d8d087f'  # a row gets the height of its box, whatever it is, once the box is ready


def exported(m, lib, nid):
    """Where an export is, in the module's first segment."""
    base, d = m.loads[0][1], m.data
    top, end = struct.unpack_from('<2I', d, m.mi + 0x24)
    while top < end:
        size, n = d[base + top], struct.unpack_from('<H', d, base + top + 6)[0]
        this, _, nids, entries = struct.unpack_from('<4I', d, base + top + 0x10)
        for i in range(n if this == lib else 0):
            if struct.unpack_from('<I', d, m._off(nids + 4 * i))[0] == nid:
                return (struct.unpack_from('<I', d, m._off(entries + 4 * i))[0] & ~1) - m.loads[0][2]
        top += size
    return None


def main():
    sys.path.insert(0, sys.argv[1])
    import check_firmwares as c
    root, bad = sys.argv[2], []
    fws = sorted(glob.glob(os.path.join(root, '3.*', 'vs0')))
    if len(fws) < 12:
        bad.append('only %d firmwares in %s' % (len(fws), root))
    sha = lambda code: hashlib.sha1(c.signature(code)[0]).hexdigest()
    ref = c.module_elf(os.path.join(root, '3.65'), 'SceSystemSettingsCore').text()[CORE_AT:CORE_AT + CORE_SIZE]
    if sha(ref) != CORE_SHA:
        bad.append('3.65: Settings\' code for a row\'s height is another (%s)' % sha(ref))
    for vs0 in fws:
        fw = os.path.dirname(vs0)
        v, paf = os.path.basename(fw), c.module_elf(fw, 'ScePaf')
        for nid, size, what, want in PAF:
            at = exported(paf, LIB, nid)
            if at is None or sha(paf.text()[at:at + size]) != want:
                bad.append('%s: PAF\'s 0x%08X is another (%s): %s' % (v, nid, at is not None and sha(paf.text()[at:at + size]), what))
        if len(c.find_all(c.module_elf(fw, 'SceSystemSettingsCore').text(), *c.signature(ref))) != 1:
            bad.append('%s: Settings\' code for a row\'s height is another' % v)
    for b in bad:
        print('row: ' + b)
    if not bad:
        print('row: an empty one has no height and is let go of, as the test has it: %d firmwares' % len(fws))
    return bool(bad)


if __name__ == '__main__':
    sys.exit(main())
