module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

module vortex.core;

namespace vortex {

    namespace {

        constexpr int kFirstGlyph = 32;
        constexpr int kGlyphCount = 95;    // 32..126

        struct GlyphArt {
            char c;
            std::array<const char*, BitmapFont::kGlyphHeight> rows;
        };

        constexpr GlyphArt kGlyphArt[] = {
#include "HudFont.inc"
        };
        static_assert(std::size(kGlyphArt) == kGlyphCount, "HudFont.inc must list every printable ASCII character");

        /// Turns the art into bitmaps. Any mistake in HudFont.inc stops the compilation here.
        consteval std::array<uint64_t, kGlyphCount> BuildGlyphs() {
            std::array<uint64_t, kGlyphCount> glyphs{};
            for (int i = 0; i < kGlyphCount; ++i) {
                const GlyphArt& art = kGlyphArt[i];
                if (art.c != static_cast<char>(kFirstGlyph + i)) throw "HudFont.inc: characters out of order";
                uint64_t bits = 0;
                for (int row = 0; row < BitmapFont::kGlyphHeight; ++row) {
                    const char* text = art.rows[static_cast<size_t>(row)];
                    if (text == nullptr) continue;
                    for (int col = 0; col < BitmapFont::kGlyphWidth; ++col) {
                        const char cell = text[col];
                        if (cell == '#') bits |= uint64_t{1} << (row * BitmapFont::kGlyphWidth + col);
                        else if (cell != '.') throw "HudFont.inc: rows are 5 cells of '.' or '#'";
                    }
                    if (text[BitmapFont::kGlyphWidth] != '\0') throw "HudFont.inc: a row is longer than 5 cells";
                }
                glyphs[static_cast<size_t>(i)] = bits;
            }
            return glyphs;
        }

        constexpr std::array<uint64_t, kGlyphCount> kGlyphs = BuildGlyphs();

        /// Pixel width of one line of `count` characters.
        float LineWidth(size_t count, int scale) {
            if (count == 0) return 0.0f;
            return static_cast<float>((static_cast<int>(count) * BitmapFont::kAdvance - 1) * scale);
        }

        HudQuad MakeQuad(float x, float y, float w, float h, Rgba color, uint64_t bits) {
            HudQuad quad;
            quad.x = x;
            quad.y = y;
            quad.w = w;
            quad.h = h;
            quad.color = color.value;
            quad.bitsLo = static_cast<uint32_t>(bits & 0xFFFFFFFFu);
            quad.bitsHi = static_cast<uint32_t>(bits >> 32);
            return quad;
        }
    }

    // ---------------------------------------------------------------------------------------------
    //  Layout
    // ---------------------------------------------------------------------------------------------

    HudRect PlaceRect(Anchor anchor, glm::vec2 size, glm::vec2 screen, glm::vec2 margin) {
        const int column = static_cast<int>(anchor) % 3;   // 0 left, 1 centre, 2 right
        const int row = static_cast<int>(anchor) / 3;      // 0 top, 1 middle, 2 bottom
        auto place = [](int slot, float extent, float available, float inset) {
            switch (slot) {
                case 0: return inset;
                case 1: return (available - extent) * 0.5f;
                default: return available - extent - inset;
            }
        };
        HudRect rect;
        rect.x = std::floor(place(column, size.x, screen.x, margin.x));
        rect.y = std::floor(place(row, size.y, screen.y, margin.y));
        rect.w = size.x;
        rect.h = size.y;
        return rect;
    }

    // ---------------------------------------------------------------------------------------------
    //  Font
    // ---------------------------------------------------------------------------------------------

    uint64_t BitmapFont::Glyph(char c) {
        const int code = static_cast<unsigned char>(c);
        if (code < kFirstGlyph || code >= kFirstGlyph + kGlyphCount) return kGlyphs['?' - kFirstGlyph];
        return kGlyphs[static_cast<size_t>(code - kFirstGlyph)];
    }

    bool BitmapFont::Pixel(uint64_t glyph, int x, int y) {
        if (x < 0 || y < 0 || x >= kGlyphWidth || y >= kGlyphHeight) return false;
        return ((glyph >> (y * kGlyphWidth + x)) & 1u) != 0;
    }

    glm::vec2 BitmapFont::Measure(std::string_view text, int scale) {
        scale = std::max(scale, 1);
        size_t lines = 1;
        size_t longest = 0;
        size_t current = 0;
        for (const char c : text) {
            if (c == '\n') {
                ++lines;
                current = 0;
                continue;
            }
            longest = std::max(longest, ++current);
        }
        const float height = static_cast<float>((static_cast<int>(lines) * kLineHeight - (kLineHeight - kGlyphHeight)) * scale);
        return {LineWidth(longest, scale), height};
    }

    // ---------------------------------------------------------------------------------------------
    //  Canvas
    // ---------------------------------------------------------------------------------------------

