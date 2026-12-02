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

constexpr int kMenuItemCount = 14;

constexpr std::array<const char *, kMenuItemCount> kMenuLabels{{
    "Resolution",
    "Window Mode",
    "Scaling",
    "Upscaler / FSR",
    "Frame Gen",
    "Display FPS",
    "Game Sim Speed",
    "VSync",
    "FPS Overlay",
    "Audio Volume",
    "Mute Audio",
    "Discord RPC",
    "Reset Defaults",
    "Resume Game",
}};

constexpr float kPanelW = 418.0f;
constexpr float kPanelH = 262.0f;

[[nodiscard]] int wrap_index(int val, int delta, int count) noexcept {
    const int next = (val + delta) % count;
    return next < 0 ? next + count : next;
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
    float row_x{};
    float row_y0{};
    float row_w{};
    float row_step{15.5f};
    float row_h{14.0f};
    float close_x{};
    float close_y{};
    float close_w{18.0f};
    float close_h{14.0f};
    float pill_x{};
    float pill_y{6.0f};
    float pill_w{108.0f};
    float pill_h{16.0f};
};

[[nodiscard]] MenuLayout compute_layout(float lw, float lh) noexcept {
    MenuLayout m{};
    m.panel_x = (lw - m.panel_w) * 0.5f;
    m.panel_y = (lh - m.panel_h) * 0.5f;
    m.row_x = m.panel_x + 12.0f;
    m.row_y0 = m.panel_y + 26.0f;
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

} // namespace

SdlHost &sdl_host() {
    static SdlHost instance;
    return instance;
}

SdlHost::~SdlHost() {
    shutdown();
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
        << "discord_app_id=" << settings_.discord_app_id << "\n";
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
    if (texture_ != nullptr) {
        SDL_SetTextureScaleMode(texture_, settings_.texture_filter == 0 ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
    }
    if (renderer_ != nullptr) {
        SDL_SetRenderVSync(renderer_, settings_.vsync ? 1 : 0);
    }
    set_master_volume(settings_.master_volume);
    set_muted(settings_.muted || (std::getenv("P2_MUTE") != nullptr));
    discord_presence().set_app_id(settings_.discord_app_id);
    discord_presence().set_enabled(settings_.discord_rpc);
    update_title();
#endif
}

bool SdlHost::initialize(const std::string &title, double target_hz, psprecomp::GuestMemory &memory, bool headless) {
    shutdown();
    base_title_ = title;
    headless_ = headless;
    log_display_ = std::getenv("P2_LOG_DISPLAY") != nullptr;
    settings_open_ = false;
    eat_game_input_ = false;
    have_prev_frame_ = false;
    menu_cursor_ = 0;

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
    last_mouse_move_ = init_now;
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

    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (renderer_ != nullptr) {
        texture_ = SDL_CreateTexture(
            renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, kPspWidth, kPspHeight);
    }

    if (std::getenv("P2_MUTE") == nullptr) {
        SDL_AudioSpec spec{};
        spec.format = SDL_AUDIO_S16;
        spec.channels = 2;
        spec.freq = 44100;
        const auto audio_cb = [](void *userdata, SDL_AudioStream *stream, int additional_amount, int /*total_amount*/) {
            if (userdata != nullptr) {
                static_cast<SdlHost *>(userdata)->mix_audio_stream(stream, additional_amount);
            }
        };
        audio_stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, +audio_cb, this);
        if (audio_stream_ != nullptr) SDL_ResumeAudioStreamDevice(audio_stream_);
    }

    gpu_.attach(memory, texture_ != nullptr || !dump_frame_path_.empty());
    input_.initialize(false);
    apply_window_and_graphics(false);
    apply_framerate_setting();

    std::cout << "[sdl] Window " << preset.w << "x" << preset.h << " ready (" << framerate_title_tag(settings_.framerate_mode)
              << ", Press F1 for Settings, Input: " << input_.active_controller_summary() << ")\n";
    return true;
#endif
}

