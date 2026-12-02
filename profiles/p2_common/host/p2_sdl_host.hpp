#pragma once

#include "p2_input.hpp"
#include "p2_postprocess.hpp"
#include "p2_soft_gpu.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

struct SDL_AudioStream;
struct SDL_Renderer;
struct SDL_Texture;
struct SDL_Window;

namespace p2_psp {

class SdlHost {
public:
    ~SdlHost();

    bool initialize(const std::string &title, double target_hz, psprecomp::GuestMemory &memory, bool headless);
    void shutdown();

    [[nodiscard]] bool active() const noexcept { return window_ != nullptr; }
    [[nodiscard]] bool headless() const noexcept { return headless_; }
    [[nodiscard]] bool quit_requested() const noexcept {
        return last_pad_.quit_requested || (max_frames_ > 0u && presented_frames_ >= max_frames_);
    }
    [[nodiscard]] std::uint64_t presented_frames() const noexcept { return presented_frames_; }
    [[nodiscard]] double measured_fps() const noexcept { return measured_fps_; }
    [[nodiscard]] SoftwareGpu &gpu() noexcept { return gpu_; }

    PadSnapshot poll_input();
    void present_frame(const psprecomp::GuestMemory &memory, std::uint32_t fb_addr, std::uint32_t stride,
        std::uint32_t format, std::uint32_t sync = 1u);
    void queue_audio(const std::int16_t *pcm_stereo, std::size_t frames);
    void queue_channel_audio(std::size_t channel, const std::int16_t *pcm_stereo, std::size_t frames);
    void mix_audio_stream(SDL_AudioStream *stream, int additional_bytes);
    void set_master_volume(int percent) noexcept;
    void set_muted(bool muted) noexcept;

private:
    struct AutoInputEvent {
        std::uint64_t start_frame{};
        std::uint64_t end_frame{};
        std::uint32_t buttons{};
    };

    void pump_events(bool force = false);
    void apply_auto_input(PadSnapshot &snap) const;
    void pace_subframe(std::chrono::steady_clock::time_point deadline, bool limit_fps);
    void render_and_present_pixels(const std::uint32_t *src_rgba);
    void update_title();
    void maybe_dump_frame(std::size_t non_black_pixels);

    struct DisplaySettings {
        int resolution_index{1}; // 0:480x272, 1:960x544, 2:1280x720, 3:1440x816, 4:1920x1080, 5:2560x1440
        bool fullscreen{false};
        int scaling_mode{0};   // 0:Aspect Fit, 1:Integer, 2:Stretch
        int texture_filter{0}; // 0:Nearest, 1:Linear, 2:FSR 1.0 Balanced, 3:FSR 1.0 Ultra Crisp
        int frame_gen{1};      // 0:Off, 1:Motion Smooth, 2:Blend Smooth
        int framerate_mode{0}; // 0:30 FPS, 1:60 FPS, 2:120 FPS, 3:Unlocked
        int sim_speed_mode{0}; // 0:1.0x Normal (30 Hz), 1:Unlocked
        bool vsync{true};
        bool show_fps_hud{true};
        int master_volume{100};
        bool muted{false};
        bool discord_rpc{true};
        std::string discord_app_id;
    };

    void load_config();
    void save_config() const;
    void apply_window_and_graphics(bool resize_window);
    void apply_framerate_setting();
    void adjust_menu_item(int index, int delta);
    void activate_menu_item(int index);
    void handle_overlay_mouse_click(float win_x, float win_y);
    void handle_overlay_mouse_move(float win_x, float win_y);
    void render_overlay();
    [[nodiscard]] std::string config_file_path() const;

    std::string base_title_{"Persona 2 (PSP)"};
    std::string dump_frame_path_;
    std::vector<AutoInputEvent> auto_inputs_;
    DisplaySettings settings_{};
    double target_hz_{30.0};
    bool lock_30hz_{true};
    bool headless_{true};
    bool fullscreen_{false};
    bool log_display_{false};
    bool settings_open_{false};
    bool eat_game_input_{false};
    int menu_cursor_{0};
    float ui_scale_{2.0f};
    float ui_logical_w_{480.0f};
    float ui_logical_h_{272.0f};
    std::chrono::steady_clock::time_point last_mouse_move_{};
    std::chrono::steady_clock::time_point last_pump_{};
    std::uint64_t max_frames_{};
    std::uint64_t presented_frames_{};
    bool dumped_non_black_{false};
    std::uint32_t last_fb_addr_{};
    bool last_fb_was_sync0_{false};

    SDL_Window *window_{};
    SDL_Renderer *renderer_{};
    SDL_Texture *texture_{};
    SDL_Texture *fsr_texture_{};
    int fsr_tex_w_{0};
    int fsr_tex_h_{0};
    SDL_AudioStream *audio_stream_{};

    SoftwareGpu gpu_;
    InputManager input_;
    PadSnapshot last_pad_{};
    std::vector<std::uint32_t> frame_rgba_;
    std::vector<std::uint32_t> prev_frame_rgba_;
    std::vector<std::uint32_t> interp_rgba_;
    std::vector<std::uint32_t> fsr_rgba_;
    bool have_prev_frame_{false};
    FrameInterpolator interpolator_;
    Fsr1Upscaler fsr_;

    struct AudioRing {
        static constexpr std::size_t kCapacityFrames = 22050u;
        std::array<std::int16_t, kCapacityFrames * 2u> pcm{};
        std::size_t read_pos{0u};
        std::size_t write_pos{0u};
        std::size_t count{0u};
    };
    static constexpr std::size_t kAudioChannels = 8u;

    std::chrono::steady_clock::time_point last_present_{};
    std::chrono::steady_clock::time_point fps_window_start_{};
    std::uint32_t fps_frames_{};
    double measured_fps_{};

    std::mutex audio_mutex_;
    std::array<AudioRing, kAudioChannels> audio_rings_{};
    int master_volume_{100};
    bool audio_muted_{false};
};

[[nodiscard]] SdlHost &sdl_host();

} // namespace p2_psp
