// The player's settings file and the HUD settings page (docs/design/game-ui.md "Settings").

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

import vortex.core;

using namespace vortex;

namespace {
    constexpr glm::vec2 kScreen{1280.0f, 720.0f};
    constexpr int kScale = 2;

    SettingsPage::Result Press(SettingsPage& page, const MenuInput& input) { return page.HandleInput(input, kScreen, kScale); }
}

TEST(GameSettings, RoundTripsAndRefusesBadValues) {
    GameSettings custom{0.75f, false, 1.5f, 90, false, false, 60, 40, 0, 100, 20};
    custom.renderScale = 1.25f;
    custom.viewChunks = 64;
    custom.fog = FogSetting::High;
    custom.skyDetail = true;
    custom.frameRate = FrameRateCorner::Full;
    custom.classicKeys = true;
    custom.wheelSteps = false;
    custom.hotbar = {1, kHotbarEmpty, 15, 0, 7};
    custom.darkBrightness = 175;
    custom.eyeAdaptation = false;
    custom.puzzleHints = false;
    custom.playerName = "mage-00a1_B";
    GameSettings parsed;
    std::string error;
    ASSERT_TRUE(ParseGameSettings(FormatGameSettings(custom), parsed, &error)) << error;
    EXPECT_EQ(parsed, custom);
    EXPECT_EQ(FormatGameSettings(GameSettings{}),
              "# Shredborne settings (key = value)\nrender_scale = 0.60\nvsync = on\nsensitivity = 1.00\nfov = 60\nplay_bounds = on\nminimap = on\n"
              "master_volume = 100\nsfx_volume = 100\nambience_volume = 80\nui_volume = 80\nmusic_volume = 70\n"
              "view_distance = 48\nfog = low\nsky = low\nshow_fps = off\nnumber_keys = hotbar\nmouse_wheel = hotbar\nhotbar = 9,8,12,4,10\n"
              "dark_brightness = 100\neye_adaptation = on\npuzzle_hints = on\n");

    for (const char* bad : {"render_scale = 2.5", "render_scale = 0.2", "render_scale = abc", "vsync = yes", "sensitivity = 0.1", "fov = 49",
                            "fov = 70.5", "fov 70", "play_bounds = 1", "minimap = maybe", "master_volume = 101", "sfx_volume = -1",
                            "music_volume = 50.5", "view_distance = 38", "view_distance = 49", "view_distance = 66", "fog = off", "sky = medium",
                            "show_fps = on", "number_keys = 1-8", "mouse_wheel = all", "hotbar = 1,2,3,4", "hotbar = 1,2,3,4,5,6",
                            "hotbar = 1,2,3,4,255", "hotbar = 1,2,3,4,16", "hotbar = 1,2,x,4,5", "hotbar = 1,,3,4,5",
                            "dark_brightness = 0", "dark_brightness = 49", "dark_brightness = 201", "dark_brightness = 1.5",
                            "eye_adaptation = yes", "puzzle_hints = 1", "player_name = two words", "player_name = abcdefghijklmnopqrstuvwxy"}) {
        GameSettings s = custom;
        error.clear();
        EXPECT_FALSE(ParseGameSettings(bad, s, &error)) << bad;
        EXPECT_EQ(s, custom) << bad;
        EXPECT_EQ(error.rfind("line 1: ", 0), 0u) << bad << ": " << error;
    }
    GameSettings s;
    EXPECT_FALSE(ParseGameSettings("fov 70", s, &error));
    EXPECT_EQ(error, "line 1: expected key = value");
    EXPECT_FALSE(ParseGameSettings("fov = 70\nvsync = maybe\n", s, nullptr));   // no error string asked for
    EXPECT_EQ(s, GameSettings{});
    // A file from before [ui-1] (no new keys) reads with the new defaults; spaces round the hotbar's commas are fine.
    ASSERT_TRUE(ParseGameSettings("render_scale = 0.75\nhotbar = 9, 8 ,-,4,10\n", s, &error)) << error;
    EXPECT_FLOAT_EQ(s.renderScale, 0.75f);
    EXPECT_EQ(s.hotbar[2], kHotbarEmpty);
    EXPECT_EQ(s.viewChunks, 48);

    // The file: saved into a folder that does not exist yet, read back; a missing file is no settings.
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / std::format("vortex-settings-test-{}", ::testing::UnitTest::GetInstance()->random_seed());
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    const std::filesystem::path file = dir / "shredborne" / "settings.txt";
    EXPECT_FALSE(LoadGameSettings(file).has_value());
    ASSERT_TRUE(SaveGameSettings(file, custom));
    const std::optional<GameSettings> loaded = LoadGameSettings(file);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(*loaded, custom);
    std::filesystem::remove_all(dir, ec);
}