    void HudCanvas::Begin(glm::vec2 size) {
        m_Size = glm::max(size, glm::vec2(0.0f));
        m_Quads.clear();
        m_Overflowed = false;
        m_Dim = 0.0f;
        m_Vignette = glm::vec4(0.0f);
        m_VignetteColour = glm::vec3(0.5f, 0.02f, 0.01f);
    }

    void HudCanvas::EdgeVignette(float strength, glm::vec2 direction, float directionShare, glm::vec3 colour) {
        if (!(strength > 0.0f) || strength <= m_Vignette.x) return;   // also rejects NaN
        const float length = glm::length(direction);
        const bool aimed = std::isfinite(length) && length > 1.0e-4f && directionShare > 0.0f;
        const glm::vec2 d = aimed ? direction / length : glm::vec2(0.0f);
        m_Vignette = glm::vec4(std::min(strength, 1.0f), d.x, d.y, aimed ? std::min(directionShare, 1.0f) : 0.0f);
        m_VignetteColour = colour;
    }

    void HudCanvas::DimBackground(float amount) {
        if (!(amount > 0.0f)) return;   // also rejects NaN
        m_Dim = std::max(m_Dim, std::min(amount, 1.0f));
    }

    namespace {
        // The breath bar in text-scale pixels: the panel's size, its distance from the bottom (the status row ends 75 over
        // it) and the track inside the panel.
        constexpr float kBreathWidth = 156.0f, kBreathHeight = 17.0f, kBreathBottom = 80.0f, kBreathSlide = 12.0f;
        constexpr float kBreathTrackX = 16.0f, kBreathTrackWidth = 120.0f, kBreathTrackHeight = 7.0f;
        constexpr std::string_view kBreathWarning = "OUT OF BREATH";

        Rgba Faded(Rgba c, float share) { return c.WithAlpha(static_cast<uint8_t>(std::lround(static_cast<float>(c.A()) * std::clamp(share, 0.0f, 1.0f)))); }
    }

    HudRect BreathBar::Rest(glm::vec2 size, int scale) {
        const float s = static_cast<float>(scale);
        return {std::floor((size.x - kBreathWidth * s) * 0.5f), std::floor(size.y - (kBreathBottom + kBreathHeight) * s), kBreathWidth * s, kBreathHeight * s};
    }

    HudRect BreathBar::WarningRest(glm::vec2 size, int scale) {
        const float s = static_cast<float>(scale);
        const glm::vec2 text = BitmapFont::Measure(kBreathWarning, scale);
        return {std::floor((size.x - text.x) * 0.5f), Rest(size, scale).y - 13.0f * s, text.x, text.y};
    }

    void BreathBar::Update(float share, float dt) {
        share = std::clamp(share, 0.0f, 1.0f);
        if (share != m_Target) m_Draining = share < m_Target;
        m_Target = share;
        const bool wanted = share < 1.0f;
        if (wanted && m_Slide <= 0.0f) {
            m_Shown = share;
            m_Time = 0.0f;
        }
        m_Shown += (m_Target - m_Shown) * (1.0f - std::exp(-12.0f * dt));
        m_Slide = std::clamp(m_Slide + (wanted ? dt : -dt) / kSlideSeconds, 0.0f, 1.0f);
        m_Time += dt;
    }

    BreathBar::State BreathBar::Current() const {
        if (m_Target <= 0.0f) return State::Empty;
        return m_Target <= kCriticalShare ? State::Critical : m_Target <= kLowShare ? State::Low : State::Calm;
    }

