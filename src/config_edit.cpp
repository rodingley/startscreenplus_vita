/*
 * taiHEN's config.txt, changed for the move from Start Screen Music to Start
 * Screen Plus (config_edit.h). It runs on the user's own file, so it reads
 * every line exactly as taiHEN does, changes only the lines that load the
 * old plugin into SceShell (and adds the Settings app's at the end), and
 * copies every other byte as it was. Tested on
 * the host on every make (tests/migrate), against taiHEN's own parser.
 */
#include "config_edit.h"

namespace {

const int kMaxLine = 256;  // taiHEN's CONFIG_MAX_LINE_LENGTH

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r'; }
char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }

// One line: its text is [start, end), its line end [end, next).
struct Line {
    int start, end, next;
};

// taiHEN ends a line at \r or \n. A \r\n is kept together here, so a line
// taken out takes its whole line end with it (to taiHEN the \n alone is one
// more empty line, which changes nothing).
Line lineAt(const char* s, int len, int pos) {
    Line l;
    l.start = pos;
    int i = pos;
    while (i < len && s[i] != '\r' && s[i] != '\n') i++;
    l.end = i;
    if (i < len) i += s[i] == '\r' && i + 1 < len && s[i + 1] == '\n' ? 2 : 1;
    l.next = i;
    return l;
}

// What a line is to taiHEN. [a, b) is the path, or the section's name.
enum Kind { COMMENT, SECTION, PATH };
struct Token {
    Kind kind;
    int a, b;
    bool halt;  // *!name: taiHEN reads no further once this section matched
};

Token tokenOf(const char* s, const Line& l) {
    Token t;
    t.halt = false;
    int a = l.start, b = l.end;
    while (a < b && isSpace(s[a])) a++;
    while (b > a && isSpace(s[b - 1])) b--;
    t.a = a;
    t.b = b;
    if (a == b || s[a] == '#') {
        t.kind = COMMENT;
        return t;
    }
    if (s[a] != '*') {
        t.kind = PATH;
        return t;
    }
    t.kind = SECTION;
    for (a++; a < b && isSpace(s[a]); a++) {}
    if (a < b && s[a] == '!') {
        t.halt = true;
        for (a++; a < b && isSpace(s[a]); a++) {}
    }
    t.a = a;
    return t;
}

// [a, b) is exactly word, as taiHEN compares section names.
bool textIs(const char* s, int a, int b, const char* word) {
    int i = 0;
    for (; a + i < b; i++)
        if (!word[i] || s[a + i] != word[i]) return false;
    return !word[i];
}

// Goes through the config line by line as taiHEN does for title (main is
// SceShell): loads is true for each plugin line it loads.
struct Reader {
    const char* s;
    const char* title;
    int len, pos;
    bool record, halt, stopped;

    Reader(const char* text, int n, const char* who = "main") : s(text), title(who), len(n), pos(0), record(false), halt(false), stopped(false) {}

    bool next(Line& l, Token& t, bool& loads) {
        if (pos >= len) return false;
        l = lineAt(s, len, pos);
        pos = l.next;
        t = tokenOf(s, l);
        loads = false;
        if (stopped) return true;
        if (l.end - l.start >= kMaxLine) {  // taiHEN's reading ends at a line this long
            stopped = true;
            return true;
        }
        if (t.kind == SECTION) {
            if (record && halt) {  // the section that matched said to stop
                stopped = true;
                return true;
            }
            halt = t.halt;
            record = textIs(s, t.a, t.b, "ALL") || textIs(s, t.a, t.b, title);
        } else if (t.kind == PATH) {
            loads = record;
        }
        return true;
    }
};

// path made comparable: lower case, no / straight after the device's colon,
// no //. Its length, or -1 when it is too long to be a config line.
int normal(const char* s, int n, char* out) {
    int m = 0;
    for (int i = 0; i < n; i++) {
        const char c = lower(s[i]);
        if (c == '/' && m > 0 && (out[m - 1] == '/' || out[m - 1] == ':')) continue;
        if (m == kMaxLine) return -1;
        out[m++] = c;
    }
    return m;
}

// A file name that can stand in a config line as it is.
bool plainName(const char* name, int n) {
    if (n <= 0 || n >= kMaxLine || name[0] == '#' || name[0] == '*') return false;
    for (int i = 0; i < n; i++)
        if (name[i] == '/' || name[i] == ':' || isSpace(name[i]) || !name[i]) return false;
    return true;
}

void copyBytes(char* to, const char* from, int n) {
    for (int i = 0; i < n; i++) to[i] = from[i];
}

}  // namespace

int textLength(const char* s) {
    int n = 0;
    while (s[n]) n++;
    return n;
}

int nameAt(const char* path, int len) {
    int at = 0;
    for (int i = 0; i < len; i++)
        if (path[i] == '/' || path[i] == ':') at = i + 1;
    return at;
}

