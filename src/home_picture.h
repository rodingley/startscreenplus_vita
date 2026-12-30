// The Wallpaper setting's Home Screen choice: the picture the home screen
// shows, kept ready as the wallpaper's own file (home_picture_file.h).
#pragma once

// Every tick of SceShell's UI loop. Unless Home Screen is chosen it does nothing
// but have a thread look at the settings file's time every 3 s.
void homePictureTick();
// Once: a theme's picture is made while SceShell puts the theme on.
void homePictureWatchThemes();
// How many times the file has been made since SceShell started.
int homePictureMade();