    void BreathBar::Draw(HudCanvas& hud, float seconds) const {
        if (!Visible()) return;
        const int scale = hud.TextScale();
        const float s = static_cast<float>(scale);
        const float in = m_Slide * m_Slide * (3.0f - 2.0f * m_Slide);
        const State state = Current();
        const bool empty = state == State::Empty;
        const float rate = empty ? 3.0f : state == State::Critical ? 2.0f : 1.0f;   // pulses a second
        const float pulse = state == State::Calm ? 0.0f : 0.5f + 0.5f * std::sin(m_Time * rate * 6.2831853f);
        const Rgba colour = state == State::Calm ? Rgba(110, 222, 240) : state == State::Low ? Rgba(255, 196, 80) : Rgba(255, 84, 66);

        HudRect panel = Rest(hud.Size(), scale);
        panel.y += std::floor((1.0f - in) * kBreathSlide * s);
        hud.Rect(panel, Faded(empty ? Rgba(static_cast<uint8_t>(60.0f + 80.0f * pulse), 12, 14, 200) : Rgba(10, 12, 16, 170), in));
        hud.Frame(panel, Faded(state == State::Calm ? Rgba(255, 255, 255, 40) : colour.WithAlpha(static_cast<uint8_t>(90.0f + 165.0f * pulse)), in),
                  std::max(1.0f, (state == State::Calm ? 0.5f : 1.0f) * s));
        // The sign at the left: a bubble.
        hud.Cells({panel.x + 5.0f * s, panel.y + 4.0f * s, 5.0f * s, 9.0f * s}, MapIcons::Ring(), Faded(colour, in));

        const HudRect track{panel.x + kBreathTrackX * s, panel.y + (kBreathHeight - kBreathTrackHeight) * 0.5f * s, kBreathTrackWidth * s, kBreathTrackHeight * s};
        hud.Rect(track, Faded(Rgba(0, 0, 0, 170), in));
        const float fill = std::floor(track.w * std::clamp(empty ? 0.0f : m_Shown, 0.0f, 1.0f));
        if (fill > 0.0f) {
            hud.Rect({track.x, track.y, fill, track.h}, Faded(colour, in * (state == State::Calm ? 1.0f : 0.7f + 0.3f * pulse)));
            hud.Rect({track.x, track.y, fill, 2.0f * s}, Faded(Rgba(255, 255, 255, 70), in));
        }
        for (int quarter = 1; quarter < 4; ++quarter)
            hud.Rect({track.x + std::floor(track.w * 0.25f * static_cast<float>(quarter)), track.y, std::max(1.0f, 0.5f * s), track.h}, Faded(Rgba(0, 0, 0, 140), in));
        hud.Frame(track, Faded(Rgba(255, 255, 255, 70), in), std::max(1.0f, 0.5f * s));
        // Bubbles rise from the fill's end while the breath runs down.
        if (m_Draining && !empty)
            for (int i = 0; i < 3; ++i) {
                const float phase = m_Time * 0.8f + static_cast<float>(i) / 3.0f;
                const float up = phase - std::floor(phase);
                const float w = (i == 1 ? 3.0f : 2.0f) * s;
                const float sway = std::sin(phase * 6.0f + static_cast<float>(i) * 2.0f) * 2.0f * s;
                hud.Rect({std::floor(track.x + fill + sway), std::floor(track.y - up * 12.0f * s), w, w}, Faded(Rgba(190, 240, 250, 200), in * (1.0f - up)));
            }
        hud.Text({track.x + track.w + 5.0f * s, panel.y + 5.0f * s}, std::to_string(static_cast<int>(std::ceil(m_Target * seconds - 0.05f))), Faded(Rgba(235, 235, 240), in),
                 scale, Align::Left, Faded(Rgba(0, 0, 0, 170), in));
        if (empty) {
            const HudRect warning = WarningRest(hud.Size(), scale);
            hud.Text({warning.x, warning.y}, kBreathWarning, Faded(Rgba(255, 110, 90, static_cast<uint8_t>(150.0f + 105.0f * pulse)), in), scale, Align::Left,
                     Faded(Rgba(0, 0, 0, 200), in));
        }
    }

    int HudCanvas::TextScale() const { return std::max(1, static_cast<int>(m_Size.y) / 360); }

    int HudCanvas::ResolveScale(int scale) const { return scale > 0 ? scale : TextScale(); }

    void HudCanvas::Push(const HudQuad& quad) {
        if (!(quad.w > 0.0f) || !(quad.h > 0.0f)) return;
        if (m_Quads.size() >= kMaxQuads) {
            m_Overflowed = true;
            return;
        }
        m_Quads.push_back(quad);
    }

    void HudCanvas::Rect(const HudRect& rect, Rgba color) {
        if (color.A() == 0) return;
        Push(MakeQuad(rect.x, rect.y, rect.w, rect.h, color, BitmapFont::kSolid));
    }

    void HudCanvas::Frame(const HudRect& rect, Rgba color, float thickness) {
        const float t = std::min({thickness, rect.w * 0.5f, rect.h * 0.5f});
        if (!(t > 0.0f)) return;
        Rect({rect.x, rect.y, rect.w, t}, color);                          // top
        Rect({rect.x, rect.y + rect.h - t, rect.w, t}, color);             // bottom
        Rect({rect.x, rect.y + t, t, rect.h - 2.0f * t}, color);           // left
        Rect({rect.x + rect.w - t, rect.y + t, t, rect.h - 2.0f * t}, color);   // right
    }

    void HudCanvas::Map(const HudRect& rect, const MapView& view) {
        if (!(rect.w > 0.0f) || !(rect.h > 0.0f)) return;
        const long scale = std::clamp(std::lround(view.texelsPerPixel * 256.0f), 1L, 65535L);
        HudQuad quad;
        quad.x = rect.x;
        quad.y = rect.y;
        quad.w = rect.w;
        quad.h = rect.h;
        quad.color = static_cast<uint32_t>(scale) | static_cast<uint32_t>(view.opacity) << 24;
        quad.bitsLo = std::bit_cast<uint32_t>(static_cast<int32_t>(std::lround(view.centreTexel.x * 16.0f)));
        quad.bitsHi = std::bit_cast<uint32_t>(static_cast<int32_t>(std::lround(view.centreTexel.y * 16.0f)));
        quad.kind = (view.look == MapLook::Minimap ? kHudKindMapMinimap : kHudKindMapParchment) | (view.circle ? kHudFlagCircle : 0u);
        Push(quad);
    }

