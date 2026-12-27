// Start Screen Plus's page in Sony's Settings app (settings_page.cpp).
#pragma once

// First thing in module_start. In SceShell: false, nothing done. In the
// Settings app: the page's hooks, and true. In any other app: true, nothing
// done (the plugin has nothing to do there).
bool settingsPageStart();
void settingsPageStop();
// Another module of this name is loaded in this app already.
bool otherModule(const char* name);
