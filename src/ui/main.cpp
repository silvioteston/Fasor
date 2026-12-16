// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "app/Paths.h"
#include "ui/App.h"
#include "ui/Window.h"

#include <cstdio>
#include <exception>

#ifdef _WIN32
    #include <windows.h>
#endif

namespace {

void showError(const char* message) {
#ifdef _WIN32
    wchar_t wide[2048];
    MultiByteToWideChar(CP_UTF8, 0, message, -1, wide, 2048);
    MessageBoxW(nullptr, wide, L"Fasor", MB_OK | MB_ICONERROR);
#else
    std::fprintf(stderr, "Fasor: %s\n", message);
#endif
}

} // namespace

int main() {
    try {
        fasor::ui::Window window("Fasor", 1180, 760);
        fasor::ui::App app(fasor::executableDir());
        while (!app.wantsExit()) {
            if (window.shouldClose()) {
                window.keepOpen();
                app.requestExit();
                continue;
            }
            if (!window.beginFrame(0.05)) {
                app.background();
                if (app.takeAttention()) window.requestAttention();
                continue;
            }
            app.frame();
            window.endFrame();
            if (app.takeAttention()) window.requestAttention();
        }
        // As leituras em curso podem levar até o timeout para terminar.
        window.hide();
        return 0;
    } catch (const std::exception& e) {
        showError(e.what());
        return 1;
    }
}
