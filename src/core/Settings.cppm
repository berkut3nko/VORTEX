module;

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

export module vortex.core:settings;

import :hud;

export namespace vortex {

    /// @brief The fog preset as the settings name it (graphics::FogPreset Low..High; Off is a flag only).
    enum class FogSetting : uint8_t { Low = 1, Medium = 2, High = 3 };
    /// @brief The top-right frame-rate text: none, `N fps`, or the fps with the CPU and GPU milliseconds.
    enum class FrameRateCorner : uint8_t { Off = 0, Fps = 1, Full = 2 };

    /// @brief The hotbar's slots (docs/design/game-ui.md "Spell selection, the hotbar and the clean HUD").
    inline constexpr size_t kHotbarSlots = 5;
    /// @brief An empty hotbar slot. Spell ids are 0-15; item ids will take another range.
    inline constexpr uint8_t kHotbarEmpty = 255;

    /// @brief The player's settings (docs/design/game-ui.md "Settings"). Saved as `key = value` lines.
    struct GameSettings {
        float renderScale = 0.6f;   ///< RenderSettings::renderScale; file 0.25..2.0
        bool vsync = true;          ///< true: PresentPreference::FifoRelaxed, false: Immediate
        float sensitivity = 1.0f;   ///< Multiplier of the game's look sensitivity; file 0.25..4.0
        int fovDegrees = 60;        ///< Vertical field of view; file 50..110
        bool playBounds = true;     ///< RenderSettings::playBounds: draw a session's play bounds ([wp-5])
        bool minimap = true;        ///< draw the minimap (docs/design/map.md "Minimap and full map")
        /// Sound volumes in percent, file 0..100 (docs/design/audio.md "Settings"): the master bus and the four under it.
        int masterVolume = 100;
        int sfxVolume = 100;
        int ambienceVolume = 80;
        int uiVolume = 80;
        int musicVolume = 70;
        // [ui-1] (game-ui.md "Settings"):
        int viewChunks = 48;                         ///< The world window across in chunks; 48, 56 or 64 (64 keeps the store under 7000); at the next start offline, at the next join in a session (at most the server's limit)
        FogSetting fog = FogSetting::Low;            ///< RenderSettings::fogPreset
        bool skyDetail = false;                      ///< RenderSettings::skyDetail
        FrameRateCorner frameRate = FrameRateCorner::Off;
        bool classicKeys = false;                    ///< 1-8 / Shift+1-8 pick the bar pages (the scheme before [ui-1])
        bool wheelSteps = true;                      ///< the mouse wheel steps through the hotbar (false: off)
        /// The game's spell ids by slot (keys 1-5): Fireball, Rebar Lance, Barricade Wave, Rising Spire, Dash.
        std::array<uint8_t, kHotbarSlots> hotbar{9, 8, 12, 4, 10};
        /// exposure.md "The light floor": the floor in percent of its default; file 50..200 (no 0: the floor stays).
        int darkBrightness = 100;
        /// exposure.md "Eye adaptation" ([eye-2]): follow the scene's brightness (a headless run keeps it off).
        bool eyeAdaptation = true;
        /// [pz-3] puzzles.md "Readability" 4: name a spell of the solution after a minute without progress at a device.
        bool puzzleHints = true;
        /// [pz-3] The name a server keeps the player's quests under: 1..24 letters, digits, '-' or '_'; empty: the game makes one.
        std::string playerName;
        friend bool operator==(const GameSettings&, const GameSettings&) = default;
    };

    /// @brief The view distances the page offers (window chunks across).
    inline constexpr std::array<int, 3> kViewChunkSteps{48, 56, 64};

    /// @brief The graphics presets (game-ui.md "Graphics presets and their cost"). Custom: the four values match none.
    enum class GraphicsPreset : uint8_t { Low = 0, Medium = 1, High = 2, Ultra = 3, Custom = 4 };
    inline constexpr int kGraphicsPresets = 4;
    const char* GraphicsPresetName(GraphicsPreset preset);
    /// @brief `settings` with the preset's render scale, view distance, fog and sky detail (Custom: unchanged).
    GameSettings WithGraphicsPreset(GameSettings settings, GraphicsPreset preset);
    /// @brief The preset whose four values `settings` has, else Custom.
    GraphicsPreset GraphicsPresetOf(const GameSettings& settings);
    /// @brief The view radius in metres of a window `viewChunks` across at 0.125 m voxels (4 m chunks): (n / 2 - 1) x 4.
    int ViewDistanceMetres(int viewChunks);

