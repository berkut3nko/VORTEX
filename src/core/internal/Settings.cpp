module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

module vortex.core;

namespace vortex {

    namespace {
        std::string_view Trim(std::string_view text) {
            const size_t begin = text.find_first_not_of(" \t");
            if (begin == std::string_view::npos) return {};
            const size_t end = text.find_last_not_of(" \t");
            return text.substr(begin, end - begin + 1);
        }

        /// The whole of `text` as a number; nothing may be left over.
        template <typename T>
        bool ParseWhole(std::string_view text, T& out) {
            if (text.empty()) return false;
            T value{};
            const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (ec != std::errc() || end != text.data() + text.size()) return false;
            out = value;
            return true;
        }

        /// The step after `current` (direction +1: the first step above it, else the first) or before it (-1: the last
        /// step below it, else the last). Floats compare with 0.001 of slack: no float equality.
        template <typename T>
        T StepIn(std::span<const T> steps, T current, int direction) {
            const T slack = static_cast<T>(std::is_floating_point_v<T> ? 0.001 : 0);
            if (direction >= 0) {
                for (T p : steps)
                    if (p > current + slack) return p;
                return steps.front();
            }
            for (size_t i = steps.size(); i-- > 0;)
                if (steps[i] < current - slack) return steps[i];
            return steps.back();
        }

        constexpr std::array<float, 7> kRenderScales{0.5f, 0.6f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f};
        constexpr std::array<float, 6> kSensitivities{0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f};
        constexpr std::array<int, 5> kFovs{60, 70, 80, 90, 100};
        constexpr std::array<int, 6> kVolumes{0, 20, 40, 60, 80, 100};
        constexpr std::array<int, 7> kDarkBrightnesses{50, 75, 100, 125, 150, 175, 200};

        /// The presets' four values (game-ui.md "Graphics presets and their cost").
        struct PresetValues {
            float renderScale;
            int viewChunks;
            FogSetting fog;
            bool skyDetail;
        };
        constexpr std::array<PresetValues, kGraphicsPresets> kPresets{{
            {0.6f, 48, FogSetting::Low, false},     // Low: the UHD 620, the build before [ui-1]
            {0.75f, 56, FogSetting::Medium, true},  // Medium
            {1.0f, 64, FogSetting::High, true},     // High: a GTX 1650 and up
            {1.5f, 64, FogSetting::High, true},     // Ultra: supersampled
        }};

        const char* OnOff(bool on) { return on ? "on" : "off"; }
        const char* FogName(FogSetting fog) { return fog == FogSetting::High ? "high" : fog == FogSetting::Medium ? "medium" : "low"; }
        const char* FrameRateName(FrameRateCorner c) { return c == FrameRateCorner::Full ? "full" : c == FrameRateCorner::Fps ? "fps" : "off"; }

        std::string HotbarText(const std::array<uint8_t, kHotbarSlots>& hotbar) {
            std::string text;
            for (size_t i = 0; i < hotbar.size(); ++i) {
                if (i > 0) text += ',';
                text += hotbar[i] == kHotbarEmpty ? std::string("-") : std::to_string(hotbar[i]);
            }
            return text;
        }

        bool ParseHotbar(std::string_view value, std::array<uint8_t, kHotbarSlots>& out) {
            std::array<uint8_t, kHotbarSlots> slots{};
            size_t count = 0;
            for (size_t start = 0; start <= value.size();) {
                const size_t comma = value.find(',', start);
                const std::string_view part = Trim(value.substr(start, comma == std::string_view::npos ? std::string_view::npos : comma - start));
                start = comma == std::string_view::npos ? value.size() + 1 : comma + 1;
                if (count >= slots.size()) return false;
                int id = 0;
                if (part == "-") id = kHotbarEmpty;
                else if (!ParseWhole(part, id) || id < 0 || id > 15) return false;   // spells 0..15 (items will take another range)
                slots[count++] = static_cast<uint8_t>(id);
            }
            if (count != slots.size()) return false;
            out = slots;
            return true;
        }
    }

    const char* GraphicsPresetName(GraphicsPreset preset) {
        switch (preset) {
            case GraphicsPreset::Low: return "Low";
            case GraphicsPreset::Medium: return "Medium";
            case GraphicsPreset::High: return "High";
            case GraphicsPreset::Ultra: return "Ultra";
            case GraphicsPreset::Custom: break;
        }
        return "Custom";
    }

