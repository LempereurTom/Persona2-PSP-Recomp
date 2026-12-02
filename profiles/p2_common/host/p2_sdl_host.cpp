#include "p2_sdl_host.hpp"
#include "p2_discord_rpc.hpp"

#if defined(P2_HAS_SDL3)
#include <SDL3/SDL.h>
#endif
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>

namespace p2_psp {
namespace {

constexpr std::uint32_t kGuestAudioRate = 44100u;
constexpr int kHostAudioOutRate = 48000;

struct ResolutionPreset {
    int w;
    int h;
    const char *label;
};

constexpr std::array<ResolutionPreset, 6> kResolutions{{
    {480, 272, "480x272 (1x Native)"},
    {960, 544, "960x544 (2x PSP)"},
    {1280, 720, "1280x720 (720p HD)"},
    {1440, 816, "1440x816 (3x PSP)"},
    {1920, 1080, "1920x1080 (1080p FHD)"},
    {2560, 1440, "2560x1440 (1440p QHD)"},
}};

constexpr int kTab0ItemCount = 13;
constexpr int kTab1ItemCount = 10;

constexpr std::array<const char *, kTab0ItemCount> kTab0Labels{{
    "GPU Backend",
    "Internal Res",
    "HD Textures",
    "2D xBRZ Filter",
    "Post Shader",
    "Window Res",
    "Window Mode",
    "Scaling",
    "Upscaler / FSR",
    "Frame Gen",
    "Display FPS",
    "Reset Defaults",
    "Resume Game",
}};

constexpr std::array<const char *, kTab1ItemCount> kTab1Labels{{
    "Game Sim Speed",
    "Fast Loading",
    "VSync",
    "FPS Overlay",
    "Audio Quality",
    "Audio Volume",
    "Mute Audio",
    "Discord RPC",
    "Reset Defaults",
    "Resume Game",
}};

constexpr float kPanelW = 434.0f;
constexpr float kPanelH = 264.0f;

[[nodiscard]] std::int64_t steady_now_ms() noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

[[nodiscard]] int wrap_index(int val, int delta, int count) noexcept {
    const int next = (val + delta) % count;
    return next < 0 ? next + count : next;
}

[[nodiscard]] const char *internal_res_label(int scale) noexcept {
    switch (scale) {
    case 1: return "1x (480x272)";
    case 2: return "2x (960x544)";
    case 4: return "4x (1920x1080)";
    case 3:
    default: return "3x (1440x816)";
    }
}

[[nodiscard]] const char *xbrz_label(int scale) noexcept {
    switch (scale) {
    case 2: return "2xBRZ (Crisp)";
    case 3: return "3xBRZ (Smooth)";
    case 4: return "4xBRZ (Ultra)";
    case 0:
    default: return "Off";
    }
}

[[nodiscard]] const char *shader_label(int preset) noexcept {
    switch (preset) {
    case 1: return "FXAA Smooth";
    case 2: return "Persona Vibrance";
    case 3: return "CRT Scanlines";
    case 4: return "Crisp Bloom";
    case 0:
    default: return "Off";
    }
}

[[nodiscard]] const char *scaling_label(int mode) noexcept {
    switch (mode) {
    case 1: return "Integer Scale";
    case 2: return "Stretch";
    case 0:
    default: return "Aspect Fit";
    }
}

[[nodiscard]] const char *upscaler_label(int mode) noexcept {
    switch (mode) {
    case 1: return "Linear (Smooth)";
    case 2: return "FSR 1.0 (Balanced)";
    case 3: return "FSR 1.0 (Ultra Crisp)";
    case 0:
    default: return "Nearest (Crisp)";
    }
}

[[nodiscard]] const char *frame_gen_label(int mode) noexcept {
    switch (mode) {
    case 0: return "Off";
    case 2: return "Blend Smooth";
    case 1:
    default: return "Motion Smooth (Auto)";
    }
}

[[nodiscard]] const char *framerate_label(int mode) noexcept {
    switch (mode) {
    case 1: return "60 FPS";
    case 2: return "120 FPS";
    case 3: return "Unlocked";
    case 0:
    default: return "30 FPS (Native)";
    }
}

[[nodiscard]] const char *framerate_title_tag(int mode) noexcept {
    switch (mode) {
    case 1: return "60 Hz";
    case 2: return "120 Hz";
    case 3: return "Unlocked";
    case 0:
    default: return "30 Hz";
    }
}

struct MenuLayout {
    float panel_x{};
    float panel_y{};
    float panel_w{kPanelW};
    float panel_h{kPanelH};
    float tab0_x{}, tab1_x{}, tab_y{}, tab_w{202.0f}, tab_h{15.0f};
    float row_x{};
    float row_y0{};
    float row_w{};
    float row_step{15.2f};
    float row_h{13.8f};
    float close_x{};
    float close_y{};
    float close_w{18.0f};
    float close_h{14.0f};
    float pill_x{};
    float pill_y{6.0f};
    float pill_w{116.0f};
    float pill_h{16.0f};
};

[[nodiscard]] MenuLayout compute_layout(float lw, float lh) noexcept {
    MenuLayout m{};
    m.panel_x = (lw - m.panel_w) * 0.5f;
    m.panel_y = (lh - m.panel_h) * 0.5f;
    m.tab0_x = m.panel_x + 12.0f;
    m.tab1_x = m.panel_x + 220.0f;
    m.tab_y = m.panel_y + 25.0f;
    m.row_x = m.panel_x + 12.0f;
    m.row_y0 = m.panel_y + 44.0f;
    m.row_w = m.panel_w - 24.0f;
    m.close_x = m.panel_x + m.panel_w - 26.0f;
    m.close_y = m.panel_y + 5.0f;
    m.pill_x = std::max(6.0f, lw - m.pill_w - 6.0f);
    return m;
}

[[nodiscard]] bool point_in_rect(float px, float py, float x, float y, float w, float h) noexcept {
    return px >= x && px <= (x + w) && py >= y && py <= (y + h);
}

std::string trim_copy(const std::string &s) {
    std::size_t b = 0u;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    std::size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1u]))) --e;
    return s.substr(b, e - b);
}

void blend_frames_rgba(
    const std::uint32_t *prev, const std::uint32_t *curr, std::size_t count, float t, std::vector<std::uint32_t> &out) {
    out.resize(count);
    const int wb = std::clamp(static_cast<int>(t * 256.0f + 0.5f), 0, 256);
    const int wa = 256 - wb;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint32_t a = prev[i];
        const std::uint32_t b = curr[i];
        const std::uint32_t r = ((a & 0xFFu) * wa + (b & 0xFFu) * wb) >> 8u;
        const std::uint32_t g = (((a >> 8u) & 0xFFu) * wa + ((b >> 8u) & 0xFFu) * wb) >> 8u;
        const std::uint32_t bl = (((a >> 16u) & 0xFFu) * wa + ((b >> 16u) & 0xFFu) * wb) >> 8u;
        out[i] = r | (g << 8u) | (bl << 16u) | 0xFF000000u;
    }
}

void sleep_until_precise(std::chrono::steady_clock::time_point deadline) {
    using Clock = std::chrono::steady_clock;
    for (;;) {
        const auto now = Clock::now();
        if (now >= deadline) break;
        const auto rem = deadline - now;
        if (rem > std::chrono::milliseconds(2)) {
            std::this_thread::sleep_for(rem - std::chrono::microseconds(1800));
        } else {
            std::this_thread::yield();
        }
    }
}

void write_ppm_rgba(const std::string &path, int w, int h, const std::uint32_t *rgba) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return;
    out << "P6\n" << w << ' ' << h << "\n255\n";
    const std::size_t total = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    for (std::size_t i = 0; i < total; ++i) {
        const std::uint32_t px = rgba[i];
        const char rgb[3] = {
            static_cast<char>(px & 0xFFu),
            static_cast<char>((px >> 8u) & 0xFFu),
            static_cast<char>((px >> 16u) & 0xFFu),
        };
        out.write(rgb, 3);
    }
}

} // namespace

SdlHost &sdl_host() {
    static SdlHost instance;
    return instance;
}

SdlHost::~SdlHost() {
    shutdown();
}

void SdlHost::note_disc_io() noexcept {
    last_disc_io_ms_.store(steady_now_ms(), std::memory_order_relaxed);
}

bool SdlHost::is_fast_loading() const noexcept {
    if (!settings_.fast_loading || settings_open_) return false;
    const std::int64_t now = steady_now_ms();
    const std::int64_t disc_age = now - last_disc_io_ms_.load(std::memory_order_relaxed);
    if (disc_age >= 0 && disc_age <= 350) return true;
    return black_frame_streak_ >= 4u;
}

std::string SdlHost::config_file_path() const {
#if defined(P2_HAS_SDL3)
    if (const char *base = SDL_GetBasePath(); base != nullptr && base[0] != '\0') {
        return std::string(base) + "p2_config.ini";
    }
#endif
    return "p2_config.ini";
}

