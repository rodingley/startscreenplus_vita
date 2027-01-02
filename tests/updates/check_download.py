#!/usr/bin/env python3
"""Every make: an update is only installed when it came down whole.

The Vita's HTTP gives no error when a connection is cut part way: a download cut
anywhere past 8 KB would be installed, and the plugin, its updater with it, gone
at the next restart. This builds download() from src/updater.cpp
for this computer, with a made-up connection and memory card, and gives it a
plugin cut at every length, one with bytes too many, one that isn't a plugin and
a connection that ends in an error: only the whole one may pass. The same code
without its check of the length must fail here, or the test no longer tests it.

usage: check_download.py <src/updater.cpp> <this computer's C++ compiler>
"""
import os, subprocess, sys, tempfile

WHOLE = ' && (uint32_t)size == whole'

BEFORE = r'''#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
typedef int SceUID;
struct Req { int unused; };
static uint8_t g_buf[16 * 1024 + 1];
const uint32_t kMinPlugin = 8 * 1024, kMaxPlugin = 1024 * 1024;
#define FILE_URL_FMT "%s"
enum { SCE_O_WRONLY, SCE_O_CREAT, SCE_O_TRUNC };
#define sceClibSnprintf snprintf
#define sceClibMemcpy memcpy
static std::vector<uint8_t> net;
static size_t at;
static bool error;
static bool get(const char*, const char*, Req&) { at = 0; return true; }
static void close(Req&) {}
static int readSome(Req&, uint8_t* buf, uint32_t cap) {
    const size_t left = net.size() - at, n = left < cap ? left : cap;
    if (!n && error) return -1;
    if (n) memcpy(buf, &net[at], n);
    at += n;
    return (int)n;
}
static int sceIoOpen(const char*, int, int) { return 3; }
static int sceIoWrite(int, const void*, int n) { return n; }
static int sceIoSyncByFd(int, int) { return 0; }
static int sceIoClose(int) { return 0; }
'''

AFTER = r'''
static bool takes(const std::vector<uint8_t>& file, bool endsInError = false) {
    int size;
    net = file;
    error = endsInError;
    return download("", "", size);
}
int main() {
    // A plugin of 40000 bytes, which says so at 0x20, as vita-make-fself writes it.
    std::vector<uint8_t> whole(40000, 7);
    const uint8_t head[4] = {'S', 'C', 'E', 0};
    const uint32_t length = (uint32_t)whole.size();
    memcpy(&whole[0], head, 4);
    memcpy(&whole[0x20], &length, 4);
    int wrong = !takes(whole), cut = 0;
    for (size_t n = 0; n < whole.size(); n++) cut += takes(std::vector<uint8_t>(whole.begin(), whole.begin() + n));
    std::vector<uint8_t> more = whole, other = whole;
    more.push_back(0);
    other[0] = '<';
    wrong += takes(more) + takes(other) + takes(whole, true);
    printf("%d %d\n", wrong, cut);
}
'''


def run(code, cxx):
    """(cases that went wrong, cut lengths taken as whole)"""
    with tempfile.TemporaryDirectory() as d:
        src, exe = os.path.join(d, 't.cpp'), os.path.join(d, 't')
        open(src, 'w', encoding='utf-8').write(BEFORE + code + AFTER)
        subprocess.run([cxx, '-std=c++11', '-O1', '-w', '-o', exe, src], check=True)
        return tuple(map(int, subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split()))


def main():
    text = open(sys.argv[1], encoding='utf-8').read()
    start = text.index('bool download(')
    code = text[start:text.index('\n}\n', start) + 3]
    if code.count(WHOLE) != 1:
        print('updates: download() no longer checks that the file is whole')
        return 1
    wrong, cut = run(code, sys.argv[2])
    if wrong or cut:
        print('updates: %d cut lengths would be installed, %d other cases wrong' % (cut, wrong))
        return 1
    if not run(code.replace(WHOLE, ''), sys.argv[2])[1]:
        print("updates: without the check of the length, a cut one is no longer caught")
        return 1
    print("updates: only a whole download is installed; without the check, cut ones are caught")
    return 0


if __name__ == '__main__':
    sys.exit(main())
