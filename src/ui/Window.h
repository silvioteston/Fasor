// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

struct GLFWwindow;

namespace fasor::ui {

// Janela do sistema com contexto OpenGL e Dear ImGui prontos.
class Window {
public:
    // Lança std::runtime_error se não houver OpenGL 3.0 ou ambiente gráfico.
    Window(const char* title, int width, int height);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    bool shouldClose() const;
    void close();
    void keepOpen(); // recusa um pedido de fechar e mostra a janela, para o usuário responder

    // Espera um evento ou seconds e inicia um quadro. Retorna false se a janela está
    // minimizada: nesse caso não há quadro a desenhar nem endFrame() a chamar.
    bool beginFrame(double seconds);
    void endFrame(); // render() seguido de present()
    void render();
    void present();
    void hide();
    void requestAttention(); // destaca o programa na barra de tarefas

    GLFWwindow* handle() const { return m_window; }

private:
    void shutdown();
    GLFWwindow* m_window = nullptr;
};

} // namespace fasor::ui
