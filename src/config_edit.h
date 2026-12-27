// taiHEN's config.txt, changed for Start Screen Plus's move from Start Screen
// Music (migrate.cpp). Plain text in memory, no system calls: the same code
// runs on the Vita and in the host test (tests/migrate).
//
// Read as taiHEN reads it (DaveeFTW's taihen-parser, the version taiHEN
// builds with): a line ends at \r or \n; spaces and tabs round it don't
// count; an empty line or one starting with # is a comment; *name starts a
// section, *!name one that ends the reading once it matched; any other line
// is a plugin's path, loaded into the processes its section names (main is
// SceShell, ALL every process but the kernel). A line of 256 bytes or more
// ends taiHEN's reading there.
#pragma once

// What rewriteConfig found and did.
struct ConfigEdit {
    int renamed;  // lines loading the old file into SceShell, now naming the new one
    int removed;  // the same, made a comment, as SceShell already loads a file of the new name
    // The first line (before the change) loading a file of the new name into
    // SceShell: where its path is in the config, or -1.
    int existingAt, existingLen;
};

enum {
    CONFIG_HAS_NUL = -1,   // a 0 byte in the file: taiHEN reads no further, so it is left alone
    CONFIG_NO_ROOM = -2,   // the result didn't fit in out, or a changed line would be too long for taiHEN
    CONFIG_BAD_NAMES = -3,  // oldPath or newName can't be used
    CONFIG_NOT_READ = -4    // taiHEN's reading ends before the end of the file: a line there would do nothing
};

// out gets the config in (len bytes) with every line that loads oldPath into
// SceShell (the same file, letters in any case) naming newName in the same
// folder instead, or made a comment where SceShell already loads a file
// called newName: then it never loads twice. Spaces after the path (taiHEN
// doesn't count them) keep every line as long as it was, so every other byte
// stays where it was, and the file can be changed in place: config.txt is
// never missing or cut short, even if the power goes. Returns the result's
// length, len, or one of the CONFIG_ codes, and then nothing in out is to be
// used.
int rewriteConfig(const char* in, int len, const char* oldPath, const char* newName, char* out, int cap,
                  ConfigEdit* edit);

// True when the config loads path into the process called title ("main" is
// SceShell; not for KERNEL).
bool configLoads(const char* in, int len, const char* title, const char* path);

// out gets the config in with "*title" and path added at its end, for title to
// load it too. Only the end grows: what was there stays as it was. Returns the
// new length; len when title loads a file of that name already; or one of the
// CONFIG_ codes. The room needed: len + the two names + 16.
int addToTitle(const char* in, int len, const char* title, const char* path, char* out, int cap);

// True when any plugin line in the config, in any section, names path.
bool configNames(const char* in, int len, const char* path);

// The same file: letters in any case, "ux0:/x" the same as "ux0:x", and "//"
// the same as "/".
bool samePath(const char* a, int alen, const char* b, int blen);

// Where the file's name starts (after the last / or :).
int nameAt(const char* path, int len);

// True when the file's name is name, in any case.
bool hasName(const char* path, int len, const char* name);

int textLength(const char* s);
