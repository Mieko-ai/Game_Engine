//
// Created by Konstantin on 22.11.2025.
//

#include "InputManager.h"

#include "../core/JsonParser.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unordered_map>
#include <utility>

namespace {

std::string upper(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    return value;
}

bool parseActionName(const std::string& name, InputAction& action) {
    static const std::unordered_map<std::string, InputAction> actions{
        {"MOVEFORWARD", InputAction::MoveForward}, {"MOVEBACKWARD", InputAction::MoveBackward},
        {"MOVELEFT", InputAction::MoveLeft}, {"MOVERIGHT", InputAction::MoveRight},
        {"MOVEUP", InputAction::MoveUp}, {"MOVEDOWN", InputAction::MoveDown},
        {"JUMP", InputAction::Jump}, {"ATTACK", InputAction::Attack},
        {"INTERACT", InputAction::Interact}, {"SPRINT", InputAction::Sprint},
        {"CROUCH", InputAction::Crouch}, {"ABILITY01", InputAction::Ability01},
        {"ABILITY02", InputAction::Ability02}, {"DASH", InputAction::Dash}
    };
    const auto it = actions.find(upper(name));
    if (it == actions.end()) return false;
    action = it->second;
    return true;
}

const char* actionName(InputAction action) {
    switch (action) {
        case InputAction::MoveForward:  return "MoveForward";
        case InputAction::MoveBackward: return "MoveBackward";
        case InputAction::MoveLeft:     return "MoveLeft";
        case InputAction::MoveRight:    return "MoveRight";
        case InputAction::MoveUp:       return "MoveUp";
        case InputAction::MoveDown:     return "MoveDown";
        case InputAction::Jump:         return "Jump";
        case InputAction::Attack:       return "Attack";
        case InputAction::Interact:     return "Interact";
        case InputAction::Sprint:       return "Sprint";
        case InputAction::Crouch:       return "Crouch";
        case InputAction::Ability01:    return "Ability01";
        case InputAction::Ability02:    return "Ability02";
        case InputAction::Dash:         return "Dash";
        case InputAction::Count:        break;
    }
    return "Unknown";
}

bool parseKeyboardControl(const std::string& text, int& control) {
    const std::string name = upper(text);
    if (name.size() == 1 && name[0] >= 'A' && name[0] <= 'Z') {
        control = GLFW_KEY_A + (name[0] - 'A');
        return true;
    }
    if (name.size() == 1 && name[0] >= '0' && name[0] <= '9') {
        control = GLFW_KEY_0 + (name[0] - '0');
        return true;
    }
    static const std::unordered_map<std::string, int> controls{
        {"SPACE", GLFW_KEY_SPACE}, {"APOSTROPHE", GLFW_KEY_APOSTROPHE},
        {"COMMA", GLFW_KEY_COMMA}, {"MINUS", GLFW_KEY_MINUS}, {"PERIOD", GLFW_KEY_PERIOD},
        {"SLASH", GLFW_KEY_SLASH}, {"SEMICOLON", GLFW_KEY_SEMICOLON},
        {"EQUAL", GLFW_KEY_EQUAL}, {"LEFT_BRACKET", GLFW_KEY_LEFT_BRACKET},
        {"BACKSLASH", GLFW_KEY_BACKSLASH}, {"RIGHT_BRACKET", GLFW_KEY_RIGHT_BRACKET},
        {"GRAVE_ACCENT", GLFW_KEY_GRAVE_ACCENT}, {"ESCAPE", GLFW_KEY_ESCAPE},
        {"ENTER", GLFW_KEY_ENTER}, {"TAB", GLFW_KEY_TAB}, {"BACKSPACE", GLFW_KEY_BACKSPACE},
        {"INSERT", GLFW_KEY_INSERT}, {"DELETE", GLFW_KEY_DELETE}, {"RIGHT", GLFW_KEY_RIGHT},
        {"LEFT", GLFW_KEY_LEFT}, {"DOWN", GLFW_KEY_DOWN}, {"UP", GLFW_KEY_UP},
        {"PAGE_UP", GLFW_KEY_PAGE_UP}, {"PAGE_DOWN", GLFW_KEY_PAGE_DOWN},
        {"HOME", GLFW_KEY_HOME}, {"END", GLFW_KEY_END}, {"CAPS_LOCK", GLFW_KEY_CAPS_LOCK},
        {"SCROLL_LOCK", GLFW_KEY_SCROLL_LOCK}, {"NUM_LOCK", GLFW_KEY_NUM_LOCK},
        {"PRINT_SCREEN", GLFW_KEY_PRINT_SCREEN}, {"PAUSE", GLFW_KEY_PAUSE},
        {"LEFT_SHIFT", GLFW_KEY_LEFT_SHIFT}, {"LEFT_CONTROL", GLFW_KEY_LEFT_CONTROL},
        {"LEFT_ALT", GLFW_KEY_LEFT_ALT}, {"LEFT_SUPER", GLFW_KEY_LEFT_SUPER},
        {"RIGHT_SHIFT", GLFW_KEY_RIGHT_SHIFT}, {"RIGHT_CONTROL", GLFW_KEY_RIGHT_CONTROL},
        {"RIGHT_ALT", GLFW_KEY_RIGHT_ALT}, {"RIGHT_SUPER", GLFW_KEY_RIGHT_SUPER},
        {"KP_0", GLFW_KEY_KP_0}, {"KP_1", GLFW_KEY_KP_1}, {"KP_2", GLFW_KEY_KP_2},
        {"KP_3", GLFW_KEY_KP_3}, {"KP_4", GLFW_KEY_KP_4}, {"KP_5", GLFW_KEY_KP_5},
        {"KP_6", GLFW_KEY_KP_6}, {"KP_7", GLFW_KEY_KP_7}, {"KP_8", GLFW_KEY_KP_8},
        {"KP_9", GLFW_KEY_KP_9}, {"KP_DECIMAL", GLFW_KEY_KP_DECIMAL},
        {"KP_DIVIDE", GLFW_KEY_KP_DIVIDE}, {"KP_MULTIPLY", GLFW_KEY_KP_MULTIPLY},
        {"KP_SUBTRACT", GLFW_KEY_KP_SUBTRACT}, {"KP_ADD", GLFW_KEY_KP_ADD},
        {"KP_ENTER", GLFW_KEY_KP_ENTER}, {"KP_EQUAL", GLFW_KEY_KP_EQUAL}
    };
    if (const auto it = controls.find(name); it != controls.end()) {
        control = it->second;
        return true;
    }
    if (name.size() >= 2 && name[0] == 'F') {
        const std::string suffix = name.substr(1);
        if (std::all_of(suffix.begin(), suffix.end(), [](unsigned char c) { return std::isdigit(c); })) {
            const int number = std::stoi(suffix);
            if (number >= 1 && number <= 25) {
                control = GLFW_KEY_F1 + number - 1;
                return true;
            }
        }
    }
    return false;
}

bool parseMouseControl(const std::string& text, int& control) {
    const std::string name = upper(text);
    static const std::unordered_map<std::string, int> controls{
        {"LEFT", GLFW_MOUSE_BUTTON_LEFT}, {"RIGHT", GLFW_MOUSE_BUTTON_RIGHT},
        {"MIDDLE", GLFW_MOUSE_BUTTON_MIDDLE}, {"BUTTON_4", GLFW_MOUSE_BUTTON_4},
        {"BUTTON_5", GLFW_MOUSE_BUTTON_5}, {"BUTTON_6", GLFW_MOUSE_BUTTON_6},
        {"BUTTON_7", GLFW_MOUSE_BUTTON_7}, {"BUTTON_8", GLFW_MOUSE_BUTTON_8}
    };
    const auto it = controls.find(name);
    if (it == controls.end()) return false;
    control = it->second;
    return true;
}

bool parseGamepadButton(const std::string& text, int& control) {
    static const std::unordered_map<std::string, int> controls{
        {"A", GLFW_GAMEPAD_BUTTON_A}, {"B", GLFW_GAMEPAD_BUTTON_B},
        {"X", GLFW_GAMEPAD_BUTTON_X}, {"Y", GLFW_GAMEPAD_BUTTON_Y},
        {"LEFT_BUMPER", GLFW_GAMEPAD_BUTTON_LEFT_BUMPER},
        {"RIGHT_BUMPER", GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER},
        {"BACK", GLFW_GAMEPAD_BUTTON_BACK}, {"START", GLFW_GAMEPAD_BUTTON_START},
        {"GUIDE", GLFW_GAMEPAD_BUTTON_GUIDE}, {"LEFT_THUMB", GLFW_GAMEPAD_BUTTON_LEFT_THUMB},
        {"RIGHT_THUMB", GLFW_GAMEPAD_BUTTON_RIGHT_THUMB},
        {"DPAD_UP", GLFW_GAMEPAD_BUTTON_DPAD_UP}, {"DPAD_RIGHT", GLFW_GAMEPAD_BUTTON_DPAD_RIGHT},
        {"DPAD_DOWN", GLFW_GAMEPAD_BUTTON_DPAD_DOWN}, {"DPAD_LEFT", GLFW_GAMEPAD_BUTTON_DPAD_LEFT}
    };
    const auto it = controls.find(upper(text));
    if (it == controls.end()) return false;
    control = it->second;
    return true;
}

bool parseGamepadAxis(const std::string& text, int& control) {
    static const std::unordered_map<std::string, int> controls{
        {"LEFT_X", GLFW_GAMEPAD_AXIS_LEFT_X}, {"LEFT_Y", GLFW_GAMEPAD_AXIS_LEFT_Y},
        {"RIGHT_X", GLFW_GAMEPAD_AXIS_RIGHT_X}, {"RIGHT_Y", GLFW_GAMEPAD_AXIS_RIGHT_Y},
        {"LEFT_TRIGGER", GLFW_GAMEPAD_AXIS_LEFT_TRIGGER},
        {"RIGHT_TRIGGER", GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER}
    };
    const auto it = controls.find(upper(text));
    if (it == controls.end()) return false;
    control = it->second;
    return true;
}

const char* deviceName(InputDevice device) {
    switch (device) {
        case InputDevice::Keyboard:     return "keyboard";
        case InputDevice::Mouse:        return "mouse";
        case InputDevice::GamepadButton:return "gamepad_button";
        case InputDevice::GamepadAxis:  return "gamepad_axis";
    }
    return "keyboard";
}

bool parseDevice(const std::string& text, InputDevice& device) {
    const std::string name = upper(text);
    if (name == "KEYBOARD") { device = InputDevice::Keyboard; return true; }
    if (name == "MOUSE") { device = InputDevice::Mouse; return true; }
    if (name == "GAMEPAD_BUTTON" || name == "GAMEPADBUTTON") {
        device = InputDevice::GamepadButton; return true;
    }
    if (name == "GAMEPAD_AXIS" || name == "GAMEPADAXIS") {
        device = InputDevice::GamepadAxis; return true;
    }
    return false;
}

bool validBinding(const InputBinding& binding) {
    switch (binding.device) {
        case InputDevice::Keyboard:
            return binding.control >= 0 && binding.control < GLFW_KEY_LAST + 1;
        case InputDevice::Mouse:
            return binding.control >= 0 && binding.control <= GLFW_MOUSE_BUTTON_LAST;
        case InputDevice::GamepadButton:
            return binding.control >= 0 && binding.control <= GLFW_GAMEPAD_BUTTON_LAST;
        case InputDevice::GamepadAxis:
            return binding.control >= 0 && binding.control <= GLFW_GAMEPAD_AXIS_LAST
                   && std::isfinite(binding.threshold);
    }
    return false;
}

void readOptionalBool(const json::NodePtr& object, const char* key, bool& value) {
    if (!object || object->kind != json::Node::Kind::Object) return;
    const auto it = object->obj.find(key);
    if (it != object->obj.end() && it->second && it->second->kind == json::Node::Kind::Bool)
        value = it->second->b;
}

std::string controlName(const InputBinding& binding) {
    if (binding.device == InputDevice::Keyboard) {
        const int code = binding.control;
        if ((code >= GLFW_KEY_A && code <= GLFW_KEY_Z) || (code >= GLFW_KEY_0 && code <= GLFW_KEY_9))
            return std::string(1, static_cast<char>(code));
        if (code >= GLFW_KEY_F1 && code <= GLFW_KEY_F25)
            return "F" + std::to_string(code - GLFW_KEY_F1 + 1);
        static const std::unordered_map<int, std::string> names{
            {GLFW_KEY_SPACE, "SPACE"}, {GLFW_KEY_ESCAPE, "ESCAPE"}, {GLFW_KEY_ENTER, "ENTER"},
            {GLFW_KEY_TAB, "TAB"}, {GLFW_KEY_BACKSPACE, "BACKSPACE"}, {GLFW_KEY_INSERT, "INSERT"},
            {GLFW_KEY_DELETE, "DELETE"}, {GLFW_KEY_RIGHT, "RIGHT"}, {GLFW_KEY_LEFT, "LEFT"},
            {GLFW_KEY_DOWN, "DOWN"}, {GLFW_KEY_UP, "UP"}, {GLFW_KEY_PAGE_UP, "PAGE_UP"},
            {GLFW_KEY_PAGE_DOWN, "PAGE_DOWN"}, {GLFW_KEY_HOME, "HOME"}, {GLFW_KEY_END, "END"},
            {GLFW_KEY_LEFT_SHIFT, "LEFT_SHIFT"}, {GLFW_KEY_LEFT_CONTROL, "LEFT_CONTROL"},
            {GLFW_KEY_LEFT_ALT, "LEFT_ALT"}, {GLFW_KEY_RIGHT_SHIFT, "RIGHT_SHIFT"},
            {GLFW_KEY_RIGHT_CONTROL, "RIGHT_CONTROL"}, {GLFW_KEY_RIGHT_ALT, "RIGHT_ALT"}
        };
        const auto it = names.find(code);
        if (it != names.end()) return it->second;
    } else if (binding.device == InputDevice::Mouse) {
        static const std::unordered_map<int, std::string> names{
            {GLFW_MOUSE_BUTTON_LEFT, "LEFT"}, {GLFW_MOUSE_BUTTON_RIGHT, "RIGHT"},
            {GLFW_MOUSE_BUTTON_MIDDLE, "MIDDLE"}, {GLFW_MOUSE_BUTTON_4, "BUTTON_4"},
            {GLFW_MOUSE_BUTTON_5, "BUTTON_5"}, {GLFW_MOUSE_BUTTON_6, "BUTTON_6"},
            {GLFW_MOUSE_BUTTON_7, "BUTTON_7"}, {GLFW_MOUSE_BUTTON_8, "BUTTON_8"}
        };
        const auto it = names.find(binding.control);
        if (it != names.end()) return it->second;
    } else if (binding.device == InputDevice::GamepadButton) {
        static const std::unordered_map<int, std::string> names{
            {GLFW_GAMEPAD_BUTTON_A, "A"}, {GLFW_GAMEPAD_BUTTON_B, "B"},
            {GLFW_GAMEPAD_BUTTON_X, "X"}, {GLFW_GAMEPAD_BUTTON_Y, "Y"},
            {GLFW_GAMEPAD_BUTTON_LEFT_BUMPER, "LEFT_BUMPER"},
            {GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER, "RIGHT_BUMPER"},
            {GLFW_GAMEPAD_BUTTON_BACK, "BACK"}, {GLFW_GAMEPAD_BUTTON_START, "START"},
            {GLFW_GAMEPAD_BUTTON_GUIDE, "GUIDE"},
            {GLFW_GAMEPAD_BUTTON_LEFT_THUMB, "LEFT_THUMB"},
            {GLFW_GAMEPAD_BUTTON_RIGHT_THUMB, "RIGHT_THUMB"},
            {GLFW_GAMEPAD_BUTTON_DPAD_UP, "DPAD_UP"},
            {GLFW_GAMEPAD_BUTTON_DPAD_RIGHT, "DPAD_RIGHT"},
            {GLFW_GAMEPAD_BUTTON_DPAD_DOWN, "DPAD_DOWN"},
            {GLFW_GAMEPAD_BUTTON_DPAD_LEFT, "DPAD_LEFT"}
        };
        const auto it = names.find(binding.control);
        if (it != names.end()) return it->second;
    } else if (binding.device == InputDevice::GamepadAxis) {
        static const std::unordered_map<int, std::string> names{
            {GLFW_GAMEPAD_AXIS_LEFT_X, "LEFT_X"}, {GLFW_GAMEPAD_AXIS_LEFT_Y, "LEFT_Y"},
            {GLFW_GAMEPAD_AXIS_RIGHT_X, "RIGHT_X"}, {GLFW_GAMEPAD_AXIS_RIGHT_Y, "RIGHT_Y"},
            {GLFW_GAMEPAD_AXIS_LEFT_TRIGGER, "LEFT_TRIGGER"},
            {GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER, "RIGHT_TRIGGER"}
        };
        const auto it = names.find(binding.control);
        if (it != names.end()) return it->second;
    }
    return {};
}

} // namespace