    void HudCanvas::Cells(const HudRect& rect, uint64_t bits, Rgba color) {
        bits &= BitmapFont::kSolid;
        if (bits == 0 || color.A() == 0) return;
        Push(MakeQuad(rect.x, rect.y, rect.w, rect.h, color, bits));
    }

    // ---------------------------------------------------------------------------------------------
    //  Map projection and marker icons
    // ---------------------------------------------------------------------------------------------

    namespace {
        /// The view as the quad carries it: the centre in 1/16 texel, the scale in 1/256.
        glm::vec2 QuadCentre(const MapView& v) { return glm::round(v.centreTexel * 16.0f) / 16.0f; }
        float QuadScale(const MapView& v) {
            return static_cast<float>(std::clamp(std::lround(v.texelsPerPixel * 256.0f), 1L, 65535L)) / 256.0f;
        }
    }

    glm::vec2 MapProjection::ToPixel(glm::vec2 texel) const { return Centre() + (texel - QuadCentre(view)) / QuadScale(view); }

    glm::vec2 MapProjection::ToTexel(glm::vec2 pixel) const { return QuadCentre(view) + (pixel - Centre()) * QuadScale(view); }

    bool MapProjection::Inside(glm::vec2 pixel, float inset) const {
        if (view.circle) return glm::length(pixel - Centre()) <= 0.5f * std::min(rect.w, rect.h) - inset;
        return pixel.x >= rect.x + inset && pixel.y >= rect.y + inset && pixel.x <= rect.x + rect.w - inset && pixel.y <= rect.y + rect.h - inset;
    }

    glm::vec2 MapProjection::ClampToRim(glm::vec2 pixel, float inset) const {
        if (Inside(pixel, inset)) return pixel;
        const glm::vec2 c = Centre();
        if (view.circle) {
            const glm::vec2 d = pixel - c;
            const float length = glm::length(d);
            return length > 0.0f ? c + d / length * (0.5f * std::min(rect.w, rect.h) - inset) : c;
        }
        return glm::clamp(pixel, glm::vec2(rect.x + inset, rect.y + inset), glm::vec2(rect.x + rect.w - inset, rect.y + rect.h - inset));
    }

    namespace {
        /// Nine rows of 5 cells, '#' set, top row first.
        consteval uint64_t Art(std::array<const char*, BitmapFont::kGlyphHeight> rows) {
            uint64_t bits = 0;
            for (int row = 0; row < BitmapFont::kGlyphHeight; ++row)
                for (int col = 0; col < BitmapFont::kGlyphWidth; ++col) {
                    const char cell = rows[static_cast<size_t>(row)][col];
                    if (cell == '#') bits |= uint64_t{1} << (row * BitmapFont::kGlyphWidth + col);
                    else if (cell != '.') throw "map icon: rows are 5 cells of '.' or '#'";
                }
            return bits;
        }

        /// The 5 x 5 square of rows 2-6 turned 90 degrees clockwise.
        constexpr uint64_t TurnClockwise(uint64_t bits) {
            uint64_t out = 0;
            for (int r = 0; r < 5; ++r)
                for (int c = 0; c < 5; ++c) {
                    const int fromRow = 4 - c, fromCol = r;
                    if (((bits >> ((fromRow + 2) * 5 + fromCol)) & 1u) != 0) out |= uint64_t{1} << ((r + 2) * 5 + c);
                }
            return out;
        }