void SdlHost::shutdown() {
    discord_presence().shutdown();
    input_.shutdown();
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
    headless_ = true;
}

void SdlHost::adjust_menu_item(int index, int delta) {
    bool changed = true;
    bool resize_win = false;
    switch (index) {
    case 0:
        settings_.resolution_index = wrap_index(settings_.resolution_index, delta, static_cast<int>(kResolutions.size()));
        settings_.fullscreen = false;
        resize_win = true;
        break;
    case 1:
        settings_.fullscreen = !settings_.fullscreen;
        break;
    case 2:
        settings_.scaling_mode = wrap_index(settings_.scaling_mode, delta, 3);
        break;
    case 3:
        settings_.texture_filter = wrap_index(settings_.texture_filter, delta, 4);
        break;
    case 4:
        settings_.frame_gen = wrap_index(settings_.frame_gen, delta, 3);
        break;
    case 5:
        settings_.framerate_mode = wrap_index(settings_.framerate_mode, delta, 4);
        break;
    case 6:
        settings_.sim_speed_mode = wrap_index(settings_.sim_speed_mode, delta, 2);
        break;
    case 7:
        settings_.vsync = !settings_.vsync;
        break;
    case 8:
        settings_.show_fps_hud = !settings_.show_fps_hud;
        break;
    case 9:
        settings_.master_volume = std::clamp(settings_.master_volume + delta * 10, 0, 100);
        if (settings_.master_volume > 0 && settings_.muted && delta > 0) settings_.muted = false;
        break;
    case 10:
        settings_.muted = !settings_.muted;
        break;
    case 11:
        settings_.discord_rpc = !settings_.discord_rpc;
        break;
    case 12:
        settings_ = DisplaySettings{};
        resize_win = true;
        break;
    case 13:
        settings_open_ = false;
        eat_game_input_ = true;
        changed = false;
        break;
    default:
        changed = false;
        break;
    }
    if (changed) {
        apply_window_and_graphics(resize_win);
        apply_framerate_setting();
        save_config();
    }
}

void SdlHost::activate_menu_item(int index) {
    if (index == 13) {
        settings_open_ = false;
        eat_game_input_ = true;
        return;
    }
    adjust_menu_item(index, 1);
}

