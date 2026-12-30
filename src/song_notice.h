// A notification for songs that have come into the Music app, or can't (song_notice.cpp).
#pragma once

enum { NOTICE_ADDED, NOTICE_CARD_FULL, NOTICE_LIST_FULL, NOTICE_KINDS };

// Asks for one: about this song, the last of those just added, or the one that can't be. It
// goes once the UI thread has given its words.
void songNoticePost(int kind, const char* title);

// The UI thread's: the kind asked for whose words are wanted, or -1.
int songNoticeAsked();
// Sony's words for it, in the system language ("The content has been added to [%1]."), and
// its "Music" for the %1; none: it is let go. Posted then, on a thread of its own.
void songNoticeWords(const wchar_t* words, const wchar_t* music);