        constexpr uint64_t kArrowUp = Art({".....", ".....", "..#..", ".###.", "#####", "..#..", "..#..", ".....", "....."});
        constexpr uint64_t kArrowUpRight = Art({".....", ".....", "..###", "...##", "..#.#", ".#...", "#....", ".....", "....."});
        constexpr uint64_t kVillage = Art({".....", "..#..", ".###.", "#####", "#...#", "#.#.#", "#.#.#", "#####", "....."});
        constexpr uint64_t kTower = Art({"#.#.#", "#####", ".###.", ".###.", ".#.#.", ".###.", ".###.", "#####", "....."});
        constexpr uint64_t kCastle = Art({"#.#.#", "#####", "#####", "##.##", "#...#", "#...#", "#####", ".....", "....."});
        constexpr uint64_t kDungeon = Art({".....", ".###.", "#...#", "#...#", "#.#.#", "#.#.#", "#####", ".....", "....."});
        constexpr uint64_t kSite = Art({".....", "..#..", ".#.#.", "#...#", ".#.#.", "..#..", ".....", ".....", "....."});
        constexpr uint64_t kShrine = Art({".###.", "#####", ".#.#.", ".#.#.", ".#.#.", ".#.#.", "#####", "#####", "....."});
        constexpr uint64_t kSpawn = Art({"##...", "####.", "#####", "##...", "#....", "#....", "#....", "#....", "....."});
        constexpr uint64_t kDot = Art({".....", ".....", ".....", ".###.", ".###.", ".###.", ".....", ".....", "....."});
        constexpr uint64_t kCross = Art({".....", ".....", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", ".....", "....."});
        constexpr uint64_t kRing = Art({".....", ".....", ".###.", "#...#", "#...#", "#...#", ".###.", ".....", "....."});
    }

    uint64_t MapIcons::Arrow(int dir8) {
        const int d = ((dir8 % 8) + 8) % 8;
        uint64_t bits = (d % 2 == 0) ? kArrowUp : kArrowUpRight;
        for (int i = 0; i < d / 2; ++i) bits = TurnClockwise(bits);
        return bits;
    }

    uint64_t MapIcons::Landmark(uint8_t kind) {
        switch (kind) {
            case 1: return kCastle;
            case 2: return kVillage;
            case 3: return kDungeon;
            case 4: return kTower;
            case 6: return kSpawn;
            case 7: return kShrine;
            default: return kSite;
        }
    }

    uint64_t MapIcons::Dot() { return kDot; }
    uint64_t MapIcons::Cross() { return kCross; }
    uint64_t MapIcons::Ring() { return kRing; }

    glm::vec2 HudCanvas::Measure(std::string_view text, int scale) const {
        return BitmapFont::Measure(text, ResolveScale(scale));
    }

    glm::vec2 HudCanvas::Text(glm::vec2 pos, std::string_view text, Rgba color, int scale, Align align, Rgba shadow) {
        scale = ResolveScale(scale);
        const float s = static_cast<float>(scale);
        const float glyphW = static_cast<float>(BitmapFont::kGlyphWidth) * s;
        const float glyphH = static_cast<float>(BitmapFont::kGlyphHeight) * s;
        const float advance = static_cast<float>(BitmapFont::kAdvance) * s;
        const float lineHeight = static_cast<float>(BitmapFont::kLineHeight) * s;

        auto draw = [&](glm::vec2 origin, Rgba ink) {
            float y = origin.y;
            size_t start = 0;
            while (start <= text.size()) {
                size_t end = text.find('\n', start);
                if (end == std::string_view::npos) end = text.size();
                const std::string_view line = text.substr(start, end - start);
                float x = origin.x;
                if (align == Align::Center) x -= std::floor(LineWidth(line.size(), scale) * 0.5f);
                else if (align == Align::Right) x -= LineWidth(line.size(), scale);
                for (const char c : line) {
                    if (c != ' ') Push(MakeQuad(x, y, glyphW, glyphH, ink, BitmapFont::Glyph(c)));
                    x += advance;
                }
                y += lineHeight;
                start = end + 1;
            }
        };

        if (color.A() == 0 && shadow.A() == 0) return Measure(text, scale);
        const glm::vec2 origin = glm::floor(pos);
        if (shadow.A() != 0) draw(origin + glm::vec2(s), shadow);
        if (color.A() != 0) draw(origin, color);
        return Measure(text, scale);
    }

    void HudCanvas::Crosshair(Rgba color, float arm, float thickness) {
        const float s = static_cast<float>(TextScale());
        if (!(arm > 0.0f)) arm = 5.0f * s;
        if (!(thickness > 0.0f)) thickness = s;
        const glm::vec2 c = glm::floor(m_Size * 0.5f);
        const float half = std::floor(thickness * 0.5f);
        const HudRect horizontal{c.x - arm, c.y - half, 2.0f * arm, thickness};
        const HudRect vertical{c.x - half, c.y - arm, thickness, 2.0f * arm};
        const Rgba outline = Rgba(0, 0, 0, static_cast<uint8_t>(color.A() / 2));
        for (const HudRect& r : {horizontal, vertical}) Rect({r.x - 1.0f, r.y - 1.0f, r.w + 2.0f, r.h + 2.0f}, outline);
        Rect(horizontal, color);
        Rect(vertical, color);
    }

    // ---------------------------------------------------------------------------------------------
    //  Menu
    // ---------------------------------------------------------------------------------------------

    MenuInput MenuInput::From(const Input& input, glm::vec2 mouse, bool hasMouse) {
        MenuInput m;
        m.up = input.KeyPressed(Key::Up) || input.KeyPressed(Key::W);
        m.down = input.KeyPressed(Key::Down) || input.KeyPressed(Key::S);
        m.activate = input.KeyPressed(Key::Enter) || input.KeyPressed(Key::Space);
        m.back = input.KeyPressed(Key::Escape);
        m.hasMouse = hasMouse;
        m.mouseMoved = hasMouse && (input.MouseDeltaX() != 0.0 || input.MouseDeltaY() != 0.0);
        m.mouse = mouse;
        m.click = hasMouse && input.MousePressed(MouseButton::Left);
        m.left = input.KeyPressed(Key::Left) || input.KeyPressed(Key::A);
        m.right = input.KeyPressed(Key::Right) || input.KeyPressed(Key::D);
        m.prevTab = input.KeyPressed(Key::Q);
        m.nextTab = input.KeyPressed(Key::E) || input.KeyPressed(Key::Tab);
        return m;
    }

    void Menu::AddItem(std::string label, int id) { m_Items.push_back(Item{std::move(label), id, HudRect{}}); }

    void Menu::ClearItems() {
        m_Items.clear();
        m_Focus = 0;
    }

    void Menu::SetFocus(int index) {
        const int count = static_cast<int>(m_Items.size());
        m_Focus = count == 0 ? 0 : std::clamp(index, 0, count - 1);
    }

    void Menu::Open() {
        SetFocus(0);
        m_PointerKnown = false;
    }

    HudRect Menu::ItemRect(size_t index) const { return index < m_Items.size() ? m_Items[index].rect : HudRect{}; }

    void Menu::Layout(glm::vec2 screen, int scale) {
        m_Screen = screen;
        m_Scale = std::max(scale, 1);
        const float s = static_cast<float>(m_Scale);
        const float pad = 8.0f * s;
        const float gap = 2.0f * s;
        const float itemHeight = static_cast<float>(BitmapFont::kGlyphHeight + 6) * s;
        const glm::vec2 title = m_Title.empty() ? glm::vec2(0.0f) : BitmapFont::Measure(m_Title, m_Scale * 2);

        float textWidth = title.x;
        for (const Item& item : m_Items) textWidth = std::max(textWidth, BitmapFont::Measure(item.label, m_Scale).x);
        const glm::vec2 header = m_Header * s, body = m_Body * s;
        const float itemWidth = std::max({textWidth + 2.0f * pad, 100.0f * s, header.x, body.x});

        const float itemsHeight = m_Items.empty() ? 0.0f
                                                  : static_cast<float>(m_Items.size()) * itemHeight +
                                                        static_cast<float>(m_Items.size() - 1) * gap;
        const float titleBlock = m_Title.empty() ? 0.0f : title.y + 2.0f * pad;
        const float headerBlock = header.y > 0.0f ? header.y + pad : 0.0f;
        const float bodyBlock = body.y > 0.0f ? body.y + pad : 0.0f;
        const glm::vec2 panelSize(itemWidth + 2.0f * pad,
                                  titleBlock + headerBlock + itemsHeight + bodyBlock + (m_Title.empty() ? 2.0f * pad : pad));
        m_Panel = PlaceRect(Anchor::Center, panelSize, screen);

        float y = m_Panel.y + (m_Title.empty() ? pad : titleBlock);
        m_HeaderRect = header.y > 0.0f ? HudRect{m_Panel.x + pad, std::floor(y), itemWidth, header.y} : HudRect{};
        y += headerBlock;
        for (Item& item : m_Items) {
            item.rect = HudRect{m_Panel.x + pad, std::floor(y), itemWidth, itemHeight};
            y += itemHeight + gap;
        }
        if (!m_Items.empty()) y += pad - gap;
        m_BodyRect = body.y > 0.0f ? HudRect{m_Panel.x + pad, std::floor(y), itemWidth, body.y} : HudRect{};
        SetFocus(m_Focus);
    }

    MenuEvent Menu::HandleInput(const MenuInput& input) {
        MenuEvent event;
        const int count = static_cast<int>(m_Items.size());
        if (input.back) {
            event.kind = MenuEvent::Kind::Back;
            return event;
        }
        if (count == 0) return event;

        // A hidden cursor makes the position stale; a moving one makes it real again.
        m_PointerKnown = input.hasMouse && (m_PointerKnown || input.mouseMoved);
        int hovered = -1;
        if (m_PointerKnown) {
            for (int i = 0; i < count; ++i) {
                if (m_Items[static_cast<size_t>(i)].rect.Contains(input.mouse)) hovered = i;
            }
            // Only a moving pointer takes the focus: a resting one must not undo Up / Down.
            if (hovered >= 0 && input.mouseMoved) m_Focus = hovered;
        }
        if (input.click) {
            if (hovered >= 0) {
                event.kind = MenuEvent::Kind::Activated;
                event.id = m_Items[static_cast<size_t>(hovered)].id;
            }
            return event;   // a click outside the items does nothing
        }
        if (input.up) m_Focus = (m_Focus + count - 1) % count;
        if (input.down) m_Focus = (m_Focus + 1) % count;
        if (input.activate) {
            event.kind = MenuEvent::Kind::Activated;
            event.id = m_Items[static_cast<size_t>(m_Focus)].id;
        }
        return event;
    }

    void Menu::Draw(HudCanvas& canvas) const {
        const float s = static_cast<float>(m_Scale);
        const float pad = 8.0f * s;
        canvas.DimBackground(0.45f);
        // render-style.md prototypes (temporary): 1 a page of the Ledger, 2 a cut slab, 3 no panel.
        const int theme = canvas.Theme();
        Rgba fill(14, 16, 22, 225), frame(255, 255, 255, 48), title(255, 206, 110), titleShadow(0, 0, 0, 160);
        Rgba item(255, 255, 255, 22), itemOn(255, 176, 64, 220), text(235, 235, 235), textOn(20, 16, 10);
        if (theme == 1) {
            fill = Rgba(236, 222, 186, 245), frame = Rgba(70, 52, 38), title = Rgba(150, 48, 30), titleShadow = Rgba::Transparent();
            item = Rgba(70, 52, 38, 26), itemOn = Rgba(70, 52, 38, 240), text = Rgba(52, 38, 28), textOn = Rgba(240, 228, 196);
        } else if (theme == 2) {
            fill = Rgba(164, 170, 182, 245), frame = Rgba::Transparent(), title = Rgba(110, 44, 24), titleShadow = Rgba(255, 255, 255, 110);
            item = Rgba(0, 0, 0, 26), itemOn = Rgba(58, 58, 60, 240), text = Rgba(40, 38, 36), textOn = Rgba(236, 230, 214);
        } else if (theme == 3) {
            fill = Rgba::Transparent(), frame = Rgba::Transparent(), title = Rgba(245, 245, 245);
            item = Rgba::Transparent(), itemOn = Rgba(245, 245, 245, 235), text = Rgba(200, 204, 212);
        }
        if (fill.A() > 0) canvas.Rect(m_Panel, fill);
        if (frame.A() > 0) canvas.Frame(m_Panel, frame, s);
        if (theme == 1) {
            // A second, thin line inside and the survey ticks at the corners.
            canvas.Frame({m_Panel.x + 3.0f * s, m_Panel.y + 3.0f * s, m_Panel.w - 6.0f * s, m_Panel.h - 6.0f * s}, frame.WithAlpha(120), std::max(1.0f, 0.5f * s));
            for (const glm::vec2 corner : {glm::vec2(0.0f, 0.0f), glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, 1.0f), glm::vec2(1.0f, 1.0f)}) {
                const glm::vec2 p(m_Panel.x + corner.x * m_Panel.w, m_Panel.y + corner.y * m_Panel.h);
                canvas.Rect({p.x - 6.0f * s, p.y - 0.5f * s, 12.0f * s, s}, frame);
                canvas.Rect({p.x - 0.5f * s, p.y - 6.0f * s, s, 12.0f * s}, frame);
            }
        } else if (theme == 2) {
            canvas.Rect({m_Panel.x, m_Panel.y, m_Panel.w, s}, Rgba(255, 255, 255, 150));
            canvas.Rect({m_Panel.x, m_Panel.y, s, m_Panel.h}, Rgba(255, 255, 255, 100));
            canvas.Rect({m_Panel.x, m_Panel.y + m_Panel.h - s, m_Panel.w, s}, Rgba(0, 0, 0, 130));
            canvas.Rect({m_Panel.x + m_Panel.w - s, m_Panel.y, s, m_Panel.h}, Rgba(0, 0, 0, 90));
        }
        if (!m_Title.empty()) {
            canvas.Text({m_Panel.x + m_Panel.w * 0.5f, m_Panel.y + pad}, m_Title, title, m_Scale * 2, Align::Center, titleShadow);
        }
        const float textOffset = 3.0f * s;
        for (size_t i = 0; i < m_Items.size(); ++i) {
            const Item& it = m_Items[i];
            const bool focused = static_cast<int>(i) == m_Focus;
            if (theme == 3) {
                // A row of loose voxels marks the focused item.
                if (focused)
                    for (int k = 0; k < 3; ++k) {
                        const float side = (3.0f - static_cast<float>(k)) * 1.5f * s, gap = static_cast<float>(k) * 7.0f * s;
                        const float y = it.rect.y + (it.rect.h - side) * 0.5f;
                        canvas.Rect({it.rect.x - 8.0f * s - gap - side, y, side, side}, itemOn);
                        canvas.Rect({it.rect.x + it.rect.w + 8.0f * s + gap, y, side, side}, itemOn);
                    }
                canvas.Text({it.rect.x + it.rect.w * 0.5f, it.rect.y + textOffset}, it.label, focused ? itemOn : text, m_Scale, Align::Center,
                            Rgba(0, 0, 0, 170));
                continue;
            }
            canvas.Rect(it.rect, focused ? itemOn : item);
            canvas.Text({it.rect.x + it.rect.w * 0.5f, it.rect.y + textOffset}, it.label, focused ? textOn : text, m_Scale, Align::Center);
        }
        if (!m_Footer.empty()) {
            canvas.Text({m_Panel.x + m_Panel.w * 0.5f, m_Panel.y + m_Panel.h + pad}, m_Footer, Rgba(200, 200, 200, 220), m_Scale,
                        Align::Center, Rgba(0, 0, 0, 160));
        }
    }

