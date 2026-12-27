#!/usr/bin/env python3
"""Every make: Sony's functions get their floats in the FPU's registers,
whichever way the SDK passes them by itself (src/paf_call.h).

1. Every type of a function pointer in src with a float among its arguments,
   or coming back, ends in SONY_FLOATS, and none is given to a template, which
   would drop it.
2. The compiler does as SONY_FLOATS says, for both kinds of SDK.
3. What this once let through (27 Dec 2026: SetMetaAlpha's Timer pointer was
   1.0 in builds from a softfp SDK) is still caught.
4. A thread that ends itself (sceKernelExitDeleteThread) holds nothing there that
   its destructor would give back: that call never returns, so none runs (27 Dec
   2026: 1.1 MB more each time the page's pictures were read, until Settings closed).

usage: check_calls.py <src> <C++ compiler>
"""
import os, re, subprocess, sys, tempfile

BY_VALUE = re.compile(r'\b(float|double)\b(?!\s*(const\s*)?[*&])|\bmath::(v[234]|matrix|quat)\b(?!\s*(const\s*)?[*&])')
POINTER = re.compile(r'(?P<ret>[\w:<>*&,\t ]*?)\(\s*\*\s*\w*\s*\)\s*\(')


def bare(text):
    """Without comments and strings, line for line."""
    blank = lambda m: re.sub(r'[^\n]', ' ', m[0])
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"', blank, text, flags=re.S)


def misses(text):
    """(line, type) of each one with floats and no SONY_FLOATS, and how many have it."""
    text, bad, good = bare(text), [], 0
    for m in POINTER.finditer(text):
        at, deep = m.end(), 1
        while at < len(text) and deep:
            deep += {'(': 1, ')': -1}.get(text[at], 0)
            at += 1
        args = text[m.end():at - 1]
        if not BY_VALUE.search(args) and not BY_VALUE.search(m['ret']):
            continue
        if re.match(r'\s*SONY_FLOATS\b', text[at:]):
            good += 1
        else:
            bad.append((text.count('\n', 0, m.start('ret')) + 1, ' '.join(text[m.start():at].split())))
    for name in re.findall(r'\(\s*\*\s*(\w+)\s*\)\s*\([^;]*?\)\s*SONY_FLOATS\b', text):
        for m in re.finditer(r'<[^<>;()]*\b%s\b[^<>;()]*>' % name, text):
            bad.append((text.count('\n', 0, m.start()) + 1, 'a template is given ' + name))
    return bad, good


def never_given_back(text, givers):
    """(line, type) of each object with a destructor still there where a thread ends itself."""
    text, bad = bare(text), []
    for end in re.finditer(r'\bsceKernelExitDeleteThread\b', text):
        starts = [m.end() for m in re.finditer(r'^[^\s{}#].*\{[ ]*$', text[:end.start()], re.M)]
        start, blocks, kept = starts[-1] if starts else 0, [], []
        for m in re.finditer(r'[{}]|\b(%s)\s+\w+\s*[({;=]' % '|'.join(sorted(givers) or ['(?!)']), text[start:end.start()]):
            if m[0] == '{':
                blocks.append(len(kept))
            elif m[0] == '}':
                if blocks:
                    del kept[blocks.pop():]  # what was in that block has been given back
            else:
                kept.append((text.count('\n', 0, start + m.start()) + 1, m[1]))
        bad += kept
    return bad


def with_destructor(text):
    return set(re.findall(r'~(\w+)\s*\(', bare(text)))


PROBE = '''#include "paf_call.h"
typedef void (*AlphaFn)(void*, float, void*, int) SONY_FLOATS;
void call(AlphaFn f, void* w, void* timer) { f(w, 1.0f, timer, 0x33); }
'''


def passed(cxx, src, abi, probe=PROBE):
    """Whether the second argument that isn't a float is in r1, and 1.0 in s0."""
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, 'probe.cpp')
        open(p, 'w').write(probe)
        asm = subprocess.run([cxx, '-O2', '-mfpu=neon', '-mfloat-abi=' + abi, '-I' + src, '-S', '-o', '-', p],
                             check=True, capture_output=True, text=True).stdout
    return bool(re.search(r'vmov\.f32\s+s0,\s*#1', asm)) and bool(re.search(r'movs?\s+r2,\s*#51', asm)) and '1065353216' not in asm


KEPT = [
    'typedef void (*AlphaFn)(Widget*, float alpha, void* timer, int anim, int, float, void*, void*);',
    'typedef int (*SoundFn)(void* framework, int no, float volume, bool evenIfOff);',
    'typedef float (*GetFn)(Widget*);',
    'int rc = ((void (*)(void*, float))fn)(w, 1);',
    'typedef void (*PosFn)(Widget*, paf::math::v3 pos);',
    'typedef void (*AlphaFn)(Widget*, float, void*) SONY_FLOATS; void f() { paf_<AlphaFn>(1)(w, 1, 0); }',
]
FINE = [
    'typedef void (*FocusFn)(float* ret, Widget*);',
    'typedef void (*CellSizeFn)(Widget*, int segment, int cell, const float* size);',
    'typedef void (*AlphaFn)(Widget*, float alpha, void* timer) SONY_FLOATS;',
    '// typedef void (*AlphaFn)(Widget*, float alpha);',
]

LEAK = '''struct Block { ~Block(); };
int thread(SceSize, void*) {
    if (first) return sceKernelExitDeleteThread(0);
%s    return sceKernelExitDeleteThread(0);
}
'''


def main():
    src, cxx = sys.argv[1:3]
    ok, good = True, 0
    for name in sorted(os.listdir(src)):
        if not name.endswith(('.cpp', '.h')):
            continue
        text = open(os.path.join(src, name), encoding='utf-8', errors='surrogateescape').read()
        for line, what in never_given_back(text, with_destructor(text)):
            print('calls: %s:%d: a %s is never given back: the thread ends itself with it' % (name, line, what))
            ok = False
        bad, n = misses(text)
        good += n
        for line, what in bad:
            print('calls: %s:%d: floats not passed as Sony takes them: %s' % (name, line, what))
            ok = False
    for abi in 'hard', 'softfp':
        if not passed(cxx, src, abi):
            print('calls: SONY_FLOATS does nothing with -mfloat-abi=' + abi)
            ok = False
    if passed(cxx, src, 'softfp', PROBE.replace(' SONY_FLOATS', '')):
        print('calls: the probe no longer tells the two ways apart')
        ok = False
    for text in KEPT:
        if not misses(text)[0]:
            print('calls: no longer caught: ' + text)
            ok = False
    for text in FINE:
        if misses(text)[0]:
            print('calls: caught, though it is fine: ' + text)
            ok = False
    for inside, caught in ('    Block work(8);\n', True), ('    {\n        Block work(8);\n    }\n', False):
        if bool(never_given_back(LEAK % inside, {'Block'})) != caught:
            print('calls: a block a thread never gives back is no longer told from one it does')
            ok = False
    if not good:
        print('calls: no such type found in ' + src)
        ok = False
    if ok:
        print('calls: %d types with floats, all passed as Sony takes them; %d kept misses still caught' % (good, len(KEPT)))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