InputManager::InputManager(Window &window) : window(window) {
    resetDefaultBindings();
    loadBindings(DEFAULT_BINDINGS_PATH);
}

void InputManager::pollFromMainThread() {
    GLFWwindow *native = window.getGLFWwindow();
    window.processInput();
    std::lock_guard<std::mutex> lock(inputMutex);
    for (int key = 0; key < KEY_COUNT; ++key) {
        keyDownRaw[key] = (glfwGetKey(native, key) == GLFW_PRESS);
    }
    for (int b = 0; b < MOUSE_BUTTON_COUNT; ++b) {
        mouseDownRaw[b] = (glfwGetMouseButton(native, b) == GLFW_PRESS);
    }
    pollGamepad(native); // GLFW-Gamepad-Calls nur hier

    double mx, my;
    glfwGetCursorPos(native, &mx, &my);
    if (mouseFirstFrame) {
        mousePos = glm::vec2(mx, my);
        mouseFirstFrame = false;
    }
    mouseDeltaRaw += glm::vec2(mx - mousePos.x, my - mousePos.y);
    mousePos = glm::vec2(mx, my);

    // F11 hier auf Main-Thread auswerten (glfwSetWindowMonitor muss Main-Thread sein)
    bool f11Now = keyDownRaw[GLFW_KEY_F11];
    if (f11Now && !f11PrevRaw) {
        window.setFullscreen(!window.isFullscreen());
    }
    f11PrevRaw = f11Now;
}

