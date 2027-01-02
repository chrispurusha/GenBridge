/*
 * GenBridge - bridge any CoreAudio device into a DAW.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/gbClockSetup.md - "// notes §k" refers there.

#include "gbClockSetup.h"

#ifdef __APPLE__

#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CLOCK_INSTALLED    "/Library/Audio/Plug-Ins/HAL/GenBridgeClock.driver"
#define CLOCK_SETUP        "/Contents/Resources/GenBridge Clock/setup"
#define RESULT             "GBRESULT "
#define PATH_LEN           (1024)

#ifndef GB_OSASCRIPT
#define GB_OSASCRIPT       "/usr/bin/osascript"    // the test has its own
#endif

enum {
    eIdle,
    eWorking,
    eDone
};

static _Atomic int gState = eIdle;
static bool        gOk;                            // these two are the worker's until gState is eDone
static char        gText[512];
static bool        gInstall;

// The setup script inside the bundle this code is in
static bool setup_path(char * out, size_t len) {
    Dl_info info;

    if ((dladdr((void *)gb_clock_setup, &info) == 0) || (info.dli_fname == NULL)) {
        return false;
    }
    const char * inside = strstr(info.dli_fname, "/Contents/MacOS/");
    int          n      = (inside == NULL) ? -1 : snprintf(out, len, "%.*s%s", (int)(inside - info.dli_fname), info.dli_fname, CLOCK_SETUP);

    return (n > 0) && ((size_t)n < len) && (access(out, R_OK) == 0);
}

// In single quotes for the shell
static bool quoted(const char * text, char * out, size_t len) {
    size_t at = 0;

    for (const char * p = text; *p != '\0'; p++) {
        const char * add = (*p == '\'') ? "'\\''" : (char[2]){
            *p, '\0'
        };
        size_t       n   = strlen(add);

        if (at + n + 1 > len) {
            return false;
        }
        memcpy(out + at, add, n);
        at += n;
    }

    out[at] = '\0';
    return true;
}

// notes §2: the last line it said, and what it ended with
static void read_answer(char * said) {
    char * result = strstr(said, RESULT);
    char * last   = NULL;

    gOk = (result != NULL) && (atoi(result + strlen(RESULT)) == 0);

    if (result == NULL) {
        bool cancelled = strstr(said, "-128") != NULL;

        snprintf(gText, sizeof(gText), "%s", cancelled ? "Nothing was changed." : "macOS did not let GenBridge do it from here. The guide in the Help menu has the other way.");
        return;
    }
    *result = '\0';

    for (char * line = strtok(said, "\r\n"); line != NULL; line = strtok(NULL, "\r\n")) {
        last = (line[strspn(line, " ")] != '\0') ? line : last;
    }

    snprintf(gText, sizeof(gText), "%s", (last != NULL) ? last : "It stopped without saying why.");
}

static void * work(void * unused) {
    static char said[16384];
    char        path[PATH_LEN], safe[PATH_LEN * 2], command[PATH_LEN * 3];
    size_t      got = 0;

    (void)unused;
    said[0] = '\0';

    if (setup_path(path, sizeof(path)) && quoted(path, safe, sizeof(safe))) {
        snprintf(command, sizeof(command), "%s -e 'on run argv' -e 'do shell script \"/bin/zsh \" & quoted form of item 1 of argv & \" %s 2>&1; r=$?; echo; echo " RESULT
                 "$r\" with prompt \"GenBridge wants to %s GenBridge Clock. All sound stops for a few seconds.\" with administrator privileges' -e 'end run' '%s' 2>&1",
                 GB_OSASCRIPT, gInstall ? "install" : "remove", gInstall ? "install" : "remove", safe);
        FILE * f = popen(command, "r");

        if (f != NULL) {
            got       = fread(said, 1, sizeof(said) - 1, f);
            said[got] = '\0';
            pclose(f);
        }
    }
    read_answer(said);
    atomic_store(&gState, eDone);
    return NULL;
}

bool gb_clock_can_install(void) {
    char path[PATH_LEN];

    return setup_path(path, sizeof(path));
}

bool gb_clock_installed(void) {
    struct stat st;

    return stat(CLOCK_INSTALLED, &st) == 0;
}

bool gb_clock_setup(bool install) {
    int       idle = eIdle;
    Dl_info   info;
    pthread_t thread;

    if (!atomic_compare_exchange_strong(&gState, &idle, eWorking)) {
        return false;
    }
    gInstall = install;

    if (dladdr((void *)gb_clock_setup, &info) != 0) {
        dlopen(info.dli_fname, RTLD_NOW);          // notes §3: kept loaded for the worker
    }

    if (pthread_create(&thread, NULL, work, NULL) != 0) {
        atomic_store(&gState, eIdle);
        return false;
    }
    pthread_detach(thread);
    return true;
}

bool gb_clock_busy(void) {
    return atomic_load(&gState) == eWorking;
}

bool gb_clock_answer(bool * ok, char * text, size_t len) {
    if (atomic_load(&gState) != eDone) {
        return false;
    }
    *ok = gOk;
    snprintf(text, len, "%s", gText);
    atomic_store(&gState, eIdle);
    return true;
}

#else

bool gb_clock_can_install(void) {
    return false;
}

bool gb_clock_installed(void) {
    return false;
}

bool gb_clock_setup(bool install) {
    (void)install;
    return false;
}

bool gb_clock_busy(void) {
    return false;
}

bool gb_clock_answer(bool * ok, char * text, size_t len) {
    (void)ok;
    (void)text;
    (void)len;
    return false;
}

#endif
