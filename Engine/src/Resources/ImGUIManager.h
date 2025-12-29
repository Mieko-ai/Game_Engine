//
// Created by Konstantin on 22.12.2025.
//

#ifndef GAME_ENVIROMENT_IMGUIMANAGER_H
#define GAME_ENVIROMENT_IMGUIMANAGER_H
#include "GLFW/glfw3.h"


class ImGUIManager {
public:
    static void Init(GLFWwindow* window);
    static void NewFrame();
    static void Render();
    static void Shutdown();

};


#endif //GAME_ENVIROMENT_IMGUIMANAGER_H