    GameSettings WithGraphicsPreset(GameSettings settings, GraphicsPreset preset) {
        const auto index = static_cast<size_t>(preset);
        if (index >= kPresets.size()) return settings;
        settings.renderScale = kPresets[index].renderScale;
        settings.viewChunks = kPresets[index].viewChunks;
        settings.fog = kPresets[index].fog;
        settings.skyDetail = kPresets[index].skyDetail;
        return settings;
    }

    GraphicsPreset GraphicsPresetOf(const GameSettings& settings) {
        for (size_t i = 0; i < kPresets.size(); ++i) {
            const PresetValues& p = kPresets[i];
            if (std::abs(settings.renderScale - p.renderScale) < 0.001f && settings.viewChunks == p.viewChunks && settings.fog == p.fog &&
                settings.skyDetail == p.skyDetail)
                return static_cast<GraphicsPreset>(i);
        }
        return GraphicsPreset::Custom;
    }

    int ViewDistanceMetres(int viewChunks) { return (viewChunks / 2 - 1) * 4; }

    bool ParseGameSettings(std::string_view text, GameSettings& out, std::string* error) {
        GameSettings s = out;
        size_t lineNumber = 0;
        for (size_t start = 0; start <= text.size();) {
            ++lineNumber;
            const size_t newline = text.find('\n', start);
            std::string_view line = text.substr(start, newline == std::string_view::npos ? std::string_view::npos : newline - start);
            start = newline == std::string_view::npos ? text.size() + 1 : newline + 1;
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            line = Trim(line);
            if (line.empty() || line.front() == '#') continue;
            const size_t equals = line.find('=');
            if (equals == std::string_view::npos) {
                if (error != nullptr) *error = std::format("line {}: expected key = value", lineNumber);
                return false;
            }
            const std::string_view key = Trim(line.substr(0, equals));
            const std::string_view value = Trim(line.substr(equals + 1));
            bool ok = true;
            if (key == "render_scale") {
                float v = 0.0f;
                ok = ParseWhole(value, v) && std::isfinite(v) && v >= 0.25f && v <= 2.0f;
                if (ok) s.renderScale = v;
            } else if (key == "vsync") {
                ok = value == "on" || value == "off";
                if (ok) s.vsync = value == "on";
            } else if (key == "sensitivity") {
                float v = 0.0f;
                ok = ParseWhole(value, v) && std::isfinite(v) && v >= 0.25f && v <= 4.0f;
                if (ok) s.sensitivity = v;
            } else if (key == "fov") {
                int v = 0;
                ok = ParseWhole(value, v) && v >= 50 && v <= 110;
                if (ok) s.fovDegrees = v;
            } else if (key == "play_bounds") {
                ok = value == "on" || value == "off";
                if (ok) s.playBounds = value == "on";
            } else if (key == "minimap") {
                ok = value == "on" || value == "off";
                if (ok) s.minimap = value == "on";
            } else if (int* volume = key == "master_volume"     ? &s.masterVolume
                                     : key == "sfx_volume"      ? &s.sfxVolume
                                     : key == "ambience_volume" ? &s.ambienceVolume
                                     : key == "ui_volume"       ? &s.uiVolume
                                     : key == "music_volume"    ? &s.musicVolume
                                                                : nullptr) {
                int v = 0;
                ok = ParseWhole(value, v) && v >= 0 && v <= 100;
                if (ok) *volume = v;
            } else if (key == "view_distance") {
                // Window chunks across: even, 40..64 (the page offers kViewChunkSteps; 80 filled the store, game-ui.md).
                int v = 0;
                ok = ParseWhole(value, v) && v >= 40 && v <= 64 && v % 2 == 0;
                if (ok) s.viewChunks = v;
            } else if (key == "fog") {
                ok = value == "low" || value == "medium" || value == "high";
                if (ok) s.fog = value == "high" ? FogSetting::High : value == "medium" ? FogSetting::Medium : FogSetting::Low;
            } else if (key == "sky") {
                ok = value == "low" || value == "high";
                if (ok) s.skyDetail = value == "high";
            } else if (key == "show_fps") {
                ok = value == "off" || value == "fps" || value == "full";
                if (ok) s.frameRate = value == "full" ? FrameRateCorner::Full : value == "fps" ? FrameRateCorner::Fps : FrameRateCorner::Off;
            } else if (key == "number_keys") {
                ok = value == "hotbar" || value == "classic";
                if (ok) s.classicKeys = value == "classic";
            } else if (key == "mouse_wheel") {
                ok = value == "hotbar" || value == "off";
                if (ok) s.wheelSteps = value == "hotbar";
            } else if (key == "hotbar") {
                ok = ParseHotbar(value, s.hotbar);
            } else if (key == "dark_brightness") {
                int v = 0;
                ok = ParseWhole(value, v) && v >= 50 && v <= 200;
                if (ok) s.darkBrightness = v;
            } else if (key == "eye_adaptation") {
                ok = value == "on" || value == "off";
                if (ok) s.eyeAdaptation = value == "on";
            } else if (key == "puzzle_hints") {
                ok = value == "on" || value == "off";
                if (ok) s.puzzleHints = value == "on";
            } else if (key == "player_name") {
                ok = value.size() <= 24 && std::all_of(value.begin(), value.end(), [](char c) {
                         return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
                     });
                if (ok) s.playerName = value;
            }
            // Any other key is skipped: a newer game's file stays readable.
            if (!ok) {
                if (error != nullptr) *error = std::format("line {}: {}: bad value '{}'", lineNumber, key, value);
                return false;
            }
        }
        out = s;
        return true;
    }