    // ---------------------------------------------------------------------------------------------
    //  Radial picker
    // ---------------------------------------------------------------------------------------------

    void RadialPicker::Open(int sectors, float radius, float deadZone) {
        m_Sectors = std::clamp(sectors, 1, 16);
        m_Radius = std::isfinite(radius) && radius > 1.0f ? radius : 1.0f;
        m_DeadZone = std::isfinite(deadZone) ? std::clamp(deadZone, 0.0f, m_Radius * 0.9f) : 0.0f;
        m_Pointer = glm::vec2(0.0f);
        m_Lit = -1;
        m_Open = true;
    }

    int RadialPicker::SectorOf(glm::vec2 p, int sectors, float deadZone) {
        if (sectors < 1 || !std::isfinite(p.x) || !std::isfinite(p.y)) return -1;
        if (glm::dot(p, p) < deadZone * deadZone || (p.x == 0.0f && p.y == 0.0f)) return -1;
        // The angle from the top, clockwise on the screen (y down): atan2(x, -y) in [0, 2 pi).
        constexpr float kTwoPi = 6.28318530718f;
        float angle = std::atan2(p.x, -p.y);
        if (angle < 0.0f) angle += kTwoPi;
        const float wedge = kTwoPi / static_cast<float>(sectors);
        // Sector 0 is centred on the top: shift by half a wedge.
        const int sector = static_cast<int>(std::floor((angle + 0.5f * wedge) / wedge));
        return sector % sectors;
    }