void SdlHost::load_config() {
    settings_ = DisplaySettings{};
    std::string path = config_file_path();
    std::ifstream in(path);
#if defined(P2_HAS_SDL3)
    if (!in) {
        if (char *pref = SDL_GetPrefPath("Persona2Recomp", "Persona2")) {
            const std::string pref_path = std::string(pref) + "p2_config.ini";
            SDL_free(pref);
            in.open(pref_path);
        }
    }
#endif
    if (!in) return;

    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim_copy(line.substr(0u, eq));
        const std::string val_str = trim_copy(line.substr(eq + 1u));
        const int val = std::atoi(val_str.c_str());
        if (key == "resolution_index") settings_.resolution_index = std::clamp(val, 0, static_cast<int>(kResolutions.size()) - 1);
        else if (key == "fullscreen") settings_.fullscreen = (val != 0);
        else if (key == "scaling_mode") settings_.scaling_mode = std::clamp(val, 0, 2);
        else if (key == "texture_filter") settings_.texture_filter = std::clamp(val, 0, 3);
        else if (key == "frame_gen") settings_.frame_gen = std::clamp(val, 0, 2);
        else if (key == "framerate_mode") settings_.framerate_mode = std::clamp(val, 0, 3);
        else if (key == "sim_speed_mode") settings_.sim_speed_mode = std::clamp(val, 0, 1);
        else if (key == "vsync") settings_.vsync = (val != 0);
        else if (key == "show_fps_hud") settings_.show_fps_hud = (val != 0);
        else if (key == "master_volume") settings_.master_volume = std::clamp(val, 0, 100);
        else if (key == "muted") settings_.muted = (val != 0);
        else if (key == "discord_rpc") settings_.discord_rpc = (val != 0);
        else if (key == "discord_app_id") settings_.discord_app_id = val_str;
        else if (key == "gpu_backend") settings_.gpu_backend = std::clamp(val, 0, 1);
        else if (key == "internal_scale") settings_.internal_scale = std::clamp(val, 1, 4);
        else if (key == "hd_textures") settings_.hd_textures = (val != 0);
        else if (key == "xbrz_scale") {
            settings_.xbrz_scale = (val == 2 || val == 3 || val == 4) ? val : 0;
        }
        else if (key == "shader_preset") settings_.shader_preset = std::clamp(val, 0, 4);
        else if (key == "fast_loading") settings_.fast_loading = (val != 0);
        else if (key == "audio_quality") settings_.audio_quality = std::clamp(val, 0, 1);
    }
}

void SdlHost::save_config() const {
    if (headless_) return;
    std::string path = config_file_path();
    std::ofstream out(path, std::ios::trunc);
#if defined(P2_HAS_SDL3)
    if (!out) {
        if (char *pref = SDL_GetPrefPath("Persona2Recomp", "Persona2")) {
            path = std::string(pref) + "p2_config.ini";
            SDL_free(pref);
            out.open(path, std::ios::trunc);
        }
    }
#endif
    if (!out) return;
    out << "resolution_index=" << settings_.resolution_index << "\n"
        << "fullscreen=" << (settings_.fullscreen ? 1 : 0) << "\n"
        << "scaling_mode=" << settings_.scaling_mode << "\n"
        << "texture_filter=" << settings_.texture_filter << "\n"
        << "frame_gen=" << settings_.frame_gen << "\n"
        << "framerate_mode=" << settings_.framerate_mode << "\n"
        << "sim_speed_mode=" << settings_.sim_speed_mode << "\n"
        << "vsync=" << (settings_.vsync ? 1 : 0) << "\n"
        << "show_fps_hud=" << (settings_.show_fps_hud ? 1 : 0) << "\n"
        << "master_volume=" << settings_.master_volume << "\n"
        << "muted=" << (settings_.muted ? 1 : 0) << "\n"
        << "discord_rpc=" << (settings_.discord_rpc ? 1 : 0) << "\n"
        << "discord_app_id=" << settings_.discord_app_id << "\n"
        << "gpu_backend=" << settings_.gpu_backend << "\n"
        << "internal_scale=" << settings_.internal_scale << "\n"
        << "hd_textures=" << (settings_.hd_textures ? 1 : 0) << "\n"
        << "xbrz_scale=" << settings_.xbrz_scale << "\n"
        << "shader_preset=" << settings_.shader_preset << "\n"
        << "fast_loading=" << (settings_.fast_loading ? 1 : 0) << "\n"
        << "audio_quality=" << settings_.audio_quality << "\n";
}

void SdlHost::apply_framerate_setting() {
    switch (settings_.framerate_mode) {
    case 1:
        target_hz_ = 60.0;
        lock_30hz_ = true;
        break;
    case 2:
        target_hz_ = 120.0;
        lock_30hz_ = true;
        break;
    case 3:
        target_hz_ = 60.0;
        lock_30hz_ = false;
        break;
    case 0:
    default:
        target_hz_ = 30.0;
        lock_30hz_ = true;
        break;
    }
    last_present_ = std::chrono::steady_clock::now();
    update_title();
}

void SdlHost::install_gpu_sinks() {
    if (memory_ == nullptr) return;
    if (hw_gpu_active_ && d3d11_gpu_.active()) {
        gpu_.set_rasterize(false);
        gpu_.ge().set_draw_sink([this](const gpu::DrawCall &call) {
            if (memory_ != nullptr) d3d11_gpu_.apply_draw(*memory_, call);
        });
        gpu_.ge().set_transfer_sink([this](const gpu::BlockTransfer &transfer) {
            if (memory_ != nullptr) {
                gpu_.apply_transfer(*memory_, transfer);
                d3d11_gpu_.apply_transfer(*memory_, transfer);
            }
        });
    } else {
        const bool sw_rast = (texture_ != nullptr) || !dump_frame_path_.empty();
        gpu_.attach(*memory_, sw_rast);
    }
}

void SdlHost::ensure_active_gpu_backend() {
#if defined(P2_HAS_SDL3)
    if (window_ == nullptr || headless_) return;
    const bool want_hw = (settings_.gpu_backend == 1) && (std::getenv("P2_SW_GPU") == nullptr);

    gpu::HwGpuSettings hw_cfg{};
    hw_cfg.internal_scale = settings_.internal_scale;
    hw_cfg.xbrz_scale = settings_.xbrz_scale;
    hw_cfg.shader_preset = settings_.shader_preset;
    hw_cfg.scaling_mode = settings_.scaling_mode;
    hw_cfg.texture_filter = settings_.texture_filter;
    hw_cfg.hd_textures = settings_.hd_textures;
    hw_cfg.vsync = settings_.vsync;

    if (want_hw) {
        if (!d3d11_gpu_.active()) {
            if (fsr_texture_ != nullptr) { SDL_DestroyTexture(fsr_texture_); fsr_texture_ = nullptr; }
            if (texture_ != nullptr) { SDL_DestroyTexture(texture_); texture_ = nullptr; }
            if (renderer_ != nullptr) { SDL_DestroyRenderer(renderer_); renderer_ = nullptr; }
            fsr_tex_w_ = 0;
            fsr_tex_h_ = 0;
            if (d3d11_gpu_.initialize(window_, base_title_, hw_cfg)) {
                hw_gpu_active_ = true;
            } else {
                hw_gpu_active_ = false;
                settings_.gpu_backend = 0;
            }
        } else {
            d3d11_gpu_.update_settings(hw_cfg);
            hw_gpu_active_ = true;
        }
    }

    if (!hw_gpu_active_) {
        if (d3d11_gpu_.active()) d3d11_gpu_.shutdown();
        if (renderer_ == nullptr) {
            renderer_ = SDL_CreateRenderer(window_, nullptr);
            if (renderer_ != nullptr) {
                texture_ = SDL_CreateTexture(
                    renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, kPspWidth, kPspHeight);
            }
        }
    }

    install_gpu_sinks();
#endif
}

