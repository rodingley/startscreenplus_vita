# Start Screen Plus for PS Vita

Music controls, a notification panel and a button peel on the PS Vita's start screen (lock screen), with ViTube Music support. It is native: built from the Vita's own parts. PS Vita plugin by rodi.

**Start Screen Plus used to be Start Screen Music.** 2.0 is a major update to it, with a new name. Start Screen Music updates to it by itself (see [Coming from Start Screen Music](#coming-from-start-screen-music)).

![Start Screen Plus on the PS Vita's start screen](images/start_screen.png)

## Features

- **Music Panel:** the song that is playing, with its cover, a volume bar and shuffle, previous, play, next and repeat.
- **Notification Panel:** the notifications that arrive while the Vita is locked. Tap one to open its app.
- **ViTube Music Support:** songs you download in ViTube Music appear in the Vita's Music app and play like any other song.
- **Song Notifications:** a notification tells you when a ViTube Music song is ready. Tap it to open the Music app.
- **Button Peel:** hold the back button to peel the start screen, as it closes a LiveArea.
- **Peel Background:** the picture behind the peel and the passcode screen, your theme's or your own.
- **Custom Theme Support:** the panels and the passcode screen are customisable: they use the colours your custom theme already has for notifications. The panels line up with its clock and never cover it.
- **Panel Opacity:** how dark the panels and the passcode screen's buttons and top bar are, from 0% to 100%, with the Vita's own theme.
- **Settings:** its own page in the Vita's Settings app, in all 20 of the Vita's languages.
- **Updates:** new versions download in the background.
- **Native:** the buttons, icons, sounds and text styles are Sony's, read from the Vita while it runs. No Sony files ship with the plugin.

### Music panel

It shows the song's cover, title, artist and time, a volume bar, and shuffle, previous, play, next and repeat. It is the Quick Menu's own Music row, scaled evenly to fit its panel, and it shows when that row does: while a song is playing, or paused with the Music app or its LiveArea open. After the Vita has slept with the music paused, it comes back once you unlock the Vita.

- A long title slides.
- Shuffle and repeat are the Music app's own: change them here or there, and both show it. White is on, dimmed is off, and a small 1 is repeat for one song.
- Previous starts the song again; in its first second, it goes to the song before. Hold previous or next to run back or on through the song.
- With no song before or after, previous and next make the sound the Music app makes for it.
- The volume bar sets the music's own volume, in the Quick Menu's 16 steps. The volume buttons still set the whole Vita's.

### Notification panel

It shows the notifications that arrive while the Vita is locked, the newest at the top, each with how long ago it came. It takes the place of Sony's own list on the start screen.

- It fits three rows and scrolls from the fourth, with Sony's scroll bar. When a new one arrives, it goes back to the top.
- Text too long for its row slides.
- Tap a notification to unlock the Vita and open its app, as the home screen's notifications do. If a passcode is set, the passcode screen comes first. A notification with nothing to open only unlocks the Vita.
- As on the home screen, each app has one notification at a time: its new one replaces the last.

### ViTube Music support

Start Screen Plus works with [ViTube Music](https://github.com/PupueStudios/vitube-music), a YouTube Music homebrew app. Songs you download there appear in the Vita's Music app, with their title, artist, album and cover. They then play like any other song.

1. Download a song in ViTube Music.
2. Wait about 10 seconds. The plugin adds the song by itself, with ViTube Music open or closed.
3. A notification with the song's name says it is ready. Tap it to open the Music app's list at that song.

Songs you only stream in ViTube Music don't show on the start screen.

**When:** the plugin looks for new downloads a minute after the Vita starts, and every second while ViTube Music is open. It adds them one at a time in the background, the oldest first. The first time, it also adds everything you had already downloaded. It waits while:

- a game or another homebrew app is open, or left open behind its LiveArea (the Vita's own apps, ViTube Music itself and the part of an app that works in the background don't count);
- the battery is low and the Vita isn't charging;
- the memory card is full, or the Music app has its limit of 10,000 songs.

**What to know:**

- Only ViTube Music's downloads are added, and only while the app is installed.
- Each song is copied, its sound unchanged. The download stays in ViTube Music, so the song takes its space on the memory card twice.
- A song is added once. If you delete it in the Music app, it stays deleted. If you delete it in ViTube Music, it stays in the Music app.
- A download the Music app can't play, or one that fails three times, is left out.
- If the memory card or the Music app is full, a notification says so.
- The plugin keeps track of up to 4,096 songs.
- There is no setting for this: it does nothing without ViTube Music.

### Button peel

Hold the back button and the start screen peels. The peel, its sound and the passcode screen after it are Sony's own, and peeling by touch works as before. The back button is ○, or X on a Vita where ○ is the enter button.

### Where the panels go

The plugin places the panels itself, by where your theme puts the clock. It never moves or covers the clock: the first panel lines up with the clock and the second with the first, on the left where there is room, clear of the peel. With Primary Panel set to Music, the two swap.

| Clock | Notifications | Music, with notifications | Music alone |
| --- | --- | --- | --- |
| Bottom left (the Vita's own place) | Top left | Top right | Top left |
| Top left | Bottom left | Bottom right | Bottom left |
| Bottom right | Bottom left | Top left | Bottom left |

The notification panel grows with its rows, up to three. When the first notification arrives, the music slides over to make room.

### Look

One set of rules for both panels and the passcode screen:

| | Without a custom theme | With a custom theme |
| --- | --- | --- |
| Panels, passcode buttons and the bar at the top of the passcode screen | Black, as dark as you set in Panel Opacity | The theme's notification background, or none if it has none |
| The panels' outline, the lines between notifications and the line under that bar | Sony's faint white | The theme's notification outline |
| Text, icons, buttons and the light when you press one | White | The theme's notification text colour |
| The passcode's dots and the glow of a pressed number | Sony's blue | The theme's glow |

The passcode screen looks the same whichever Peel Background you choose. Every other keypad and keyboard stays as it was.

With the Vita's own theme:

![The passcode screen with buttons that match the panels](images/passcode.png)

With the custom theme [Next](https://github.com/rodingley/next_vita):

![Both panels in the colours of the custom theme Next](images/theme.png)

![A song's notification in the colours of the custom theme Next](images/song_notification.png)

![The passcode screen in the colours of the custom theme Next](images/passcode_theme.png)

### PS Vita universal

It works like one of the Vita's own features:

- Every language: the settings are in all 20 of the Vita's languages, and titles and artists show in any script.
- Every theme and clock place.
- The passcode lock: a tap and a peel both go through it.

The PS TV has no start screen, so the panels and the settings page don't show there.

## Settings

![The whole settings page](images/settings.png)

Settings > Theme & Background > Start Screen Plus. After a new install or an update from Start Screen Music, it appears at the second restart (see [Download and install](#download-and-install)).

| Setting | What it does | Standard |
| --- | --- | --- |
| Music | Shows the music panel. | On |
| Notifications | Shows the notification panel. When it is off, the start screen shows no notifications at all. | On |
| Primary Panel | Which panel is next to the clock when both show. A panel on its own is always there. | Notifications |
| Panel Opacity | How dark both panels and the passcode screen's buttons and top bar are: 100%, 75%, 50%, 25% or 0%. With a custom theme, the theme's colours are used instead. | 50% |
| Peel Background | The picture behind the start screen when you peel it, and behind the passcode screen. | Default |
| Peel Zoom | The Vita's own zoom once the start screen is peeled. When it is off, the picture stays still from the peel to the passcode screen. | On |
| Peel with Button | Lets you peel the start screen by holding the back button. Peeling by touch always works. | On |

A setting that would do nothing isn't shown: Panel Opacity while a custom theme colours the panels, and Primary Panel unless both panels are on.

A change shows the next time the start screen comes up.

### Peel Background

Its page works like Sony's own Start Screen page beside it, with three pictures in the same order:

- **The current theme** (under the theme's name): the picture of the home screen page you were last on. It changes with the theme and the page, and is ready as soon as a new theme is on. One of the Vita's own moving backgrounds shows as a still picture. Its small picture is the theme's own, as in the list of themes; tap it to see the real one. It is there only with a custom theme, as on Sony's page.
- **Image:** your own picture. Tap it to open the same list of photos Sony's page opens, and tap it again later to pick another. See [Your own picture](#your-own-picture).
- **Default:** Sony's own blue. The plugin starts with it. Its small picture is the one Sony's Start Screen page has for Default; tap it to see the blue.

Tap the theme or Default to see it larger, then choose Select.

When you pick a theme, Peel Background goes to that theme's picture, even if you had picked your own, as the Vita's other backgrounds do. The Vita's own theme sets it to Default. You can pick your own picture again after that.

![The Peel Background page: the theme Next, Image and Default](images/peel_background.png)

The picture you choose is used for both the peel and the passcode screen, at the same size and in the same place, whatever is on your start screen. If it can't be read, Sony's blue stays.

#### Your own picture

- **Size:** 960 x 544 fits the whole screen exactly; the status bar covers its top 32 pixels. A 960 x 512 picture, a theme's size, is shown at its own size under the status bar. Any other size is cropped from the middle and scaled to fill the screen, never stretched.
- **On the start screen too:** pick the same picture in Sony's Settings > Theme & Background > Start Screen > Image and here, and the two line up, whatever its size. A picture wider than the screen that you picked in 2.0 or 2.0.1 has to be picked once more for this.
- **Type:** any picture the Vita's Photos app shows, such as a PNG or JPEG. A theme needs PNGs in 256 colours; here the plugin does that for you.
- **Getting it on the Vita:** use Content Manager, or copy it over and choose Export media in VitaShell. It then shows in the list of photos.

![The start screen half peeled, with an own picture behind it](images/peel.png)

## Download and install

Get `StartScreenPlus.suprx` from the [Releases](../../releases) page. Every homebrew firmware, 3.60 to 3.74, with taiHEN: tested on a PCH-1000 with 3.65 (Ensō, an SD2Vita through StorageMgr). The other firmwares are checked against each one's own system files, not run on a Vita. The plugin checks SceShell before hooking it, and on a firmware it doesn't know it does nothing.

### Coming from Start Screen Music

There is nothing to do on most Vitas: Start Screen Music updates itself to Start Screen Plus. On 3.60 to 3.68 without iTLS-Enso it can't reach GitHub (see [Updates](#updates)): install Start Screen Plus by hand, as below.

At the first restart after the update, the plugin:

- copies itself to `ur0:tai/StartScreenPlus.suprx`;
- changes its own line in `ur0:tai/config.txt` to the new name, and adds two lines at the end for the settings page;
- keeps your old file as `ur0:tai/config_before_StartScreenPlus.txt`;
- moves `ux0:data/startscreenmusic` to `ux0:data/StartScreenPlus`, so your covers stay.

Leave the Vita on for a few minutes before the second restart. At that one, the settings page appears, and the plugin removes the old `startscreenmusic.suprx` with its log and update files.

To move by hand: copy `StartScreenPlus.suprx` to `ur0:tai/`, change the line `ur0:tai/startscreenmusic.suprx` in `config.txt` to `ur0:tai/StartScreenPlus.suprx`, and restart. Change the line; don't keep both. The plugin does the rest.

### New install

1. Copy `StartScreenPlus.suprx` to `ur0:tai/`.
2. Open `ur0:tai/config.txt`. If your Vita has `ux0:tai/config.txt`, use that one: taiHEN reads it instead.
3. Add these lines. The first pair is for the start screen, the second for the settings page:

   ```
   *main
   ur0:tai/StartScreenPlus.suprx

   *NPXS10015
   ur0:tai/StartScreenPlus.suprx
   ```

   If the file already has a `*main` line, add only the path under it.
4. Restart the Vita.

If you leave out the second pair, the plugin adds it at the end of the file by itself. It keeps the file as it was beside it, as `config_before_StartScreenPlus.txt`. The settings page then appears at the second restart.

### Removing it

1. In `config.txt`, delete both `ur0:tai/StartScreenPlus.suprx` lines, and the `*NPXS10015` line directly above the second one if nothing else is under it. Leave any other `*NPXS10015` lines: they belong to other plugins.
2. Restart the Vita.
3. Delete what is left, if you like: the `StartScreenPlus` files in `ur0:tai/`, `config_before_StartScreenPlus.txt`, and the folders `ur0:data/StartScreenPlus` and `ux0:data/StartScreenPlus`.

Songs added from ViTube Music stay in the Music app until you delete them there.

If the Vita ever won't start, hold L while it boots: Ensō then skips all plugins.

### Updates

The plugin keeps itself up to date. Once a boot, two minutes after the Vita starts, it asks this repository for its latest release. If Wi-Fi isn't connected yet, it keeps looking for 30 minutes. When there is a newer version, it downloads it in the background and puts it in place of the old one; the new version starts with the next restart. There is no pop-up and nothing to press.

**On 3.60 to 3.68 you need [iTLS-Enso](https://github.com/SKGleba/iTLS-Enso) for updates.** Those firmwares have no TLS 1.2, which GitHub needs; iTLS-Enso adds it, on a Vita with Ensō. Without it everything else works, but the plugin can't update itself: copy each new version to `ur0:tai/` by hand.

To update straight away: restart the Vita, keep it on Wi-Fi for 3 minutes, then restart it again.

If a check is cut short three times, by turning the Vita off during it for example, that version stops checking. An update can then never stop the Vita from starting.

### Covers

The plugin asks the Music app's own list of songs where each cover is, so it shows the one the Music app shows. SceShell has about 1 MB of memory free, so each cover is decoded a little at a time and made a 120 px square. JPEG and PNG covers both work; progressive JPEGs and interlaced PNGs show the no-cover square.

Like the Vita's own media apps, the plugin keeps the small covers on the memory card: one for an album, and one for each song in it with a cover of its own. A song then shows its cover at once, even after a restart. As the Music app does, it looks for new songs when the Music LiveArea opens and makes their covers in the background. A song whose file has changed has its cover made again, and once there are 300 covers (about 13 MB) the oldest go.

### Files on the Vita

In `ur0:tai/`:

- `StartScreenPlus.suprx`: the plugin;
- `StartScreenPlus_settings.txt`: your settings;
- `StartScreenPlus_log.txt` (and `StartScreenPlus_log_prev.txt`, the boot before): the log, one line per event;
- `StartScreenPlus_update.txt`: the update check's notes;
- `config_before_StartScreenPlus.txt`: `config.txt` as it was before the plugin changed it.

In `ur0:data/StartScreenPlus/`, the pictures for Peel Background:

- `own_picture.p8`: the picture you picked, and `own_picture_whole.p8`: the same with nothing cut off its sides, for one wider than the screen;
- `wallpaper_home.p8` and `wallpaper_home.txt`: the current theme's picture, and which one it was made from;
- `wallpaper_kept0` to `wallpaper_kept2` (`.p8` and `.txt`): those of the last three themes, so going back to one is quick;
- `home_box.p8`: the current theme's picture, small, for the Peel Background page.

In `ux0:data/StartScreenPlus/`:

- `covers/` and `library.bin`: the small covers, and how far the plugin is through the Music app's songs;
- `music_added.bin`: the ViTube Music downloads already added to the Music app;
- `music_new/`: the song being added.

You can delete both folders at any time. Covers and the theme's picture are made again; your own picture has to be picked again. Without `music_added.bin`, downloads you had deleted from the Music app are added again.

### Testing and reporting a problem

Start Screen Plus is tested on a PCH-1000 with 3.65. Reports from other firmwares and the PCH-2000 help most.

1. Play a song, lock the Vita with the power button and wake it: the music panel should show. Take a screenshot (PS + START).
2. Get notifications from a few apps while the Vita is locked. They should show in their own panel, which scrolls from the fourth.
3. Tap a notification: the Vita should unlock, with the passcode screen first if one is set, and open the app.
4. Hold the back button: the start screen should peel.
5. Choose a Peel Background, lock the Vita and peel: the picture should show behind the peel and on the passcode screen.
6. With a theme that puts the clock somewhere else, the panels should sit clear of it.

Send your model, your firmware (Settings > System > System Information), your screenshots, and `ur0:tai/StartScreenPlus_log.txt` and `ur0:tai/StartScreenPlus_log_prev.txt` in a [GitHub issue](../../issues), or on Discord to `rodingley`. The log can name the songs you played and the apps your notifications came from.

## Building from source

You need [VitaSDK](https://vitasdk.org) with taiHEN's stubs (`vdpm install taihen`), and Python 3 and a C++ compiler for your computer, which run the checks. The PAF headers aren't in this repository (see Credits and licences); fetch them once:

```
sh tools/get_paf.sh
```

Then:

```
mkdir build && cd build
cmake -DFIRMWARE_CHECK=OFF ..
make
```

The result is `build/StartScreenPlus.suprx`.

`make` also runs the plugin's checks (`tests/`), and stops if one fails. `FIRMWARE_CHECK` is the check against every firmware from 3.60 to 3.74. It needs each firmware's unpacked files, which aren't in this repository, so it is off here.

With VitaShell's FTP on (SELECT in VitaShell), `make send` builds and puts the plugin in `ur0:tai/`, and `make log` brings back its log and any new screenshots (deleting those from the Vita). Set the Vita's IP once with `cmake -DVITA_IP=192.168.1.20 ..`.

### Publishing a new version

1. Raise `VERSION` in `CMakeLists.txt` (`2.0` → `2.1`, ...).
2. `make release` builds and copies the plugin to `release/StartScreenPlus.suprx`.
3. Commit and push, then publish a GitHub release tagged `v` + that version (`v2.1`, ...) with the `.suprx` attached.

The auto-updater reads the latest release's tag and downloads `release/StartScreenPlus.suprx` at that tag through api.github.com (the Vita cannot make secure connections to GitHub's release file servers).

## How it works

| File | What it does |
| --- | --- |
| `src/main.cpp` | Hooks the start screen, builds the music panel from the Quick Menu's Music row, follows the music player and the Music LiveArea, keeps each song's cover, and writes the log |
| `src/music_db.cpp` | Asks the Music app's own list about a song: its title, artist, album and cover |
| `src/cover_image.cpp` | Turns a JPEG or PNG cover into a small picture, a little at a time |
| `src/mode_icons.cpp`, `src/music_modes.h` | The shuffle and repeat buttons, always the same as in the Music app, and Sony's pictures in a theme's colours |
| `src/notify_panel.cpp`, `src/panel_slots.h`, `src/fill_parts.h`, `src/glow_shapes.h` | The notification panel: Sony's own list, made to work like the home screen's panel. Also where both panels go, the theme's colours, and opening a tapped notification |
| `src/finger.h` | What a finger on either panel does: a tap, a hold or a scroll |
| `src/peel.cpp` | The button peel and Peel Zoom, on Sony's own page turn |
| `src/settings_page.cpp`, `src/settings_rows.h`, `src/settings_words.h` | The settings page in Sony's Settings app, which of its rows show, and its words in 20 languages |
| `src/settings.cpp`, `src/settings_file.cpp` | Keeps the settings in a file and reads them at each start screen |
| `src/picture_page.cpp`, `src/peel_page.h`, `src/page_row.h`, `src/set_page.h` | The Peel Background page, its second page, and how they behave |
| `src/own_picture.cpp`, `src/big_png.cpp` | Peel Background's Image: opens Sony's list of photos and reads the one you pick, a big PNG a row at a time |
| `src/picture_p8.cpp` | Makes the plugin's copy of a picture, your own or the theme's, in 256 colours |
| `src/home_picture.cpp`, `src/home_follow.h` | Peel Background's current theme: which home screen page is showing, and when its picture is needed |
| `src/home_picture_file.cpp`, `src/home_picture_read.cpp` | Finds that page's picture and reads it, and makes the small pictures on the Peel Background page |
| `src/home_wave.cpp`, `src/home_wave_numbers.h` | Draws one of the Vita's own moving backgrounds as a still picture |
| `src/wallpaper.cpp`, `src/peel_fit.h`, `src/wallpaper_passcode.cpp` | Shows the picture behind the peel and on the passcode screen |
| `src/passcode_keys.h`, `src/theme_colours.h` | The passcode screen's buttons: which keypad gets them, and their colours |
| `src/music_import.cpp`, `src/m4a.cpp` | Adds ViTube Music's downloads to the Music app: makes each one an M4A with its title and cover, and hands it to Sony's own music service |
| `src/song_notice.cpp` | The notification for a new song, or for a full memory card |
| `src/migrate.cpp`, `src/config_edit.cpp` | Moves Start Screen Music to Start Screen Plus: its file, its `config.txt` lines and its data folder |
| `src/updater.cpp`, `src/update_certs.h` | The auto-updater: checks GitHub, downloads a new version and puts it in place |
| `src/paf_call.h` | How Sony's functions take decimal numbers, whichever way VitaSDK was built |
| `src/sysmem_stub.S` | System functions the plugin calls that VitaSDK doesn't link for plugins |
| `tools/get_paf.sh` | Fetches the PAF headers |
| `tools/fetch_log.sh` | `make log`: brings back the log and screenshots |
| `tools/rco_dump.py` | Reads the Vita's RCO resource files |
| `tools/check_centring.py`, `tests/centring/` | Measures the panels on the README picture and on test screenshots; the gaps on opposite sides must match |
| `tests/migrate/` | The `config.txt` changes, read back by taiHEN's own parser, and the whole move with the power going off at every step |
| `tests/settings/` | The settings file, and every word in all 20 languages |
| `tests/picture_page/` | The Peel Background page: what each tap does, and that it is never left empty |
| `tests/home_picture/`, `tests/own_picture/`, `tests/wallpaper/` | The Peel Background pictures, damaged files too, and the picture being there at the first start screen |
| `tests/music_import/` | The songs from ViTube Music: damaged files, and the power going off at every step |
| `tests/hooks/`, `tests/calls/` | That the plugin only hooks parts no other app shares, and calls Sony's functions the way they expect |
| `tests/keys/`, `tests/firmware/` | Part of the firmware check: the passcode keypad on every firmware, and mistakes the check must keep catching |
| `tests/slots/`, `tests/modes/` | Where each panel goes for every clock, and shuffle and repeat against the Music app |
| `tests/notify/` | Run by hand: Sony's own code filling the notification panel |

## Legal notice

This is an unofficial, non-commercial project. It is not made, endorsed, sponsored or approved by Sony Interactive Entertainment, and is not affiliated with it in any way.

"PlayStation" and "PS Vita" are trademarks of Sony Interactive Entertainment. YouTube and YouTube Music are trademarks of Google LLC. All trademarks belong to their respective owners and are used only to describe what this software works with.

No Sony files are included in this repository or its releases: the plugin reads the Vita's own parts from the Vita while it runs.

The software is free and must not be sold. It is provided "as is", without warranty of any kind; use it at your own risk.

If you are a rights holder and have a concern about this project, please open an issue or contact the author and it will be dealt with promptly, including removal if you ask.

## Credits and licences

- Start Screen Plus: rodi - Instagram `@rodingley`, Discord `rodingley`
- Support rodi's work on [Ko-fi](https://ko-fi.com/N0Q52CZPS1).
- Idea (the music controls): DavidGamerAnimations (Reddit `u/Prior_Ad_2344`)
- Adding a page to the Settings app: the method follows [HENkaku](https://github.com/henkaku/henkaku)'s own settings, by molecule (MIT licence)
- Songs from ViTube Music: [ViTube Music](https://github.com/PupueStudios/vitube-music) by PupueStudios keeps the downloads; no code from it is used
- PAF headers (`third_party/paf`, fetched by `tools/get_paf.sh`): [ScePaf-RE](https://github.com/GrapheneCt/ScePaf-RE) b76d6ae by GrapheneCt, patched with [vitasdk-paf-component](https://github.com/Princess-of-Sleeping/vitasdk-paf-component) 9a68b07 by Princess-of-Sleeping (MIT licence). ScePaf-RE has no licence file, so its headers aren't in this repository.
- taiHEN's config parser (`tests/migrate`): [taihen-parser](https://github.com/DaveeFTW/taihen-parser) by DaveeFTW 6d817fd (MIT licence, `tests/migrate/taihen-parser/LICENSE`)
- Music service methods: [libSceMusic](https://github.com/GrapheneCt/libSceMusic) by GrapheneCt
- Shell service lookup, switching the buttons on and loading covers: [vita-shell-companion](https://github.com/Breezyslasher/vita-shell-companion) by Breezyslasher
- JPEG decoding (`third_party/picojpeg`): [picojpeg](https://github.com/richgel999/picojpeg) 8ab33a9 (v1.1) by Rich Geldreich (public domain)
- PNG unpacking (`third_party/uzlib`): [uzlib](https://github.com/pfalcon/uzlib) 6d60d65 by Paul Sokolovsky (zlib licence, `third_party/uzlib/LICENSE`)
- Root certificates for the update check (`src/update_certs.h`): the Mozilla list, as Debian's ca-certificates ships it
- Quick Menu row, notification frame, clock layout, no-cover square and strings: read from the Vita's `vs0:` with `tools/rco_dump.py`

The plugin's own code is (c) 2026 rodi, under its own licence ([`LICENSE`](LICENSE)): you may read it, learn from it and change it for yourself, but not share changed versions or sell it. If it breaks, is reported in an issue here and gets no fix or reply for 12 months, anyone may share a fixed version under another name, with credit.
