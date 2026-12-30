// Sony's own list of the songs in the Music app (ux0:mms/music/AVContent.db), asked as
// SceShell asks it, through SceDbutil. Only read, never written.
#pragma once
#include <stdint.h>

const int kSongText = 512;  // bytes of a title, an album or an artist kept (170 letters of any script)

struct MusicDbSong {
    int64_t id;  // numbered as they came
    char title[kSongText], album[kSongText], artist[kSongText];
    char path[256];               // its file
    uint32_t coverAt, coverSize;  // where its cover is in that file; 0 bytes for none
};
// Under 0 each: the list can't be read now (Sony's error).
// UTF-8 into cap bytes, its last letter whole.
void musicDbCut(char* to, const char* from, int cap);
// The song of that title that matches says is the one: 1, or 0 when it isn't there.
int musicDbFind(const char* title, bool (*matches)(const char* album, const char* artist, void* arg), void* arg, MusicDbSong* song);
// The number of the newest: 1, or 0 with no songs.
int musicDbNewest(int64_t* id);
// The next songs with a cover after that number, at most most of them: how many.
int musicDbAfter(int64_t id, MusicDbSong* songs, int most);