void SdlHost::apply_window_and_graphics(bool resize_window) {
#if !defined(P2_HAS_SDL3)
    (void)resize_window;
#else
    if (window_ != nullptr) {
        fullscreen_ = settings_.fullscreen;
        SDL_SetWindowFullscreen(window_, settings_.fullscreen);
        if (resize_window && !settings_.fullscreen) {
            const auto &preset = kResolutions[static_cast<std::size_t>(settings_.resolution_index)];
            SDL_SetWindowSize(window_, preset.w, preset.h);
            SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        }
    }
    ensure_active_gpu_backend();
    if (texture_ != nullptr) {
        SDL_SetTextureScaleMode(texture_, settings_.texture_filter == 0 ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
    }
    if (renderer_ != nullptr) {
        SDL_SetRenderVSync(renderer_, settings_.vsync ? 1 : 0);
    }
    set_master_volume(settings_.master_volume);
    set_muted(settings_.muted || (std::getenv("P2_MUTE") != nullptr));
    {
        std::lock_guard<std::mutex> lock(audio_mutex_);
        audio_quality_ = settings_.audio_quality;
    }
    discord_presence().set_app_id(settings_.discord_app_id);
    discord_presence().set_enabled(settings_.discord_rpc);
    update_title();
#endif
}

bool SdlHost::initialize(const std::string &title, double target_hz, psprecomp::GuestMemory &memory, bool headless) {
    shutdown();
    base_title_ = title;
    memory_ = &memory;
    headless_ = headless;
    log_display_ = std::getenv("P2_LOG_DISPLAY") != nullptr;
    settings_open_ = false;
    eat_game_input_ = false;
    have_prev_frame_ = false;
    menu_tab_ = 0;
    menu_cursor_ = 0;
    black_frame_streak_ = 0u;
    last_disc_io_ms_.store(0, std::memory_order_relaxed);
    last_active_audio_ms_.store(0, std::memory_order_relaxed);

    dump_frame_path_.clear();
    if (const char *dump_env = std::getenv("P2_DUMP_FRAME"); dump_env != nullptr && dump_env[0] != '\0') {
        dump_frame_path_ = dump_env;
    }
    max_frames_ = 0u;
    if (const char *max_env = std::getenv("P2_MAX_FRAMES"); max_env != nullptr && max_env[0] != '\0') {
        max_frames_ = std::strtoull(max_env, nullptr, 10);
    }
    auto_inputs_.clear();
    if (const char *auto_env = std::getenv("P2_AUTO_INPUT"); auto_env != nullptr && auto_env[0] != '\0') {
        std::stringstream ss(auto_env);
        std::string item;
        while (std::getline(ss, item, ',')) {
            const auto colon = item.find(':');
            if (colon == std::string::npos) continue;
            const std::string range = item.substr(0, colon);
            std::string btn = item.substr(colon + 1);
            std::transform(btn.begin(), btn.end(), btn.begin(), [](unsigned char c) { return std::tolower(c); });
            const auto dash = range.find('-');
            const std::uint64_t s = std::strtoull(range.substr(0, dash).c_str(), nullptr, 10);
            const std::uint64_t e = dash == std::string::npos ? (s + 4u) : std::strtoull(range.substr(dash + 1).c_str(), nullptr, 10);
            std::uint32_t mask = 0u;
            if (btn == "cross" || btn == "x") mask = psp_button::kCross;
            else if (btn == "circle" || btn == "o") mask = psp_button::kCircle;
            else if (btn == "square") mask = psp_button::kSquare;
            else if (btn == "triangle") mask = psp_button::kTriangle;
            else if (btn == "start") mask = psp_button::kStart;
            else if (btn == "select") mask = psp_button::kSelect;
            else if (btn == "up") mask = psp_button::kUp;
            else if (btn == "down") mask = psp_button::kDown;
            else if (btn == "left") mask = psp_button::kLeft;
            else if (btn == "right") mask = psp_button::kRight;
            else if (btn == "l") mask = psp_button::kLTrigger;
            else if (btn == "r") mask = psp_button::kRTrigger;
            if (mask != 0u) auto_inputs_.push_back({s, e, mask});
        }
    }
    presented_frames_ = 0u;
    dumped_non_black_ = false;
    fps_frames_ = 0u;
    measured_fps_ = 0.0;
    const auto init_now = std::chrono::steady_clock::now();
    last_present_ = init_now;
    fps_window_start_ = init_now;
    last_ui_activity_ = init_now;
    last_pump_ = init_now - std::chrono::milliseconds(10);

#if !defined(P2_HAS_SDL3)
    target_hz_ = target_hz > 1.0 ? target_hz : 30.0;
    lock_30hz_ = std::getenv("P2_UNLOCK_FPS") == nullptr;
    headless_ = true;
    gpu_.attach(memory, !dump_frame_path_.empty());
    input_.initialize(true);
    return true;
#else
    if (headless_) {
        target_hz_ = target_hz > 1.0 ? target_hz : 30.0;
        lock_30hz_ = std::getenv("P2_UNLOCK_FPS") == nullptr;
        gpu_.attach(memory, !dump_frame_path_.empty());
        input_.initialize(true);
        return true;
    }

    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_SWITCH, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_XBOX, "1");

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK)) {
        std::cerr << "[sdl] SDL_Init failed (" << SDL_GetError() << "); running headless\n";
        headless_ = true;
        gpu_.attach(memory, !dump_frame_path_.empty());
        input_.initialize(true);
        return false;
    }

    load_config();
    if (target_hz >= 55.0 && settings_.framerate_mode == 0) settings_.framerate_mode = 1;
    if (std::getenv("P2_UNLOCK_FPS") != nullptr) {
        settings_.framerate_mode = 3;
        settings_.sim_speed_mode = 1;
    }
    if (std::getenv("P2_SW_GPU") != nullptr) {
        settings_.gpu_backend = 0;
    }
    if (const char *scale_env = std::getenv("P2_INTERNAL_SCALE"); scale_env != nullptr && scale_env[0] != '\0') {
        settings_.internal_scale = std::clamp(std::atoi(scale_env), 1, 4);
    }
    if (const char *xbrz_env = std::getenv("P2_XBRZ"); xbrz_env != nullptr && xbrz_env[0] != '\0') {
        const int xv = std::atoi(xbrz_env);
        settings_.xbrz_scale = (xv == 2 || xv == 3 || xv == 4) ? xv : 0;
    }
    if (const char *shader_env = std::getenv("P2_SHADER"); shader_env != nullptr && shader_env[0] != '\0') {
        settings_.shader_preset = std::clamp(std::atoi(shader_env), 0, 4);
    }
    if (const char *tab_env = std::getenv("P2_OPEN_SETTINGS_TAB"); tab_env != nullptr && tab_env[0] != '\0') {
        settings_open_ = true;
        menu_tab_ = std::clamp(std::atoi(tab_env), 0, 1);
    }

    const auto &preset = kResolutions[static_cast<std::size_t>(settings_.resolution_index)];
    window_ = SDL_CreateWindow((base_title_ + " [30 Hz]").c_str(), preset.w, preset.h, SDL_WINDOW_RESIZABLE);
    if (window_ == nullptr) {
        std::cerr << "[sdl] SDL_CreateWindow failed (" << SDL_GetError() << "); running headless\n";
        shutdown();
        headless_ = true;
        gpu_.attach(memory, !dump_frame_path_.empty());
        input_.initialize(true);
        return false;
    }
#if defined(_WIN32)
    if (HWND hwnd = static_cast<HWND>(
            SDL_GetPointerProperty(SDL_GetWindowProperties(window_), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr))) {
        const HINSTANCE hinst = GetModuleHandleW(nullptr);
        if (HICON big_ico = LoadIconW(hinst, MAKEINTRESOURCEW(1))) {
            SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big_ico));
            SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(big_ico));
        }
    }
#endif

    if (std::getenv("P2_MUTE") == nullptr) {
        SDL_AudioSpec spec{};
        spec.format = SDL_AUDIO_F32;
        spec.channels = 2;
        spec.freq = kHostAudioOutRate;
        const auto audio_cb = [](void *userdata, SDL_AudioStream *stream, int additional_amount, int /*total_amount*/) {
            if (userdata != nullptr) {
                static_cast<SdlHost *>(userdata)->mix_audio_stream(stream, additional_amount);
            }
        };
        audio_stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, +audio_cb, this);
        if (audio_stream_ != nullptr) SDL_ResumeAudioStreamDevice(audio_stream_);
    }

    input_.initialize(false);
    apply_window_and_graphics(false);
    apply_framerate_setting();

    std::cout << "[sdl] Window " << preset.w << "x" << preset.h << " ready ("
              << (hw_gpu_active_ ? "Hardware D3D11" : "Software CPU")
              << ", " << settings_.internal_scale << "x Res, "
              << framerate_title_tag(settings_.framerate_mode)
              << ", Press F1 for Settings, Input: " << input_.active_controller_summary() << ")\n";
    return true;
#endif
}

void SdlHost::shutdown() {
    discord_presence().shutdown();
    input_.shutdown();
    hw_gpu_active_ = false;
    d3d11_gpu_.shutdown();
#if defined(P2_HAS_SDL3)
    if (audio_stream_ != nullptr) {
        SDL_DestroyAudioStream(audio_stream_);
        audio_stream_ = nullptr;
    }
    if (fsr_texture_ != nullptr) {
        SDL_DestroyTexture(fsr_texture_);
        fsr_texture_ = nullptr;
    }
    fsr_tex_w_ = 0;
    fsr_tex_h_ = 0;
    if (texture_ != nullptr) {
        SDL_DestroyTexture(texture_);
        texture_ = nullptr;
    }
    if (renderer_ != nullptr) {
        SDL_DestroyRenderer(renderer_);
        renderer_ = nullptr;
    }
    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
    if (!headless_) SDL_Quit();
#endif
    memory_ = nullptr;
    headless_ = true;
}

int SdlHost::current_tab_item_count() const noexcept {
    return menu_tab_ == 0 ? kTab0ItemCount : kTab1ItemCount;
}