    glm::vec2 RadialPicker::SectorCentre(int sector, int sectors, float radius) {
        constexpr float kTwoPi = 6.28318530718f;
        const float angle = kTwoPi * static_cast<float>(sector) / static_cast<float>(std::max(sectors, 1));
        return glm::vec2(std::sin(angle) * radius, -std::cos(angle) * radius);
    }

    void RadialPicker::Move(glm::vec2 delta) {
        if (!m_Open || !std::isfinite(delta.x) || !std::isfinite(delta.y)) return;
        m_Pointer += delta;
        const float length = glm::length(m_Pointer);
        if (length > m_Radius) m_Pointer *= m_Radius / length;
        const int sector = SectorOf(m_Pointer, m_Sectors, m_DeadZone);
        if (sector < 0 || m_Lit < 0 || sector == m_Lit) {
            m_Lit = sector;
            return;
        }
        // Keep the lit sector while the pointer is within the hysteresis past its edge.
        constexpr float kTwoPi = 6.28318530718f;
        const float wedge = kTwoPi / static_cast<float>(m_Sectors);
        float angle = std::atan2(m_Pointer.x, -m_Pointer.y);
        float off = angle - wedge * static_cast<float>(m_Lit);
        off = std::remainder(off, kTwoPi);   // -pi..pi from the lit sector's middle
        const float keep = 0.5f * wedge + kHysteresisDegrees * kTwoPi / 360.0f;
        if (std::abs(off) > keep) m_Lit = sector;
    }

    // ---------------------------------------------------------------------------------------------
    //  Cursor capture
    // ---------------------------------------------------------------------------------------------

    CursorCapture::Result CursorCapture::Update(const Inputs& inputs) {
        Result result;
        if (inputs.escape && !m_Paused) {
            m_Paused = true;
            result.justPaused = true;
        }
        const bool wanted = !inputs.headless && inputs.focused && !inputs.editorOpen && !m_Paused && !inputs.freeCursor;
        const bool captured = wanted && (m_Captured || inputs.pointerInside);
        result.captured = captured;
        result.justCaptured = captured && !m_Captured;
        result.justReleased = !captured && m_Captured;
        m_Captured = captured;

        if (result.justCaptured) {
            m_ClicksBlocked = true;
            m_SinceCapture = 0.0f;
        } else if (captured && m_ClicksBlocked && inputs.dt > 0.0f) {   // also rejects NaN
            m_SinceCapture += inputs.dt;
        }
        if (captured && m_ClicksBlocked && !inputs.leftButtonDown && m_SinceCapture >= kClickGrace) m_ClicksBlocked = false;
        result.clicks = captured && !m_ClicksBlocked;
        return result;
    }
}
