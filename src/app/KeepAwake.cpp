// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "app/KeepAwake.h"

#ifdef _WIN32
    #include <windows.h>
#else
    #include <fcntl.h>
    #include <signal.h>
    #include <spawn.h>
    #include <string>
    #include <sys/wait.h>
    #include <unistd.h>

extern char** environ;
#endif

namespace fasor {

void KeepAwake::set(bool on) {
    if (on == m_on) return;
    m_on = on;
#ifdef _WIN32
    SetThreadExecutionState(on ? ES_CONTINUOUS | ES_SYSTEM_REQUIRED : ES_CONTINUOUS);
#else
    if (on) {
        // O bloqueio vale enquanto o processo filho viver, e ele acaba junto com o Fasor.
        std::string arguments[] = {"systemd-inhibit", "--what=sleep:idle", "--who=Fasor", "--why=Datalog em andamento",
                                   "tail", "--pid=" + std::to_string(getpid()), "-f", "/dev/null"};
        char* argv[std::size(arguments) + 1] = {};
        for (size_t i = 0; i < std::size(arguments); ++i) argv[i] = arguments[i].data();
        posix_spawn_file_actions_t files;
        posix_spawn_file_actions_init(&files);
        for (const int fd : {0, 1, 2}) posix_spawn_file_actions_addopen(&files, fd, "/dev/null", O_RDWR, 0);
        pid_t child = 0;
        m_child = posix_spawnp(&child, "systemd-inhibit", &files, nullptr, argv, environ) == 0 ? child : 0;
        posix_spawn_file_actions_destroy(&files);
    } else if (m_child > 0) {
        kill(m_child, SIGTERM);
        waitpid(m_child, nullptr, 0);
        m_child = 0;
    }
#endif
}

} // namespace fasor