    std::string FormatGameSettings(const GameSettings& settings) {
        return std::format("# Shredborne settings (key = value)\nrender_scale = {:.2f}\nvsync = {}\nsensitivity = {:.2f}\nfov = {}\nplay_bounds = {}\nminimap = {}\n"
                           "master_volume = {}\nsfx_volume = {}\nambience_volume = {}\nui_volume = {}\nmusic_volume = {}\n"
                           "view_distance = {}\nfog = {}\nsky = {}\nshow_fps = {}\nnumber_keys = {}\nmouse_wheel = {}\nhotbar = {}\n"
                           "dark_brightness = {}\neye_adaptation = {}\npuzzle_hints = {}\n{}",
                           settings.renderScale, OnOff(settings.vsync), settings.sensitivity, settings.fovDegrees, OnOff(settings.playBounds),
                           OnOff(settings.minimap), settings.masterVolume, settings.sfxVolume, settings.ambienceVolume, settings.uiVolume,
                           settings.musicVolume, settings.viewChunks, FogName(settings.fog), settings.skyDetail ? "high" : "low",
                           FrameRateName(settings.frameRate), settings.classicKeys ? "classic" : "hotbar", settings.wheelSteps ? "hotbar" : "off",
                           HotbarText(settings.hotbar), settings.darkBrightness, OnOff(settings.eyeAdaptation), OnOff(settings.puzzleHints),
                           settings.playerName.empty() ? std::string() : std::format("player_name = {}\n", settings.playerName));
    }

