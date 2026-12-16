// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

// Abre o Fasor sobre uma pasta de dados e obedece a comandos da entrada padrão, um por linha.
// Serve para testar a interface e gerar capturas de tela sem usar o mouse.
//   fasor-roteiro PASTA [LARGURA ALTURA]
//     clique X Y | digite TEXTO | tecla Tab|Enter|Escape|Backspace|Delete|Home|End|CtrlA
//     rolar LINHAS | espere SEGUNDOS | captura ARQUIVO.ppm | fechar | sair

#include "ui/App.h"
#include "ui/Window.h"

#include <GLFW/glfw3.h>
#include <imgui.h>

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 2 && argc != 4) return 1;
#ifdef __linux__
    glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11); // o Wayland não permite mover o ponteiro
#endif
    fasor::ui::Window window("Fasor (roteiro)", argc == 4 ? std::atoi(argv[2]) : 1180, argc == 4 ? std::atoi(argv[3]) : 760);
    fasor::ui::App app(argv[1]);
    auto& io = ImGui::GetIO();

    const auto frames = [&](int count) {
        for (int i = 0; i < count; ++i) {
            if (!window.beginFrame(0.001)) continue;
            app.frame();
            window.endFrame();
        }
    };
    const auto press = [&](ImGuiKey key) {
        io.AddKeyEvent(key, true);
        frames(2);
        io.AddKeyEvent(key, false);
        frames(2);
    };
    const std::map<std::string, ImGuiKey> keys{
        {"Tab", ImGuiKey_Tab}, {"Enter", ImGuiKey_Enter}, {"Escape", ImGuiKey_Escape}, {"Backspace", ImGuiKey_Backspace},
        {"Delete", ImGuiKey_Delete}, {"Home", ImGuiKey_Home}, {"End", ImGuiKey_End}};

    frames(5);
    std::string line;
    while (!window.shouldClose() && !app.wantsExit() && std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string command;
        in >> command >> std::ws;
        std::string rest;
        if (command == "clique") {
            float x = 0, y = 0;
            in >> x >> y;
            glfwSetCursorPos(window.handle(), x, y); // o backend relê o ponteiro real a cada quadro
            io.AddMousePosEvent(x, y);
            frames(2);
            io.AddMouseButtonEvent(0, true);
            frames(2);
            io.AddMouseButtonEvent(0, false);
        } else if (command == "digite") {
            std::getline(in, rest);
            io.AddInputCharactersUTF8(rest.c_str());
        } else if (command == "tecla") {
            in >> rest;
            if (rest == "CtrlA") {
                io.AddKeyEvent(ImGuiMod_Ctrl, true);
                press(ImGuiKey_A);
                io.AddKeyEvent(ImGuiMod_Ctrl, false);
            } else if (const auto it = keys.find(rest); it != keys.end()) {
                press(it->second);
            }
        } else if (command == "rolar") {
            float lines = 0;
            in >> lines;
            io.AddMouseWheelEvent(0, lines);
            frames(20);
        } else if (command == "espere") {
            double seconds = 0;
            in >> seconds;
            const double end = glfwGetTime() + seconds;
            while (glfwGetTime() < end) frames(1);
        } else if (command == "captura") {
            in >> rest;
            frames(5);
            while (!window.beginFrame(0.001)) {}
            app.frame();
            window.render(); // lê antes de exibir: depois da troca o conteúdo do buffer é indefinido
            int w, h;
            glfwGetFramebufferSize(window.handle(), &w, &h);
            std::vector<unsigned char> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 3);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
            window.present();
            std::ofstream out(rest, std::ios::binary);
            out << "P6\n" << w << ' ' << h << "\n255\n";
            for (int y = h - 1; y >= 0; --y)
                out.write(reinterpret_cast<const char*>(&pixels[static_cast<size_t>(y) * static_cast<size_t>(w) * 3]), w * 3);
        } else if (command == "fechar") { // como o X da janela
            app.requestExit();
            frames(3);
        } else if (command == "sair") {
            break;
        } else if (!command.empty()) {
            std::cerr << "Comando desconhecido: " << command << '\n';
            return 1;
        }
        frames(3);
    }
    return 0;
}
