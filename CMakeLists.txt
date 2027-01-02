cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    if(NOT DEFINED ENV{VITASDK})
        message(FATAL_ERROR "VITASDK is not set")
    endif()
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain")
endif()

project(StartScreenPlus VERSION 2.2.1 LANGUAGES C CXX ASM)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

add_executable(StartScreenPlus src/main.cpp src/cover_image.cpp src/notify_panel.cpp src/peel.cpp src/updater.cpp src/migrate.cpp src/config_edit.cpp
    src/m4a.cpp src/music_import.cpp src/music_db.cpp src/song_notice.cpp src/mode_icons.cpp
    src/settings.cpp src/settings_file.cpp src/settings_page.cpp src/wallpaper.cpp src/wallpaper_passcode.cpp
    src/home_picture.cpp src/home_picture_file.cpp src/home_picture_read.cpp src/home_wave.cpp
    src/own_picture.cpp src/big_png.cpp src/picture_p8.cpp src/picture_page.cpp
    third_party/picojpeg/picojpeg.c
    third_party/uzlib/tinflate.c third_party/uzlib/adler32.c third_party/uzlib/crc32.c
    src/sysmem_stub.S)
target_include_directories(StartScreenPlus PRIVATE third_party/paf/include third_party/picojpeg third_party/uzlib)
# No C runtime inside SceShell; PAF's 16-bit wchar_t; no static constructors.
target_compile_options(StartScreenPlus PRIVATE
    "$<$<COMPILE_LANGUAGE:CXX>:-O2;-fno-rtti;-fno-exceptions;-fno-unwind-tables;-fno-builtin;-fshort-wchar;-fno-threadsafe-statics;-fno-sized-deallocation;-Wno-template-body;-Werror=ignored-attributes;-D__declspec(x)=>"
    "$<$<COMPILE_LANGUAGE:C>:-O2;-fno-unwind-tables;-fno-builtin;-fshort-wchar;-Wno-shift-negative-value>")
target_compile_definitions(StartScreenPlus PRIVATE SSM_VERSION="${PROJECT_VERSION}")
# The data starts at a fixed 256 KB: vita-elf-create puts the module's own tables
# (about 1 KB) after the code, and by itself the linker starts the data at the
# next 64 KB, too close whenever the code ends just short of it ("segment 1
# overlaps"). The gap is addresses, not memory: each segment loads on its own.
target_link_options(StartScreenPlus PRIVATE -nostartfiles -nostdlib -Wl,--section-start=.data=0x81050000)
target_link_libraries(StartScreenPlus
    taihen_stub
    SceLibKernel_stub
    SceIofilemgr_stub
    SceKernelThreadMgr_stub
    SceKernelModulemgr_stub
    SceAudio_stub
    SceTouch_stub
    SceCtrl_stub
    SceRegistryMgr_stub
    SceAppMgr_stub
    SceProcessmgr_stub
    SceSysmodule_stub
    ScePower_stub
    gcc)

vita_create_self(StartScreenPlus.suprx StartScreenPlus
    CONFIG ${CMAKE_CURRENT_SOURCE_DIR}/exports.yml UNSAFE)

# Every make: the panel's insides must be dead centre in its glass, measured
# on the release picture (images/start_screen.png, a Vita screenshot), and
# every miss the check once let through (tests/centring) must still be caught.
# make fails if not.
add_custom_target(check_centring ALL
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/check_centring.py --battery
    VERBATIM)

# Every make: Sony's functions take floats in the FPU's registers, and an SDK
# built for "softfp" passes them elsewhere, so every such call must say so
# (src/paf_call.h), and the one that once didn't (tests/calls) must still be
# caught. make fails if not.
add_custom_target(check_calls ALL
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/calls/check_calls.py ${CMAKE_SOURCE_DIR}/src ${CMAKE_CXX_COMPILER}
    VERBATIM)

# Every make: nothing hooks one of Sony's shared libraries, which would change it
# for every other app too (tests/hooks). make fails if something does.
add_custom_target(check_hooks ALL COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/hooks/check_hooks.py ${CMAKE_SOURCE_DIR}/src VERBATIM)

# The tests below run on this computer.
find_program(HOST_CXX NAMES c++ clang++ g++ NO_CMAKE_FIND_ROOT_PATH)
if(NOT HOST_CXX)
    message(FATAL_ERROR "No C++ compiler for this computer, for the tests that run on it")