TEST(GameSettings, UnknownKeysAndCommentsAreSkipped) {
    GameSettings s;
    std::string error;
    ASSERT_TRUE(ParseGameSettings("# x\n\n  colour = red\nfov = 80\r\n", s, &error)) << error;
    EXPECT_EQ(s.fovDegrees, 80);
    GameSettings expected;
    expected.fovDegrees = 80;
    EXPECT_EQ(s, expected);
}

TEST(GraphicsPresets, LowIsTheDefaultAndEachPresetRoundTrips) {
    EXPECT_EQ(GraphicsPresetOf(GameSettings{}), GraphicsPreset::Low);
    for (int p = 0; p < kGraphicsPresets; ++p) {
        const GameSettings s = WithGraphicsPreset(GameSettings{}, static_cast<GraphicsPreset>(p));
        EXPECT_EQ(GraphicsPresetOf(s), static_cast<GraphicsPreset>(p)) << GraphicsPresetName(static_cast<GraphicsPreset>(p));
        // A preset changes only the four graphics values.
        GameSettings rest = s;
        rest.renderScale = 0.6f;
        rest.viewChunks = 48;
        rest.fog = FogSetting::Low;
        rest.skyDetail = false;
        EXPECT_EQ(rest, GameSettings{});
    }
    EXPECT_EQ(WithGraphicsPreset(GameSettings{}, GraphicsPreset::Custom), GameSettings{});
    EXPECT_STREQ(GraphicsPresetName(GraphicsPreset::Custom), "Custom");
    EXPECT_EQ(ViewDistanceMetres(48), 92);
    EXPECT_EQ(ViewDistanceMetres(64), 124);
}