void SdlHost::adjust_menu_item(int index, int delta) {
    bool changed = true;
    bool resize_win = false;
    if (menu_tab_ == 0) {
        switch (index) {
        case 0:
            settings_.gpu_backend = wrap_index(settings_.gpu_backend, delta, 2);
            break;
        case 1:
            settings_.internal_scale = std::clamp(wrap_index(settings_.internal_scale - 1, delta, 4) + 1, 1, 4);
            break;
        case 2:
            settings_.hd_textures = !settings_.hd_textures;
            break;
        case 3: {
            constexpr std::array<int, 4> kXbrzOrder{0, 2, 3, 4};
            int pos = 0;
            for (int k = 0; k < 4; ++k) {
                if (kXbrzOrder[static_cast<std::size_t>(k)] == settings_.xbrz_scale) pos = k;
            }
            settings_.xbrz_scale = kXbrzOrder[static_cast<std::size_t>(wrap_index(pos, delta, 4))];
            break;
        }
        case 4:
            settings_.shader_preset = wrap_index(settings_.shader_preset, delta, 5);
            break;
        case 5:
            settings_.resolution_index = wrap_index(settings_.resolution_index, delta, static_cast<int>(kResolutions.size()));
            settings_.fullscreen = false;
            resize_win = true;
            break;
        case 6:
            settings_.fullscreen = !settings_.fullscreen;
            break;
        case 7:
            settings_.scaling_mode = wrap_index(settings_.scaling_mode, delta, 3);
            break;
        case 8:
            settings_.texture_filter = wrap_index(settings_.texture_filter, delta, 4);
            break;
        case 9:
            settings_.frame_gen = wrap_index(settings_.frame_gen, delta, 3);
            break;
        case 10:
            settings_.framerate_mode = wrap_index(settings_.framerate_mode, delta, 4);
            break;
        case 11:
            settings_ = DisplaySettings{};
            resize_win = true;
            break;
        case 12:
            settings_open_ = false;
            eat_game_input_ = true;
            last_ui_activity_ = std::chrono::steady_clock::now();
            changed = false;
            break;
        default:
            changed = false;
            break;
        }
    } else {
        switch (index) {
        case 0:
            settings_.sim_speed_mode = wrap_index(settings_.sim_speed_mode, delta, 2);
            break;
        case 1:
            settings_.fast_loading = !settings_.fast_loading;
            break;
        case 2:
            settings_.vsync = !settings_.vsync;
            break;
        case 3:
            settings_.show_fps_hud = !settings_.show_fps_hud;
            break;
        case 4:
            settings_.audio_quality = wrap_index(settings_.audio_quality, delta, 2);
            break;
        case 5:
            settings_.master_volume = std::clamp(settings_.master_volume + delta * 10, 0, 100);
            if (settings_.master_volume > 0 && settings_.muted && delta > 0) settings_.muted = false;
            break;
        case 6:
            settings_.muted = !settings_.muted;
            break;
        case 7:
            settings_.discord_rpc = !settings_.discord_rpc;
            break;
        case 8:
            settings_ = DisplaySettings{};
            resize_win = true;
            break;
        case 9:
            settings_open_ = false;
            eat_game_input_ = true;
            last_ui_activity_ = std::chrono::steady_clock::now();
            changed = false;
            break;
        default:
            changed = false;
            break;
        }
    }
    if (changed) {
        apply_window_and_graphics(resize_win);
        apply_framerate_setting();
        save_config();
    }
}

void SdlHost::activate_menu_item(int index) {
    const int close_idx = current_tab_item_count() - 1;
    if (index == close_idx) {
        settings_open_ = false;
        eat_game_input_ = true;
        last_ui_activity_ = std::chrono::steady_clock::now();
        return;
    }
    adjust_menu_item(index, 1);
}

void SdlHost::handle_overlay_mouse_move(float win_x, float win_y) {
#if !defined(P2_HAS_SDL3)
    (void)win_x; (void)win_y;
#else
    if (!settings_open_) return;
    float rx = win_x, ry = win_y;
    if (renderer_ != nullptr) {
        SDL_RenderCoordinatesFromWindow(renderer_, win_x, win_y, &rx, &ry);
    } else if (window_ != nullptr) {
        int ww = 1, wh = 1, pw = 1, ph = 1;
        SDL_GetWindowSize(window_, &ww, &wh);
        SDL_GetWindowSizeInPixels(window_, &pw, &ph);
        rx = (ww > 0) ? (win_x * static_cast<float>(pw) / static_cast<float>(ww)) : win_x;
        ry = (wh > 0) ? (win_y * static_cast<float>(ph) / static_cast<float>(wh)) : win_y;
    }
    const float lx = rx / std::max(ui_scale_, 1.0f);
    const float ly = ry / std::max(ui_scale_, 1.0f);
    const MenuLayout m = compute_layout(ui_logical_w_, ui_logical_h_);
    const int count = current_tab_item_count();
    for (int i = 0; i < count; ++i) {
        const float y = m.row_y0 + static_cast<float>(i) * m.row_step;
        if (point_in_rect(lx, ly, m.row_x, y, m.row_w, m.row_h)) {
            menu_cursor_ = i;
            return;
        }
    }
#endif
}

void SdlHost::handle_overlay_mouse_click(float win_x, float win_y) {
#if !defined(P2_HAS_SDL3)
    (void)win_x; (void)win_y;
#else
    float rx = win_x, ry = win_y;
    if (renderer_ != nullptr) {
        SDL_RenderCoordinatesFromWindow(renderer_, win_x, win_y, &rx, &ry);
    } else if (window_ != nullptr) {
        int ww = 1, wh = 1, pw = 1, ph = 1;
        SDL_GetWindowSize(window_, &ww, &wh);
        SDL_GetWindowSizeInPixels(window_, &pw, &ph);
        rx = (ww > 0) ? (win_x * static_cast<float>(pw) / static_cast<float>(ww)) : win_x;
        ry = (wh > 0) ? (win_y * static_cast<float>(ph) / static_cast<float>(wh)) : win_y;
    } else {
        return;
    }
    const float lx = rx / std::max(ui_scale_, 1.0f);
    const float ly = ry / std::max(ui_scale_, 1.0f);
    const MenuLayout m = compute_layout(ui_logical_w_, ui_logical_h_);

    if (!settings_open_) {
        if (point_in_rect(lx, ly, m.pill_x, m.pill_y, m.pill_w, m.pill_h)) {
            settings_open_ = true;
            eat_game_input_ = true;
            menu_cursor_ = std::min(menu_cursor_, current_tab_item_count() - 1);
        }
        return;
    }

    if (point_in_rect(lx, ly, m.close_x, m.close_y, m.close_w, m.close_h) ||
        !point_in_rect(lx, ly, m.panel_x, m.panel_y, m.panel_w, m.panel_h)) {
        settings_open_ = false;
        eat_game_input_ = true;
        last_ui_activity_ = std::chrono::steady_clock::now();
        return;
    }

    if (point_in_rect(lx, ly, m.tab0_x, m.tab_y, m.tab_w, m.tab_h)) {
        menu_tab_ = 0;
        menu_cursor_ = 0;
        return;
    }
    if (point_in_rect(lx, ly, m.tab1_x, m.tab_y, m.tab_w, m.tab_h)) {
        menu_tab_ = 1;
        menu_cursor_ = 0;
        return;
    }

    const int count = current_tab_item_count();
    const int action_start = count - 2;
    for (int i = 0; i < count; ++i) {
        const float y = m.row_y0 + static_cast<float>(i) * m.row_step;
        if (point_in_rect(lx, ly, m.row_x, y, m.row_w, m.row_h)) {
            menu_cursor_ = i;
            if (i < action_start) {
                const float mid = m.row_x + 300.0f;
                adjust_menu_item(i, (lx >= m.row_x + 170.0f && lx < mid) ? -1 : 1);
            } else {
                activate_menu_item(i);
            }
            return;
        }
    }
#endif
}