void SdlHost::handle_overlay_mouse_move(float win_x, float win_y) {
#if !defined(P2_HAS_SDL3)
    (void)win_x; (void)win_y;
#else
    if (!settings_open_ || renderer_ == nullptr) return;
    float rx = win_x, ry = win_y;
    SDL_RenderCoordinatesFromWindow(renderer_, win_x, win_y, &rx, &ry);
    const float lx = rx / std::max(ui_scale_, 1.0f);
    const float ly = ry / std::max(ui_scale_, 1.0f);
    const MenuLayout m = compute_layout(ui_logical_w_, ui_logical_h_);
    for (int i = 0; i < kMenuItemCount; ++i) {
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
    if (renderer_ == nullptr) return;
    float rx = win_x, ry = win_y;
    SDL_RenderCoordinatesFromWindow(renderer_, win_x, win_y, &rx, &ry);
    const float lx = rx / std::max(ui_scale_, 1.0f);
    const float ly = ry / std::max(ui_scale_, 1.0f);
    const MenuLayout m = compute_layout(ui_logical_w_, ui_logical_h_);

    if (!settings_open_) {
        if (point_in_rect(lx, ly, m.pill_x, m.pill_y, m.pill_w, m.pill_h)) {
            settings_open_ = true;
            eat_game_input_ = true;
        }
        return;
    }

    if (point_in_rect(lx, ly, m.close_x, m.close_y, m.close_w, m.close_h) ||
        !point_in_rect(lx, ly, m.panel_x, m.panel_y, m.panel_w, m.panel_h)) {
        settings_open_ = false;
        eat_game_input_ = true;
        return;
    }

    for (int i = 0; i < kMenuItemCount; ++i) {
        const float y = m.row_y0 + static_cast<float>(i) * m.row_step;
        if (point_in_rect(lx, ly, m.row_x, y, m.row_w, m.row_h)) {
            menu_cursor_ = i;
            if (i < 12) {
                const float mid = m.row_x + 290.0f;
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
            last_mouse_move_ = now;
            handle_overlay_mouse_move(ev.motion.x, ev.motion.y);
            if (!settings_open_) input_.handle_sdl_event(ev, window_);
            continue;
        }
        if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) {
            last_mouse_move_ = now;
            const bool was_open = settings_open_;
            handle_overlay_mouse_click(ev.button.x, ev.button.y);
            if (!was_open && !settings_open_) input_.handle_sdl_event(ev, window_);
            continue;
        }
        if (ev.type == SDL_EVENT_KEY_DOWN) {
            if ((ev.key.key == SDLK_F1 || ev.key.key == SDLK_F10) && !ev.key.repeat) {
                settings_open_ = !settings_open_;
                eat_game_input_ = true;
                continue;
            }
            if (settings_open_) {
                switch (ev.key.key) {
                case SDLK_ESCAPE:
                case SDLK_BACKSPACE:
                    settings_open_ = false;
                    eat_game_input_ = true;
                    break;
                case SDLK_UP:
                case SDLK_W:
                    menu_cursor_ = wrap_index(menu_cursor_, -1, kMenuItemCount);
                    break;
                case SDLK_DOWN:
                case SDLK_S:
                    menu_cursor_ = wrap_index(menu_cursor_, 1, kMenuItemCount);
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
                continue;
            }
            if (settings_open_) {
                switch (ev.gbutton.button) {
                case SDL_GAMEPAD_BUTTON_DPAD_UP:
                    menu_cursor_ = wrap_index(menu_cursor_, -1, kMenuItemCount);
                    break;
                case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
                    menu_cursor_ = wrap_index(menu_cursor_, 1, kMenuItemCount);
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
                    break;
                default:
                    break;
                }
                continue;
            }
        }
        if (ev.type == SDL_EVENT_JOYSTICK_HAT_MOTION && settings_open_) {
            if ((ev.jhat.value & SDL_HAT_UP) != 0u) menu_cursor_ = wrap_index(menu_cursor_, -1, kMenuItemCount);
            else if ((ev.jhat.value & SDL_HAT_DOWN) != 0u) menu_cursor_ = wrap_index(menu_cursor_, 1, kMenuItemCount);
            else if ((ev.jhat.value & SDL_HAT_LEFT) != 0u) adjust_menu_item(menu_cursor_, -1);
            else if ((ev.jhat.value & SDL_HAT_RIGHT) != 0u) adjust_menu_item(menu_cursor_, 1);
            continue;
        }
        if (ev.type == SDL_EVENT_WINDOW_RESIZED) {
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
    std::ofstream out(dump_frame_path_, std::ios::binary | std::ios::trunc);
    if (!out) return;
    out << "P6\n" << kPspWidth << ' ' << kPspHeight << "\n255\n";
    for (const std::uint32_t px : frame_rgba_) {
        const char rgb[3] = {
            static_cast<char>(px & 0xFFu),
            static_cast<char>((px >> 8u) & 0xFFu),
            static_cast<char>((px >> 16u) & 0xFFu),
        };
        out.write(rgb, 3);
    }
    if (first_lit || log_display_) {
        std::cout << "[sdl] Dumped frame #" << presented_frames_ << " to " << dump_frame_path_
                  << " (non_black=" << non_black_pixels << ")\n";
    }
}

void SdlHost::render_overlay() {
#if defined(P2_HAS_SDL3)
    if (renderer_ == nullptr) return;
    int out_w = 960;
    int out_h = 544;
    SDL_GetRenderOutputSize(renderer_, &out_w, &out_h);
    const float sx = static_cast<float>(out_w) / 450.0f;
    const float sy = static_cast<float>(out_h) / 276.0f;
    ui_scale_ = std::max(1.0f, std::min(sx, sy));
    ui_logical_w_ = static_cast<float>(out_w) / ui_scale_;
    ui_logical_h_ = static_cast<float>(out_h) / ui_scale_;

    const MenuLayout m = compute_layout(ui_logical_w_, ui_logical_h_);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderScale(renderer_, ui_scale_, ui_scale_);

    const auto now = std::chrono::steady_clock::now();
    const bool show_pill = settings_.show_fps_hud ||
        std::chrono::duration<double>(now - last_mouse_move_).count() < 3.5;

    if (!settings_open_) {
        if (settings_.show_fps_hud) {
            const bool fsr_on = settings_.texture_filter >= 2;
            const SDL_FRect hud{6.0f, 6.0f, fsr_on ? 196.0f : 156.0f, 16.0f};
            SDL_SetRenderDrawColor(renderer_, 10, 14, 24, 175);
            SDL_RenderFillRect(renderer_, &hud);
            SDL_SetRenderDrawColor(renderer_, 85, 115, 165, 200);
            SDL_RenderRect(renderer_, &hud);
            char hud_txt[96];
            std::snprintf(hud_txt, sizeof(hud_txt), "%.1f FPS | %s%s",
                measured_fps_, framerate_title_tag(settings_.framerate_mode), fsr_on ? " | FSR1" : "");
            SDL_SetRenderDrawColor(renderer_, 235, 242, 255, 255);
            SDL_RenderDebugText(renderer_, hud.x + 6.0f, hud.y + 4.0f, hud_txt);
        }
        if (show_pill) {
            const SDL_FRect pill{m.pill_x, m.pill_y, m.pill_w, m.pill_h};
            SDL_SetRenderDrawColor(renderer_, 24, 30, 48, 195);
            SDL_RenderFillRect(renderer_, &pill);
            SDL_SetRenderDrawColor(renderer_, 120, 165, 235, 225);
            SDL_RenderRect(renderer_, &pill);
            SDL_SetRenderDrawColor(renderer_, 240, 246, 255, 255);
            SDL_RenderDebugText(renderer_, pill.x + 6.0f, pill.y + 4.0f, "[F1] Settings");
        }
        SDL_SetRenderScale(renderer_, 1.0f, 1.0f);
        return;
    }

    const SDL_FRect dim{0.0f, 0.0f, ui_logical_w_, ui_logical_h_};
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 150);
    SDL_RenderFillRect(renderer_, &dim);

    const SDL_FRect panel{m.panel_x, m.panel_y, m.panel_w, m.panel_h};
    SDL_SetRenderDrawColor(renderer_, 14, 18, 30, 242);
    SDL_RenderFillRect(renderer_, &panel);
    SDL_SetRenderDrawColor(renderer_, 105, 150, 225, 255);
    SDL_RenderRect(renderer_, &panel);

    const SDL_FRect hdr{m.panel_x, m.panel_y, m.panel_w, 22.0f};
    SDL_SetRenderDrawColor(renderer_, 28, 38, 64, 255);
    SDL_RenderFillRect(renderer_, &hdr);
    SDL_SetRenderDrawColor(renderer_, 245, 248, 255, 255);
    SDL_RenderDebugText(renderer_, m.panel_x + 10.0f, m.panel_y + 7.0f, "GRAPHICS, FSR, FRAME GEN & FPS SETTINGS");

    const SDL_FRect close_btn{m.close_x, m.close_y, m.close_w, m.close_h};
    SDL_SetRenderDrawColor(renderer_, 160, 48, 56, 240);
    SDL_RenderFillRect(renderer_, &close_btn);
    SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
    SDL_RenderDebugText(renderer_, m.close_x + 5.0f, m.close_y + 3.0f, "X");

    for (int i = 0; i < kMenuItemCount; ++i) {
        const float y = m.row_y0 + static_cast<float>(i) * m.row_step;
        const bool selected = (i == menu_cursor_);
        const SDL_FRect row{m.row_x, y, m.row_w, m.row_h};
        if (selected) {
            SDL_SetRenderDrawColor(renderer_, 52, 82, 138, 235);
            SDL_RenderFillRect(renderer_, &row);
            SDL_SetRenderDrawColor(renderer_, 155, 200, 255, 255);
            SDL_RenderRect(renderer_, &row);
        } else {
            SDL_SetRenderDrawColor(renderer_, 22, 28, 44, 190);
            SDL_RenderFillRect(renderer_, &row);
        }

        SDL_SetRenderDrawColor(renderer_, selected ? 255 : 210, selected ? 255 : 220, selected ? 255 : 235, 255);
        SDL_RenderDebugText(renderer_, m.row_x + 8.0f, y + 3.0f, kMenuLabels[static_cast<std::size_t>(i)]);

        char val_buf[64]{};
        switch (i) {
        case 0:
            std::snprintf(val_buf, sizeof(val_buf), "< %s >", kResolutions[static_cast<std::size_t>(settings_.resolution_index)].label);
            break;
        case 1:
            std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.fullscreen ? "Fullscreen" : "Windowed");
            break;
        case 2:
            std::snprintf(val_buf, sizeof(val_buf), "< %s >", scaling_label(settings_.scaling_mode));
            break;
        case 3:
            std::snprintf(val_buf, sizeof(val_buf), "< %s >", upscaler_label(settings_.texture_filter));
            break;
        case 4:
            std::snprintf(val_buf, sizeof(val_buf), "< %s >", frame_gen_label(settings_.frame_gen));
            break;
        case 5:
            std::snprintf(val_buf, sizeof(val_buf), "< %s >", framerate_label(settings_.framerate_mode));
            break;
        case 6:
            std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.sim_speed_mode == 0 ? "1.0x Normal (30Hz)" : "Unlocked Speed");
            break;
        case 7:
            std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.vsync ? "On" : "Off");
            break;
        case 8:
            std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.show_fps_hud ? "On" : "Off");
            break;
        case 9:
            std::snprintf(val_buf, sizeof(val_buf), "< %d%% >", settings_.master_volume);
            break;
        case 10:
            std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.muted ? "Muted" : "Active");
            break;
        case 11:
            std::snprintf(val_buf, sizeof(val_buf), "< %s >", settings_.discord_rpc ? "Active" : "Off");
            break;
        case 12:
            std::snprintf(val_buf, sizeof(val_buf), "[Restore Defaults]");
            break;
        case 13:
            std::snprintf(val_buf, sizeof(val_buf), "[Save & Back]");
            break;
        default:
            break;
        }
        SDL_SetRenderDrawColor(renderer_, selected ? 255 : 170, selected ? 235 : 210, selected ? 130 : 255, 255);
        SDL_RenderDebugText(renderer_, m.row_x + 172.0f, y + 3.0f, val_buf);
    }

    SDL_SetRenderDrawColor(renderer_, 170, 185, 210, 255);
    SDL_RenderDebugText(renderer_, m.panel_x + 12.0f, m.panel_y + m.panel_h - 14.0f,
        "Arrows/D-Pad: Navigate  Enter/Click: Change  F1/Esc: Close");
    SDL_SetRenderScale(renderer_, 1.0f, 1.0f);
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
    // Cap CPU FSR 1.0 EASU+RCAS super-resolution at 2x PSP (960x544), letting GPU linear scale fill dst.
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
    render_overlay();
    SDL_RenderPresent(renderer_);