TEST(SettingsPage, ActivatingCyclesThePresets) {
    SettingsPage page;
    page.Open(GameSettings{});
    ASSERT_TRUE(page.IsOpen());
    ASSERT_EQ(page.Tab(), SettingsTab::Graphics);
    ASSERT_EQ(page.ItemIds(), (std::vector<int>{SettingsPage::kPreset, SettingsPage::kRenderScale, SettingsPage::kViewDistance, SettingsPage::kFog,
                                                SettingsPage::kSky, SettingsPage::kDarkBrightness, SettingsPage::kEyeAdaptation,
                                                SettingsPage::kVsync, SettingsPage::kBack}));
    // The preset walks Low -> Medium -> High -> Ultra -> Low; Left goes back.
    for (GraphicsPreset want : {GraphicsPreset::Medium, GraphicsPreset::High, GraphicsPreset::Ultra, GraphicsPreset::Low}) {
        const SettingsPage::Result r = Press(page, MenuInput{.activate = true});
        EXPECT_TRUE(r.changed);
        EXPECT_FALSE(r.closed);
        EXPECT_EQ(GraphicsPresetOf(page.Settings()), want);
    }
    EXPECT_TRUE(Press(page, MenuInput{.left = true}).changed);
    EXPECT_EQ(GraphicsPresetOf(page.Settings()), GraphicsPreset::Ultra);
    EXPECT_FLOAT_EQ(page.Settings().renderScale, 1.5f);
    EXPECT_EQ(page.Settings().viewChunks, 64);
    Press(page, MenuInput{.right = true});   // Ultra -> Low
    EXPECT_EQ(page.Settings(), GameSettings{}) << "Low is the default";

    // Render scale: 0.6 -> 0.75 -> 1.0 -> 1.25 -> 1.5 -> 2.0 -> 0.5 -> 0.6; off a preset value the preset is Custom.
    EXPECT_FALSE(Press(page, MenuInput{.down = true}).changed);
    for (float want : {0.75f, 1.0f, 1.25f, 1.5f, 2.0f, 0.5f, 0.6f}) {
        EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
        EXPECT_FLOAT_EQ(page.Settings().renderScale, want);
    }
    Press(page, MenuInput{.right = true});
    EXPECT_EQ(GraphicsPresetOf(page.Settings()), GraphicsPreset::Custom);
    Press(page, MenuInput{.left = true});
    EXPECT_EQ(GraphicsPresetOf(page.Settings()), GraphicsPreset::Low);
    // View distance: 48 -> 56 -> 64 -> 48 chunks; Left from 48 is 64.
    Press(page, MenuInput{.down = true});
    for (int want : {56, 64, 48}) {
        EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
        EXPECT_EQ(page.Settings().viewChunks, want);
    }
    Press(page, MenuInput{.left = true});
    EXPECT_EQ(page.Settings().viewChunks, 64);
    Press(page, MenuInput{.right = true});
    // Fog low -> medium -> high -> low; the sky and vsync toggle.
    Press(page, MenuInput{.down = true});
    for (FogSetting want : {FogSetting::Medium, FogSetting::High, FogSetting::Low}) {
        EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
        EXPECT_EQ(page.Settings().fog, want);
    }
    Press(page, MenuInput{.down = true});
    EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
    EXPECT_TRUE(page.Settings().skyDetail);
    Press(page, MenuInput{.activate = true});
    // Dark brightness (exposure.md): 100 -> 125 ... 200 -> 50 -> 75 -> 100 %; Left from 100 is 75.
    Press(page, MenuInput{.down = true});
    for (int want : {125, 150, 175, 200, 50, 75, 100}) {
        EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
        EXPECT_EQ(page.Settings().darkBrightness, want);
    }
    Press(page, MenuInput{.left = true});
    EXPECT_EQ(page.Settings().darkBrightness, 75);
    Press(page, MenuInput{.right = true});
    // Eye adaptation (exposure.md [eye-2]) toggles.
    Press(page, MenuInput{.down = true});
    EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
    EXPECT_FALSE(page.Settings().eyeAdaptation);
    Press(page, MenuInput{.activate = true});
    Press(page, MenuInput{.down = true});
    EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
    EXPECT_FALSE(page.Settings().vsync);
    EXPECT_TRUE(page.IsOpen());

    // Controls: mouse speed walks its presets and wraps; the number keys and the wheel toggle.
    const SettingsPage::Result t = Press(page, MenuInput{.nextTab = true});
    EXPECT_TRUE(t.tabChanged);
    EXPECT_FALSE(t.changed);
    ASSERT_EQ(page.Tab(), SettingsTab::Controls);
    EXPECT_EQ(page.Focus(), 0) << "a new tab starts at its first item";
    for (float want : {1.25f, 1.5f, 2.0f, 0.5f}) {
        EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
        EXPECT_FLOAT_EQ(page.Settings().sensitivity, want);
    }
    Press(page, MenuInput{.down = true});
    EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
    EXPECT_TRUE(page.Settings().classicKeys);
    Press(page, MenuInput{.down = true});
    EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
    EXPECT_FALSE(page.Settings().wheelSteps);

    // Audio: the volumes step by 20 and wrap to 0; a value that is no step goes to the next one.
    Press(page, MenuInput{.nextTab = true});
    ASSERT_EQ(page.Tab(), SettingsTab::Audio);
    for (int want : {0, 20, 40}) {
        EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
        EXPECT_EQ(page.Settings().masterVolume, want);
    }
    for (int i = 0; i < 4; ++i) Press(page, MenuInput{.down = true});
    EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
    EXPECT_EQ(page.Settings().musicVolume, 80) << "70 from the defaults goes to the next step";

    // Gameplay: field of view, the minimap, play bounds ([wp-5]), the frame-rate corner.
    Press(page, MenuInput{.nextTab = true});
    ASSERT_EQ(page.Tab(), SettingsTab::Gameplay);
    for (int want : {70, 80, 90, 100, 60}) {
        EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
        EXPECT_EQ(page.Settings().fovDegrees, want);
    }
    Press(page, MenuInput{.down = true});
    EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
    EXPECT_FALSE(page.Settings().minimap);
    Press(page, MenuInput{.down = true});
    EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
    EXPECT_FALSE(page.Settings().playBounds);
    Press(page, MenuInput{.down = true});
    for (FrameRateCorner want : {FrameRateCorner::Fps, FrameRateCorner::Full, FrameRateCorner::Off}) {
        EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
        EXPECT_EQ(page.Settings().frameRate, want);
    }
    Press(page, MenuInput{.down = true});
    EXPECT_TRUE(Press(page, MenuInput{.activate = true}).changed);
    EXPECT_FALSE(page.Settings().puzzleHints);
    // E wraps to Graphics, Q back to Gameplay.
    Press(page, MenuInput{.nextTab = true});
    EXPECT_EQ(page.Tab(), SettingsTab::Graphics);
    Press(page, MenuInput{.prevTab = true});
    EXPECT_EQ(page.Tab(), SettingsTab::Gameplay);

    GameSettings odd;
    odd.renderScale = 0.9f;   // a value from the file that is no preset
    EXPECT_EQ(GraphicsPresetOf(odd), GraphicsPreset::Custom);
    SettingsPage other;
    other.Open(odd);
    Press(other, MenuInput{.down = true});
    EXPECT_TRUE(Press(other, MenuInput{.activate = true}).changed);
    EXPECT_FLOAT_EQ(other.Settings().renderScale, 1.0f);
    // Custom's next preset is Low, its previous one Ultra.
    SettingsPage custom;
    custom.Open(odd);
    Press(custom, MenuInput{.left = true});
    EXPECT_EQ(GraphicsPresetOf(custom.Settings()), GraphicsPreset::Ultra);
}