bool hasName(const char* path, int len, const char* name) {
    const int at = nameAt(path, len);
    int i = 0;
    for (; at + i < len; i++)
        if (!name[i] || lower(path[at + i]) != lower(name[i])) return false;
    return !name[i];
}

bool samePath(const char* a, int alen, const char* b, int blen) {
    char na[kMaxLine], nb[kMaxLine];
    const int n = normal(a, alen, na);
    if (n < 0 || n != normal(b, blen, nb)) return false;
    for (int i = 0; i < n; i++)
        if (na[i] != nb[i]) return false;
    return true;
}

bool configNames(const char* in, int len, const char* path) {
    const int pathLen = textLength(path);
    for (int pos = 0; pos < len;) {
        const Line l = lineAt(in, len, pos);
        pos = l.next;
        const Token t = tokenOf(in, l);
        if (t.kind == PATH && samePath(in + t.a, t.b - t.a, path, pathLen)) return true;
    }
    return false;
}

bool configLoads(const char* in, int len, const char* title, const char* path) {
    const int pathLen = textLength(path);
    Line l;
    Token t;
    bool loads;
    for (Reader r(in, len, title); r.next(l, t, loads);)
        if (loads && samePath(in + t.a, t.b - t.a, path, pathLen)) return true;
    return false;
}

int addToTitle(const char* in, int len, const char* title, const char* path, char* out, int cap) {
    const int titleLen = textLength(title), pathLen = textLength(path);
    const char* name = path + nameAt(path, pathLen);
    if (!plainName(title, titleLen) || pathLen <= 0 || pathLen >= kMaxLine || path[0] == '#' || path[0] == '*' ||
        isSpace(path[0]) || !plainName(name, textLength(name)))
        return CONFIG_BAD_NAMES;
    for (int i = 0; i < len; i++)
        if (!in[i]) return CONFIG_HAS_NUL;
    Line l;
    Token t;
    bool loads, there = false;
    Reader r(in, len, title);
    while (r.next(l, t, loads))
        if (loads && hasName(in + t.a, t.b - t.a, name)) there = true;
    if (!there && (r.stopped || (r.record && r.halt))) return CONFIG_NOT_READ;
    const int need = len + (there ? 0 : titleLen + pathLen + 7);
    if (need > cap) return CONFIG_NO_ROOM;
    copyBytes(out, in, len);
    if (there) return len;
    // The file's own line ends; its last line may have none.
    int n = len;
    bool cr = false;
    for (int i = 0; i + 1 < len && !cr; i++) cr = in[i] == '\r' && in[i + 1] == '\n';
    const bool open = len > 0 && in[len - 1] != '\n' && in[len - 1] != '\r';
    for (int part = open ? 0 : 1; part < 3; part++) {
        if (part == 1) {
            out[n++] = '*';
            copyBytes(out + n, title, titleLen);
            n += titleLen;
        } else if (part == 2) {
            copyBytes(out + n, path, pathLen);
            n += pathLen;
        }
        if (cr) out[n++] = '\r';
        out[n++] = '\n';
    }
    return n;
}

int rewriteConfig(const char* in, int len, const char* oldPath, const char* newName, char* out, int cap,
                  ConfigEdit* edit) {
    edit->renamed = edit->removed = 0;
    edit->existingAt = edit->existingLen = -1;
    const int oldLen = textLength(oldPath), newLen = textLength(newName);
    if (oldLen <= 0 || oldLen >= kMaxLine || !plainName(newName, newLen) || hasName(oldPath, oldLen, newName))
        return CONFIG_BAD_NAMES;
    for (int i = 0; i < len; i++)
        if (!in[i]) return CONFIG_HAS_NUL;

    Line l;
    Token t;
    bool loads;
    // Does SceShell load a file of the new name already?
    for (Reader r(in, len); r.next(l, t, loads);)
        if (loads && hasName(in + t.a, t.b - t.a, newName)) {
            edit->existingAt = t.a;
            edit->existingLen = t.b - t.a;
            break;
        }
    bool newLoaded = edit->existingAt >= 0;

    if (len > cap) return CONFIG_NO_ROOM;
    copyBytes(out, in, len);
    for (Reader r(in, len); r.next(l, t, loads);) {
        if (!loads || !samePath(in + t.a, t.b - t.a, oldPath, oldLen)) continue;
        // The same folder, as written, with the new name; or a comment. Spaces to the old path's end.
        int at = t.a + nameAt(in + t.a, t.b - t.a);
        if (newLoaded) {
            at = t.a;
            out[at++] = '#';
            if (at + 1 + newLen <= t.b) out[at++] = ' ';
        }
        if (at + newLen <= t.b) {
            copyBytes(out + at, newName, newLen);
            at += newLen;
        } else if (!newLoaded) {
            return CONFIG_NO_ROOM;
        }
        while (at < t.b) out[at++] = ' ';
        if (newLoaded) edit->removed++;
        else edit->renamed++;
        newLoaded = true;
    }
    return len;
}