void InputManager::processInput() {
    std::lock_guard<std::mutex> lock(inputMutex);

    // Trigger-Berechnung aus gecachtem Raw-State (kein GLFW)
    keyDownLastFrame = keyDown;
    keyDown = keyDownRaw;
    for (int key = 0; key < KEY_COUNT; ++key) {
        keyTrigger[key] = (keyDown[key] && !keyDownLastFrame[key]);
    }

    mouseDownLastFrame = mouseDown;
    mouseDown = mouseDownRaw;
    for (int b = 0; b < MOUSE_BUTTON_COUNT; ++b) {
        mouseTrigger[b] = (mouseDown[b] && !mouseDownLastFrame[b]);
    }

    for (int i = 0; i < GAMEPAD_BUTTON_COUNT; ++i) {
        gamepadButtonsLastFrame[i] = gamepadButtons[i];
        gamepadButtons[i] = gamepadButtonsRaw[i];
        const bool pressedNow  = gamepadButtons[i] == GLFW_PRESS;
        const bool pressedLast = gamepadButtonsLastFrame[i] == GLFW_PRESS;
        gamepadButtonsTriggered[i] = (pressedNow && !pressedLast) ? GLFW_PRESS : GLFW_RELEASE;
    }

    mouseDelta = mouseDeltaRaw;
    mouseDeltaRaw = glm::vec2(0.0f);
    checkConnected();
    updateActionStates();
}

