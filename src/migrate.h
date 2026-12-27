// Moving Start Screen Music's users to Start Screen Plus (migrate.cpp).
#pragma once

// Start Screen Plus's folder on the memory card: the covers and the song
// library.
#define DATA_DIR "ux0:data/StartScreenPlus"

// Starts the move on a thread of its own. Call it once from the main thread,
// once SceShell has settled, before the cover thread starts.
void startMigration();

// Waits until the move is done (or has given up), so nothing goes into the
// data folder while it may still be moving.
void waitForMigration();

// The file SceShell loads the plugin from at the next restart, for the
// updater: the new name once this boot's move has changed config.txt, else
// the file loaded now. Waits for the move. False when not known.
bool nextBootPath(char* out, int cap);
