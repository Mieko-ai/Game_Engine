#include <cmath>
#include <cstdio>
#include <iostream>
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include "../include/core/Shader.h"
#include "../lib/stb/stb_image.h"
#include "Square.h"

#include <chrono>
#include <thread>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

using namespace glm;

void framebuffer_size_callback(GLFWwindow *window, int width, int height);
void processInput(GLFWwindow *window);

const unsigned int WIDTH = 800;
const unsigned int HEIGHT = 800;

unsigned int cubeVAO, cubeVBO, cubeEBO, cubeTexture ;
unsigned int smileTexture;
unsigned int triVAO, triVBO, triEBO;


float vertices[] = {
    -0.5f, -0.5f, -0.5f,  0.0f, 0.0f,
     0.5f, -0.5f, -0.5f,  1.0f, 0.0f,
     0.5f,  0.5f, -0.5f,  1.0f, 1.0f,
     0.5f,  0.5f, -0.5f,  1.0f, 1.0f,
    -0.5f,  0.5f, -0.5f,  0.0f, 1.0f,
    -0.5f, -0.5f, -0.5f,  0.0f, 0.0f,

    -0.5f, -0.5f,  0.5f,  0.0f, 0.0f,
     0.5f, -0.5f,  0.5f,  1.0f, 0.0f,
     0.5f,  0.5f,  0.5f,  1.0f, 1.0f,
     0.5f,  0.5f,  0.5f,  1.0f, 1.0f,
    -0.5f,  0.5f,  0.5f,  0.0f, 1.0f,
    -0.5f, -0.5f,  0.5f,  0.0f, 0.0f,

    -0.5f,  0.5f,  0.5f,  1.0f, 0.0f,
    -0.5f,  0.5f, -0.5f,  1.0f, 1.0f,
    -0.5f, -0.5f, -0.5f,  0.0f, 1.0f,
    -0.5f, -0.5f, -0.5f,  0.0f, 1.0f,
    -0.5f, -0.5f,  0.5f,  0.0f, 0.0f,
    -0.5f,  0.5f,  0.5f,  1.0f, 0.0f,

     0.5f,  0.5f,  0.5f,  1.0f, 0.0f,
     0.5f,  0.5f, -0.5f,  1.0f, 1.0f,
     0.5f, -0.5f, -0.5f,  0.0f, 1.0f,
     0.5f, -0.5f, -0.5f,  0.0f, 1.0f,
     0.5f, -0.5f,  0.5f,  0.0f, 0.0f,
     0.5f,  0.5f,  0.5f,  1.0f, 0.0f,

    -0.5f, -0.5f, -0.5f,  0.0f, 1.0f,
     0.5f, -0.5f, -0.5f,  1.0f, 1.0f,
     0.5f, -0.5f,  0.5f,  1.0f, 0.0f,
     0.5f, -0.5f,  0.5f,  1.0f, 0.0f,
    -0.5f, -0.5f,  0.5f,  0.0f, 0.0f,
    -0.5f, -0.5f, -0.5f,  0.0f, 1.0f,

    -0.5f,  0.5f, -0.5f,  0.0f, 1.0f,
     0.5f,  0.5f, -0.5f,  1.0f, 1.0f,
     0.5f,  0.5f,  0.5f,  1.0f, 0.0f,
     0.5f,  0.5f,  0.5f,  1.0f, 0.0f,
    -0.5f,  0.5f,  0.5f,  0.0f, 0.0f,
    -0.5f,  0.5f, -0.5f,  0.0f, 1.0f
};



// Vertexdaten: Positions (X,Y,Z) + Farbe (RGB)
float rectVertices[] = {
    // x,y,z,       r,g,b,       u,v,         animU, animV
    0.5f,  0.5f, 0.0f,   1,0,0,    1.0f, 1.0f,   0.125f, 1.0f,   // top right
    0.5f, -0.5f, 0.0f,   1,1,0,    1.0f, 0.0f,   0.125f, 0.0f,   // bottom right
   -0.5f, -0.5f, 0.0f,   0,0,1,    0.0f, 0.0f,   0.0f,   0.0f,   // bottom left
   -0.5f,  0.5f, 0.0f,   1,1,0,    0.0f, 1.0f,   0.0f,   1.0f    // top left
};