    std::filesystem::path DefaultSettingsPath() {
#ifdef _WIN32
        if (const char* appData = std::getenv("APPDATA"); appData != nullptr && *appData != '\0')
            return std::filesystem::path(appData) / "Shredborne" / "settings.txt";
        return {};
#else
        if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg != nullptr && *xdg != '\0')
            return std::filesystem::path(xdg) / "shredborne" / "settings.txt";
        if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0')
            return std::filesystem::path(home) / ".config" / "shredborne" / "settings.txt";
        return {};
#endif
    }

    std::optional<GameSettings> LoadGameSettings(const std::filesystem::path& path) {
        if (path.empty()) return std::nullopt;
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) || ec) return std::nullopt;   // no file yet: the defaults, quietly
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            Log::Warn("Settings: {}: cannot be read", path.string());
            return std::nullopt;
        }
        std::ostringstream text;
        text << in.rdbuf();
        GameSettings settings;
        std::string error;
        if (!ParseGameSettings(text.str(), settings, &error)) {
            Log::Warn("Settings: {}: {}", path.string(), error);
            return std::nullopt;
        }
        return settings;
    }

    bool SaveGameSettings(const std::filesystem::path& path, const GameSettings& settings) {
        if (path.empty()) return false;
        std::error_code ec;
        if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            Log::Warn("Settings: {}: {}", path.string(), ec.message());
            return false;
        }
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << FormatGameSettings(settings);
        out.close();
        if (!out) {
            Log::Warn("Settings: {}: cannot be written", path.string());
            return false;
        }
        return true;
    }

    // ---------------------------------------------------------------------------------------------
    //  The page
    // ---------------------------------------------------------------------------------------------

    namespace {
        constexpr std::array<const char*, kSettingsTabs> kTabNames{"Graphics", "Controls", "Audio", "Gameplay"};

        /// The Controls text's lines split at '|': the key column and the text column.
        struct ControlLine {
            std::string_view key, text;
        };
        std::vector<ControlLine> ControlLines(std::string_view text) {
            std::vector<ControlLine> lines;
            for (size_t start = 0; start < text.size();) {
                const size_t newline = text.find('\n', start);
                const std::string_view line = text.substr(start, newline == std::string_view::npos ? std::string_view::npos : newline - start);
                start = newline == std::string_view::npos ? text.size() : newline + 1;
                const size_t bar = line.find('|');
                lines.push_back(bar == std::string_view::npos ? ControlLine{line, {}} : ControlLine{line.substr(0, bar), line.substr(bar + 1)});
            }
            return lines;
        }
        /// The key column's width and the whole block's size at text scale 1.
        glm::vec2 ControlsSize(const std::vector<ControlLine>& lines, float* keyWidth) {
            float key = 0.0f, text = 0.0f;
            for (const ControlLine& l : lines) {
                key = std::max(key, BitmapFont::Measure(l.key, 1).x);
                text = std::max(text, BitmapFont::Measure(l.text, 1).x);
            }
            if (keyWidth != nullptr) *keyWidth = key;
            const float rows = static_cast<float>(lines.size());
            return lines.empty() ? glm::vec2(0.0f) : glm::vec2(key + 12.0f + text, rows * static_cast<float>(BitmapFont::kLineHeight));
        }
    }

    void SettingsPage::Open(const GameSettings& current, SettingsTab tab) {
        m_Settings = current;
        m_Open = true;
        m_Menu.SetTitle("SETTINGS");
        m_Menu.SetFooter("Q / E tab   Left / Right or Enter change   Esc back");
        m_Tab = tab;
        m_Menu.ClearItems();
        Rebuild();
        m_Menu.Open();
    }

    void SettingsPage::SetTab(SettingsTab tab) {
        m_Tab = tab;
        m_Menu.ClearItems();   // the focus goes to the first item
        Rebuild();
    }

    std::vector<int> SettingsPage::ItemIds() const { return m_Ids; }

    std::string SettingsPage::ViewDistanceNote(int viewChunks) const {
        if (!m_Session) return "next start";
        if (m_ViewLimit > 0 && viewChunks > m_ViewLimit) return std::format("server limit {} m", ViewDistanceMetres(m_ViewLimit));
        return "next join";
    }

    void SettingsPage::Rebuild() {
        const int focus = m_Menu.Focus();   // ClearItems resets it
        m_Menu.ClearItems();
        m_Ids.clear();
        const auto add = [this](std::string label, int id) {
            m_Menu.AddItem(std::move(label), id);
            m_Ids.push_back(id);
        };
        const GameSettings& s = m_Settings;
        switch (m_Tab) {
            case SettingsTab::Graphics:
                add(std::format("Preset          {}", GraphicsPresetName(GraphicsPresetOf(s))), kPreset);
                add(std::format("Render scale    {}%", static_cast<int>(std::lround(s.renderScale * 100.0f))), kRenderScale);
                add(std::format("View distance   {} m ({})", ViewDistanceMetres(s.viewChunks), ViewDistanceNote(s.viewChunks)), kViewDistance);
                add(std::format("Fog             {}", FogName(s.fog)), kFog);
                add(std::format("Sky detail      {}", s.skyDetail ? "high" : "low"), kSky);
                add(std::format("Dark brightness {}%", s.darkBrightness), kDarkBrightness);
                add(std::format("Eye adaptation  {}", OnOff(s.eyeAdaptation)), kEyeAdaptation);
                add(std::format("VSync           {}", OnOff(s.vsync)), kVsync);
                break;
            case SettingsTab::Controls:
                add(std::format("Mouse speed     {:.2f}", s.sensitivity), kSensitivity);
                add(std::format("Number keys     {}", s.classicKeys ? "classic 1-8" : "hotbar 1-5"), kNumberKeys);
                add(std::format("Mouse wheel     {}", s.wheelSteps ? "hotbar" : "off"), kMouseWheel);
                break;
            case SettingsTab::Audio:
                add(std::format("Volume          {}", s.masterVolume), kMasterVolume);
                add(std::format("  Effects       {}", s.sfxVolume), kSfxVolume);
                add(std::format("  Ambience      {}", s.ambienceVolume), kAmbienceVolume);
                add(std::format("  Interface     {}", s.uiVolume), kUiVolume);
                add(std::format("  Music         {}", s.musicVolume), kMusicVolume);
                break;
            case SettingsTab::Gameplay:
                add(std::format("Field of view   {}", s.fovDegrees), kFov);
                add(std::format("Minimap         {}", OnOff(s.minimap)), kMinimap);
                add(std::format("Play bounds     {}", OnOff(s.playBounds)), kPlayBounds);
                add(std::format("Frame rate      {}", FrameRateName(s.frameRate)), kFrameRate);
                add(std::format("Puzzle hints    {}", OnOff(s.puzzleHints)), kPuzzleHints);
                break;
        }
        add("Back", kBack);
        m_Menu.SetFocus(focus);
    }

    void SettingsPage::Layout(glm::vec2 screen, int scale) {
        m_Scale = std::max(scale, 1);
        float tabsWidth = 0.0f;
        for (const char* name : kTabNames) tabsWidth += BitmapFont::Measure(name, 1).x + 16.0f;
        // Every tab is as wide as the widest (the Controls tab's key list), so the panel keeps its width on a tab change.
        const glm::vec2 controls = ControlsSize(ControlLines(m_Controls), nullptr);
        const glm::vec2 header(std::max(tabsWidth, controls.x), static_cast<float>(BitmapFont::kGlyphHeight + 6));
        const glm::vec2 body = m_Tab == SettingsTab::Controls ? controls : glm::vec2(0.0f);
        m_Menu.SetReserve(header, body);
        m_Menu.Layout(screen, m_Scale);
        const HudRect row = m_Menu.HeaderRect();
        const float gap = 2.0f * static_cast<float>(m_Scale);
        const float w = std::floor((row.w - gap * static_cast<float>(kSettingsTabs - 1)) / static_cast<float>(kSettingsTabs));
        for (int i = 0; i < kSettingsTabs; ++i)
            m_Tabs[static_cast<size_t>(i)] = HudRect{row.x + static_cast<float>(i) * (w + gap), row.y, w, row.h};
    }

    bool SettingsPage::Step(int id, int direction) {
        GameSettings& s = m_Settings;
        switch (id) {
            case kPreset: {
                // From Custom the next preset is Low, the previous Ultra.
                const GraphicsPreset now = GraphicsPresetOf(s);
                int next = now == GraphicsPreset::Custom ? (direction >= 0 ? 0 : kGraphicsPresets - 1)
                                                         : (static_cast<int>(now) + (direction >= 0 ? 1 : kGraphicsPresets - 1)) % kGraphicsPresets;
                s = WithGraphicsPreset(s, static_cast<GraphicsPreset>(next));
                return true;
            }
            case kRenderScale: s.renderScale = StepIn<float>(kRenderScales, s.renderScale, direction); return true;
            case kViewDistance: s.viewChunks = StepIn<int>(kViewChunkSteps, s.viewChunks, direction); return true;
            case kFog: {
                constexpr std::array<int, 3> fogs{1, 2, 3};
                s.fog = static_cast<FogSetting>(StepIn<int>(fogs, static_cast<int>(s.fog), direction));
                return true;
            }
            case kSky: s.skyDetail = !s.skyDetail; return true;
            case kDarkBrightness: s.darkBrightness = StepIn<int>(kDarkBrightnesses, s.darkBrightness, direction); return true;
            case kEyeAdaptation: s.eyeAdaptation = !s.eyeAdaptation; return true;
            case kVsync: s.vsync = !s.vsync; return true;
            case kSensitivity: s.sensitivity = StepIn<float>(kSensitivities, s.sensitivity, direction); return true;
            case kNumberKeys: s.classicKeys = !s.classicKeys; return true;
            case kMouseWheel: s.wheelSteps = !s.wheelSteps; return true;
            case kPlayBounds: s.playBounds = !s.playBounds; return true;
            case kPuzzleHints: s.puzzleHints = !s.puzzleHints; return true;
            case kMinimap: s.minimap = !s.minimap; return true;
            case kFrameRate: {
                constexpr std::array<int, 3> corners{0, 1, 2};
                s.frameRate = static_cast<FrameRateCorner>(StepIn<int>(corners, static_cast<int>(s.frameRate), direction));
                return true;
            }
            case kFov: s.fovDegrees = StepIn<int>(kFovs, s.fovDegrees, direction); return true;
            case kMasterVolume:
            case kSfxVolume:
            case kAmbienceVolume:
            case kUiVolume:
            case kMusicVolume: {
                int& v = id == kMasterVolume     ? s.masterVolume
                         : id == kSfxVolume      ? s.sfxVolume
                         : id == kAmbienceVolume ? s.ambienceVolume
                         : id == kUiVolume       ? s.uiVolume
                                                 : s.musicVolume;
                v = StepIn<int>(kVolumes, v, direction);   // 0, 20 ... 100, then 0 again
                return true;
            }
            default: return false;
        }
    }

    SettingsPage::Result SettingsPage::HandleInput(const MenuInput& input, glm::vec2 screen, int scale) {
        Result result;
        if (!m_Open) return result;
        Layout(screen, scale);
        // The tabs: Q / E (Tab) or a click on one.
        int tab = static_cast<int>(m_Tab);
        if (input.prevTab) tab = (tab + kSettingsTabs - 1) % kSettingsTabs;
        if (input.nextTab) tab = (tab + 1) % kSettingsTabs;
        if (input.click && input.hasMouse)
            for (int i = 0; i < kSettingsTabs; ++i)
                if (m_Tabs[static_cast<size_t>(i)].Contains(input.mouse)) tab = i;
        if (tab != static_cast<int>(m_Tab)) {
            SetTab(static_cast<SettingsTab>(tab));
            Layout(screen, scale);
            result.tabChanged = true;
            return result;
        }
        const MenuEvent event = m_Menu.HandleInput(input);
        if (event.kind == MenuEvent::Kind::Back || (event.kind == MenuEvent::Kind::Activated && event.id == kBack)) {
            m_Open = false;
            result.closed = true;
            return result;
        }
        int id = -1, direction = 1;
        if (event.kind == MenuEvent::Kind::Activated) {
            id = event.id;
        } else if (input.left || input.right) {
            const int focus = m_Menu.Focus();
            if (focus >= 0 && focus < static_cast<int>(m_Ids.size())) id = m_Ids[static_cast<size_t>(focus)];
            direction = input.left ? -1 : 1;
        }
        if (id < 0 || !Step(id, direction)) return result;
        Rebuild();
        result.changed = true;
        return result;
    }

    void SettingsPage::Draw(HudCanvas& canvas, glm::vec2 screen, int scale) {
        if (!m_Open) return;
        Layout(screen, scale);
        m_Menu.Draw(canvas);
        const float s = static_cast<float>(m_Scale);
        // The tabs: the shown one amber with dark text, the others faint.
        for (int i = 0; i < kSettingsTabs; ++i) {
            const HudRect& r = m_Tabs[static_cast<size_t>(i)];
            const bool shown = i == static_cast<int>(m_Tab);
            canvas.Rect(r, shown ? Rgba(255, 206, 110, 230) : kHudSlot);
            canvas.Text({r.x + r.w * 0.5f, r.y + 3.0f * s}, kTabNames[static_cast<size_t>(i)], shown ? Rgba(20, 16, 10) : Rgba(220, 220, 225),
                        m_Scale, Align::Center, shown ? Rgba::Transparent() : kHudShadow);
        }
        if (m_Tab != SettingsTab::Controls) return;
        // The key list: keys amber in the left column, what they do in the right one.
        const std::vector<ControlLine> lines = ControlLines(m_Controls);
        float keyWidth = 0.0f;
        ControlsSize(lines, &keyWidth);
        const HudRect body = m_Menu.BodyRect();
        // A page of text: the veil behind it, a little wider than the text.
        canvas.Rect({body.x - 6.0f * s, body.y - 4.0f * s, body.w + 12.0f * s, body.h + 8.0f * s}, kHudScrim);
        float y = body.y;
        for (const ControlLine& l : lines) {
            canvas.Text({body.x, y}, l.key, Rgba(255, 206, 110), m_Scale, Align::Left, kHudShadow);
            canvas.Text({body.x + (keyWidth + 12.0f) * s, y}, l.text, Rgba(225, 225, 230), m_Scale, Align::Left, kHudShadow);
            y += static_cast<float>(BitmapFont::kLineHeight) * s;
        }
    }
}
