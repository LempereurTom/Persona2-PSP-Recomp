#include "p2_input.hpp"

#if defined(P2_HAS_SDL3)
#include <SDL3/SDL.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <unordered_map>

namespace p2_psp {
namespace {

constexpr float kStickDeadzone = 0.18f;

float normalize_axis(std::int16_t raw) noexcept {
    const float v = raw < 0 ? static_cast<float>(raw) / 32768.0f : static_cast<float>(raw) / 32767.0f;
    return std::abs(v) < kStickDeadzone ? 0.0f : std::clamp(v, -1.0f, 1.0f);
}

std::uint8_t to_psp_axis(float normalized) noexcept {
    return static_cast<std::uint8_t>(std::clamp(128.0f + normalized * 127.0f, 0.0f, 255.0f));
}

} // namespace

#if !defined(P2_HAS_SDL3)

struct InputManager::Impl {};

InputManager::~InputManager() { shutdown(); }
void InputManager::initialize(bool) {}
void InputManager::shutdown() { delete impl_; impl_ = nullptr; }
void InputManager::scan_existing_controllers() {}
void InputManager::open_device(std::uint32_t) {}
void InputManager::close_device(std::uint32_t) {}
void InputManager::handle_sdl_event(const SDL_Event &, SDL_Window *) {}
PadSnapshot InputManager::poll(SDL_Window *) { return PadSnapshot{}; }
std::string InputManager::active_controller_summary() const { return "Headless"; }

#else

struct InputManager::Impl {
    std::unordered_map<SDL_JoystickID, SDL_Gamepad *> gamepads;
    std::unordered_map<SDL_JoystickID, SDL_Joystick *> joysticks;
};

InputManager::~InputManager() {
    shutdown();
}

void InputManager::initialize(bool headless) {
    if (impl_ == nullptr) impl_ = new Impl();
    if (headless) return;
    scan_existing_controllers();
}

void InputManager::shutdown() {
    if (impl_ == nullptr) return;
    for (auto &[id, pad] : impl_->gamepads) {
        (void)id;
        SDL_CloseGamepad(pad);
    }
    for (auto &[id, joy] : impl_->joysticks) {
        (void)id;
        SDL_CloseJoystick(joy);
    }
    impl_->gamepads.clear();
    impl_->joysticks.clear();
    delete impl_;
    impl_ = nullptr;
}

void InputManager::scan_existing_controllers() {
    if (impl_ == nullptr) return;
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    if (ids == nullptr) return;
    for (int i = 0; i < count; ++i) open_device(ids[i]);
    SDL_free(ids);
}

void InputManager::open_device(std::uint32_t instance_id) {
    if (impl_ == nullptr) return;
    const auto id = static_cast<SDL_JoystickID>(instance_id);
    if (SDL_IsGamepad(id)) {
        if (impl_->gamepads.contains(id)) return;
        if (SDL_Gamepad *pad = SDL_OpenGamepad(id)) {
            impl_->gamepads.emplace(id, pad);
            const char *name = SDL_GetGamepadName(pad);
            std::cout << "[input] Gamepad connected: " << (name != nullptr ? name : "Unknown") << "\n";
        }
        return;
    }
    if (impl_->joysticks.contains(id)) return;
    if (SDL_Joystick *joy = SDL_OpenJoystick(id)) {
        impl_->joysticks.emplace(id, joy);
        const char *name = SDL_GetJoystickName(joy);
        std::cout << "[input] Generic controller connected: " << (name != nullptr ? name : "Unknown") << "\n";
    }
}

void InputManager::close_device(std::uint32_t instance_id) {
    if (impl_ == nullptr) return;
    const auto id = static_cast<SDL_JoystickID>(instance_id);
    if (auto it = impl_->gamepads.find(id); it != impl_->gamepads.end()) {
        SDL_CloseGamepad(it->second);
        impl_->gamepads.erase(it);
        std::cout << "[input] Gamepad disconnected\n";
    }
    if (auto it = impl_->joysticks.find(id); it != impl_->joysticks.end()) {
        SDL_CloseJoystick(it->second);
        impl_->joysticks.erase(it);
        std::cout << "[input] Generic controller disconnected\n";
    }
}

void InputManager::handle_sdl_event(const SDL_Event &event, SDL_Window *window) {
    switch (event.type) {
    case SDL_EVENT_QUIT:
        quit_requested_ = true;
        break;
    case SDL_EVENT_GAMEPAD_ADDED:
    case SDL_EVENT_JOYSTICK_ADDED:
        open_device(event.gdevice.which);
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
    case SDL_EVENT_JOYSTICK_REMOVED:
        close_device(event.gdevice.which);
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (event.wheel.y > 0.0f) wheel_up_frames_ = 4;
        else if (event.wheel.y < 0.0f) wheel_down_frames_ = 4;
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if (mouse_analog_) {
            mouse_accum_dx_ = std::clamp(mouse_accum_dx_ + event.motion.xrel * 0.05f, -1.0f, 1.0f);
            mouse_accum_dy_ = std::clamp(mouse_accum_dy_ + event.motion.yrel * 0.05f, -1.0f, 1.0f);
        }
        break;
    case SDL_EVENT_KEY_DOWN:
        if (!event.key.repeat) {
            if (event.key.scancode == SDL_SCANCODE_F11) toggle_fullscreen_ = true;
            if (event.key.scancode == SDL_SCANCODE_F5) toggle_30hz_lock_ = true;
            if (event.key.scancode == SDL_SCANCODE_M) {
                mouse_analog_ = !mouse_analog_;
                mouse_accum_dx_ = 0.0f;
                mouse_accum_dy_ = 0.0f;
                if (window != nullptr) SDL_SetWindowRelativeMouseMode(window, mouse_analog_);
                std::cout << "[input] Mouse analog mode: " << (mouse_analog_ ? "ON" : "OFF") << "\n";
            }
        }
        break;
    default:
        break;
    }
}

PadSnapshot InputManager::poll(SDL_Window *window) {
    (void)window;
    PadSnapshot snap{};
    snap.quit_requested = quit_requested_;
    snap.toggle_fullscreen = toggle_fullscreen_;
    snap.toggle_30hz_lock = toggle_30hz_lock_;
    toggle_fullscreen_ = false;
    toggle_30hz_lock_ = false;

    float stick_x = 0.0f;
    float stick_y = 0.0f;

    // 1. Mapped Gamepads (Xbox Series/One/360, DualSense/DualShock USB+BT, Switch Pro, 8BitDo, etc.)
    if (impl_ != nullptr) {
        for (const auto &[id, pad] : impl_->gamepads) {
            (void)id;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH)) snap.buttons |= psp_button::kCross;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST)) snap.buttons |= psp_button::kCircle;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_WEST)) snap.buttons |= psp_button::kSquare;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_NORTH)) snap.buttons |= psp_button::kTriangle;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP)) snap.buttons |= psp_button::kUp;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) snap.buttons |= psp_button::kDown;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) snap.buttons |= psp_button::kLeft;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) snap.buttons |= psp_button::kRight;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) ||
                SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 10000)
                snap.buttons |= psp_button::kLTrigger;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) ||
                SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 10000)
                snap.buttons |= psp_button::kRTrigger;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START)) snap.buttons |= psp_button::kStart;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK)) snap.buttons |= psp_button::kSelect;

            const float ax = normalize_axis(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX));
            const float ay = normalize_axis(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY));
            if (std::abs(ax) > std::abs(stick_x)) stick_x = ax;
            if (std::abs(ay) > std::abs(stick_y)) stick_y = ay;
        }

        // 2. Generic unmapped 3rd-party Bluetooth/HID joysticks
        for (const auto &[id, joy] : impl_->joysticks) {
            (void)id;
            const int nbtn = SDL_GetNumJoystickButtons(joy);
            if (nbtn > 0 && SDL_GetJoystickButton(joy, 0)) snap.buttons |= psp_button::kCross;
            if (nbtn > 1 && SDL_GetJoystickButton(joy, 1)) snap.buttons |= psp_button::kCircle;
            if (nbtn > 2 && SDL_GetJoystickButton(joy, 2)) snap.buttons |= psp_button::kSquare;
            if (nbtn > 3 && SDL_GetJoystickButton(joy, 3)) snap.buttons |= psp_button::kTriangle;
            if (nbtn > 4 && SDL_GetJoystickButton(joy, 4)) snap.buttons |= psp_button::kLTrigger;
            if (nbtn > 5 && SDL_GetJoystickButton(joy, 5)) snap.buttons |= psp_button::kRTrigger;
            if (nbtn > 6 && SDL_GetJoystickButton(joy, 6)) snap.buttons |= psp_button::kSelect;
            if (nbtn > 7 && SDL_GetJoystickButton(joy, 7)) snap.buttons |= psp_button::kStart;
            if (SDL_GetNumJoystickHats(joy) > 0) {
                const Uint8 hat = SDL_GetJoystickHat(joy, 0);
                if ((hat & SDL_HAT_UP) != 0) snap.buttons |= psp_button::kUp;
                if ((hat & SDL_HAT_DOWN) != 0) snap.buttons |= psp_button::kDown;
                if ((hat & SDL_HAT_LEFT) != 0) snap.buttons |= psp_button::kLeft;
                if ((hat & SDL_HAT_RIGHT) != 0) snap.buttons |= psp_button::kRight;
            }
            if (SDL_GetNumJoystickAxes(joy) >= 2) {
                const float ax = normalize_axis(SDL_GetJoystickAxis(joy, 0));
                const float ay = normalize_axis(SDL_GetJoystickAxis(joy, 1));
                if (std::abs(ax) > std::abs(stick_x)) stick_x = ax;
                if (std::abs(ay) > std::abs(stick_y)) stick_y = ay;
            }
        }
    }

    // 3. Keyboard mapping (WASD = Analog, Arrows = D-Pad, J/Z/Enter = Cross, K/X/Esc = Circle, U/C = Square, I/V = Triangle, Q/E = L/R, Space = Start, Tab = Select)
    const bool *keys = SDL_GetKeyboardState(nullptr);
    if (keys != nullptr) {
        if (keys[SDL_SCANCODE_UP]) snap.buttons |= psp_button::kUp;
        if (keys[SDL_SCANCODE_DOWN]) snap.buttons |= psp_button::kDown;
        if (keys[SDL_SCANCODE_LEFT]) snap.buttons |= psp_button::kLeft;
        if (keys[SDL_SCANCODE_RIGHT]) snap.buttons |= psp_button::kRight;
        if (keys[SDL_SCANCODE_J] || keys[SDL_SCANCODE_Z] || keys[SDL_SCANCODE_RETURN])
            snap.buttons |= psp_button::kCross;
        if (keys[SDL_SCANCODE_K] || keys[SDL_SCANCODE_X] || keys[SDL_SCANCODE_ESCAPE] || keys[SDL_SCANCODE_BACKSPACE])
            snap.buttons |= psp_button::kCircle;
        if (keys[SDL_SCANCODE_U] || keys[SDL_SCANCODE_C]) snap.buttons |= psp_button::kSquare;
        if (keys[SDL_SCANCODE_I] || keys[SDL_SCANCODE_V]) snap.buttons |= psp_button::kTriangle;
        if (keys[SDL_SCANCODE_Q] || keys[SDL_SCANCODE_LEFTBRACKET]) snap.buttons |= psp_button::kLTrigger;
        if (keys[SDL_SCANCODE_E] || keys[SDL_SCANCODE_RIGHTBRACKET]) snap.buttons |= psp_button::kRTrigger;
        if (keys[SDL_SCANCODE_SPACE]) snap.buttons |= psp_button::kStart;
        if (keys[SDL_SCANCODE_TAB] || keys[SDL_SCANCODE_RSHIFT]) snap.buttons |= psp_button::kSelect;

        if (keys[SDL_SCANCODE_A]) stick_x = -1.0f;
        if (keys[SDL_SCANCODE_D]) stick_x = 1.0f;
        if (keys[SDL_SCANCODE_W]) stick_y = -1.0f;
        if (keys[SDL_SCANCODE_S]) stick_y = 1.0f;
    }

    // 4. Mouse mapping (Left=Cross, Right=Circle, Middle=Triangle, Side X1/X2=L/R, Wheel=D-Pad Up/Down, M-toggle=Analog)
    const SDL_MouseButtonFlags mouse = SDL_GetMouseState(nullptr, nullptr);
    if ((mouse & SDL_BUTTON_LMASK) != 0) snap.buttons |= psp_button::kCross;
    if ((mouse & SDL_BUTTON_RMASK) != 0) snap.buttons |= psp_button::kCircle;
    if ((mouse & SDL_BUTTON_MMASK) != 0) snap.buttons |= psp_button::kTriangle;
    if ((mouse & SDL_BUTTON_X1MASK) != 0) snap.buttons |= psp_button::kLTrigger;
    if ((mouse & SDL_BUTTON_X2MASK) != 0) snap.buttons |= psp_button::kRTrigger;
    if (wheel_up_frames_ > 0) {
        --wheel_up_frames_;
        snap.buttons |= psp_button::kUp;
    }
    if (wheel_down_frames_ > 0) {
        --wheel_down_frames_;
        snap.buttons |= psp_button::kDown;
    }
    if (mouse_analog_) {
        if (std::abs(mouse_accum_dx_) > std::abs(stick_x)) stick_x = mouse_accum_dx_;
        if (std::abs(mouse_accum_dy_) > std::abs(stick_y)) stick_y = mouse_accum_dy_;
        mouse_accum_dx_ *= 0.85f;
        mouse_accum_dy_ *= 0.85f;
    }

    snap.lx = to_psp_axis(stick_x);
    snap.ly = to_psp_axis(stick_y);
    return snap;
}

std::string InputManager::active_controller_summary() const {
    if (impl_ == nullptr) return "Headless";
    if (!impl_->gamepads.empty()) {
        const char *name = SDL_GetGamepadName(impl_->gamepads.begin()->second);
        return name != nullptr ? name : "Gamepad";
    }
    if (!impl_->joysticks.empty()) {
        const char *name = SDL_GetJoystickName(impl_->joysticks.begin()->second);
        return name != nullptr ? name : "Controller";
    }
    return "Keyboard+Mouse";
}

#endif

} // namespace p2_psp
