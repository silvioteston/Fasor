// Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
// SPDX-License-Identifier: GPL-3.0-only

#include "ui/Window.h"

#include "ui/Theme.h"

#include "Icone64.h"

#include <GLFW/glfw3.h>
#include <implot.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <stdexcept>
#include <string>

namespace fasor::ui {

namespace {

std::string glfwReason() {
    const char* text = nullptr;
    glfwGetError(&text);
    return text ? std::string(" (") + text + ")" : std::string();
}

} // namespace

Window::Window(const char* title, int width, int height) {
    if (!glfwInit()) throw std::runtime_error("Não foi possível iniciar a interface gráfica" + glfwReason());
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);

    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    const float scale = monitor ? ImGui_ImplGlfw_GetContentScaleForMonitor(monitor) : 1.0f;
    width = static_cast<int>(static_cast<float>(width) * scale);
    height = static_cast<int>(static_cast<float>(height) * scale);
    if (monitor) {
        int x, y, w, h;
        glfwGetMonitorWorkarea(monitor, &x, &y, &w, &h);
        if (w > 0 && h > 0) {
            width = std::min(width, w);
            height = std::min(height, h);
        }
    }
    m_window = glfwCreateWindow(width, height, title, nullptr, nullptr);
    if (!m_window) {
        const auto reason = glfwReason();
        glfwTerminate();
        throw std::runtime_error("Este computador não oferece OpenGL 3.0, necessário para o Fasor" + reason);
    }
    glfwSetWindowSizeLimits(m_window, static_cast<int>(900 * scale), static_cast<int>(560 * scale),
                            GLFW_DONT_CARE, GLFW_DONT_CARE);
#ifdef __linux__
    if (glfwGetPlatform() == GLFW_PLATFORM_X11) { // o Wayland não permite ícone pela aplicação
        const GLFWimage icon{64, 64, const_cast<unsigned char*>(kIcone64)};
        glfwSetWindowIcon(m_window, 1, &icon);
    }
#endif
    glfwMakeContextCurrent(m_window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr; // a configuração do usuário fica só no fasor.db
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    applyTheme(scale);
    if (!ImGui_ImplGlfw_InitForOpenGL(m_window, true) || !ImGui_ImplOpenGL3_Init("#version 130")) {
        shutdown();
        throw std::runtime_error("Não foi possível iniciar o OpenGL");
    }
}

Window::~Window() { shutdown(); }

void Window::shutdown() {
    if (ImGui::GetIO().BackendRendererUserData) ImGui_ImplOpenGL3_Shutdown();
    if (ImGui::GetIO().BackendPlatformUserData) ImGui_ImplGlfw_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    glfwDestroyWindow(m_window);
    glfwTerminate();
}

bool Window::shouldClose() const { return glfwWindowShouldClose(m_window); }
void Window::close() { glfwSetWindowShouldClose(m_window, GLFW_TRUE); }
void Window::keepOpen() {
    glfwSetWindowShouldClose(m_window, GLFW_FALSE);
    if (glfwGetWindowAttrib(m_window, GLFW_ICONIFIED)) glfwRestoreWindow(m_window);
}
void Window::requestAttention() { glfwRequestWindowAttention(m_window); }
void Window::hide() { glfwHideWindow(m_window); }

bool Window::beginFrame(double seconds) {
    const bool minimized = glfwGetWindowAttrib(m_window, GLFW_ICONIFIED);
    glfwWaitEventsTimeout(minimized ? 0.5 : seconds);
    if (glfwGetWindowAttrib(m_window, GLFW_ICONIFIED)) return false;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    return true;
}

void Window::endFrame() {
    render();
    present();
}

void Window::render() {
    ImGui::Render();
    int w, h;
    glfwGetFramebufferSize(m_window, &w, &h);
    glViewport(0, 0, w, h);
    const auto& background = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    glClearColor(background.x, background.y, background.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void Window::present() { glfwSwapBuffers(m_window); }

} // namespace fasor::ui