endif()

# Every make: an update is only installed when it came down whole: the updater's
# own download code, built for this computer and given one cut at every length
# (tests/updates). make fails if one would be installed.
add_custom_target(check_updates ALL
    COMMAND python3 -B ${CMAKE_SOURCE_DIR}/tests/updates/check_download.py ${CMAKE_SOURCE_DIR}/src/updater.cpp ${HOST_CXX}
    VERBATIM)

# Every make: the change Start Screen Plus makes to taiHEN's config.txt when
# it moves a Start Screen Music user over (src/config_edit.cpp) runs on the
# user's own file, so it is built for this computer and run on real-looking
# configs and 40000 made-up and damaged ones (tests/migrate), each checked
# byte for byte and as taiHEN's own parser reads it. make fails if one comes
# out wrong.
set(MIGRATE_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_config_edit)
set(TAIHEN_PARSER ${CMAKE_SOURCE_DIR}/tests/migrate/taihen-parser)
add_custom_command(OUTPUT ${MIGRATE_TEST}
    COMMAND ${HOST_CXX} -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/src -I${TAIHEN_PARSER}/include
            -x c ${TAIHEN_PARSER}/src/lexer.c ${TAIHEN_PARSER}/src/parser.c
            -x c++ ${CMAKE_SOURCE_DIR}/tests/migrate/test_config_edit.cpp ${CMAKE_SOURCE_DIR}/src/config_edit.cpp
            -o ${MIGRATE_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/config_edit.cpp ${CMAKE_SOURCE_DIR}/src/config_edit.h
            ${CMAKE_SOURCE_DIR}/tests/migrate/test_config_edit.cpp ${TAIHEN_PARSER}/src/lexer.c
            ${TAIHEN_PARSER}/src/parser.c ${TAIHEN_PARSER}/include/taihen/lexer.h ${TAIHEN_PARSER}/include/taihen/parser.h
    VERBATIM)
# And the whole move, src/migrate.cpp itself, with the power going at every file step.
set(POWER_CUT_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_power_cut)
add_custom_command(OUTPUT ${POWER_CUT_TEST}
    COMMAND ${HOST_CXX} -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/tests/migrate/fake -I${CMAKE_SOURCE_DIR}/src -I${TAIHEN_PARSER}/include
            -x c ${TAIHEN_PARSER}/src/lexer.c ${TAIHEN_PARSER}/src/parser.c
            -x c++ ${CMAKE_SOURCE_DIR}/tests/migrate/test_power_cut.cpp ${CMAKE_SOURCE_DIR}/src/config_edit.cpp
            -o ${POWER_CUT_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/config_edit.cpp ${CMAKE_SOURCE_DIR}/src/config_edit.h
            ${CMAKE_SOURCE_DIR}/src/migrate.cpp ${CMAKE_SOURCE_DIR}/src/migrate.h
            ${CMAKE_SOURCE_DIR}/src/own_picture.h ${CMAKE_SOURCE_DIR}/src/settings.h
            ${CMAKE_SOURCE_DIR}/tests/migrate/test_power_cut.cpp ${CMAKE_SOURCE_DIR}/tests/migrate/fake/vita.h
    VERBATIM)
add_custom_target(check_migrate ALL
    COMMAND ${MIGRATE_TEST} ${CMAKE_SOURCE_DIR}/tests/migrate/configs
    COMMAND ${POWER_CUT_TEST}
    DEPENDS ${MIGRATE_TEST} ${POWER_CUT_TEST}
    VERBATIM)

# Every make: the settings file's text, written and read back (tests/settings).
set(SETTINGS_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_settings)
add_custom_command(OUTPUT ${SETTINGS_TEST}
    COMMAND ${HOST_CXX} -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/tests/settings/test_settings.cpp
            ${CMAKE_SOURCE_DIR}/src/settings_file.cpp -o ${SETTINGS_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/settings_file.cpp ${CMAKE_SOURCE_DIR}/src/settings.h ${CMAKE_SOURCE_DIR}/src/settings_rows.h
            ${CMAKE_SOURCE_DIR}/tests/settings/test_settings.cpp
    VERBATIM)
# And that SceShell notices a choice made in Settings, and follows the home
# screen's page, while the start screen keeps what it came up with.
set(FOLLOW_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_follow)
add_custom_command(OUTPUT ${FOLLOW_TEST}
    COMMAND ${HOST_CXX} -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/tests/migrate/fake -I${CMAKE_SOURCE_DIR}/src
            ${CMAKE_SOURCE_DIR}/tests/settings/test_follow.cpp ${CMAKE_SOURCE_DIR}/src/settings.cpp
            ${CMAKE_SOURCE_DIR}/src/settings_file.cpp -o ${FOLLOW_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/settings.cpp ${CMAKE_SOURCE_DIR}/src/settings_file.cpp ${CMAKE_SOURCE_DIR}/src/settings.h
            ${CMAKE_SOURCE_DIR}/src/settings_rows.h ${CMAKE_SOURCE_DIR}/src/home_follow.h ${CMAKE_SOURCE_DIR}/tests/settings/test_follow.cpp
            ${CMAKE_SOURCE_DIR}/tests/migrate/fake/vita.h
    VERBATIM)
add_custom_target(check_settings ALL COMMAND ${SETTINGS_TEST} COMMAND ${FOLLOW_TEST} DEPENDS ${SETTINGS_TEST} ${FOLLOW_TEST} VERBATIM)

# Every make: the settings page's words, all there in all 20 languages.
set(WORDS_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_words)
add_custom_command(OUTPUT ${WORDS_TEST}
    COMMAND ${HOST_CXX} -std=c++11 -O1 -Wall -Wextra -Werror -I${CMAKE_SOURCE_DIR}/src
            ${CMAKE_SOURCE_DIR}/tests/settings/test_words.cpp -o ${WORDS_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/settings_words.h ${CMAKE_SOURCE_DIR}/src/settings.h
            ${CMAKE_SOURCE_DIR}/tests/settings/test_words.cpp
    VERBATIM)
add_custom_target(check_words ALL
    COMMAND ${WORDS_TEST} ${CMAKE_SOURCE_DIR}/src/settings_page.cpp ${CMAKE_SOURCE_DIR}/src/picture_page.h
    DEPENDS ${WORDS_TEST}
    VERBATIM)

# Every make: the Peel Background's second page is never left empty.
set(SET_PAGE_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_set_page)
add_custom_command(OUTPUT ${SET_PAGE_TEST}
    COMMAND ${HOST_CXX} -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/tests/picture_page/test_set_page.cpp -o ${SET_PAGE_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/set_page.h ${CMAKE_SOURCE_DIR}/tests/picture_page/test_set_page.cpp
    VERBATIM)
add_custom_target(check_set_page ALL COMMAND ${SET_PAGE_TEST} DEPENDS ${SET_PAGE_TEST} VERBATIM)

# Every make: its first page's row, against a list that lets go of empty rows as
# Sony's does (check_row.py holds Sony's code against that list).
set(PAGE_ROW_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_page_row)
add_custom_command(OUTPUT ${PAGE_ROW_TEST}
    COMMAND ${HOST_CXX} -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/tests/picture_page/test_page_row.cpp -o ${PAGE_ROW_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/page_row.h ${CMAKE_SOURCE_DIR}/tests/picture_page/test_page_row.cpp
    VERBATIM)
add_custom_target(check_page_row ALL COMMAND ${PAGE_ROW_TEST} DEPENDS ${PAGE_ROW_TEST} VERBATIM)

# Every make: what a tap, the photo list and Select do on it, as on Sony's page.
set(PEEL_PAGE_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_peel_page)
add_custom_command(OUTPUT ${PEEL_PAGE_TEST}
    COMMAND ${HOST_CXX} -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/tests/picture_page/test_peel_page.cpp -o ${PEEL_PAGE_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/peel_page.h ${CMAKE_SOURCE_DIR}/src/picture_page.h ${CMAKE_SOURCE_DIR}/src/settings.h
            ${CMAKE_SOURCE_DIR}/tests/picture_page/test_peel_page.cpp
    VERBATIM)
add_custom_target(check_peel_page ALL COMMAND ${PEEL_PAGE_TEST} DEPENDS ${PEEL_PAGE_TEST} VERBATIM)

# Every make: the file made of a picked picture (tests/own_picture).
set(OWN_PICTURE_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_own_picture)
add_custom_command(OUTPUT ${OWN_PICTURE_TEST}
    COMMAND ${HOST_CXX} -std=c++17 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/tests/own_picture/test_own_picture.cpp
            ${CMAKE_SOURCE_DIR}/src/picture_p8.cpp -o ${OWN_PICTURE_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/picture_p8.cpp ${CMAKE_SOURCE_DIR}/src/picture_p8.h
            ${CMAKE_SOURCE_DIR}/src/own_picture.h ${CMAKE_SOURCE_DIR}/tests/own_picture/test_own_picture.cpp
    VERBATIM)
add_custom_target(check_own_picture ALL COMMAND ${OWN_PICTURE_TEST} DEPENDS ${OWN_PICTURE_TEST} VERBATIM)

# Every make: a big PNG, read a row at a time.
set(BIG_PNG_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_big_png)
add_custom_command(OUTPUT ${BIG_PNG_TEST}
    COMMAND ${HOST_CXX} -std=c++17 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/src -I${CMAKE_SOURCE_DIR}/third_party/uzlib
            ${CMAKE_SOURCE_DIR}/tests/own_picture/test_big_png.cpp ${CMAKE_SOURCE_DIR}/src/big_png.cpp
            -x c -std=gnu11 -w ${CMAKE_SOURCE_DIR}/third_party/uzlib/tinflate.c ${CMAKE_SOURCE_DIR}/third_party/uzlib/adler32.c
            ${CMAKE_SOURCE_DIR}/third_party/uzlib/crc32.c -o ${BIG_PNG_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/big_png.cpp ${CMAKE_SOURCE_DIR}/src/big_png.h ${CMAKE_SOURCE_DIR}/src/picture_p8.h ${CMAKE_SOURCE_DIR}/tests/own_picture/test_big_png.cpp
    VERBATIM)
add_custom_target(check_big_png ALL COMMAND ${BIG_PNG_TEST} DEPENDS ${BIG_PNG_TEST} VERBATIM)

# Every make: the first start screen after a restart comes up with the picture.
set(START_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_start)
add_custom_command(OUTPUT ${START_TEST}
    COMMAND ${HOST_CXX} -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/tests/wallpaper/fake -I${CMAKE_SOURCE_DIR}/tests/migrate/fake -I${CMAKE_SOURCE_DIR}/src
            ${CMAKE_SOURCE_DIR}/tests/wallpaper/test_start.cpp -o ${START_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/wallpaper.cpp ${CMAKE_SOURCE_DIR}/src/peel_fit.h ${CMAKE_SOURCE_DIR}/src/wallpaper.h ${CMAKE_SOURCE_DIR}/src/settings.h
            ${CMAKE_SOURCE_DIR}/src/own_picture.h ${CMAKE_SOURCE_DIR}/src/picture_p8.h ${CMAKE_SOURCE_DIR}/src/home_picture_file.h
            ${CMAKE_SOURCE_DIR}/src/settings_rows.h ${CMAKE_SOURCE_DIR}/tests/wallpaper/test_start.cpp ${CMAKE_SOURCE_DIR}/tests/wallpaper/fake/paf.h
            ${CMAKE_SOURCE_DIR}/tests/migrate/fake/vita.h
    VERBATIM)
add_custom_target(check_start ALL COMMAND ${CMAKE_COMMAND} -E env ASAN_OPTIONS=detect_leaks=0 ${START_TEST} DEPENDS ${START_TEST} VERBATIM)

# Every make: songs downloaded in YouTube Music homebrew into the Music app
# (src/m4a.cpp, src/music_import.cpp): the M4A file made of one, read back,
# damaged songs and lists, and the power going at every file step.
set(MUSIC_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_music_import)
add_custom_command(OUTPUT ${MUSIC_TEST}
    COMMAND ${HOST_CXX} -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/tests/migrate/fake -I${CMAKE_SOURCE_DIR}/src
            ${CMAKE_SOURCE_DIR}/tests/music_import/test_music_import.cpp ${CMAKE_SOURCE_DIR}/src/m4a.cpp -o ${MUSIC_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/m4a.cpp ${CMAKE_SOURCE_DIR}/src/m4a.h ${CMAKE_SOURCE_DIR}/src/music_import.cpp
            ${CMAKE_SOURCE_DIR}/src/music_import.h ${CMAKE_SOURCE_DIR}/src/song_notice.h ${CMAKE_SOURCE_DIR}/src/migrate.h
            ${CMAKE_SOURCE_DIR}/tests/music_import/test_music_import.cpp ${CMAKE_SOURCE_DIR}/tests/migrate/fake/vita.h
    VERBATIM)
add_custom_target(check_music_import ALL
    COMMAND ${MUSIC_TEST} ${CMAKE_SOURCE_DIR}/tests/music_import/files
    DEPENDS ${MUSIC_TEST}
    VERBATIM)

# Every make: which slot each panel is in, for every clock, what shows and the Primary Panel setting.
set(SLOTS_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_slots)
add_custom_command(OUTPUT ${SLOTS_TEST}
    COMMAND ${HOST_CXX} -std=c++11 -O1 -Wall -Wextra -Werror
            -I${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/tests/slots/test_slots.cpp -o ${SLOTS_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/panel_slots.h ${CMAKE_SOURCE_DIR}/src/finger.h ${CMAKE_SOURCE_DIR}/src/fill_parts.h ${CMAKE_SOURCE_DIR}/tests/slots/test_slots.cpp
    VERBATIM)
add_custom_target(check_slots ALL COMMAND ${SLOTS_TEST} DEPENDS ${SLOTS_TEST} VERBATIM)

# Every make: shuffle and repeat on the music panel, against a stand-in for the music service.
set(MODES_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_modes)
add_custom_command(OUTPUT ${MODES_TEST}
    COMMAND ${HOST_CXX} -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/tests/modes/test_modes.cpp -o ${MODES_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/src/music_modes.h ${CMAKE_SOURCE_DIR}/tests/modes/test_modes.cpp
    VERBATIM)
add_custom_target(check_modes ALL COMMAND ${MODES_TEST} DEPENDS ${MODES_TEST} VERBATIM)

# Every make: the home screen's picture into the wallpaper's file
# (src/home_picture_read.cpp) reads the user's own theme, pictures and app.db,
# so it is built for this computer and run on each kind, checked, and on
# damaged copies of them (tests/home_picture). Sony's waves (src/home_wave.cpp)
# are all drawn, and checked against what Sony's own shaders make of the same
# numbers (files/waves.bin). make fails if one is wrong.
set(HOME_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_home_picture)
set(UZLIB ${CMAKE_SOURCE_DIR}/third_party/uzlib)
add_custom_command(OUTPUT ${HOME_TEST}
    COMMAND ${HOST_CXX} -std=c++17 -pthread -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/src -I${UZLIB}
            ${CMAKE_SOURCE_DIR}/tests/home_picture/test_home_picture.cpp ${CMAKE_SOURCE_DIR}/src/home_picture_read.cpp
            ${CMAKE_SOURCE_DIR}/src/home_wave.cpp ${CMAKE_SOURCE_DIR}/src/picture_p8.cpp
            -x c -w ${UZLIB}/tinflate.c ${UZLIB}/adler32.c ${UZLIB}/crc32.c
            -o ${HOME_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/tests/home_picture/test_home_picture.cpp ${CMAKE_SOURCE_DIR}/src/home_picture_read.cpp
            ${CMAKE_SOURCE_DIR}/src/home_picture_read.h ${CMAKE_SOURCE_DIR}/src/home_wave.cpp
            ${CMAKE_SOURCE_DIR}/src/home_wave.h ${CMAKE_SOURCE_DIR}/src/home_wave_numbers.h ${CMAKE_SOURCE_DIR}/src/picture_p8.cpp ${CMAKE_SOURCE_DIR}/src/picture_p8.h ${UZLIB}/tinflate.c ${UZLIB}/uzlib.h
    VERBATIM)
# And that file put in place by SceShell and by Settings at once
# (src/home_picture_file.cpp), changing over at every step.
set(HOME_FILE_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_home_file)
add_custom_command(OUTPUT ${HOME_FILE_TEST}
    COMMAND ${HOST_CXX} -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -pthread
            -I${CMAKE_SOURCE_DIR}/tests/migrate/fake -I${CMAKE_SOURCE_DIR}/src -I${UZLIB}
            ${CMAKE_SOURCE_DIR}/tests/home_picture/test_home_file.cpp ${CMAKE_SOURCE_DIR}/src/home_picture_read.cpp
            ${CMAKE_SOURCE_DIR}/src/home_wave.cpp ${CMAKE_SOURCE_DIR}/src/picture_p8.cpp
            -x c -w ${UZLIB}/tinflate.c ${UZLIB}/adler32.c ${UZLIB}/crc32.c
            -o ${HOME_FILE_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/tests/home_picture/test_home_file.cpp ${CMAKE_SOURCE_DIR}/tests/migrate/fake/vita.h
            ${CMAKE_SOURCE_DIR}/src/home_picture_file.cpp ${CMAKE_SOURCE_DIR}/src/home_picture_file.h
            ${CMAKE_SOURCE_DIR}/src/home_picture_read.cpp ${CMAKE_SOURCE_DIR}/src/home_picture_read.h
            ${CMAKE_SOURCE_DIR}/src/home_wave.cpp ${CMAKE_SOURCE_DIR}/src/home_wave.h
            ${CMAKE_SOURCE_DIR}/src/home_wave_numbers.h ${CMAKE_SOURCE_DIR}/src/picture_p8.cpp ${CMAKE_SOURCE_DIR}/src/picture_p8.h ${UZLIB}/tinflate.c ${UZLIB}/uzlib.h
    VERBATIM)
# Image's small picture on the Peel Background page, as Sony's page has a photo's.
set(PHOTO_THUMB_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_photo_thumb)
add_custom_command(OUTPUT ${PHOTO_THUMB_TEST}
    COMMAND ${HOST_CXX} -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all
            -I${CMAKE_SOURCE_DIR}/src -I${UZLIB}
            ${CMAKE_SOURCE_DIR}/tests/home_picture/test_photo_thumb.cpp ${CMAKE_SOURCE_DIR}/src/home_picture_read.cpp
            ${CMAKE_SOURCE_DIR}/src/home_wave.cpp ${CMAKE_SOURCE_DIR}/src/picture_p8.cpp
            -x c -w ${UZLIB}/tinflate.c ${UZLIB}/adler32.c ${UZLIB}/crc32.c
            -o ${PHOTO_THUMB_TEST}
    DEPENDS ${CMAKE_SOURCE_DIR}/tests/home_picture/test_photo_thumb.cpp ${CMAKE_SOURCE_DIR}/src/home_picture_read.cpp
            ${CMAKE_SOURCE_DIR}/src/home_picture_read.h ${CMAKE_SOURCE_DIR}/src/home_wave.cpp ${CMAKE_SOURCE_DIR}/src/home_wave.h
            ${CMAKE_SOURCE_DIR}/src/picture_p8.cpp ${CMAKE_SOURCE_DIR}/src/picture_p8.h ${CMAKE_SOURCE_DIR}/src/own_picture.h
            ${UZLIB}/tinflate.c ${UZLIB}/uzlib.h
    VERBATIM)
add_custom_target(check_home_picture ALL
    COMMAND ${HOME_TEST} ${CMAKE_SOURCE_DIR}/tests/home_picture/files
    COMMAND ${HOME_FILE_TEST} ${CMAKE_SOURCE_DIR}/tests/home_picture/files
    COMMAND ${PHOTO_THUMB_TEST}
    DEPENDS ${HOME_TEST} ${HOME_FILE_TEST} ${PHOTO_THUMB_TEST}
    VERBATIM)

# Every make: everything the plugin reaches in Sony's code (SceShell's start
# screen, the plugin's own imports, functions looked up by NID, hooked imports,
# Sony's resource IDs) must be there on every firmware from 3.60 to 3.74, read
# from each firmware's own files by the shared firmware check (one copy, in
# ~/Downloads/vita-firmware/tools, that every project uses), and every miss it
# once let through (tests/firmware) must still be caught. make fails if not.
# Without the firmware files: -DFIRMWARE_CHECK=OFF.
option(FIRMWARE_CHECK "Check against every firmware's own files" ON)
set(FIRMWARE_TOOLS "$ENV{HOME}/Downloads/vita-firmware/tools" CACHE PATH "The shared firmware check's folder")
if(FIRMWARE_CHECK)
    # The passcode's keypad, told from every other in each firmware's ime_plugin (tests/keys).
    set(KEYS_TEST ${CMAKE_CURRENT_BINARY_DIR}/test_keys)
    add_custom_command(OUTPUT ${KEYS_TEST}
        COMMAND ${HOST_CXX} -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined
                -fno-sanitize-recover=all -I${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/tests/keys/test_keys.cpp
                -o ${KEYS_TEST}
        DEPENDS ${CMAKE_SOURCE_DIR}/src/passcode_keys.h ${CMAKE_SOURCE_DIR}/src/theme_colours.h
                ${CMAKE_SOURCE_DIR}/src/glow_shapes.h ${CMAKE_SOURCE_DIR}/tests/keys/test_keys.cpp
        VERBATIM)
    add_custom_target(check_keys ALL COMMAND ${KEYS_TEST} ${FIRMWARE_TOOLS}/.. DEPENDS ${KEYS_TEST} VERBATIM)
    if(NOT EXISTS "${FIRMWARE_TOOLS}/check_firmwares.py")
        message(FATAL_ERROR "No firmware check in ${FIRMWARE_TOOLS}: set -DFIRMWARE_TOOLS=<folder>, or -DFIRMWARE_CHECK=OFF to build without it")
    endif()
    # What Sony's template draws over what on the Peel Background page.
    add_custom_target(check_order ALL
        COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/picture_page/check_order.py ${CMAKE_SOURCE_DIR}/src/picture_page.h
                ${FIRMWARE_TOOLS}/..
        VERBATIM)
    # What Sony's list does with an empty row, as test_page_row.cpp has it.
    add_custom_target(check_row ALL
        COMMAND python3 -B ${CMAKE_SOURCE_DIR}/tests/picture_page/check_row.py ${FIRMWARE_TOOLS} ${FIRMWARE_TOOLS}/..
        VERBATIM)
    # Our round goes on SceShell's loop only where Sony puts its own there.
    add_custom_target(check_first_round ALL
        COMMAND python3 -B ${CMAKE_SOURCE_DIR}/tests/wallpaper/check_first_round.py ${CMAKE_SOURCE_DIR}/src/main.cpp
                ${FIRMWARE_TOOLS} ${FIRMWARE_TOOLS}/..
        VERBATIM)
    add_custom_target(check_firmwares ALL
        COMMAND python3 ${FIRMWARE_TOOLS}/check_firmwares.py --project ${CMAKE_SOURCE_DIR}
                --elf ${CMAKE_CURRENT_BINARY_DIR}/StartScreenPlus.velf --battery
        VERBATIM)
    add_dependencies(check_firmwares StartScreenPlus-velf)
    # The project's own files: nothing left over, and no mistake made before (the shared check).
    add_custom_target(check_project ALL
        COMMAND python3 -B ${FIRMWARE_TOOLS}/check_project.py --project ${CMAKE_SOURCE_DIR}
        VERBATIM)
endif()

# make release: the plugin into release/, the copy the updater downloads
# (commit it, then tag the release).
add_custom_target(release
    COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target all
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_SOURCE_DIR}/release
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_BINARY_DIR}/StartScreenPlus.suprx ${CMAKE_SOURCE_DIR}/release/
    COMMAND ${CMAKE_COMMAND} -E echo "release/StartScreenPlus.suprx is ${PROJECT_VERSION}. Commit it and tag v${PROJECT_VERSION}.")

# make send: the plugin to the Vita's ur0:tai over VitaShell's FTP (press
# SELECT in VitaShell first); make log: its log and new screenshots into build/.
# Set once with: cmake -DVITA_IP=<the IP VitaShell shows> ..
set(VITA_IP "" CACHE STRING "The PS Vita's IP, as VitaShell's FTP screen shows it")
if(VITA_IP)
    # Builds the plugin first (a target's DEPENDS names files, so without this,
    # send could send the old one), then sends. Only the plugin: a test build
    # still goes when the release picture is the part the centring check fails.
    add_custom_target(send
        COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target StartScreenPlus.suprx-self
        COMMAND curl --fail -sS -T ${CMAKE_BINARY_DIR}/StartScreenPlus.suprx ftp://${VITA_IP}:1337/ur0:/tai/
        COMMAND ${CMAKE_COMMAND} -E echo "Sent ${PROJECT_VERSION}. Restart the Vita to load it.")
    add_custom_target(log
        COMMAND sh ${CMAKE_SOURCE_DIR}/tools/fetch_log.sh ${VITA_IP} ${CMAKE_BINARY_DIR})
endif()