float cubeVertices[] = {
    // pos                 // color     // uv  // animUV  (uvs hier Platzhalter)
    -0.5f,-0.5f,-0.5f,     1,0,0,       0,0,   0,0,   // 0
     0.5f,-0.5f,-0.5f,     0,1,0,       1,0,   0,0,   // 1
     0.5f, 0.5f,-0.5f,     0,0,1,       1,1,   0,0,   // 2
    -0.5f, 0.5f,-0.5f,     1,1,0,       0,1,   0,0,   // 3
    -0.5f,-0.5f, 0.5f,     1,0,1,       0,0,   0,0,   // 4
     0.5f,-0.5f, 0.5f,     0,1,1,       1,0,   0,0,   // 5
     0.5f, 0.5f, 0.5f,     1,1,1,       1,1,   0,0,   // 6
    -0.5f, 0.5f, 0.5f,     0.5,0.5,0.5, 0,1,   0,0    // 7
};

unsigned int cubeIndices[] = {
    // Front  (z+)
    4,5,6,  6,7,4,
    // Back   (z-)
    1,0,3,  3,2,1,
    // Left   (x-)
    0,4,7,  7,3,0,
    // Right  (x+)
    5,1,2,  2,6,5,
    // Top    (y+)
    3,7,6,  6,2,3,
    // Bottom (y-)
    0,1,5,  5,4,0
};



unsigned int rectIndices[] = {0, 1, 3, 1, 2, 3};

float triVertices[] = {
    -1.0f, -1.0f, 0.0f,  1.0f, 0.0f, 1.0f, // links unten
     1.0f, -1.0f, 0.0f,  0.0f, 1.0f, 1.0f, // rechts unten
     0.0f,  1.0f, 0.0f,  1.0f, 1.0f, 1.0f  // oben
};

float texCoords[] = {
    0.0f, 0.0f,  // lower-left corner
    1.0f, 0.0f,  // lower-right corner
    0.5f, 1.0f   // top-center corner
};



unsigned int triIndices[] = {0, 1, 2};

int notMain() {



    glfwInit();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow *window = glfwCreateWindow(WIDTH, HEIGHT, "OpenGL Rechteck Rand", NULL, NULL);
    if (!window) {
        std::cout << "Failed to create GLFW window\n";
        glfwTerminate();
        return -1;
    }
    glfwMakeContextCurrent(window);
    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);

    if (!gladLoadGLLoader((GLADloadproc) glfwGetProcAddress)) {
        std::cout << "Failed to initialize GLAD\n";
        return -1;
    }

    // Shader laden
    Shader shader("../src/shaders_files/vertex_shader.glsl",
                  "../src/shaders_files/fragment_shader.glsl");

    int stride = 5;
    // Rechteck VAO/VBO/EBO
    glGenVertexArrays(1, &cubeVAO);
    glGenBuffers(1, &cubeVBO);
    glGenBuffers(1, &cubeEBO);
    glBindVertexArray(cubeVAO);
    glBindBuffer(GL_ARRAY_BUFFER, cubeVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
 //   glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, cubeEBO);
 //   glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(cubeIndices), cubeIndices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3,GL_FLOAT,GL_FALSE, stride * sizeof(float), (void *) 0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3,GL_FLOAT,GL_FALSE, stride * sizeof(float), (void *) (3 * sizeof(float)));
    glEnableVertexAttribArray(1);

    // Dreieck VAO/VBO/EBO
    glGenVertexArrays(1, &triVAO);
    glGenBuffers(1, &triVBO);
    glGenBuffers(1, &triEBO);

    glBindVertexArray(triVAO);
    glBindBuffer(GL_ARRAY_BUFFER, triVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(triVertices), triVertices, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, triEBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(triIndices), triIndices, GL_STATIC_DRAW);
    // Position
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);

    // Color
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);

    // Texture coords
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);


    shader.use();

