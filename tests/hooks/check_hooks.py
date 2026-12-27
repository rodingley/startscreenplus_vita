#!/usr/bin/env python3
"""Every make: only a module each app has for itself is hooked or patched.

Sony's libraries (ScePaf, SceGxm, SceLibKernel...) are in memory every app shares,
from 0xE0000000. taiHEN lets one be hooked from the home screen, but changes that
one copy, and every other app then jumps to code only the home screen has (27 Dec
2026: calls out of ScePaf were measured that way; Settings and VitaShell closed as
they opened).

So every hook and patch in src names one of the modules in OWN, and an offset is
one into SceShell itself. The miss this once let through is still caught.

usage: check_hooks.py <src>
"""
import os, re, sys

OWN = {'SceShell', 'SceSettings', 'SceSystemSettingsCore'}
CALL = re.compile(r'\b(tai(?:Hook|Inject)\w*)\s*\(')
SHELLS = {'ti.modid', 'g_shellModid', 'shellModid'}
MISS = '''
    for (int i = 0; i < HOOKS; i++) {
        const SceUID uid = taiHookFunctionImport(&g_hooks[i].ref, "ScePaf", g_hooks[i].lib, g_hooks[i].nid, fns[i]);
'''


def bare(text):
    return re.sub(r'//[^\n]*|/\*.*?\*/', lambda m: re.sub(r'[^\n]', ' ', m[0]), text, flags=re.S)


def arguments(text, at):
    args, deep, start = [], 1, at
    while at < len(text):
        c = text[at]
        if c == '"':
            at += 1
            while text[at] != '"':
                at += 2 if text[at] == '\\' else 1
        elif c in '([{':
            deep += 1
        elif c in ')]}':
            deep -= 1
            if not deep:
                return args + [text[start:at].strip()]
        elif c == ',' and deep == 1:
            args.append(text[start:at].strip())
            start = at + 1
        at += 1
    return args


def misses(text):
    text, bad, good = bare(text), [], 0
    for m in CALL.finditer(text):
        name, args = m[1], arguments(text, m.end())
        if name.endswith('Release'):
            continue
        line = text.count('\n', 0, m.start()) + 1
        if name in ('taiHookFunctionImport', 'taiHookFunctionExport'):
            ok = re.fullmatch(r'"(\w+)"', args[1]) and args[1][1:-1] in OWN
            what = args[1]
        elif name == 'taiInjectData':
            ok, what = args[0] in SHELLS, args[0]
        elif name == 'taiHookFunctionOffsetForUser':
            at = [x[1] for x in re.finditer(r'\bargs\.modid\s*=\s*([\w.]+)\s*;', text[:m.start()])]
            what = at[-1] if at else '?'
            ok = what in SHELLS
            if what == 'ti.modid':  # which module that is
                asked = re.findall(r'taiGetModuleInfo\s*\(\s*([^,]+),\s*&ti\b', text[:m.start()])
                ok = bool(asked) and asked[-1].strip() in ('"SceShell"', '(const char*)TAI_MAIN_MODULE')
                what = asked[-1] if asked else '?'
        else:
            ok, what = False, 'not a kind this check knows'
        if ok:
            good += 1
        else:
            bad.append((line, name, what))
    return bad, good


def main(src):
    failed, all_good = 0, 0
    for f in sorted(os.listdir(src)):
        if not f.endswith(('.cpp', '.h', '.c')):
            continue
        bad, good = misses(open(os.path.join(src, f), encoding='utf-8').read())
        all_good += good
        for line, name, what in bad:
            print('check_hooks: %s:%d: %s on %s: not a module of one app alone' % (f, line, name, what))
            failed = 1
    if not misses(MISS)[0]:
        print('check_hooks: the hook on ScePaf (27 Dec 2026) is no longer caught')
        failed = 1
    if not all_good:
        print('check_hooks: no hooks found at all: this check no longer reads src')
        failed = 1
    if not failed:
        print('check_hooks: %d hooks and patches, each on a module of one app alone; the one on ScePaf still caught' % all_good)
    return failed


sys.exit(main(sys.argv[1]))