#endif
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
            // Preserve frame cadence when present finishes slightly past deadline.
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
    const bool need_pixels = (texture_ != nullptr) || !dump_frame_path_.empty();
    std::size_t non_black = 0u;
    if (need_pixels) {
        gpu_.extract_framebuffer_rgba(memory, fb_addr, stride, format, frame_rgba_);
        if (!dump_frame_path_.empty() || log_display_) {
            for (const std::uint32_t px : frame_rgba_) {
                if ((px & 0x00FFFFFFu) != 0u) ++non_black;
            }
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
    if (renderer_ == nullptr || texture_ == nullptr) return;

    using Clock = std::chrono::steady_clock;
    const bool unlock_all = (settings_.sim_speed_mode == 1) || !lock_30hz_;
    int subframes = 1;
    double sub_hz = target_hz_;
    if (settings_.sim_speed_mode == 0 && lock_30hz_) {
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
    if (subframes > 1 && have_prev_frame_ && settings_.frame_gen == 1) {
        interpolator_.prepare_motion(prev_frame_rgba_.data(), frame_rgba_.data(),
            static_cast<int>(kPspWidth), static_cast<int>(kPspHeight));
    }

    for (int s = 0; s < subframes - 1; ++s) {
        const auto sub_deadline = base_time + sub_period * (s + 1);
        pump_events(true);
        const float t = static_cast<float>(s + 1) / static_cast<float>(subframes);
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
        pace_subframe(sub_deadline, !unlock_all);
    }

    const auto final_deadline = base_time + sub_period * subframes;
    render_and_present_pixels(frame_rgba_.data());
    pace_subframe(final_deadline, !unlock_all);

    prev_frame_rgba_ = frame_rgba_;
    have_prev_frame_ = true;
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
    const char *fsr_tag = settings_.texture_filter >= 2 ? " | FSR1" : "";
    std::snprintf(buf, sizeof(buf), "%s | %.1f FPS (%s, %s%s) | %dx%d | [F1] Settings | %s%s",
        base_title_.c_str(), measured_fps_, framerate_title_tag(settings_.framerate_mode),
        sim_tag, fsr_tag, win_w, win_h, input_.active_controller_summary().c_str(),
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
    std::size_t remaining = static_cast<std::size_t>((additional_bytes + 3) / 4);
    constexpr std::size_t kChunk = 512u;
    std::array<std::int32_t, kChunk * 2u> mix{};
    std::array<std::int16_t, kChunk * 2u> out{};
    while (remaining > 0u) {
        const std::size_t chunk = remaining < kChunk ? remaining : kChunk;
        mix.fill(0);
        int vol = 100;
        {
            std::lock_guard<std::mutex> lock(audio_mutex_);
            vol = audio_muted_ ? 0 : master_volume_;
            for (std::size_t ch = 0u; ch < kAudioChannels; ++ch) {
                AudioRing &ring = audio_rings_[ch];
                const std::size_t take = chunk < ring.count ? chunk : ring.count;
                for (std::size_t i = 0u; i < take; ++i) {
                    const std::size_t src = ((ring.read_pos + i) % AudioRing::kCapacityFrames) * 2u;
                    mix[i * 2u] += ring.pcm[src];
                    mix[i * 2u + 1u] += ring.pcm[src + 1u];
                }
                ring.read_pos = (ring.read_pos + take) % AudioRing::kCapacityFrames;
                ring.count -= take;
            }
        }
        for (std::size_t i = 0u; i < chunk * 2u; ++i) {
            const std::int32_t scaled = (mix[i] * vol) / 100;
            const std::int32_t clamped = scaled < -32768 ? -32768 : (scaled > 32767 ? 32767 : scaled);
            out[i] = static_cast<std::int16_t>(clamped);
        }
        SDL_PutAudioStreamData(stream, out.data(), static_cast<int>(chunk * 2u * sizeof(std::int16_t)));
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