void SdlHost::pump_events(bool force) {
#if !defined(P2_HAS_SDL3)
    (void)force;
#else
    if (window_ == nullptr) return;
    const auto now = std::chrono::steady_clock::now();
    if (!force && (now - last_pump_) < std::chrono::milliseconds(2)) {
        return;
    }
    last_pump_ = now;

    SDL_Event ev{};
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_EVENT_MOUSE_MOTION) {
            last_ui_activity_ = now;
            handle_overlay_mouse_move(ev.motion.x, ev.motion.y);
            if (!settings_open_) input_.handle_sdl_event(ev, window_);
            continue;
        }
        if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) {
            last_ui_activity_ = now;
            const bool was_open = settings_open_;
            handle_overlay_mouse_click(ev.button.x, ev.button.y);
            if (!was_open && !settings_open_) input_.handle_sdl_event(ev, window_);
            continue;
        }
        if (ev.type == SDL_EVENT_KEY_DOWN) {
            if ((ev.key.key == SDLK_F1 || ev.key.key == SDLK_F10) && !ev.key.repeat) {
                settings_open_ = !settings_open_;
                eat_game_input_ = true;
                last_ui_activity_ = now;
                menu_cursor_ = std::min(menu_cursor_, current_tab_item_count() - 1);
                continue;
            }
            if (settings_open_) {
                const int count = current_tab_item_count();
                switch (ev.key.key) {
                case SDLK_ESCAPE:
                case SDLK_BACKSPACE:
                    settings_open_ = false;
                    eat_game_input_ = true;
                    last_ui_activity_ = now;
                    break;
                case SDLK_TAB:
                case SDLK_Q:
                case SDLK_E:
                    menu_tab_ = (menu_tab_ == 0) ? 1 : 0;
                    menu_cursor_ = 0;
                    break;
                case SDLK_UP:
                case SDLK_W:
                    menu_cursor_ = wrap_index(menu_cursor_, -1, count);
                    break;
                case SDLK_DOWN:
                case SDLK_S:
                    menu_cursor_ = wrap_index(menu_cursor_, 1, count);
                    break;
                case SDLK_LEFT:
                case SDLK_A:
                    adjust_menu_item(menu_cursor_, -1);
                    break;
                case SDLK_RIGHT:
                case SDLK_D:
                    adjust_menu_item(menu_cursor_, 1);
                    break;
                case SDLK_RETURN:
                case SDLK_KP_ENTER:
                case SDLK_SPACE:
                    activate_menu_item(menu_cursor_);
                    break;
                default:
                    break;
                }
                continue;
            }
        }
        if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
            if (ev.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE) {
                settings_open_ = !settings_open_;
                eat_game_input_ = true;
                last_ui_activity_ = now;
                continue;
            }
            if (settings_open_) {
                const int count = current_tab_item_count();
                switch (ev.gbutton.button) {
                case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
                case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
                    menu_tab_ = (menu_tab_ == 0) ? 1 : 0;
                    menu_cursor_ = 0;
                    break;
                case SDL_GAMEPAD_BUTTON_DPAD_UP:
                    menu_cursor_ = wrap_index(menu_cursor_, -1, count);
                    break;
                case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
                    menu_cursor_ = wrap_index(menu_cursor_, 1, count);
                    break;
                case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
                    adjust_menu_item(menu_cursor_, -1);
                    break;
                case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
                    adjust_menu_item(menu_cursor_, 1);
                    break;
                case SDL_GAMEPAD_BUTTON_SOUTH:
                    activate_menu_item(menu_cursor_);
                    break;
                case SDL_GAMEPAD_BUTTON_EAST:
                case SDL_GAMEPAD_BUTTON_BACK:
                    settings_open_ = false;
                    eat_game_input_ = true;
                    last_ui_activity_ = now;
                    break;
                default:
                    break;
                }
                continue;
            }
        }
        if (ev.type == SDL_EVENT_JOYSTICK_HAT_MOTION && settings_open_) {
            const int count = current_tab_item_count();
            if ((ev.jhat.value & SDL_HAT_UP) != 0u) menu_cursor_ = wrap_index(menu_cursor_, -1, count);
            else if ((ev.jhat.value & SDL_HAT_DOWN) != 0u) menu_cursor_ = wrap_index(menu_cursor_, 1, count);
            else if ((ev.jhat.value & SDL_HAT_LEFT) != 0u) adjust_menu_item(menu_cursor_, -1);
            else if ((ev.jhat.value & SDL_HAT_RIGHT) != 0u) adjust_menu_item(menu_cursor_, 1);
            continue;
        }
        if (ev.type == SDL_EVENT_WINDOW_RESIZED) {
            if (hw_gpu_active_) d3d11_gpu_.on_window_resized();
            update_title();
        }
        input_.handle_sdl_event(ev, window_);
    }

    last_pad_ = input_.poll(window_);
    if (last_pad_.toggle_fullscreen) {
        settings_.fullscreen = !settings_.fullscreen;
        apply_window_and_graphics(false);
        save_config();
    }
    if (last_pad_.toggle_30hz_lock) {
        settings_.framerate_mode = settings_.framerate_mode == 0 ? 1 : (settings_.framerate_mode == 1 ? 3 : 0);
        apply_framerate_setting();
        save_config();
    }
    if (settings_open_) {
        last_pad_.buttons = 0u;
        last_pad_.lx = 0x80u;
        last_pad_.ly = 0x80u;
        eat_game_input_ = true;
    } else if (eat_game_input_) {
        if (last_pad_.buttons == 0u) {
            eat_game_input_ = false;
        } else {
            last_pad_.buttons = 0u;
            last_pad_.lx = 0x80u;
            last_pad_.ly = 0x80u;
        }
    }
#endif
}

void SdlHost::apply_auto_input(PadSnapshot &snap) const {
    for (const auto &ev : auto_inputs_) {
        if (presented_frames_ >= ev.start_frame && presented_frames_ <= ev.end_frame) {
            snap.buttons |= ev.buttons;
        }
    }
}

PadSnapshot SdlHost::poll_input() {
    pump_events(false);
    PadSnapshot snap = last_pad_;
    apply_auto_input(snap);
    return snap;
}

void SdlHost::maybe_dump_frame(std::size_t non_black_pixels) {
    if (dump_frame_path_.empty() || frame_rgba_.size() < static_cast<std::size_t>(kPspWidth) * kPspHeight) return;
    const bool periodic = (presented_frames_ % 30u) == 0u || (max_frames_ > 0u && presented_frames_ == max_frames_);
    const bool first_lit = !dumped_non_black_ && non_black_pixels > 0u;
    if (!first_lit && !periodic) return;
    if (first_lit) dumped_non_black_ = true;
    write_ppm_rgba(dump_frame_path_, static_cast<int>(kPspWidth), static_cast<int>(kPspHeight), frame_rgba_.data());
    if (first_lit || log_display_) {
        std::cout << "[sdl] Dumped frame #" << presented_frames_ << " to " << dump_frame_path_
                  << " (non_black=" << non_black_pixels << ")\n";
    }
}

void SdlHost::maybe_dump_hw_frame() {
    if (dump_frame_path_.empty() || !hw_gpu_active_) return;
    const bool periodic = (presented_frames_ % 30u) == 0u || (max_frames_ > 0u && presented_frames_ == max_frames_);
    if (dumped_non_black_ && !periodic) return;

    std::vector<std::uint32_t> bb;
    int bw = 0, bh = 0;
    if (!d3d11_gpu_.capture_backbuffer_rgba(bb, bw, bh) || bb.empty()) return;

    std::size_t non_black = 0u;
    for (const std::uint32_t px : bb) {
        if ((px & 0x00FFFFFFu) != 0u) ++non_black;
    }
    const bool first_lit = !dumped_non_black_ && non_black > 0u;
    if (!first_lit && !periodic) return;
    if (first_lit) dumped_non_black_ = true;
    write_ppm_rgba(dump_frame_path_, bw, bh, bb.data());
    if (first_lit || log_display_) {
        std::cout << "[sdl] Dumped HW GPU frame #" << presented_frames_ << " (" << bw << "x" << bh << ") to "
                  << dump_frame_path_ << " (non_black=" << non_black << ")\n";
    }
}