bool InputManager::isBindingDown(const InputBinding& binding) const {
    if (!validBinding(binding)) return false;
    switch (binding.device) {
        case InputDevice::Keyboard: return keyDown[binding.control];
        case InputDevice::Mouse: return mouseDown[binding.control];
        case InputDevice::GamepadButton:
            return gamepadConnected && gamepadButtons[binding.control] == GLFW_PRESS;
        case InputDevice::GamepadAxis:
            return gamepadConnected && gamepadAxes[binding.control] > binding.threshold;
    }
    return false;
}

void InputManager::updateActionStates() {
    for (std::size_t i = 0; i < ACTION_COUNT; ++i) {
        bool downNow = false;
        for (const InputBinding& binding : actionBindings[i]) {
            if (isBindingDown(binding)) {
                downNow = true;
                break;
            }
        }
        ActionState& state = actionStates[i];
        state.pressed = downNow && !state.down;
        state.released = !downNow && state.down;
        state.down = downNow;
    }
}

bool InputManager::isPressed(InputAction action) const {
    const std::size_t index = static_cast<std::size_t>(action);
    if (index >= ACTION_COUNT) return false;
    std::lock_guard<std::mutex> lock(inputMutex);
    return actionStates[index].pressed;
}

bool InputManager::isHeld(InputAction action) const {
    const std::size_t index = static_cast<std::size_t>(action);
    if (index >= ACTION_COUNT) return false;
    std::lock_guard<std::mutex> lock(inputMutex);
    return actionStates[index].down;
}

bool InputManager::isReleased(InputAction action) const {
    const std::size_t index = static_cast<std::size_t>(action);
    if (index >= ACTION_COUNT) return false;
    std::lock_guard<std::mutex> lock(inputMutex);
    return actionStates[index].released;
}

bool InputManager::hasGamepad() const {
    std::lock_guard<std::mutex> lock(inputMutex);
    return gamepadConnected;
}

bool InputManager::setBindings(InputAction action, const std::vector<InputBinding>& bindings) {
    const std::size_t index = static_cast<std::size_t>(action);
    if (index >= ACTION_COUNT || !std::all_of(bindings.begin(), bindings.end(), validBinding)) return false;
    std::lock_guard<std::mutex> lock(inputMutex);
    actionBindings[index] = bindings;
    actionStates[index] = {};
    return true;
}

