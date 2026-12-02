#pragma once

#include <cstdint>
#include <string>

struct SDL_Window;
union SDL_Event;

namespace p2_psp {

namespace psp_button {
inline constexpr std::uint32_t kSelect = 0x000001u;
inline constexpr std::uint32_t kStart = 0x000008u;
inline constexpr std::uint32_t kUp = 0x000010u;
inline constexpr std::uint32_t kRight = 0x000020u;
inline constexpr std::uint32_t kDown = 0x000040u;
inline constexpr std::uint32_t kLeft = 0x000080u;
inline constexpr std::uint32_t kLTrigger = 0x000100u;
inline constexpr std::uint32_t kRTrigger = 0x000200u;
inline constexpr std::uint32_t kTriangle = 0x001000u;
inline constexpr std::uint32_t kCircle = 0x002000u;
inline constexpr std::uint32_t kCross = 0x004000u;
inline constexpr std::uint32_t kSquare = 0x008000u;
} // namespace psp_button

struct PadSnapshot {
    std::uint32_t buttons{};
    std::uint8_t lx{0x80u};
    std::uint8_t ly{0x80u};
    bool quit_requested{};
    bool toggle_fullscreen{};
    bool toggle_30hz_lock{};
};

class InputManager {
public:
    ~InputManager();

    void initialize(bool headless);
    void shutdown();

    void handle_sdl_event(const SDL_Event &event, SDL_Window *window);
    [[nodiscard]] PadSnapshot poll(SDL_Window *window);
    [[nodiscard]] std::string active_controller_summary() const;
    [[nodiscard]] bool mouse_analog_enabled() const noexcept { return mouse_analog_; }

private:
    void scan_existing_controllers();
    void open_device(std::uint32_t instance_id);
    void close_device(std::uint32_t instance_id);

    struct Impl;
    Impl *impl_{};
    bool mouse_analog_{};
    int wheel_up_frames_{};
    int wheel_down_frames_{};
    bool quit_requested_{};
    bool toggle_fullscreen_{};
    bool toggle_30hz_lock_{};
    float mouse_accum_dx_{};
    float mouse_accum_dy_{};
};

} // namespace p2_psp