void SdlHost::render_overlay(bool hw_backend) {
#if defined(P2_HAS_SDL3)
    int out_w = 960;
    int out_h = 544;
    if (hw_backend) {
        out_w = d3d11_gpu_.output_width();
        out_h = d3d11_gpu_.output_height();
    } else if (renderer_ != nullptr) {
        SDL_GetRenderOutputSize(renderer_, &out_w, &out_h);
    } else {
        return;
    }

    const float sx = static_cast<float>(out_w) / 454.0f;
    const float sy = static_cast<float>(out_h) / 278.0f;
    ui_scale_ = std::max(1.0f, std::min(sx, sy));
    ui_logical_w_ = static_cast<float>(out_w) / ui_scale_;
    ui_logical_h_ = static_cast<float>(out_h) / ui_scale_;

    const auto fill_rect = [&](float x, float y, float w, float h, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
        if (hw_backend) {
            d3d11_gpu_.fill_rect(x, y, w, h, r, g, b, a);
        } else {
            const SDL_FRect rc{x, y, w, h};
            SDL_SetRenderDrawColor(renderer_, r, g, b, a);
            SDL_RenderFillRect(renderer_, &rc);
        }
    };
    const auto stroke_rect = [&](float x, float y, float w, float h, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
        if (hw_backend) {
            d3d11_gpu_.stroke_rect(x, y, w, h, r, g, b, a);
        } else {
            const SDL_FRect rc{x, y, w, h};
            SDL_SetRenderDrawColor(renderer_, r, g, b, a);
            SDL_RenderRect(renderer_, &rc);
        }
    };
    const auto draw_text = [&](float x, float y, const char *txt, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
        if (hw_backend) {
            d3d11_gpu_.draw_text(x, y, txt, r, g, b, a);
        } else {
            SDL_SetRenderDrawColor(renderer_, r, g, b, a);
            SDL_RenderDebugText(renderer_, x, y, txt);
        }
    };

    if (hw_backend) {
        d3d11_gpu_.begin_overlay(ui_scale_, ui_logical_w_, ui_logical_h_);
    } else {
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderScale(renderer_, ui_scale_, ui_scale_);
    }

    const MenuLayout m = compute_layout(ui_logical_w_, ui_logical_h_);
    const auto now = std::chrono::steady_clock::now();

    if (!settings_open_) {
        if (settings_.show_fps_hud) {
            char hud_txt[128];
            if (hw_gpu_active_) {
                std::snprintf(hud_txt, sizeof(hud_txt), "%.1f FPS | GPU %dx%s%s",
                    measured_fps_, settings_.internal_scale,
                    settings_.xbrz_scale >= 2 ? " | xBRZ" : "",
                    settings_.shader_preset > 0 ? " | FX" : "");
            } else {
                const bool fsr_on = settings_.texture_filter >= 2;
                std::snprintf(hud_txt, sizeof(hud_txt), "%.1f FPS | %s%s",
                    measured_fps_, framerate_title_tag(settings_.framerate_mode), fsr_on ? " | FSR1" : "");
            }
            const float hud_w = std::max(146.0f, static_cast<float>(std::strlen(hud_txt)) * 8.0f + 14.0f);
            fill_rect(6.0f, 6.0f, hud_w, 16.0f, 10, 14, 24, 175);
            stroke_rect(6.0f, 6.0f, hud_w, 16.0f, 85, 115, 165, 200);
            draw_text(12.0f, 10.0f, hud_txt, 235, 242, 255, 255);
        }

        // Gradually vanish the [F1] Settings prompt during active gameplay.
        const double idle_s = std::chrono::duration<double>(now - last_ui_activity_).count();
        float fade = 1.0f;
        if (idle_s > 2.0) {
            if (idle_s >= 4.5) {
                fade = 0.0f;
            } else {
                const float t = static_cast<float>((idle_s - 2.0) / 2.5);
                fade = 1.0f - (t * t * (3.0f - 2.0f * t));
            }
        }
        if (fade > 0.01f) {
            const auto bg_a = static_cast<std::uint8_t>(std::lround(195.0f * fade));
            const auto bd_a = static_cast<std::uint8_t>(std::lround(225.0f * fade));
            const auto tx_a = static_cast<std::uint8_t>(std::lround(255.0f * fade));
            fill_rect(m.pill_x, m.pill_y, m.pill_w, m.pill_h, 24, 30, 48, bg_a);
            stroke_rect(m.pill_x, m.pill_y, m.pill_w, m.pill_h, 120, 165, 235, bd_a);
            draw_text(m.pill_x + 6.0f, m.pill_y + 4.0f, "[F1] Settings", 240, 246, 255, tx_a);
        }

        if (hw_backend) {
            d3d11_gpu_.flush_overlay();
        } else {
            SDL_SetRenderScale(renderer_, 1.0f, 1.0f);
        }
        return;
    }

    fill_rect(0.0f, 0.0f, ui_logical_w_, ui_logical_h_, 0, 0, 0, 150);
    fill_rect(m.panel_x, m.panel_y, m.panel_w, m.panel_h, 14, 18, 30, 242);
    stroke_rect(m.panel_x, m.panel_y, m.panel_w, m.panel_h, 105, 150, 225, 255);

    fill_rect(m.panel_x, m.panel_y, m.panel_w, 22.0f, 28, 38, 64, 255);
    draw_text(m.panel_x + 10.0f, m.panel_y + 7.0f, "PERSONA 2 PC SETTINGS  (F1 / TAB)", 245, 248, 255, 255);

    fill_rect(m.close_x, m.close_y, m.close_w, m.close_h, 160, 48, 56, 240);
    draw_text(m.close_x + 5.0f, m.close_y + 3.0f, "X", 255, 255, 255, 255);

    // Tab bar: [1] Video & Shaders | [2] Speed & Audio
    fill_rect(m.tab0_x, m.tab_y, m.tab_w, m.tab_h,
        menu_tab_ == 0 ? 52 : 24, menu_tab_ == 0 ? 84 : 32, menu_tab_ == 0 ? 142 : 52, 240);
    stroke_rect(m.tab0_x, m.tab_y, m.tab_w, m.tab_h,
        menu_tab_ == 0 ? 155 : 70, menu_tab_ == 0 ? 200 : 95, menu_tab_ == 0 ? 255 : 140, 255);
    draw_text(m.tab0_x + 21.0f, m.tab_y + 4.0f, "[1] Video & Shaders",
        menu_tab_ == 0 ? 255 : 185, menu_tab_ == 0 ? 255 : 198, menu_tab_ == 0 ? 255 : 220, 255);

    fill_rect(m.tab1_x, m.tab_y, m.tab_w, m.tab_h,
        menu_tab_ == 1 ? 52 : 24, menu_tab_ == 1 ? 84 : 32, menu_tab_ == 1 ? 142 : 52, 240);
    stroke_rect(m.tab1_x, m.tab_y, m.tab_w, m.tab_h,
        menu_tab_ == 1 ? 155 : 70, menu_tab_ == 1 ? 200 : 95, menu_tab_ == 1 ? 255 : 140, 255);
    draw_text(m.tab1_x + 21.0f, m.tab_y + 4.0f, "[2] Speed & System",
        menu_tab_ == 1 ? 255 : 185, menu_tab_ == 1 ? 255 : 198, menu_tab_ == 1 ? 255 : 220, 255);

    const int count = current_tab_item_count();
    for (int i = 0; i < count; ++i) {
        const float y = m.row_y0 + static_cast<float>(i) * m.row_step;
        const bool selected = (i == menu_cursor_);
        if (selected) {
            fill_rect(m.row_x, y, m.row_w, m.row_h, 52, 82, 138, 235);
            stroke_rect(m.row_x, y, m.row_w, m.row_h, 155, 200, 255, 255);
        } else {
            fill_rect(m.row_x, y, m.row_w, m.row_h, 22, 28, 44, 190);
        }

        const char *label = menu_tab_ == 0 ? kTab0Labels[static_cast<std::size_t>(i)]
                                           : kTab1Labels[static_cast<std::size_t>(i)];
        draw_text(m.row_x + 8.0f, y + 3.0f, label,
            selected ? 255 : 210, selected ? 255 : 220, selected ? 255 : 235, 255);

        char val_buf[72]{};
        if (menu_tab_ == 0) {
            switch (i) {
            case 0: std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.gpu_backend == 1 ? "Hardware GPU (D3D11)" : "Software (CPU)"); break;
            case 1: std::snprintf(val_buf, sizeof(val_buf), "< %s >", internal_res_label(settings_.internal_scale)); break;
            case 2: std::snprintf(val_buf, sizeof(val_buf), "< %s (%zu) >", settings_.hd_textures ? "On" : "Off", d3d11_gpu_.hd_texture_count()); break;
            case 3: std::snprintf(val_buf, sizeof(val_buf), "< %s >", xbrz_label(settings_.xbrz_scale)); break;
            case 4: std::snprintf(val_buf, sizeof(val_buf), "< %s >", shader_label(settings_.shader_preset)); break;
            case 5: std::snprintf(val_buf, sizeof(val_buf), "< %s >", kResolutions[static_cast<std::size_t>(settings_.resolution_index)].label); break;
            case 6: std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.fullscreen ? "Fullscreen" : "Windowed"); break;
            case 7: std::snprintf(val_buf, sizeof(val_buf), "< %s >", scaling_label(settings_.scaling_mode)); break;
            case 8: std::snprintf(val_buf, sizeof(val_buf), "< %s >", upscaler_label(settings_.texture_filter)); break;
            case 9: std::snprintf(val_buf, sizeof(val_buf), "< %s >", frame_gen_label(settings_.frame_gen)); break;
            case 10: std::snprintf(val_buf, sizeof(val_buf), "< %s >", framerate_label(settings_.framerate_mode)); break;
            case 11: std::snprintf(val_buf, sizeof(val_buf), "[Restore Defaults]"); break;
            case 12: std::snprintf(val_buf, sizeof(val_buf), "[Save & Back]"); break;
            default: break;
            }
        } else {
            switch (i) {
            case 0: std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.sim_speed_mode == 0 ? "1.0x Normal (30Hz)" : "Unlocked Speed"); break;
            case 1: std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.fast_loading ? "On (Turbo Load)" : "Off"); break;
            case 2: std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.vsync ? "On" : "Off"); break;
            case 3: std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.show_fps_hud ? "On" : "Off"); break;
            case 4: std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.audio_quality == 1 ? "Hi-Fi (48k Soft-Lim)" : "Standard"); break;
            case 5: std::snprintf(val_buf, sizeof(val_buf), "< %d%% >", settings_.master_volume); break;
            case 6: std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.muted ? "Muted" : "Active"); break;
            case 7: std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.discord_rpc ? "Active" : "Off"); break;
            case 8: std::snprintf(val_buf, sizeof(val_buf), "[Restore Defaults]"); break;
            case 9: std::snprintf(val_buf, sizeof(val_buf), "[Save & Back]"); break;
            default: break;
            }
        }
        draw_text(m.row_x + 168.0f, y + 3.0f, val_buf,
            selected ? 255 : 170, selected ? 235 : 210, selected ? 130 : 255, 255);
    }

    draw_text(m.panel_x + 16.0f, m.panel_y + m.panel_h - 14.0f,
        "Tab: Switch Tab  Arrows: Move  Click/Enter: Edit",
        170, 185, 210, 255);

    if (hw_backend) {
        d3d11_gpu_.flush_overlay();
    } else {
        SDL_SetRenderScale(renderer_, 1.0f, 1.0f);
    }
#endif
}

