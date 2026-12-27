// The settings page's words, checked by every make: every language has every
// one, none is there twice, the page (src/settings_page.cpp and picture_page.h,
// their paths given) asks for no word that isn't there and none is left over,
// and each fits: no longer than a length that was measured to fit in the Vita's
// own fonts.
#include "settings_words.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

static int g_failed;
static void fail(const char* what, const std::string& id, int lang = -1) {
    g_failed++;
    std::printf("settings words: FAILED: %s: %s", what, id.c_str());
    if (lang >= 0) std::printf(" (language %d)", lang);
    std::printf("\n");
}

// In half-width letters: Chinese, Japanese and Korean ones count as two.
static int width(const char16_t* t) {
    int n = 0;
    for (; *t; t++) n += *t >= 0x1100 ? 2 : 1;
    return n;
}
static bool letter(char16_t c) {
    return (c >= 0x20 && c < 0x7F) || (c >= 0xA1 && c < 0x180) || (c >= 0x400 && c < 0x460) ||
           (c >= 0x3000 && c < 0x3100) || (c >= 0x4E00 && c < 0xA000) || (c >= 0xAC00 && c < 0xD7A4) ||
           (c >= 0xFF01 && c < 0xFF5F) || (c >= 0x3400 && c < 0x4DC0);
}

// Every name after `call("`, but not in the #define lines.
static void names(const std::string& src, const std::string& call, const std::string& end, std::set<std::string>& out) {
    for (size_t at = 0; (at = src.find(call, at)) != std::string::npos;) {
        at += call.size();
        const std::string n = src.substr(at, src.find('"', at) - at);
        if (!n.empty() && n.find_first_not_of("abcdefghijklmnopqrstuvwxyz_0123456789") == std::string::npos)
            out.insert(n + end);
    }
}

int main(int argc, char** argv) {
    std::string src;
    for (int i = 1; i < argc; i++) {
        std::ifstream f(argv[i]);
        src.append((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    }
    std::set<std::string> asked, have;
    names(src, "ROW(\"toggle_switch\", \"", "", asked);
    names(src, "ROW(\"list\", \"", "", asked);
    names(src, "CHOICE(\"", "", asked);
    names(src, "HINT(\"", "_hint", asked);
    asked.insert("start_screen_plus");
    if (asked.size() < 10) fail("the page wasn't read", argc > 1 ? argv[1] : "no path");
    for (unsigned i = 0; i < kWordsNum; i++) {
        const std::string id = kWords[i].id;
        if (!have.insert(id).second) fail("there twice", id);
        if (!asked.count(id)) fail("not on the page", id);
        const bool hint = id.size() > 5 && !id.compare(id.size() - 5, 5, "_hint");
        for (int l = 0; l < kLanguages; l++) {
            const char16_t* t = kWords[i].text[l];
            if (!t || !*t) {
                fail("missing", id, l);
                continue;
            }
            if (width(t) > (hint ? 170 : 36)) fail("too long", id, l);
            for (; *t; t++)
                if (!letter(*t)) {
                    fail("a letter the Vita may not have", id, l);
                    break;
                }
        }
    }
    for (const std::string& id : asked)
        if (!have.count(id)) fail("on the page, no word for it", id);
    if (g_failed) return 1;
    std::printf("settings words: %u words, each in %d languages\n", kWordsNum, kLanguages);
    return 0;
}