//    Square square("../src/shaders_files/vertex_shader.glsl",
//                  "../src/shaders_files/fragment_shader.glsl");

    // Texture binden
    glBindVertexArray(cubeVAO);

    // Rect Texture
    glGenTextures(1, &cubeTexture);
    glBindTexture(GL_TEXTURE_2D, cubeTexture);
    // set the texture wrapping/filtering options (on the currently bound texture object)
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    // load and generate the texture
    int width, height, nrChannels;
    unsigned char *data = stbi_load("../recourses/img_1.png", &width, &height, &nrChannels, 0);
    if (data)
    {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, data);
        glGenerateMipmap(GL_TEXTURE_2D);
    }
    else
    {
        std::cout << "Failed to load texture" << std::endl;
    }
    stbi_image_free(data);

    glEnable(GL_DEPTH_TEST);

    // Smile Texture
    glGenTextures(1, &smileTexture);
    glBindTexture(GL_TEXTURE_2D, smileTexture);
    // set the texture wrapping/filtering options (on the currently bound texture object)
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);	// set texture wrapping to GL_REPEAT (default wrapping method)
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    // set texture filtering parameters
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    // load and generate the texture
    stbi_set_flip_vertically_on_load(true); // tell stb_image.h to flip loaded texture's on the y-axis.
    data = stbi_load("../recourses/img_2.png", &width, &height, &nrChannels, 0);
    if (data)
    {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
        glGenerateMipmap(GL_TEXTURE_2D);
    }
    else
    {
        std::cout << "Failed to load texture" << std::endl;
    }
    stbi_image_free(data);



    shader.setInt("texture1", 0);
    shader.setInt("texture2", 1);

    shader.setFloat("frame", 0);
    shader.setFloat("frameSize", 0.125f);


    const double FPS = 120.0;
    const double frameDuration = 1.0 / FPS;

    // zwei separate Timer
    double lastTimeRender = glfwGetTime();
    double lastTimeFPS = glfwGetTime();
    int nbFrames = 0;

    mat4 model = mat4(1.0f);
    mat4 view = mat4(1.0f);
    mat4 projection = mat4(1.0f);

    model = translate(model, vec3(0.0f, 0.0f, 0.0f));
    model = glm::rotate(model, glm::radians(-100.0f), glm::vec3(1.0f, 0.0f, 0.0f));      //weltenpos
    view = glm::translate(view, glm::vec3(0.0f, 0.0f, -3.0f));  //Cameradrehung
    projection = glm::perspective(glm::radians(45.0f), 800.0f / 600.0f, 0.1f, 100.0f);  // perspektive


    shader.use();
    shader.setMat4("model", model);
    shader.setMat4("view", view);
    shader.setMat4("projection", projection);


    while (!glfwWindowShouldClose(window)) {
        double currentTime = glfwGetTime();
        double delta = currentTime - lastTimeRender;

        // FPS-Zähler
        nbFrames++;
        if (currentTime - lastTimeFPS >= 1.0) {
     //       std::cout << "FPS: " << nbFrames << std::endl;
            nbFrames = 0;
            lastTimeFPS += 1.0;
        }
        float rotationSpeed = 30.0f; // Grad pro Sekunde
        static float angle = 0.0f;   // aktueller Winkel

        angle += rotationSpeed * delta; // Drehung abhängig von der verstrichenen Zeit

        if (delta >= frameDuration) {


            model = glm::mat4(1.0f); // Reset jedes Frame
            model = glm::translate(model, glm::vec3(0.0f, 0.0f, 0.0f));
            model = glm::rotate(model, glm::radians(angle), glm::vec3(0.0f, 1.0f, 0.0f));
            shader.setMat4("model", model);

            lastTimeRender = currentTime;

            processInput(window);
            glClearColor(0.0f, 1.0f, 1.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); // also clear the depth buffer now!

            shader.use();

            int totalFrames = 8;
            int currentFrame = static_cast<int>(fmod(currentTime * 5, totalFrames));
            shader.setFloat("frame", (float) currentFrame);

            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, cubeTexture);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, smileTexture);


            glBindVertexArray(cubeVAO);
            glDrawArrays(GL_TRIANGLES, 0, 36);
            glfwSwapBuffers(window);
            glfwPollEvents();
        }
        else {
            // kurze Pause, CPU/GPU entlasten
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    glDeleteVertexArrays(1, &cubeVAO);
    glDeleteBuffers(1, &cubeVBO);
    glDeleteBuffers(1, &cubeEBO);
    glDeleteVertexArrays(1, &triVAO);
    glDeleteBuffers(1, &triVBO);
    glDeleteBuffers(1, &triEBO);

    glfwTerminate();
    return 0;
}

void framebuffer_size_callback(GLFWwindow *window, int width, int height) {
    glViewport(0, 0, width, height);
}

void processInput(GLFWwindow *window) {
    if (glfwGetKey(window,GLFW_KEY_ESCAPE) == GLFW_PRESS)
        glfwSetWindowShouldClose(window, true);
}