bool InputManager::addBinding(InputAction action, InputBinding binding) {
    const std::size_t index = static_cast<std::size_t>(action);
    if (index >= ACTION_COUNT || !validBinding(binding)) return false;
    std::lock_guard<std::mutex> lock(inputMutex);
    actionBindings[index].push_back(binding);
    actionStates[index] = {};
    return true;
}

void InputManager::clearBindings(InputAction action) {
    const std::size_t index = static_cast<std::size_t>(action);
    if (index >= ACTION_COUNT) return;
    std::lock_guard<std::mutex> lock(inputMutex);
    actionBindings[index].clear();
    actionStates[index] = {};
}

std::vector<InputBinding> InputManager::getBindings(InputAction action) const {
    const std::size_t index = static_cast<std::size_t>(action);
    if (index >= ACTION_COUNT) return {};
    std::lock_guard<std::mutex> lock(inputMutex);
    return actionBindings[index];
}

void InputManager::resetDefaultBindings() {
    std::lock_guard<std::mutex> lock(inputMutex);
    for (auto& bindings : actionBindings) bindings.clear();
    actionStates.fill(ActionState{});
    cameraInputOptions = CameraInputOptions{};

    actionBindings[static_cast<std::size_t>(InputAction::MoveForward)] = {
        {InputDevice::Keyboard, GLFW_KEY_W}, {InputDevice::GamepadButton, GLFW_GAMEPAD_BUTTON_DPAD_UP}};
    actionBindings[static_cast<std::size_t>(InputAction::MoveBackward)] = {
        {InputDevice::Keyboard, GLFW_KEY_S}, {InputDevice::GamepadButton, GLFW_GAMEPAD_BUTTON_DPAD_DOWN}};
    actionBindings[static_cast<std::size_t>(InputAction::MoveLeft)] = {
        {InputDevice::Keyboard, GLFW_KEY_A}, {InputDevice::GamepadButton, GLFW_GAMEPAD_BUTTON_DPAD_LEFT}};
    actionBindings[static_cast<std::size_t>(InputAction::MoveRight)] = {
        {InputDevice::Keyboard, GLFW_KEY_D}, {InputDevice::GamepadButton, GLFW_GAMEPAD_BUTTON_DPAD_RIGHT}};
    actionBindings[static_cast<std::size_t>(InputAction::MoveUp)] = {
        {InputDevice::Keyboard, GLFW_KEY_E}};
    actionBindings[static_cast<std::size_t>(InputAction::MoveDown)] = {
        {InputDevice::Keyboard, GLFW_KEY_Q}};
    actionBindings[static_cast<std::size_t>(InputAction::Jump)] = {
        {InputDevice::Keyboard, GLFW_KEY_SPACE}, {InputDevice::GamepadButton, GLFW_GAMEPAD_BUTTON_B}};
    actionBindings[static_cast<std::size_t>(InputAction::Attack)] = {
        {InputDevice::Mouse, GLFW_MOUSE_BUTTON_LEFT},
        {InputDevice::GamepadButton, GLFW_GAMEPAD_BUTTON_X},
        {InputDevice::GamepadAxis, GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER, 0.0f}};
    actionBindings[static_cast<std::size_t>(InputAction::Interact)] = {
        {InputDevice::Keyboard, GLFW_KEY_F}, {InputDevice::Mouse, GLFW_MOUSE_BUTTON_RIGHT},
        {InputDevice::GamepadButton, GLFW_GAMEPAD_BUTTON_A}};
    actionBindings[static_cast<std::size_t>(InputAction::Sprint)] = {
        {InputDevice::Keyboard, GLFW_KEY_LEFT_SHIFT},
        {InputDevice::GamepadButton, GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER}};
    actionBindings[static_cast<std::size_t>(InputAction::Crouch)] = {
        {InputDevice::Keyboard, GLFW_KEY_LEFT_CONTROL},
        {InputDevice::GamepadButton, GLFW_GAMEPAD_BUTTON_RIGHT_THUMB}};
    actionBindings[static_cast<std::size_t>(InputAction::Ability01)] = {
        {InputDevice::Keyboard, GLFW_KEY_K}, {InputDevice::GamepadButton, GLFW_GAMEPAD_BUTTON_LEFT_THUMB}};
    actionBindings[static_cast<std::size_t>(InputAction::Ability02)] = {
        {InputDevice::Keyboard, GLFW_KEY_L},
        {InputDevice::GamepadAxis, GLFW_GAMEPAD_AXIS_LEFT_TRIGGER, 0.0f}};
    actionBindings[static_cast<std::size_t>(InputAction::Dash)] = {
        {InputDevice::Keyboard, GLFW_KEY_LEFT_ALT},
        {InputDevice::GamepadButton, GLFW_GAMEPAD_BUTTON_LEFT_BUMPER}};
}