    /// @brief Parses `text`. On success writes `out` and returns true; on the first bad line returns false,
    /// leaves `out` unchanged and, if `error` is given, writes "line N: ...".
    bool ParseGameSettings(std::string_view text, GameSettings& out, std::string* error);
    /// @brief The file text: a comment line, then render_scale, vsync, sensitivity, fov, play_bounds, minimap, master_volume,
    /// sfx_volume, ambience_volume, ui_volume, music_volume, view_distance, fog, sky, show_fps, number_keys, mouse_wheel, hotbar,
    /// dark_brightness, eye_adaptation, puzzle_hints and, when there is one, player_name.
    std::string FormatGameSettings(const GameSettings& settings);
    /// @brief The default file path: `%APPDATA%/Shredborne/settings.txt` on Windows, else
    /// `$XDG_CONFIG_HOME/shredborne/settings.txt` or `$HOME/.config/shredborne/settings.txt`; empty when no home
    /// directory is known.
    std::filesystem::path DefaultSettingsPath();
    /// @brief Reads and parses `path`; std::nullopt when it is missing or bad (a bad file is logged as a warning).
    std::optional<GameSettings> LoadGameSettings(const std::filesystem::path& path);
    /// @brief Writes `settings` to `path` (parent directories created). false on failure (logged).
    bool SaveGameSettings(const std::filesystem::path& path, const GameSettings& settings);

    /// @brief The settings page's tabs, left to right.
    enum class SettingsTab : uint8_t { Graphics = 0, Controls = 1, Audio = 2, Gameplay = 3 };
    inline constexpr int kSettingsTabs = 4;

    /**
     * @brief The HUD settings page shown from the pause menu: a row of tabs over the items of the shown tab. Q / E,
     * Tab or a click on a tab change the tab; Enter, Space, a click or Right step the focused item to its next value,
     * Left to the one before; Back or Escape close the page.
     */
    class SettingsPage {
    public:
        enum Item : int {
            kRenderScale = 1, kVsync = 2, kSensitivity = 3, kFov = 4, kBack = 5, kPlayBounds = 6,
            kMasterVolume = 7, kSfxVolume = 8, kAmbienceVolume = 9, kUiVolume = 10, kMusicVolume = 11, kMinimap = 12,
            kPreset = 13, kViewDistance = 14, kFog = 15, kSky = 16, kFrameRate = 17, kNumberKeys = 18, kMouseWheel = 19,
            kDarkBrightness = 20, kEyeAdaptation = 21, kPuzzleHints = 22
        };
        struct Result {
            bool changed = false;     ///< A setting changed this frame (apply and save it).
            bool closed = false;      ///< Back or Escape: show the pause menu again.
            bool tabChanged = false;  ///< The shown tab changed (the game's menu sound).
        };

        void Open(const GameSettings& current, SettingsTab tab = SettingsTab::Graphics);
        bool IsOpen() const { return m_Open; }
        void Close() { m_Open = false; }
        const GameSettings& Settings() const { return m_Settings; }
        SettingsTab Tab() const { return m_Tab; }
        /// @brief Shows `tab` with the focus on its first item.
        void SetTab(SettingsTab tab);
        /// @brief The view distance's note: "next start" offline; in a session "server limit N m" past the limit, else
        /// "next join".
        std::string ViewDistanceNote(int viewChunks) const;
        /// @brief In a session: the server's window limit (chunks; 0 none). The view distance then reads "(server limit N m)"
        /// while the setting is past it, else "(next join)"; offline (the default) "(next start)".
        void SetSessionView(int limitChunks) {
            m_Session = true;
            m_ViewLimit = limitChunks;
        }
        /// @brief The read-only text under the Controls tab's items: lines of `key|what it does` (the game's keys).
        void SetControlsText(std::string text) { m_Controls = std::move(text); }
        /// @brief The focused item's index (a change is a move: the game's menu sound).
        int Focus() const { return m_Menu.Focus(); }
        /// @brief The shown tab's item ids, top to bottom (Back last).
        std::vector<int> ItemIds() const;
        /// @brief The rectangle of tab `tab` after a HandleInput or Draw (for clicks).
        HudRect TabRect(SettingsTab tab) const { return m_Tabs[static_cast<size_t>(tab)]; }
        /// @brief One frame of input (lays the page out for `screen` / `scale` first).
        Result HandleInput(const MenuInput& input, glm::vec2 screen, int scale);
        void Draw(HudCanvas& canvas, glm::vec2 screen, int scale);

    private:
        void Rebuild();                     ///< Item labels from m_Settings, focus kept.
        void Layout(glm::vec2 screen, int scale);
        bool Step(int id, int direction);   ///< The item's next (+1) or previous (-1) value; false for none.
        Menu m_Menu;
        GameSettings m_Settings;
        SettingsTab m_Tab = SettingsTab::Graphics;
        std::string m_Controls;
        bool m_Session = false;
        int m_ViewLimit = 0;
        std::vector<int> m_Ids;
        std::array<HudRect, kSettingsTabs> m_Tabs{};
        int m_Scale = 1;
        bool m_Open = false;
    };
}
