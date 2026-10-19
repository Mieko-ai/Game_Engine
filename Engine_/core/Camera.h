#ifndef CAMERA_H
#define CAMERA_H

#include <glad/glad.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "MathComponents.h"

#include <resources/EcsComponents.h>
#include "../resources/InputManager.h"
#include "core/SnapshotBuilder.h"


// Defines several possible options for camera movement. Used as abstraction to stay away from window-system specific input methods
enum Camera_Movement {
    FORWARD,
    BACKWARD,
    LEFT,
    RIGHT
};

// Default camera values
const float YAW = -90.0f;
const float PITCH = 0.0f;
const float SPEED = 10.f;
const float SENSITIVITY = 0.1f;
const float ZOOM = 45.0f;

// Rechter Gamepad-Stick: Werte unterhalb der Deadzone gelten als Ruhelage.
// Stick-Drift liegt typisch bei 0.05–0.15; darüber hilft nur Kalibrieren
// im Treiber, die Maus bleibt aber in jedem Fall benutzbar.
const float LOOK_DEADZONE    = 0.2f;
const float LOOK_SENSITIVITY = 100.0f; // Grad pro Sekunde bei vollem Ausschlag


// An abstract camera class that processes input and calculates the corresponding Euler Angles, Vectors and Matrices for use in OpenGL
class Camera {
public:
    // camera Attributes
    glm::vec3 Position;
    glm::vec3 Front;
    glm::vec3 Up;
    glm::vec3 Right;
    glm::vec3 WorldUp;
    // euler Angles
    float Yaw;
    float Pitch;
    // camera options
    float MovementSpeed;
    float MouseSensitivity;
    float Zoom;

    // constructor with vectors
    Camera(glm::vec3 position = glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3 up = glm::vec3(0.0f, 1.0f, 0.0f),
           float yaw = YAW, float pitch = PITCH) : Front(glm::vec3(0.0f, 0.0f, -1.0f)), MovementSpeed(SPEED),
                                                   MouseSensitivity(SENSITIVITY), Zoom(ZOOM) {
        Position = position;
        WorldUp = up;
        Yaw = yaw;
        Pitch = pitch;
        updateCameraVectors();
    }

    // constructor with scalar values
    Camera(float posX, float posY, float posZ, float upX, float upY, float upZ, float yaw,
           float pitch) : Front(glm::vec3(0.0f, 0.0f, -1.0f)), MovementSpeed(SPEED), MouseSensitivity(SENSITIVITY),
                          Zoom(ZOOM) {
        Position = glm::vec3(posX, posY, posZ);
        WorldUp = glm::vec3(upX, upY, upZ);
        Yaw = yaw;
        Pitch = pitch;
        updateCameraVectors();
    }

    // returns the view matrix calculated using Euler Angles and the LookAt Matrix
    glm::mat4 GetViewMatrix() {
        return glm::lookAt(Position, Position + Front, Up);
    }

    // processes input received from any keyboard-like input system. Accepts input parameter in the form of camera defined ENUM (to abstract it from windowing systems)
    void ProcessKeyboard(Camera_Movement direction, float deltaTime) {
        float velocity = MovementSpeed * deltaTime;
        if (direction == FORWARD)
            Position += Front * velocity;
        if (direction == BACKWARD)
            Position -= Front * velocity;
        if (direction == LEFT)
            Position -= Right * velocity;
        if (direction == RIGHT)
            Position += Right * velocity;
    }

    // processes input received from a mouse input system. Expects the offset value in both the x and y direction.
    void ProcessMouseMovement(float xoffset, float yoffset, GLboolean constrainPitch = true) {
        xoffset *= MouseSensitivity;
        yoffset *= MouseSensitivity;

        Yaw += xoffset;
        Pitch += yoffset;

        // make sure that when pitch is out of bounds, screen doesn't get flipped
        if (constrainPitch) {
            if (Pitch > 89.0f)
                Pitch = 89.0f;
            if (Pitch < -89.0f)
                Pitch = -89.0f;
        }

        // update Front, Right and Up Vectors using the updated Euler angles
        updateCameraVectors();
    }

    // processes input received from a mouse scroll-wheel event. Only requires input on the vertical wheel-axis
    void ProcessMouseScroll(float yoffset) {
        Zoom -= (float) yoffset;
        if (Zoom < 1.0f)
            Zoom = 1.0f;
        if (Zoom > 45.0f)
            Zoom = 45.0f;
    }


    void update(float delta_time, InputManager &input_manager) {
        if (isMovable) {
            if (followEntity != nullptr) {
                //Todo updat follow Target
                //updateFollowTarget(delta_time, world.transforms.get(*followEntity).position);
            } else {
                updateFreeMove(delta_time, input_manager);
            }
        }
        // Snapshot NACH der Bewegung publizieren: sonst cullt der Render-Thread
        // immer gegen die Blickrichtung des VORIGEN Update-Ticks → Chunks am
        // Bildrand ploppen beim Schwenken einen Tick zu spät auf.
        viewMatrixSnapshot.buildSnapshot(GetViewMatrix());
    }
// 11.06.2026 Eine Neue Ära beginnt
    // jetzt auch im 3D modus
    Camera& operator=(Camera&& other) noexcept {
        Position        = other.Position;
        Front           = other.Front;
        Up              = other.Up;
        Right           = other.Right;
        WorldUp         = other.WorldUp;
        Yaw             = other.Yaw;
        Pitch           = other.Pitch;
        MovementSpeed   = other.MovementSpeed;
        MouseSensitivity= other.MouseSensitivity;
        Zoom            = other.Zoom;
        isMovable       = other.isMovable;
        followEntity    = other.followEntity;
        offset          = other.offset;
        // viewMatrixSnapshot beginnt frisch — kein Transfer nötig
        return *this;
    }