bool InputManager::loadBindings(const std::string& path) {
    std::ifstream file(path);
    if (!file) return false;

    std::array<std::vector<InputBinding>, ACTION_COUNT> loaded;
    CameraInputOptions loadedCameraOptions;
    {
        std::lock_guard<std::mutex> lock(inputMutex);
        loaded = actionBindings;
        loadedCameraOptions = cameraInputOptions;
    }

    try {
        std::ostringstream contents;
        contents << file.rdbuf();
        const json::NodePtr root = json::parseString(contents.str());
        if (!root || root->kind != json::Node::Kind::Object) return false;
        const auto bindingsIt = root->obj.find("bindings");
        if (bindingsIt == root->obj.end() || !bindingsIt->second
            || bindingsIt->second->kind != json::Node::Kind::Object) return false;

        for (const auto& [name, actionNode] : bindingsIt->second->obj) {
            InputAction action{};
            if (!parseActionName(name, action) || !actionNode || actionNode->kind != json::Node::Kind::Array)
                continue;
            std::vector<InputBinding> parsed;
            for (const json::NodePtr& bindingNode : actionNode->arr) {
                if (!bindingNode || bindingNode->kind != json::Node::Kind::Object) continue;
                const auto deviceIt = bindingNode->obj.find("device");
                const auto controlIt = bindingNode->obj.find("control");
                if (deviceIt == bindingNode->obj.end() || controlIt == bindingNode->obj.end()
                    || !deviceIt->second || !controlIt->second
                    || deviceIt->second->kind != json::Node::Kind::Str) continue;

                InputBinding binding;
                if (!parseDevice(deviceIt->second->s, binding.device)) continue;
                if (controlIt->second->kind == json::Node::Kind::Str) {
                    bool parsedControl = false;
                    const std::string& nameText = controlIt->second->s;
                    switch (binding.device) {
                        case InputDevice::Keyboard:
                            parsedControl = parseKeyboardControl(nameText, binding.control); break;
                        case InputDevice::Mouse:
                            parsedControl = parseMouseControl(nameText, binding.control); break;
                        case InputDevice::GamepadButton:
                            parsedControl = parseGamepadButton(nameText, binding.control); break;
                        case InputDevice::GamepadAxis:
                            parsedControl = parseGamepadAxis(nameText, binding.control); break;
                    }
                    if (!parsedControl) continue;
                } else if (controlIt->second->kind == json::Node::Kind::Num) {
                    binding.control = static_cast<int>(controlIt->second->n);
                } else {
                    continue;
                }

                const auto thresholdIt = bindingNode->obj.find("threshold");
                if (thresholdIt != bindingNode->obj.end() && thresholdIt->second
                    && thresholdIt->second->kind == json::Node::Kind::Num)
                    binding.threshold = static_cast<float>(thresholdIt->second->n);
                if (validBinding(binding)) parsed.push_back(binding);
            }
            loaded[static_cast<std::size_t>(action)] = std::move(parsed);
        }

        const auto cameraIt = root->obj.find("camera");
        if (cameraIt != root->obj.end() && cameraIt->second &&
            cameraIt->second->kind == json::Node::Kind::Object) {
            const auto mouseIt = cameraIt->second->obj.find("mouse");
            if (mouseIt != cameraIt->second->obj.end()) {
                readOptionalBool(mouseIt->second, "invertX", loadedCameraOptions.mouseInvertX);
                readOptionalBool(mouseIt->second, "invertY", loadedCameraOptions.mouseInvertY);
            }
            const auto controllerIt = cameraIt->second->obj.find("controller");
            if (controllerIt != cameraIt->second->obj.end()) {
                readOptionalBool(controllerIt->second, "invertX", loadedCameraOptions.controllerInvertX);
                readOptionalBool(controllerIt->second, "invertY", loadedCameraOptions.controllerInvertY);
            }
        }
    } catch (const std::exception& error) {
        std::cerr << "[input] Bindings konnten nicht geladen werden: " << error.what() << '\n';
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(inputMutex);
        actionBindings = std::move(loaded);
        actionStates.fill(ActionState{});
        cameraInputOptions = loadedCameraOptions;
    }
    return true;
}

bool InputManager::saveBindings(const std::string& path) const {
    std::lock_guard<std::mutex> lock(inputMutex);
    try {
        const std::filesystem::path filePath(path);
        if (filePath.has_parent_path()) std::filesystem::create_directories(filePath.parent_path());
        std::ofstream file(path, std::ios::trunc);
        if (!file) return false;

        file << "{\n  \"bindings\": {\n";
        for (std::size_t i = 0; i < ACTION_COUNT; ++i) {
            file << "    \"" << actionName(static_cast<InputAction>(i)) << "\": [";
            const auto& bindings = actionBindings[i];
            if (!bindings.empty()) file << '\n';
            for (std::size_t j = 0; j < bindings.size(); ++j) {
                const InputBinding& binding = bindings[j];
                const std::string name = controlName(binding);
                file << "      { \"device\": \"" << deviceName(binding.device) << "\", \"control\": ";
                if (name.empty()) file << binding.control;
                else file << '"' << name << '"';
                if (binding.device == InputDevice::GamepadAxis)
                    file << ", \"threshold\": " << binding.threshold;
                file << " }" << (j + 1 < bindings.size() ? "," : "") << '\n';
            }
            file << "    ]" << (i + 1 < ACTION_COUNT ? "," : "") << '\n';
        }
        file << "  },\n  \"camera\": {\n"
             << "    \"mouse\": { \"invertX\": "
             << (cameraInputOptions.mouseInvertX ? "true" : "false")
             << ", \"invertY\": "
             << (cameraInputOptions.mouseInvertY ? "true" : "false") << " },\n"
             << "    \"controller\": { \"invertX\": "
             << (cameraInputOptions.controllerInvertX ? "true" : "false")
             << ", \"invertY\": "
             << (cameraInputOptions.controllerInvertY ? "true" : "false") << " }\n"
             << "  }\n}\n";
        return static_cast<bool>(file);
    } catch (const std::exception& error) {
        std::cerr << "[input] Bindings konnten nicht gespeichert werden: " << error.what() << '\n';
        return false;
    }
}

void InputManager::checkConnected() {
    if (lastConnectedGamepad != gamepadConnected) {
        lastConnectedGamepad = gamepadConnected;
    }
}

void InputManager::setCameraInputOptions(const CameraInputOptions& options) {
    std::lock_guard<std::mutex> lock(inputMutex);
    cameraInputOptions = options;
}