TEST(SettingsPage, TabsAreClickedAndTheControlsListIsDrawn) {
    SettingsPage page;
    page.SetControlsText("W A S D|walk\nC (hold)|the spell wheel");
    page.Open(GameSettings{}, SettingsTab::Controls);
    HudCanvas canvas;
    canvas.Begin(kScreen);
    page.Draw(canvas, kScreen, kScale);
    const size_t controlsQuads = canvas.Quads().size();
    const HudRect audio = page.TabRect(SettingsTab::Audio);
    ASSERT_GT(audio.w, 0.0f);
    // The tabs never overlap and stay inside the panel.
    for (int i = 0; i + 1 < kSettingsTabs; ++i) {
        const HudRect a = page.TabRect(static_cast<SettingsTab>(i)), b = page.TabRect(static_cast<SettingsTab>(i + 1));
        EXPECT_LE(a.x + a.w, b.x);
        EXPECT_EQ(a.y, b.y);
    }
    // A click on the Audio tab shows it; a click elsewhere changes nothing.
    MenuInput click{.hasMouse = true, .mouseMoved = true, .mouse = glm::vec2(audio.x + 2.0f, audio.y + 2.0f), .click = true};
    EXPECT_TRUE(Press(page, click).tabChanged);
    EXPECT_EQ(page.Tab(), SettingsTab::Audio);
    click.mouse = glm::vec2(1.0f, 1.0f);
    EXPECT_FALSE(Press(page, click).tabChanged);
    EXPECT_EQ(page.Tab(), SettingsTab::Audio);
    // The Controls tab draws its key list: the glyphs of "WASDwalkC(hold)thespellwheel" at least.
    canvas.Begin(kScreen);
    page.Draw(canvas, kScreen, kScale);
    EXPECT_GT(controlsQuads, canvas.Quads().size());
    // Back is the last item on every tab.
    for (int tab = 0; tab < kSettingsTabs; ++tab) {
        page.SetTab(static_cast<SettingsTab>(tab));
        ASSERT_FALSE(page.ItemIds().empty());
        EXPECT_EQ(page.ItemIds().back(), SettingsPage::kBack);
    }
}

TEST(SettingsPage, BackClosesThePage) {
    GameSettings start;
    start.fovDegrees = 90;
    SettingsPage page;
    page.Open(start);
    SettingsPage::Result r = Press(page, MenuInput{.back = true});
    EXPECT_TRUE(r.closed);
    EXPECT_FALSE(r.changed);
    EXPECT_FALSE(page.IsOpen());
    EXPECT_EQ(page.Settings(), start);

    page.Open(start);
    for (int i = 0; i < 8; ++i) Press(page, MenuInput{.down = true});
    r = Press(page, MenuInput{.activate = true});
    EXPECT_TRUE(r.closed);
    EXPECT_FALSE(r.changed);
    EXPECT_FALSE(page.IsOpen());
    EXPECT_EQ(page.Settings(), start);
    // Left / Right on Back change nothing.
    page.Open(start);
    for (int i = 0; i < 8; ++i) Press(page, MenuInput{.down = true});
    EXPECT_FALSE(Press(page, MenuInput{.right = true}).changed);
    EXPECT_TRUE(page.IsOpen());
    // A closed page takes no input.
    page.Close();
    r = Press(page, MenuInput{.activate = true});
    EXPECT_FALSE(r.closed);
    EXPECT_FALSE(r.changed);
}

// The view distance applies at the next start offline and at the next join in a session, where the server's zones may
// hold less: the page says which.
TEST(SettingsPage, TheViewDistanceSaysWhenAndHowFarItApplies) {
    SettingsPage page;
    EXPECT_EQ(page.ViewDistanceNote(64), "next start");
    page.SetSessionView(48);
    EXPECT_EQ(page.ViewDistanceNote(48), "next join");
    EXPECT_EQ(page.ViewDistanceNote(56), "server limit 92 m");
    EXPECT_EQ(page.ViewDistanceNote(64), "server limit 92 m");
    page.SetSessionView(0);
    EXPECT_EQ(page.ViewDistanceNote(64), "next join");
}