    void setMovable(bool movable) {
        isMovable = movable;
    }

    void setFollowEntity(Entity *entity) {
        followEntity = entity;
    }


    // Einmal pro Render-Frame aufrufen, BEVOR ein Pass zeichnet: konsumiert den
    // Kamera-Snapshot genau einmal und friert ihn fuers ganze Frame ein.
    // Vorher konsumierte jeder der fuenf Aufrufer (Skybox, Entities, Chunk-Pass
    // zweimal, TerrainWorld) einzeln — publizierte der Update-Thread dazwischen
    // waehrend die Kamera eine 1024-m-Grenze kreuzt, bekamen Entities und Terrain
    // im selben Frame UNTERSCHIEDLICHE Rebase-Origins. Genau das verbietet
    // RenderRebase.h ("All consumers in a frame must use the SAME origin").
    void beginRenderFrame() {
        latchedView_    = viewMatrixSnapshot.getSnapshot();
        hasLatchedView_ = true;
    }

    glm::mat4  GetViewMatrixFromSnapshot() {
        // Fallback, falls jemand ausserhalb eines Render-Frames fragt.
        if (!hasLatchedView_) beginRenderFrame();
        return latchedView_;
    }

    bool isMovable = true;


private:
    // calculates the front vector from the Camera's (updated) Euler Angles
    void updateCameraVectors() {
        // calculate the new Front vector
        glm::vec3 front;
        front.x = cos(glm::radians(Yaw)) * cos(glm::radians(Pitch));
        front.y = sin(glm::radians(Pitch));
        front.z = sin(glm::radians(Yaw)) * cos(glm::radians(Pitch));
        Front = glm::normalize(front);
        // also re-calculate the Right and Up vector
        Right = glm::normalize(glm::cross(Front, WorldUp));
        // normalize the vectors, because their length gets closer to 0 the more you look up or down which results in slower movement.
        Up = glm::normalize(glm::cross(Right, Front));
    }

    glm::vec3 offset = glm::vec3(0, 0, 20);
    Entity *followEntity = nullptr;

    void updateFollowTarget(float delta_time, glm::vec3 followPos) {
        glm::vec3 targetPos = followPos + offset;
        //   std::cout << "Camera Position: " << Position.x << ", " << Position.y << ", " << Position.z << std::endl;
        //   std::cout << "Target Position: " << targetPos.x << ", " << targetPos.y << ", " << targetPos.z << std::endl;
        Position = exponentialDecay(Position, targetPos, 10.0f, delta_time);
    }

    void updateFreeMove(float delta_time, InputManager &input_manager) {
        // WASD / Linker Stick - Bewegung
        glm::vec2 directionalInput = input_manager.getDirectionalInput();

        if (directionalInput.y > 0.0f) {
            Position += Front * MovementSpeed * directionalInput.y * delta_time;
        }
        if (directionalInput.y < 0.0f) {
            Position += Front * MovementSpeed * directionalInput.y * delta_time;
        }
        if (directionalInput.x > 0.0f) {
            Position += Right * MovementSpeed * directionalInput.x * delta_time;
        }
        if (directionalInput.x < 0.0f) {
            Position += Right * MovementSpeed * directionalInput.x * delta_time;
        }

        // Hoch/Runter (Q/E)
        if (input_manager.isKeyHeld(GLFW_KEY_E)) {
            Position += WorldUp * MovementSpeed * delta_time;
        }
        if (input_manager.isKeyHeld(GLFW_KEY_Q)) {
            Position -= WorldUp * MovementSpeed * delta_time;
        }

        // ── Blickrichtung ────────────────────────────────────────────────────
        // Maus IMMER auswerten. Sie lag früher im else-Zweig der Gamepad-Abfrage
        // und war damit komplett tot, sobald GLFW irgendein Gamepad meldete.
        glm::vec2 mouseDelta = input_manager.getMouseDelta();
        if (mouseDelta.x != 0.0f || mouseDelta.y != 0.0f) {
            ProcessMouseMovement(mouseDelta.x, -mouseDelta.y);
        }

        // Rechter Gamepad-Stick zusätzlich — radiale Deadzone wie beim linken
        // Stick. Die frühere Prüfung (|x| > dz ODER |y| > dz) liess die jeweils
        // andere Achse ungefiltert durch: schon leichter Ruhe-Drift auf Y zog
        // den Blick dauerhaft nach oben.
        if (input_manager.hasGamepad()) {
            glm::vec2 look(input_manager.getGamepadAxis(GLFW_GAMEPAD_AXIS_RIGHT_X),
                           input_manager.getGamepadAxis(GLFW_GAMEPAD_AXIS_RIGHT_Y));
            const float length = glm::length(look);
            if (length > LOOK_DEADZONE) {
                // [deadzone..1] → [0..1], sonst springt der Blick an der Grenze
                const float remapped =
                    glm::clamp((length - LOOK_DEADZONE) / (1.0f - LOOK_DEADZONE), 0.0f, 1.0f);
                look = (look / length) * remapped;
                ProcessMouseMovement(look.x * LOOK_SENSITIVITY * delta_time,
                                     -look.y * LOOK_SENSITIVITY * delta_time);
            }
        }
    }

    SnapshotBuilder<glm::mat4> viewMatrixSnapshot;

    // Pro Render-Frame gelatchte View-Matrix (s. beginRenderFrame()).
    glm::mat4 latchedView_    = glm::mat4(1.0f);
    bool      hasLatchedView_ = false;
};


#endif