void SdlHost::render_and_present_pixels(const std::uint32_t *src_rgba) {
#if !defined(P2_HAS_SDL3)
    (void)src_rgba;
#else
    if (renderer_ == nullptr || texture_ == nullptr || src_rgba == nullptr) return;

    int out_w = 960;
    int out_h = 544;
    SDL_GetRenderOutputSize(renderer_, &out_w, &out_h);
    SDL_FRect dst{};
    if (settings_.scaling_mode == 2) {
        dst = {0.0f, 0.0f, static_cast<float>(out_w), static_cast<float>(out_h)};
    } else if (settings_.scaling_mode == 1 && out_w >= static_cast<int>(kPspWidth) && out_h >= static_cast<int>(kPspHeight)) {
        const int scale = std::max(1, std::min(out_w / static_cast<int>(kPspWidth), out_h / static_cast<int>(kPspHeight)));
        dst.w = static_cast<float>(kPspWidth * static_cast<std::uint32_t>(scale));
        dst.h = static_cast<float>(kPspHeight * static_cast<std::uint32_t>(scale));
        dst.x = (static_cast<float>(out_w) - dst.w) * 0.5f;
        dst.y = (static_cast<float>(out_h) - dst.h) * 0.5f;
    } else {
        const float target_aspect = static_cast<float>(kPspWidth) / static_cast<float>(kPspHeight);
        const float win_aspect = out_h > 0 ? static_cast<float>(out_w) / static_cast<float>(out_h) : target_aspect;
        if (win_aspect > target_aspect) {
            dst.h = static_cast<float>(out_h);
            dst.w = dst.h * target_aspect;
            dst.x = (static_cast<float>(out_w) - dst.w) * 0.5f;
            dst.y = 0.0f;
        } else {
            dst.w = static_cast<float>(out_w);
            dst.h = dst.w / target_aspect;
            dst.x = 0.0f;
            dst.y = (static_cast<float>(out_h) - dst.h) * 0.5f;
        }
    }

    SDL_Texture *present_tex = texture_;
    const int dst_px_w = std::clamp(static_cast<int>(std::lround(dst.w)), 1, static_cast<int>(kPspWidth * 2u));
    const int dst_px_h = std::clamp(static_cast<int>(std::lround(dst.h)), 1, static_cast<int>(kPspHeight * 2u));
    const bool use_fsr = (settings_.texture_filter >= 2) &&
        (dst_px_w > static_cast<int>(kPspWidth) || dst_px_h > static_cast<int>(kPspHeight));
    if (use_fsr) {
        if (fsr_texture_ == nullptr || fsr_tex_w_ != dst_px_w || fsr_tex_h_ != dst_px_h) {
            if (fsr_texture_ != nullptr) SDL_DestroyTexture(fsr_texture_);
            fsr_texture_ = SDL_CreateTexture(
                renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, dst_px_w, dst_px_h);
            fsr_tex_w_ = dst_px_w;
            fsr_tex_h_ = dst_px_h;
            if (fsr_texture_ != nullptr) SDL_SetTextureScaleMode(fsr_texture_, SDL_SCALEMODE_LINEAR);
        }
        if (fsr_texture_ != nullptr) {
            const float sharp = settings_.texture_filter == 3 ? 0.90f : 0.55f;
            fsr_.upscale(src_rgba, static_cast<int>(kPspWidth), static_cast<int>(kPspHeight),
                fsr_rgba_, dst_px_w, dst_px_h, sharp);
            SDL_UpdateTexture(fsr_texture_, nullptr, fsr_rgba_.data(), dst_px_w * static_cast<int>(sizeof(std::uint32_t)));
            present_tex = fsr_texture_;
        }
    }
    if (present_tex == texture_) {
        SDL_UpdateTexture(texture_, nullptr, src_rgba, static_cast<int>(kPspWidth * sizeof(std::uint32_t)));
    }

    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    SDL_RenderTexture(renderer_, present_tex, nullptr, &dst);
    render_overlay(false);
    SDL_RenderPresent(renderer_);
#endif
}

void SdlHost::render_and_present_hw(float interp_t, int frame_gen_mode) {
    d3d11_gpu_.render_scene_pass(interp_t, frame_gen_mode);
    render_overlay(true);
    if (interp_t >= 0.999f) maybe_dump_hw_frame();
    d3d11_gpu_.present();
}

void SdlHost::pace_subframe(std::chrono::steady_clock::time_point deadline, bool limit_fps) {
#if !defined(P2_HAS_SDL3)
    (void)deadline; (void)limit_fps;
#else
    using Clock = std::chrono::steady_clock;
    if (limit_fps) {
        const auto now = Clock::now();
        if (now < deadline) {
            sleep_until_precise(deadline);
            last_present_ = deadline;
        } else if ((now - deadline) < std::chrono::milliseconds(16)) {
            last_present_ = deadline;
        } else {
            last_present_ = now;
        }
    } else {
        last_present_ = Clock::now();
    }

    ++fps_frames_;
    const auto now = Clock::now();
    const double elapsed_s = std::chrono::duration<double>(now - fps_window_start_).count();
    if (elapsed_s >= 0.5) {
        measured_fps_ = static_cast<double>(fps_frames_) / elapsed_s;
        fps_frames_ = 0u;
        fps_window_start_ = now;
        update_title();
        if (log_display_) {
            std::cout << "[sdl] fps=" << measured_fps_ << " lock_30hz=" << lock_30hz_
                      << " frames=" << presented_frames_ << "\n";
        }
    }
#endif
}

void SdlHost::present_frame(const psprecomp::GuestMemory &memory, std::uint32_t fb_addr, std::uint32_t stride,
    std::uint32_t format, std::uint32_t sync) {
    pump_events(true);
    if (fb_addr == 0u || stride == 0u) {
        last_fb_addr_ = 0u;
        last_fb_was_sync0_ = false;
        ++black_frame_streak_;
        if (log_display_ && presented_frames_ < 30u) {
            std::cout << "[display] blank addr=0x" << std::hex << fb_addr << std::dec
                      << " stride=" << stride << " fmt=" << format << " sync=" << sync << "\n";
        }
        return;
    }

    const std::uint32_t norm_addr = fb_addr & 0x1FFFFFFFu;
    if (sync != 0u && last_fb_was_sync0_ && norm_addr == last_fb_addr_) {
        last_fb_was_sync0_ = false;
        return;
    }
    last_fb_addr_ = norm_addr;
    last_fb_was_sync0_ = (sync == 0u);

    ++presented_frames_;
    const bool need_sw_pixels = (!hw_gpu_active_ && texture_ != nullptr) ||
                                (!hw_gpu_active_ && !dump_frame_path_.empty()) ||
                                hw_gpu_active_;
    std::size_t non_black = 0u;
    if (need_sw_pixels) {
        gpu_.extract_framebuffer_rgba(memory, fb_addr, stride, format, frame_rgba_);
        // Sample sparsely if running on hardware GPU to detect pure-black load screens quickly.
        const std::size_t step = hw_gpu_active_ ? 17u : 1u;
        for (std::size_t i = 0; i < frame_rgba_.size(); i += step) {
            if ((frame_rgba_[i] & 0x00FFFFFFu) != 0u) {
                ++non_black;
                if (hw_gpu_active_) break;
            }
        }
        if (non_black == 0u && hw_gpu_active_) {
            // Confirm black-ness only on a few more samples so UI edges aren't missed.
            for (const std::uint32_t px : frame_rgba_) {
                if ((px & 0x00FFFFFFu) != 0u) { ++non_black; break; }
            }
        }
        black_frame_streak_ = (non_black == 0u) ? (black_frame_streak_ + 1u) : 0u;
        if (!hw_gpu_active_ && (!dump_frame_path_.empty() || log_display_)) {
            maybe_dump_frame(non_black);
        }
    }
    if (log_display_ && (presented_frames_ <= 30u || (presented_frames_ % 60u) == 0u)) {
        std::cout << "[display] #" << presented_frames_ << " addr=0x" << std::hex << fb_addr << std::dec
                  << " stride=" << stride << " fmt=" << format << " sync=" << sync
                  << " non_black=" << non_black << "\n";
    }

#if !defined(P2_HAS_SDL3)
    (void)sync;
#else
    if (!hw_gpu_active_ && (renderer_ == nullptr || texture_ == nullptr)) return;

    if (hw_gpu_active_) {
        d3d11_gpu_.begin_display_frame(memory, fb_addr, stride, format, frame_rgba_.data());
    }

    const bool fast_load = is_fast_loading();
    const bool unlock_all = (settings_.sim_speed_mode == 1) || !lock_30hz_ || fast_load;
    int subframes = 1;
    double sub_hz = target_hz_;
    if (!fast_load && settings_.sim_speed_mode == 0 && lock_30hz_) {
        if (settings_.framerate_mode == 1) {
            subframes = 2;
            sub_hz = 60.0;
        } else if (settings_.framerate_mode == 2) {
            subframes = 4;
            sub_hz = 120.0;
        } else {
            subframes = 1;
            sub_hz = 30.0;
        }
    }

    const auto sub_period = std::chrono::microseconds(static_cast<std::int64_t>(1'000'000.0 / sub_hz));
    const auto base_time = last_present_;
    if (!hw_gpu_active_ && subframes > 1 && have_prev_frame_ && settings_.frame_gen == 1) {
        interpolator_.prepare_motion(prev_frame_rgba_.data(), frame_rgba_.data(),
            static_cast<int>(kPspWidth), static_cast<int>(kPspHeight));
    }

    for (int s = 0; s < subframes - 1; ++s) {
        const auto sub_deadline = base_time + sub_period * (s + 1);
        pump_events(true);
        const float t = static_cast<float>(s + 1) / static_cast<float>(subframes);
        if (hw_gpu_active_) {
            render_and_present_hw(t, settings_.frame_gen);
        } else {
            const std::uint32_t *sub_src = frame_rgba_.data();
            if (have_prev_frame_ && settings_.frame_gen == 1) {
                interpolator_.synthesize(prev_frame_rgba_.data(), frame_rgba_.data(),
                    static_cast<int>(kPspWidth), static_cast<int>(kPspHeight), t, interp_rgba_);
                sub_src = interp_rgba_.data();
            } else if (have_prev_frame_ && settings_.frame_gen == 2) {
                blend_frames_rgba(prev_frame_rgba_.data(), frame_rgba_.data(), frame_rgba_.size(), t, interp_rgba_);
                sub_src = interp_rgba_.data();
            }
            render_and_present_pixels(sub_src);
        }
        pace_subframe(sub_deadline, !unlock_all);
    }

    const auto final_deadline = base_time + sub_period * subframes;
    if (hw_gpu_active_) {
        render_and_present_hw(1.0f, 0);
    } else {
        render_and_present_pixels(frame_rgba_.data());
        prev_frame_rgba_ = frame_rgba_;
        have_prev_frame_ = true;
    }
    pace_subframe(final_deadline, !unlock_all);
#endif
}

