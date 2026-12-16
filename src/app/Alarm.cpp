// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "app/Alarm.h"

#ifdef _WIN32
    #include <windows.h>
#else
    #include <spawn.h>
    #include <sys/wait.h>
extern char** environ;
#endif

namespace fasor {

void playAlarm() {
#ifdef _WIN32
    MessageBeep(MB_ICONWARNING);
#else
    // O sh sai na hora e deixa o som tocando: não sobra processo para esperar.
    char shell[] = "sh", option[] = "-c", command[] = "canberra-gtk-play -i dialog-warning >/dev/null 2>&1 &";
    char* argv[] = {shell, option, command, nullptr};
    pid_t child = 0;
    if (posix_spawnp(&child, "sh", nullptr, nullptr, argv, environ) == 0) waitpid(child, nullptr, 0);
#endif
}

} // namespace fasor
