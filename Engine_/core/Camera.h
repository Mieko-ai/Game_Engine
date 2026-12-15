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
const float SPEED = 30.f;
const float SENSITIVITY = 0.1f;
const float ZOOM = 35.0f;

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
            updateFreeMove(delta_time, input_manager);
        }
        // Snapshot NACH der Bewegung publizieren: sonst cullt der Render-Thread
        // immer gegen die Blickrichtung des VORIGEN Update-Ticks → Chunks am
        // Bildrand ploppen beim Schwenken einen Tick zu spät auf.
        publishView();
    }

    // Den View-Snapshot erneut veröffentlichen. WorldBase::manageUpdate ruft
    // Camera::update VOR onUpdate auf — wer die Kamera erst in onUpdate setzt
    // (Player::update folgt dem Spieler), publiziert sonst nie und der
    // Render-Thread sieht die Kameralage von VORVORLETZTEM Tick: zwei Ticks
    // Versatz zwischen Kamera und Entity-Snapshot, proportional zu dt*velocity.
    // Das Spielermodell wanderte dadurch beim Anlaufen/Abbremsen über den Schirm.
    void publishView() {
        viewMatrixSnapshot.buildSnapshot(GetViewMatrix());
    }

    // 11.06.2026 Eine Neue Ära beginnt
    // jetzt auch im 3D modus
    Camera &operator=(Camera &&other) noexcept {
        Position = other.Position;
        Front = other.Front;
        Up = other.Up;
        Right = other.Right;
        WorldUp = other.WorldUp;
        Yaw = other.Yaw;
        Pitch = other.Pitch;
        MovementSpeed = other.MovementSpeed;
        MouseSensitivity = other.MouseSensitivity;
        Zoom = other.Zoom;
        isMovable = other.isMovable;
        followEntity = other.followEntity;
        offset = other.offset;
        // viewMatrixSnapshot beginnt frisch — kein Transfer nötig
        return *this;
    }

    void setMovable(bool movable) {
        isMovable = movable;
    }


    // Einmal pro Render-Frame aufrufen, BEVOR ein Pass zeichnet: konsumiert den
    // Kamera-Snapshot genau einmal und friert ihn fuers ganze Frame ein.
    // Vorher konsumierte jeder der fuenf Aufrufer (Skybox, Entities, Chunk-Pass
    // zweimal, TerrainWorld) einzeln — publizierte der Update-Thread dazwischen
    // waehrend die Kamera eine 1024-m-Grenze kreuzt, bekamen Entities und Terrain
    // im selben Frame UNTERSCHIEDLICHE Rebase-Origins. Genau das verbietet
    // RenderRebase.h ("All consumers in a frame must use the SAME origin").
    void beginRenderFrame() {
        latchedView_ = viewMatrixSnapshot.getSnapshot();
        hasLatchedView_ = true;
    }

    glm::mat4 GetViewMatrixFromSnapshot() {
        // Fallback, falls jemand ausserhalb eines Render-Frames fragt.
        if (!hasLatchedView_) beginRenderFrame();
        return latchedView_;
    }


    void lookAtPosition(const glm::vec3& targetPosition) {
        // Richtung von der Kamera zum Ziel berechnen
        glm::vec3 direction = glm::normalize(targetPosition - Position);

        // Pitch (vertikaler Blickwinkel) berechnen
        Pitch = glm::degrees(asin(direction.y));

        // Yaw (horizontaler Blickwinkel) berechnen
        Yaw = glm::degrees(atan2(direction.z, direction.x));

        // Front, Right und Up aktualisieren
        updateCameraVectors();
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

    void updateFreeMove(float delta_time, InputManager &input_manager) {
        // Bewegung kommt als gemeinsamer vec3 aus Tastatur und linkem Stick:
        // X = seitlich, Y = hoch/runter, Z = vor/zurück.
        const glm::vec3 movement = input_manager.getMovementInput();
        Position += Right * MovementSpeed * movement.x * delta_time;
        Position += WorldUp * MovementSpeed * movement.y * delta_time;
        Position += Front * MovementSpeed * movement.z * delta_time;

        // ── Blickrichtung ────────────────────────────────────────────────────
        // Maus IMMER auswerten. Sie lag früher im else-Zweig der Gamepad-Abfrage
        // und war damit komplett tot, sobald GLFW irgendein Gamepad meldete.
        const glm::vec3 mouseDelta = input_manager.getMouseDelta();
        if (mouseDelta.x != 0.0f || mouseDelta.y != 0.0f) {
            ProcessMouseMovement(mouseDelta.x, mouseDelta.y);
        }

        // Der InputManager wendet auf den rechten Stick dieselbe radiale
        // Deadzone wie auf den linken an und liefert ihn als vec3 zurück.
        const glm::vec3 look = input_manager.getRightStickDirection();
        if (look.x != 0.0f || look.y != 0.0f) {
            ProcessMouseMovement(look.x * LOOK_SENSITIVITY * delta_time,
                                 look.y * LOOK_SENSITIVITY * delta_time);
        }
    }

    SnapshotBuilder<glm::mat4> viewMatrixSnapshot;

    // Pro Render-Frame gelatchte View-Matrix (s. beginRenderFrame()).
    glm::mat4 latchedView_ = glm::mat4(1.0f);
    bool hasLatchedView_ = false;
};


#endif