void SdlHost::update_title() {
#if defined(P2_HAS_SDL3)
    if (window_ == nullptr) return;
    int win_w = 960;
    int win_h = 544;
    SDL_GetWindowSize(window_, &win_w, &win_h);
    char buf[256];
    const char *sim_tag = settings_.sim_speed_mode == 0 ? "1.0x Sim" : "Fast Sim";
    std::string gfx_tag;
    if (hw_gpu_active_) {
        gfx_tag = "D3D11 " + std::to_string(settings_.internal_scale) + "x";
        if (settings_.xbrz_scale >= 2) gfx_tag += " + " + std::to_string(settings_.xbrz_scale) + "xBRZ";
    } else {
        gfx_tag = settings_.texture_filter >= 2 ? "SW + FSR1" : "SW";
    }
    std::snprintf(buf, sizeof(buf), "%s | %.1f FPS (%s, %s, %s) | %dx%d | [F1] Settings | %s%s",
        base_title_.c_str(), measured_fps_, framerate_title_tag(settings_.framerate_mode),
        sim_tag, gfx_tag.c_str(), win_w, win_h, input_.active_controller_summary().c_str(),
        input_.mouse_analog_enabled() ? " [MouseStick]" : "");
    SDL_SetWindowTitle(window_, buf);

    discord_presence().update_activity(base_title_, "", "PC Port");
#endif
}

void SdlHost::queue_audio(const std::int16_t *pcm_stereo, std::size_t frames) {
    queue_channel_audio(0u, pcm_stereo, frames);
}

void SdlHost::queue_channel_audio(std::size_t channel, const std::int16_t *pcm_stereo, std::size_t frames) {
    if (audio_stream_ == nullptr || pcm_stereo == nullptr || frames == 0u) return;
    bool has_energy = false;
    for (std::size_t i = 0; i < frames * 2u; i += 8u) {
        if (std::abs(static_cast<int>(pcm_stereo[i])) > 24) {
            has_energy = true;
            break;
        }
    }
    if (has_energy) {
        last_active_audio_ms_.store(steady_now_ms(), std::memory_order_relaxed);
    }

    const std::size_t ch = channel < kAudioChannels ? channel : 0u;
    if (frames > AudioRing::kCapacityFrames) {
        pcm_stereo += (frames - AudioRing::kCapacityFrames) * 2u;
        frames = AudioRing::kCapacityFrames;
    }
    std::lock_guard<std::mutex> lock(audio_mutex_);
    AudioRing &ring = audio_rings_[ch];
    constexpr std::size_t kMaxLatencyFrames = 44100u / 6u;
    if (ring.count + frames > kMaxLatencyFrames) {
        const std::size_t drop = (ring.count + frames) - kMaxLatencyFrames;
        const std::size_t clamped_drop = drop < ring.count ? drop : ring.count;
        ring.read_pos = (ring.read_pos + clamped_drop) % AudioRing::kCapacityFrames;
        ring.count -= clamped_drop;
    }
    for (std::size_t i = 0u; i < frames; ++i) {
        const std::size_t dst = ring.write_pos * 2u;
        ring.pcm[dst] = pcm_stereo[i * 2u];
        ring.pcm[dst + 1u] = pcm_stereo[i * 2u + 1u];
        ring.write_pos = (ring.write_pos + 1u) % AudioRing::kCapacityFrames;
    }
    ring.count += frames;
}

void SdlHost::mix_audio_stream(SDL_AudioStream *stream, int additional_bytes) {
#if !defined(P2_HAS_SDL3)
    (void)stream; (void)additional_bytes;
#else
    if (stream == nullptr || additional_bytes <= 0) return;
    // Output stream expects interleaved stereo float32 (8 bytes per frame) at 48000 Hz.
    std::size_t remaining = static_cast<std::size_t>((additional_bytes + 7) / 8);
    constexpr std::size_t kChunk = 512u;
    constexpr double kRateStep = static_cast<double>(kGuestAudioRate) / static_cast<double>(kHostAudioOutRate);
    std::array<float, kChunk * 2u> mix{};

    while (remaining > 0u) {
        const std::size_t chunk = remaining < kChunk ? remaining : kChunk;
        mix.fill(0.0f);
        float vol_scale = 1.0f;
        int quality = 1;
        {
            std::lock_guard<std::mutex> lock(audio_mutex_);
            vol_scale = audio_muted_ ? 0.0f : (static_cast<float>(master_volume_) / 100.0f);
            quality = audio_quality_;
            for (std::size_t ch = 0u; ch < kAudioChannels; ++ch) {
                AudioRing &ring = audio_rings_[ch];
                if (ring.count == 0u) continue;
                for (std::size_t i = 0u; i < chunk; ++i) {
                    if (ring.count == 0u) {
                        // Gentle decay avoids abrupt pops when a voice ring empties.
                        ring.curr_l *= 0.85f;
                        ring.curr_r *= 0.85f;
                        mix[i * 2u] += ring.curr_l;
                        mix[i * 2u + 1u] += ring.curr_r;
                        continue;
                    }
                    const std::size_t src0 = (ring.read_pos % AudioRing::kCapacityFrames) * 2u;
                    const std::size_t src1 = (ring.count > 1u)
                        ? (((ring.read_pos + 1u) % AudioRing::kCapacityFrames) * 2u)
                        : src0;
                    const float l0 = static_cast<float>(ring.pcm[src0]) / 32768.0f;
                    const float r0 = static_cast<float>(ring.pcm[src0 + 1u]) / 32768.0f;
                    const float l1 = static_cast<float>(ring.pcm[src1]) / 32768.0f;
                    const float r1 = static_cast<float>(ring.pcm[src1 + 1u]) / 32768.0f;
                    const float t = (quality >= 1) ? static_cast<float>(ring.frac_pos) : 0.0f;
                    const float sl = l0 + (l1 - l0) * t;
                    const float sr = r0 + (r1 - r0) * t;
                    ring.curr_l = sl;
                    ring.curr_r = sr;
                    mix[i * 2u] += sl;
                    mix[i * 2u + 1u] += sr;

                    ring.frac_pos += kRateStep;
                    while (ring.frac_pos >= 1.0 && ring.count > 0u) {
                        ring.frac_pos -= 1.0;
                        ring.read_pos = (ring.read_pos + 1u) % AudioRing::kCapacityFrames;
                        --ring.count;
                    }
                }
            }
        }

        for (std::size_t i = 0u; i < chunk; ++i) {
            float l = mix[i * 2u] * vol_scale;
            float r = mix[i * 2u + 1u] * vol_scale;
            if (quality >= 1) {
                // High-pass DC blocker removes subsonic thumps on track cuts.
                const float dl = l - dc_prev_in_l_ + 0.996f * dc_prev_out_l_;
                const float dr = r - dc_prev_in_r_ + 0.996f * dc_prev_out_r_;
                dc_prev_in_l_ = l;
                dc_prev_out_l_ = dl;
                dc_prev_in_r_ = r;
                dc_prev_out_r_ = dr;
                l = dl;
                r = dr;
                // Soft-knee limiter above 0.78 preserves crystal clarity without harsh digital clipping.
                if (std::abs(l) > 0.78f) l = std::tanh(l * 0.95f) / std::tanh(0.95f);
                if (std::abs(r) > 0.78f) r = std::tanh(r * 0.95f) / std::tanh(0.95f);
            }
            mix[i * 2u] = std::clamp(l, -1.0f, 1.0f);
            mix[i * 2u + 1u] = std::clamp(r, -1.0f, 1.0f);
        }

        SDL_PutAudioStreamData(stream, mix.data(), static_cast<int>(chunk * 2u * sizeof(float)));
        remaining -= chunk;
    }
#endif
}

void SdlHost::set_master_volume(int percent) noexcept {
    std::lock_guard<std::mutex> lock(audio_mutex_);
    master_volume_ = percent < 0 ? 0 : (percent > 100 ? 100 : percent);
}

void SdlHost::set_muted(bool muted) noexcept {
    std::lock_guard<std::mutex> lock(audio_mutex_);
    audio_muted_ = muted;
}

} // namespace p2_psp