CameraInputOptions InputManager::getCameraInputOptions() const {
    std::lock_guard<std::mutex> lock(inputMutex);
    return cameraInputOptions;
}

int InputManager::getPressedKeyCount() const {
    std::lock_guard<std::mutex> lock(inputMutex);
    int count = 0;
    for (int i = 0; i < KEY_COUNT; ++i)
        if (keyDown[i]) ++count;
    return count;
}

int InputManager::getPressedButtonCount() const {
    std::lock_guard<std::mutex> lock(inputMutex);
    if (!gamepadConnected) return 0;
    int count = 0;
    for (int i = 0; i < GAMEPAD_BUTTON_COUNT; ++i)
        if (gamepadButtons[i] == GLFW_PRESS) ++count;
    return count;
}

bool InputManager::isKeyPressed(int keycode) {
    if (keycode < 0 || keycode >= KEY_COUNT) return false;
    std::lock_guard<std::mutex> lock(inputMutex);
    return keyTrigger[keycode];
}

bool InputManager::isKeyReleased(int keycode) {
    if (keycode < 0 || keycode >= KEY_COUNT) return false;
    std::lock_guard<std::mutex> lock(inputMutex);
    return !keyDown[keycode] && keyDownLastFrame[keycode];
}

bool InputManager::isKeyHeld(int keycode) {
    if (keycode < 0 || keycode >= KEY_COUNT) return false;
    std::lock_guard<std::mutex> lock(inputMutex);
    return keyDown[keycode];
}

bool InputManager::isMouseButtonPressed(int button) {
    if (button < 0 || button >= MOUSE_BUTTON_COUNT) return false;
    std::lock_guard<std::mutex> lock(inputMutex);
    return mouseTrigger[button];
}

bool InputManager::isMouseButtonReleased(int button) {
    if (button < 0 || button >= MOUSE_BUTTON_COUNT) return false;
    std::lock_guard<std::mutex> lock(inputMutex);
    return !mouseDown[button] && mouseDownLastFrame[button];
}

bool InputManager::isMouseButtonHeld(int button) {
    if (button < 0 || button >= MOUSE_BUTTON_COUNT) return false;
    std::lock_guard<std::mutex> lock(inputMutex);
    return mouseDown[button];
}

glm::vec3 InputManager::getMovementInput() {
    const glm::vec3 stick = getLeftStickDirection();
    const float digitalX = static_cast<float>(isHeld(InputAction::MoveRight))
                           - static_cast<float>(isHeld(InputAction::MoveLeft));
    const float digitalY = static_cast<float>(isHeld(InputAction::MoveUp))
                           - static_cast<float>(isHeld(InputAction::MoveDown));
    const float digitalZ = static_cast<float>(isHeld(InputAction::MoveForward))
                           - static_cast<float>(isHeld(InputAction::MoveBackward));

    // Eine Taste liefert -1/0/+1, der Stick einen analogen Wert. Beides wird
    // achsenweise addiert und begrenzt. Gegensätzliche Eingaben heben sich auf.
    glm::vec3 movement(
        glm::clamp(digitalX + stick.x, -1.0f, 1.0f),
        glm::clamp(digitalY, -1.0f, 1.0f),
        glm::clamp(digitalZ + stick.z, -1.0f, 1.0f));
    const float length = glm::length(movement);
    if (length > 1.0f) movement /= length;
    return movement;
}

glm::vec2 InputManager::getDirectionalInput() {
    const glm::vec3 movement = getMovementInput();
    return {movement.x, movement.z};
}

bool InputManager::isGamepadButtonPressed(int button) {
    std::lock_guard<std::mutex> lock(inputMutex);
    if (!gamepadConnected || button < 0 || button >= GAMEPAD_BUTTON_COUNT) {
        return false;
    }
    return gamepadButtonsTriggered[button] == GLFW_PRESS;
}

bool InputManager::isGamepadButtonReleased(int button) {
    std::lock_guard<std::mutex> lock(inputMutex);
    if (!gamepadConnected || button < 0 || button >= GAMEPAD_BUTTON_COUNT) {
        return false;
    }
    return gamepadButtons[button] == GLFW_RELEASE && gamepadButtonsLastFrame[button] == GLFW_PRESS;
}

bool InputManager::isGamepadButtonHeld(int button) {
    std::lock_guard<std::mutex> lock(inputMutex);
    if (!gamepadConnected || button < 0 || button >= GAMEPAD_BUTTON_COUNT) {
        return false;
    }
    return gamepadButtons[button] == GLFW_PRESS;
}

float InputManager::getGamepadAxis(int axis) const {
    std::lock_guard<std::mutex> lock(inputMutex);
    if (!gamepadConnected || axis < 0 || axis >= GAMEPAD_AXIS_COUNT) {
        return 0.0f;
    }
    return gamepadAxes[axis];
}

bool InputManager::inputTriggered(int keyboardKey, int gamepadButton) {
    return isGamepadButtonPressed(gamepadButton) || isKeyPressed(keyboardKey);
}

bool InputManager::inputJumpTriggered() {
    return isPressed(InputAction::Jump);
}

bool InputManager::inputJumpHeld() {
    return isHeld(InputAction::Jump);
}

bool InputManager::inputSprintTriggered() {
    return isHeld(InputAction::Sprint);
}

bool InputManager::inputAbility01Triggered() {
    return isPressed(InputAction::Ability01);
}

bool InputManager::inputAbility02Triggered() {
    return isPressed(InputAction::Ability02);
}

bool InputManager::inputDashTriggered() {
    return isPressed(InputAction::Dash);
}

