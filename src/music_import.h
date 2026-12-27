// Songs downloaded in YouTube Music homebrew, added to the Music app
// (music_import.cpp).
#pragma once

// Starts looking for them, on a thread of its own. Call it once from the main
// thread, after startMigration().
void startMusicImport();
