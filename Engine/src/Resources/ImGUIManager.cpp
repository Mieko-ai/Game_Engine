#include "ImGUIManager.h"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"

void ImGUIManager::Init(GLFWwindow* window) {
    // ImGui Context erstellen
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); (void)io;
    
    // Optional: Konfigurationsflags setzen
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;  // Tastaturnavigation
     io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;   // Gamepad-Unterstützung
    // io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;      // Docking (nur in docking Branch)
    
    // ImGui Style festlegen
    ImGui::StyleColorsDark();
    // ImGui::StyleColorsLight();
    // ImGui::StyleColorsClassic();
    
    // Backends initialisieren
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330");  // GLSL Version passend zu deinem Projekt
    // Setup Platform/Renderer backends

}

void ImGUIManager::NewFrame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void ImGUIManager::Render() {
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void ImGUIManager::Shutdown() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}