void InputManager::pollGamepad(GLFWwindow *nativeWindow) {
    if (!nativeWindow) {
        gamepadConnected = false;
        gamepadButtonsRaw.fill(GLFW_RELEASE);
        gamepadButtons.fill(GLFW_RELEASE);
        gamepadButtonsTriggered.fill(GLFW_RELEASE);
        gamepadAxes.fill(0.0f);
        return;
    }

    bool wasConnected = gamepadConnected;

    bool isPresent = glfwJoystickPresent(GLFW_JOYSTICK_1) != 0 &&
                     glfwJoystickIsGamepad(GLFW_JOYSTICK_1) != 0;

    if (!isPresent) {
        disconnectedFrames++;
        if (disconnectedFrames > 5) {
            gamepadConnected = false;
            gamepadButtonsRaw.fill(GLFW_RELEASE);
            gamepadButtons.fill(GLFW_RELEASE);
            gamepadButtonsTriggered.fill(GLFW_RELEASE);
            gamepadAxes.fill(0.0f);
        }
        return;
    }
    disconnectedFrames = 0;
    gamepadConnected = true;

    if (!wasConnected) {
        const char* padName = glfwGetGamepadName(GLFW_JOYSTICK_1);
        std::cout << "[input] Gamepad verbunden: " << (padName ? padName : "unbekannt")
                  << " — rechter Stick steuert die Blickrichtung mit\n";
    }

    GLFWgamepadstate state{};
    if (!glfwGetGamepadState(GLFW_JOYSTICK_1, &state)) {
        gamepadConnected = false;
        gamepadButtonsRaw.fill(GLFW_RELEASE);
        gamepadButtons.fill(GLFW_RELEASE);
        gamepadButtonsTriggered.fill(GLFW_RELEASE);
        gamepadAxes.fill(0.0f);
        return;
    }

    for (int buttonIndex = 0; buttonIndex < GAMEPAD_BUTTON_COUNT; ++buttonIndex) {
        gamepadButtonsRaw[buttonIndex] = state.buttons[buttonIndex];
        if (!wasConnected) {
            gamepadButtonsRaw[buttonIndex] = GLFW_RELEASE;
        }
    }

    for (int axisIndex = 0; axisIndex < GAMEPAD_AXIS_COUNT; ++axisIndex) {
        gamepadAxes[axisIndex] = state.axes[axisIndex];
    }
}

glm::vec3 InputManager::getLeftStickDirection() const {
    // Rohwerte aus GLFW-Gamepad-Achsen
    float rawX = getGamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_X);
    float rawY = getGamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y);

    // Deadzone, damit kleine Wackler ignoriert werden
    const float deadzone = 0.2f;

    glm::vec2 stickDirection(rawX, rawY);

    // Nintendo / viele Controller haben Y nach unten positiv → invertieren, wenn du "nach oben = +1" willst:
    stickDirection.y = -stickDirection.y;

    // Deadzone anwenden + auf [0..1] remappen
    float length = glm::length(stickDirection);
    if (length < deadzone) {
        return glm::vec3(0.0f);
    }

    // [deadzone..1] → [0..1] damit bei vollem Ausschlag auch volle Geschwindigkeit
    float remapped = (length - deadzone) / (1.0f - deadzone);
    remapped = glm::clamp(remapped, 0.0f, 1.0f);
    stickDirection = (stickDirection / length) * remapped;

    return glm::vec3(stickDirection.x, 0.0f, stickDirection.y);
}

glm::vec3 InputManager::getRightStickDirection() const {
    float rawX = getGamepadAxis(GLFW_GAMEPAD_AXIS_RIGHT_X);
    float rawY = getGamepadAxis(GLFW_GAMEPAD_AXIS_RIGHT_Y);

    const float deadzone = 0.2f;

    glm::vec2 stickDirection(rawX, rawY);

    // Auch hier Y invertieren, wenn du "hoch = +1" willst
    stickDirection.y = -stickDirection.y;

    float length = glm::length(stickDirection);
    if (length < deadzone) {
        return glm::vec3(0.0f);
    }

    float remapped = (length - deadzone) / (1.0f - deadzone);
    remapped = glm::clamp(remapped, 0.0f, 1.0f);
    stickDirection = (stickDirection / length) * remapped;

    const CameraInputOptions inversion = getCameraInputOptions();
    if (inversion.controllerInvertX) stickDirection.x = -stickDirection.x;
    if (inversion.controllerInvertY) stickDirection.y = -stickDirection.y;

    return glm::vec3(stickDirection.x, stickDirection.y, 0.0f);
}

bool InputManager::inputJumpRelease() {
    return isReleased(InputAction::Jump);
}

glm::vec3 InputManager::getMouseDelta() const {
    std::lock_guard<std::mutex> lock(inputMutex);
    return {
        mouseDelta.x * (cameraInputOptions.mouseInvertX ? -1.0f : 1.0f),
        -mouseDelta.y * (cameraInputOptions.mouseInvertY ? -1.0f : 1.0f),
        0.0f
    };
}

glm::vec3 InputManager::getCameraInput(float deltaTime, float mouseSensitivity,
                                       float stickDegreesPerSecond) const {
    const glm::vec3 mouse = getMouseDelta();
    const glm::vec3 stick = getRightStickDirection();
    return {
        mouse.x * mouseSensitivity + stick.x * stickDegreesPerSecond * deltaTime,
        mouse.y * mouseSensitivity + stick.y * stickDegreesPerSecond * deltaTime,
        0.0f
    };
}

void InputManager::resetMouseDelta() {
    std::lock_guard<std::mutex> lock(inputMutex);
    mouseFirstFrame = true;
    mouseDeltaRaw   = glm::vec2(0.0f);
    mouseDelta      = glm::vec2(0.0f);
}
