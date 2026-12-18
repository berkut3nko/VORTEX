# Game UI and cursor capture (design, as built)

[[../../../00 Docs Map|Docs map]] · [[networking|networking (session keys)]] · [[../../../README#Controls|game README controls]] · [[../notes/core-fx-editor|core/fx/editor notes]]

| | |
|---|---|
| Status | Built. Sections marked **Deviation** say where the build differs from the first version of this design and why. Windowed behaviour (pointer lock on Wayland / X11, focus, menu clicks, the ImGui overlay with Alt) is confirmed only by the owner: headless runs cannot exercise it. The checks and their results are in the game's [docs/owner-checks.md](../../../docs/owner-checks.md). |
| Decided | - Owner's request: "rework interface, make lock mouse at center on play mode (at least at wayland). Leave ImGui for debugging and map editor."<br>- Us (this design, built with networking stage 1, 2026-11-11): the game interface is a HUD drawn by the engine without ImGui; ImGui only for the F3 debug overlay and the editor ("Goals").<br>- Owner's request ([ui-1], 2026-12-09): "make it looks finished, no extra useless info for player, think how rework spell casting make easier, usually misses with that 16 spell routing with mouse wheel ... maybe like in GTA wheel of selection guns. Also graphical settings to increase render scale and distance on high end pcs, make setting with tabs for future improvements".<br>- Us: a hotbar of 5 slots and a hold-C wheel of 8 sectors, the clean HUD, tabs and graphics presets ("Spell selection, the hotbar and the clean HUD"). |
| Next | [ui-1]: items on the hotbar (the inventory). The session's view distance is built (2026-12-11, "Settings": the client window follows the setting, at most the server's limit). M2a's HUD: [fight.md](fight.md) "HUD" (built in [wp-7]). `[wp-5]` (built 2026-11-23) added the Play bounds row to the settings page (id 6, before Back) and the session's edge hint ("Settings"). |
| Open | none |
| History | [before-rewrite-2026-11-18.md](../history/game-ui/before-rewrite-2026-11-18.md): the original header and the owner checks as they stood here (now in the game's `docs/owner-checks.md`) |
| Marks | Measured = a headless run on the UHD 620 (1280x720 output, median of 120 frames), stated where it appears; the CPU cost of building the HUD is an estimate. |

## Goals

- Play mode: cursor locked and hidden the whole time (`GLFW_CURSOR_DISABLED` + raw motion when
  supported). Mouse look without holding a button. Works on Wayland and X11.
- Escape opens a pause menu (Resume / Settings / Quit) and releases the cursor; it no longer quits.
- A game interface without ImGui: crosshair, small HUD (walk / fly, view, tool placeholder, FPS,
  key hints), pause menu. Drawn by a tiny engine-side screen-space layer.
- ImGui only for debugging (F3 overlay, hidden by default) and the map editor (F1). In play with
  no overlay, ImGui neither draws nor captures input.

## Module placement (respects layering)

| Part | Module | GPU | Tested |
|---|---|---|---|
| `HudCanvas` (quad list), `BitmapFont` (embedded glyphs, `Measure`), `Rgba`, `HudRect`, `PlaceRect` / `Anchor` / `Align` | partition `vortex.core:hud` (Core) | no | unit |
| `Menu` (items, focus, `HandleInput(MenuInput) -> MenuEvent`, `Draw`) | `vortex.core:hud` | no | unit |
| `CursorCapture` state machine (facts -> captured + edges, pause flag) | `vortex.core:hud` | no | unit |
| HUD pipeline (`hud.vert` / `hud.frag`, `u_Hud` binding 10, pass `hud`) | `vortex.graphics` (`Renderer`) | yes | contract tests + headless screenshot |
| `Engine::Hud()`, `HudCursor()`, `WindowFocused()`, `SetImGuiInput()` | `vortex.engine` | - | headless |
| Game wiring: pause menu, HUD content, cursor edges, F3 overlay | `src/main.cpp` | - | headless |

Core gets no GPU and no GLFW: the canvas is plain data, the state machines take booleans.

**Deviation (no separate `vortex.graphics:hud` / `HudRenderer`).** The HUD is one more pipeline of
the renderer's `PipelineSet` with its quads in a per-frame storage buffer, like particles. It
reuses `BindPipeline`, `Upload`, the deletion queue, the timestamp pool and pipeline rebuilds on
a swapchain format change, which a separate class would have had to duplicate.

## API the game uses

```cpp
HudCanvas& hud = engine.Hud();                    // cleared and sized by the engine every frame
hud.Rect({x, y, w, h}, Rgba(0, 0, 0, 128));
hud.Text({x, y}, "FLY", Rgba::White(), /*scale, 0 = auto*/ 0, Align::Left, /*shadow*/ Rgba(0, 0, 0, 170));
glm::vec2 size = hud.Measure("Resume");
hud.Crosshair(Rgba::White());
hud.DimBackground(0.45f);                         // darken the 3D image under the HUD (free)

menu.Layout(hud.Size(), hud.TextScale());
MenuEvent e = menu.HandleInput(MenuInput::From(engine.GetInput(), engine.HudCursor(), cursorFree));
menu.Draw(hud);                                   // later in the frame, on top of the rest

CursorCapture::Inputs c;                          // focused, pointerInside (Window::IsHovered), editorOpen,
c.freeCursor = overlay && input.KeyDownRaw(Key::LeftAlt);   // raw: ImGui must not flip it mid-drag
c.leftButtonDown = input.MouseDownRaw(MouseButton::Left); c.dt = dt; // ... escape, headless
CursorCapture::Result r = capture.Update(c);
if (r.justPaused) { menu.Open(); editor.ReleaseInput(engine); }
if (r.justCaptured) window->SetCursorCaptured(true); else if (r.justReleased) window->SetCursorCaptured(false);
engine.SetImGuiInput(editorOpen || (overlay && !r.captured));
if (r.clicks && input.MousePressed(MouseButton::Left)) Shoot();
```

**Deviation.** The first design had `MenuState::Update(hud, input, visible)` doing input and
drawing at once, and `engine.SetPlayCapture(bool)`. Input and drawing are split so the game can
react to the menu (resume, quit) before anything else reads input in the frame, and draw the menu
last, on top of the HUD. The capture edges are applied by the game through the existing
`Window::SetCursorCaptured`, because the editor also drives that call during its right-button look
and only the game knows when the editor owns the cursor.

Coordinates are framebuffer pixels, y down; `Engine::HudCursor()` converts the window-coordinate
cursor (`Input::MouseX/Y`) with framebuffer / window size, which differs on HiDPI and scaled
Wayland outputs. Integer text scale `TextScale() = max(1, height / 360)` (2 at 720p, 3 at 1080p)
keeps the bitmap crisp.

## Cursor-capture state machine

`CursorCapture::Update(Inputs)`, once per frame, inputs `headless, focused, pointerInside,
editorOpen, freeCursor, escape, leftButtonDown, dt`; it owns the pause flag.

```
if (escape && !paused) paused = true                          // justPaused
wanted   = !headless && focused && !editorOpen && !paused && !freeCursor
captured = wanted && (captured last frame || pointerInside)   // starts only with the pointer over the window
justCaptured / justReleased = edges of captured
clicks   = captured && left button seen up >= kClickGrace (0.15 s) after justCaptured
```

**Deviation (review).** The capture starts only with the pointer over the window
(`Window::IsHovered`, GLFW_HOVERED) and is kept while wanted. On Wayland GLFW locks the pointer
only when it enters the surface, so a focused window with the pointer outside (Alt-Tab) used to
count as captured: no "Click to play", and the first click after moving in was a shot. Now the
entry is the capture edge. Game clicks (`clicks`) additionally wait until the button that brought
the game back has been released and 0.15 s have passed: focus-in and the button press can arrive
in different polls (X11 click-to-focus, Wayland keyboard / pointer objects), so blocking only the
`justCaptured` frame was not enough. Mouse look still starts one frame after the capture.

| From | Event | To | Cursor |
|---|---|---|---|
| start (windowed) | window focused | Playing | captured |
| start, unfocused | - | Playing (waiting, HUD says "Click to play") | free until the window gets the focus |
| Playing | Escape | Paused | released, menu shown |
| Paused | Escape (menu Back) or Resume | Playing | captured |
| Paused | Quit | exit | - |
| Paused | Settings | Paused, settings page shown | free; Escape / Back returns to the pause menu ("Settings") |
| Paused | click outside the menu items | stays Paused | free |
| Playing | focus lost | Playing (waiting) | released |
| Playing (waiting) | focus gained (a click into the window gives it) and pointer over the window | Playing | captured; clicks blocked until the button is up and 0.15 s passed |
| Playing (waiting, focused) | pointer enters the window | Playing | captured (Wayland: the lock starts here) |
| any | F1 editor open | Editor | released; the editor owns it (its right-button look keeps working) |
| Editor | F1 close | Playing | captured on the same frame |
| Editor | Escape | Paused | released: the game calls `Editor::ReleaseInput`, which ends its look (cursor, ImGui `NoMouse`) |
| Playing | F3 overlay shown | Playing + overlay | captured; hold Left Alt to free the cursor and use ImGui (Alt read raw, `Input::KeyDownRaw`: ImGui has the keyboard during a slider drag and a filtered read would re-lock mid-drag) |
| Paused | focus lost | Paused | stays paused |
| any | headless | - | never captured; no GLFW calls |

- The Escape that closes the menu is consumed: the game passes `escape = false` on every frame
  that started paused, so it cannot reopen the menu on the same frame.
- While paused the game does not call `Editor::OnUpdate` (F1 and the tools are inert) and skips
  all game input, including on the frame the menu closes: the click on "Resume" does not also
  blast a hole. **The simulation is not paused** - sessions are networked; "pause" is a menu.
- Mouse look needs `captured && !justCaptured`; the left-button action needs `clicks` (see
  above): the click that gives the window the focus back is not a shot. Look reads `Input::MouseDelta*` only;
  `Window::SetCursorCaptured` resets the delta on every mode change, so there is no jump.
- **Deviation:** Escape pauses with the editor open too (the design only paused from play): the
  pause menu is now the only in-game way to quit, so it must be reachable from the editor.

## Wayland specifics (GLFW 3.4, read from `_deps/glfw-src/src/wl_window.c`)

- `GLFW_CURSOR_DISABLED` uses `zwp_pointer_constraints_v1` lock + `zwp_relative_pointer_v1`
  (`lockPointer`, ~line 2918). Relative motion is accumulated into a virtual cursor position and
  delivered through the normal cursor-pos callback (`relativePointerHandleRelativeMotion`),
  using the unaccelerated deltas when `GLFW_RAW_MOUSE_MOTION` is on (always supported on
  Wayland). So the delta-based `Input::OnCursor` works unchanged; absolute positions are never
  used for look. `Window::SetCursorCaptured` enables raw motion before the lock and disables it
  after the unlock.
- The lock is only applied while the pointer is over the surface (`wl.hovered`); otherwise the
  mode is stored and applied in `pointerHandleEnter`. `CursorCapture` therefore starts a capture
  only while `Window::IsHovered()`, so the HUD says "Click to play" until the pointer is in and
  the entry is the capture edge (clicks grace).
- If the compositor lacks `relative_pointer_manager`, `lockPointer` reports a GLFW error (logged by
  the window's error callback) and returns; the cursor is hidden but look does not move.
  **Deviation:** no fallback to `GLFW_CURSOR_HIDDEN` + absolute deltas was built: KDE, GNOME,
  sway and Hyprland all provide both protocols. The first capture logs the platform and whether
  raw motion is on (`Window: cursor captured for mouse look on Wayland (pointer lock), raw motion on`).
- `glfwSetCursorPos` is unsupported on Wayland: nothing calls it (ImGui only does with keyboard
  navigation, which is off). On release the compositor puts the pointer back where it was locked.
- Focus: capture is only requested while `GLFW_FOCUSED` is true, and re-requested when it
  becomes true again (the state machine re-evaluates every frame).
- X11: `GLFW_CURSOR_DISABLED` grabs and warps to the centre; raw motion via XInput2. Same code.
- ImGui's GLFW backend sets `GLFW_CURSOR_NORMAL` every frame unless the cursor is disabled or
  `ImGuiConfigFlags_NoMouseCursorChange` is set: play mode sets it (`SetImGuiInput(false)`).

## Input routing

- Order inside the game's `OnUpdate`: pause menu (if the frame started paused) -> editor (if not)
  -> F3 / F5 / F12 -> `CursorCapture::Update` + edges -> `SetImGuiInput` -> game input -> HUD.
- `UiLayer::SetInputEnabled(false)` (via `Engine::SetImGuiInput`) sets `ImGuiConfigFlags_NoMouse |
  NoMouseCursorChange` and makes `UpdateInputCapture` report no capture, so `io.WantCapture*` of a
  hidden window can never block keys. **Deviation (review):** the first version toggled the
  flags on each change and cleared both bits on enable, which could remove the editor's own
  `NoMouse` in the middle of its look. Now the layer remembers the bits it added, re-applies them
  at every `BeginFrame` while disabled and clears only those on enable; the editor sets its
  `NoMouse` on every frame of the look. ImGui input is on while the editor is open, and on the
  F3 overlay while the cursor is free (Alt held or paused).
- The pause menu: `Menu::Open()` on `justPaused` (focus on Resume, pointer unknown). The pointer
  counts only after it moves (`MenuInput::mouseMoved`, from the cursor delta, which is zero for
  the first position after a capture change), so the stale position of a just-released cursor
  can neither hover nor click "Quit"; and only a moving pointer takes the focus, so one resting
  on an item does not undo Up / Down every frame.
- ImGui frames still run every frame; with the overlay hidden and the editor closed no window is
  submitted and `UiLayer::Draw` returns early (`TotalVtxCount == 0`).
- The former "Shredborne" ImGui window is the F3 debug overlay ("Debug (F3)"), hidden by default.

## Spell selection, the hotbar and the clean HUD ([ui-1])

Owner's request (2026-12-09): "make it looks finished, no extra useless info for player, think how rework spell
casting make easier, usually misses with that 16 spell routing with mouse wheel, check design in other games, since
we will have inventar (like 5 slot) and 16 spells, maybe like in GTA wheel of selection guns. Also graphical settings
to increase render scale and distance on high end pcs, make setting with tabs for future improvements".

### What other games do

| Game | Many choices | Quick access | Time while choosing | What we take |
|---|---|---|---|---|
| GTA V | weapon wheel: hold Tab, 8 sectors (one per weapon class), the mouse direction picks, release confirms; the scroll wheel cycles inside a class | the last weapon on a key | slowed alone, not slowed online | the hold-and-release wheel, direction only, 8 sectors; the world does not stop |
| Witcher 3 | sign and item wheel: hold Tab, the direction picks | the chosen sign stays on one key | slowed | the chosen spell stays on RMB until the next pick |
| Magicka | 8 elements on Q W E R A S D F, combined | none | real time | a spell is a pair (form, element): our 4 x 4 table, kept as the advanced mode (X) |
| Skyrim | the favourites list | number keys bound from the favourites menu | stopped | put a spell on a number key from the selection screen |
| Diablo IV, Path of Exile | 6 skill slots on keys and mouse buttons | the slots are the access | real time | a small fixed bar, always visible, keys printed on it |
| Elden Ring | quick slots per hand, cycled with one button; a pouch of items on a modifier | one button per hand | real time | cycle only through a few slots |
| Minecraft | a 9-slot hotbar, the wheel steps through it | 1-9 | real time | the scroll wheel steps through a few slots, never through all |

Radial menus in general: a sector pick needs only a direction, not a distance, so the target is the whole wedge out
to the edge of the screen (Fitts's law: a target with no outer edge cannot be overshot). More than 8 sectors on one
ring make each wedge narrower than 45 degrees and the error rate rises; a second ring needs a distance and is easy to
miss with a mouse. Moving the mouse back to the middle (the dead zone) cancels.

### Recommended design

The errors came from the mouse wheel: 16 spells on two pages of 8, one notch each, with no feedback but the bar. The
fix keeps few targets on the fast paths and puts all 16 behind a wheel.

1. **Hotbar: 5 slots on keys 1-5** at the bottom centre. Each slot holds a spell now and an item later (see "Room
   for items"). The mouse wheel steps through the 5 slots only. Default slots: Fireball (spell 9), Rebar Lance,
   Barricade Wave, Rising Spire, Dash.
2. **Spell wheel: hold C.** A ring of 8 sectors in the middle of the screen with the 8 spells of the shown page
   (FIGHT or BUILD, the old bar pages). The mouse moves a hidden pointer (the raw motion, clamped to the ring's
   radius); the sector in its direction is lit, and its spell, cost and draw hint show in the middle; releasing C
   selects it. With the pointer in the dead zone (the middle) nothing is lit: a release there cancels. The mouse
   wheel or R flips the page while the wheel is open. While the wheel is open, 1-5 put the lit spell on that hotbar slot (Skyrim's favourites; a copy on another slot swaps with it). The camera does not turn and no spell is
   cast while the wheel is open; the player keeps walking (W A S D). **Time is not slowed** (a session is multiplayer).
3. **The selected spell stays on RMB** until the next pick (Witcher 3). A spell picked from the wheel that is on no
   hotbar slot shows in the "hand" slot left of the 5 slots; the name and cost of the selected spell show over the bar.
   Spell 9 shows as the Fireball only (the owner, 2026-12-09: the Meltdown Beam goes; a later stage removes it). A thin
   charge meter over the selected slot fills while RMB charges a spell that takes no drawn shape (full at 2 s, the
   coming overcharge: 50 % greater for the same mana); a drawn spell shows none. The overcharge stage sets its value
   (`SpellPanelView::charge`; today the presentation's charge clock).
4. **Classic keys** (Controls tab, `number_keys = classic`): 1-8 the FIGHT page, Shift+1-8 the BUILD page, R the other
   page, the wheel through the shown page: the old scheme, for players who learnt it. The mouse wheel can be set to
   off (`mouse_wheel = off`).
5. **The advanced gesture mode (X)** stays as it was (1-4 force a form, R cycles the element).

The selection is client-only: the input still carries the selected spell in the integer `sim::PlayerInput` spell
byte; nothing on the wire changes (no protocol bump).

**Room for items.** The hotbar is a list of 5 entries. `GameSettings::hotbar` stores spell ids 0-15 and 255 for an
empty slot; item ids will take another range. The wheel gets a third page, ITEMS, when items exist. LMB keeps the
hands and will use the item in hand.

### The clean HUD

| Place | Shows | Removed |
|---|---|---|
| top left | the minimap | the two key-hint lines right of it |
| top right | nothing by default; `Frame rate` (Gameplay tab: off, fps, full = fps with the CPU and GPU ms) | the fps text and the session's `cpu / gpu` text by default |
| bottom left | the vitals: a health bar and a mana bar (10 voxels each, render-style.md) with their numbers, no panel | the mode panel (WALK / AIR, 1st / 3rd person, `Hands [LMB]`..., `ONLINE host slot N`, ping, player count, `TERRAIN FROM SERVER`) and the page panel (`[R] FIGHT [X] gestures`) |
| bottom centre | the hotbar (the hand slot and 5 slots with the keys 1-5), the selected spell's name and cost over it, its draw hint when it takes a drawn shape, `[C] spells` left of it | the 16-slot double bar |
| middle | the crosshair, one context prompt under it (use E, a held body, castle hints), the gesture preview while RMB is held | |
| over the bar | the status row (ROOTED, BURNING ...); over it the breath bar while the breath is not full ([swimming.md](swimming.md) "The breath bar") | |

A session that waits to join shows `JOINING` and the chunks still to come in the middle. A lost connection, the round
banner and the scoreboard stay as they are ([fight.md](fight.md) "HUD"). A ping of 150 ms or more shows as `PING N MS`
in the top right (a warning, not a debug number). While paused (Esc), or with Frame rate set to full, a session
 also shows its line there: `ONLINE host:port  slot N   ping N ms   players N`, and `TERRAIN FROM SERVER` in server
terrain mode (the owner checks look for them).

**Context prompts.** One shared function draws every short prompt under the crosshair in one style
(`DrawContextPrompt` in `src/UsePrompt.h`: a faint panel and centred text in the caller's colour), so the castle hints and the
use prompt look the same.

**Style.** One panel colour (10, 12, 16, 150) with a thin light frame (255, 255, 255, 40), the canvas text scale for
all text and half of it (at least 1) for key digits, amber (255, 206, 110) for titles and the focus, the element
colours for spells, red (220, 70, 60) for health, blue (90, 150, 255) for mana. Every widget takes `HudStyle`.

**Controls page.** The full key list moves to the settings page's Controls tab. The pause menu gets a `Controls` item
that opens the page on that tab.

### Engine parts (GPU-free, tested)

- `vortex::RadialPicker` (`vortex.core:hud`): the hidden pointer (raw motion in, clamped to a radius), the lit sector
  (0 at the top, clockwise, y down; none in the dead zone) with a hysteresis of 4 degrees at the sector edges so a
  pointer on an edge does not flicker, and the sector centres for drawing.
- `vortex::GameSettings` gains the graphics preset, the view distance, the fog and sky detail, the frame-rate corner,
  the number-key scheme, the mouse wheel and the hotbar; `SettingsPage` gains tabs.

## Settings

Built in `[wp-4]` (2026-11-23); tabs and the graphics preset in [ui-1]. `vortex::GameSettings`, its file and the HUD
`SettingsPage` are engine code (`vortex.core:settings`, GPU-free, tested); the game loads, applies and saves them.

- **The page.** Esc, Settings (the pause menu: Resume / Settings / Controls / Quit; a session's quit item is Leave
  the session) replaces the pause menu with the page titled `SETTINGS`, with a row of four tabs over the items:
  **Graphics**, **Controls**, **Audio**, **Gameplay**. Q / E, Tab or a click on a tab change the tab. Up / Down move the
  focus, Enter, Space, a click or Right change the focused item to the next value and wrap; Left to the previous one.
  Escape or Back returns to the pause menu, still paused; Resume closes both. The Enter that opens the page is not
  also an input of the page (its input starts the next frame). It draws as the pause menu does (no panel, the
  backdrop dim in present; render-style.md "The HUD's look").
  - Graphics: Preset (Low, Medium, High, Ultra; Custom when a value below differs from every preset), Render scale
    (0.5, 0.6, 0.75, 1.0, 1.25, 1.5, 2.0), View distance (92, 108, 124 m; offline at the next start, in a session at the next join and at most the server's limit: the row reads `(next start)`, `(next join)` or `(server limit N m)`), Fog (low, medium,
    high), Sky detail (low, high), VSync (on, off).
  - Controls: Mouse speed, Number keys (hotbar, classic), Mouse wheel (hotbar, off), then the key list (read only).
  - Audio: the five volumes.
  - Gameplay: Field of view, Minimap, Play bounds, Frame rate (off, fps, full).
- **Presets.** A preset sets render scale, view distance, fog and sky detail at once (values in "Graphics presets
  and their cost"). Low is the default and equals the build before [ui-1] (render scale 0.6, 92 m, fog low, sky low),
  so the UHD 620 costs what it cost. Changing one of the four values by hand makes the preset Custom.
- **Applied at once** (`Engine::ApplySettings`, only the fields that changed): render scale (`RenderSettings::renderScale`, the targets are
  recreated), vsync (`RenderSettings::present`: on = `FifoRelaxed`, off = `Immediate`; the swapchain is recreated and
  its `Swapchain:` line logged), fog and sky detail (`RenderSettings::fogPreset`, `skyDetail`: read every frame), field of view (`Camera::fovY`), play bounds (`RenderSettings::playBounds`: a
  session's curtain at its play bounds, [wp-5]), dark brightness and eye adaptation (exposure.md), the volumes. The
  same function runs offline and in a session, and the start applies the file's values before the command line
  (checked 2026-12-11: no setting saves without effect). Only the view distance waits: the world window is built once
  (the store, the grid and the renderer's chunk pool), so it applies at the next start offline and at the next join in a
  session. Mouse speed multiplies the game's own look sensitivity (0.0025 rad per unit of motion), offline and in a
  session.
- **The file**, saved on every change: `$XDG_CONFIG_HOME/shredborne/settings.txt`, else
  `$HOME/.config/shredborne/settings.txt`; on Windows `%APPDATA%/Shredborne/settings.txt`; `--settings FILE`
  replaces the path. `key = value` lines: `render_scale` (0.25..2.0), `vsync` (`on` / `off`), `sensitivity`
  (0.25..4.0), `fov` (integer, 50..110), `play_bounds` (`on` / `off`, [wp-5]); [ui-1]: `view_distance` (chunks, even,
  40..64), `fog` (`low` / `medium` / `high`), `sky` (`low` / `high`), `show_fps` (`off` / `fps` / `full`), `number_keys`
  (`hotbar` / `classic`), `mouse_wheel` (`hotbar` / `off`), `hotbar` (5 spell ids 0..15 or `-`, comma-separated; a wheel
  pick that binds a slot saves it); a file from before [ui-1] reads with their defaults; `#` comments and blank lines are skipped, unknown keys are skipped (a newer
  file stays readable). A bad line makes the whole file count as absent (`Settings: PATH: line N: ...` warning) and
  the defaults are used (0.6, on, 1.0, 60, on). **Headless runs never read or write it**: gates see the defaults.
  Command-line flags win over it (`--scale`, `--no-vsync`, `--present`) until the player changes that same setting
  on the page: a change applies only the field that changed, so changing the field of view keeps `--no-vsync`. The
  page shows (and saves) the file's values, not a flag's.
- **Edge hint** ([wp-5]): while a session's predicted feet are within 3 m (`kEdgeHintMetres` in `src/Session.cpp`) of
  the feet area's edge (`sim::DistanceToPlayAreaEdge` against `sim::PlayAreaOf`, where the walls stop the player),
  `EDGE OF THE FIELD` is drawn centred 40 px x text scale above the screen centre, amber (255, 214, 120), its alpha
  rising from 120 to 255 as the edge comes nearer. Not while paused or joining.
- **Corner text** ([ui-1]): the top right is empty by default. Gameplay, Frame rate: `fps` shows `N fps`, `full` adds
  `cpu X ms   gpu Y ms` (`Engine::LivePerformance`: the `CPU: frame` profiler average and the last GPU pass sum
  without upload), offline and in a session. A session's ping of 150 ms or more shows as `PING N MS` there.

### Graphics presets and their cost

| Preset | Render scale | View distance | Fog | Sky detail |
|---|---|---|---|---|
| Low (the default) | 0.6 | 48 chunks, 92 m | low | low |
| Medium | 0.75 | 56 chunks, 108 m | medium | high |
| High | 1.0 | 64 chunks, 124 m | high | high |
| Ultra | 1.5 (supersampled) | 64 chunks, 124 m | high | high |

Measured (m) 2026-12-09 on this PC's Intel(R) Graphics (the Windows laptop, not the UHD 620), headless, 1280x720
output, the G21 camera (`--camera=-1,61,65,-0.241,-0.55`), `--frames 1200`, the median of the last 120 frames
(`GPU sum p50`), with `--scale`, `--fog`, `--sky` and `--view-chunks`. Other sessions shared the GPU: the same Low run
gave 1.71 to 4.47 ms, so only the lowest run of each case counts, and the ratios matter more than the values.

| Case | GPU sum | render target | chunk store |
|---|---|---|---|
| Low | 1.71 ms | 768 x 432 | 3441 / 12 288 |
| Medium | 2.95 ms | 960 x 540 | 4745 |
| High | 5.43 ms | 1280 x 720 | 6295 |
| Ultra | 10.59 ms | 1920 x 1080 | 6295 |
| render scale 2.0 (Custom), 48 chunks | 19.25 ms | 2560 x 1440 | 3441 |
| Low with fog medium / high, sky high | 1.70-2.81 ms, within the noise: composite stays 0.20 of gbuffer in every run | | |
| Low at 56 / 64 / 80 chunks | 2.44 / 2.62 / 2.95 ms | 768 x 432 | 4745 / 6295 / 10 454, **2012 store-full loads at 80** |

- The cost follows the pixel count: High is 2.8x Low (the pixel ratio is 2.8), Ultra 6.2x (6.25). On the UHD 620 the
  Low preset is the build before [ui-1] (same values, same cost); High and Ultra are for a GTX 1650 or better.
- The view distance stops at 64 chunks: 80 chunks filled the chunk store (10 454 of 12 288 slots, 2012 loads refused),
  and the game stays under 7000 (contract "A chunk is 32^3 voxels"). 64 chunks takes 6295 slots, with room for edits
  and rubble.
- **In a session** the client's window is the setting, at most the server's limit: the Welcome names the widest client
  window the server's sim zones hold (`Welcome::maxWindowChunks`, protocol 35; `net::MaxClientWindowChunks`: the zone
  window less 24 chunks, so a lone zone keeps its 12 chunks of room). `zone_window` 72 (the world session) holds 48,
  80 holds 56, 88 holds 64; a server with a fixed window names no limit. The window is built at the join, so a change
  applies at the next join. The world session stays at 72: wider zones are 1.5x the server's zone memory and change
  the split and merge distances G26 and G27 judge. Measured on the world map at the plaza (this PC's Intel Graphics,
  headless, 1500 frames): 48 chunks 3126 store slots, GPU sum 2.54 ms; 64 chunks (zone_window 88) 6423 slots, 2.67 ms;
  both with 0 corrections, 0 hash mismatches. Offline on this PC the same camera swung 2.2-6.9 ms between identical
  runs (the shared GPU's clock), so the table above (+0.9 ms at 64 chunks, measured with a quiet GPU) stays the figure.
- The HUD: the play HUD 245 quads, 0.01 ms; the spell wheel open 617 quads, 0.01 ms (`hud` pass; the dim is in present,
  L6); the settings page 183-523 quads, 0.02-0.04 ms.

## Rendering and cost

**Deviation (quads with cell bits instead of vertices + font texture).** A `HudQuad` is
`{x, y, w, h, colour, bitsLo, bitsHi, reserved}` (32 bytes, `VxHudQuad` in `common.glsl`). The
quad is covered by a 5 x 9 grid of cells; a cell is drawn when its bit is set. A solid rectangle
has all 45 bits set, a glyph has its bitmap. So there is no font atlas, no texture upload, no
sampler and no image layout to track: `hud.vert` expands quad `gl_InstanceIndex` into 6
vertices (`vkCmdDraw(6, quadCount, 0, 0)`, no vertex buffer), `hud.frag` tests one bit. One
pipeline, one draw call, premultiplied alpha, no depth, no `discard` (an unset cell writes 0).
Vertices are pixels mapped to NDC with `u_Frame.outputSize.zw`.

Order inside the backbuffer rendering scope: present (tone mapping) -> hud -> imgui, each with
its own timestamp interval (`GPU present / hud / imgui` in the headless log). Quads are uploaded
into a per-frame host-visible buffer (grows like the others; cap 8192 quads per frame = 256 KiB,
overflow dropped and logged once).

**Deviation (backdrop dim).** The menu's darkened backdrop was a full-screen blended quad: it
measured 0.15 ms on the UHD 620 at 1280x720. It is now `FrameUniforms::settings.w` (0..255,
`HudCanvas::DimBackground`), multiplied in by `present.frag`, which writes every pixel anyway:
no measurable cost.

Measured on the UHD 620, headless, 1280x720 output, median of 120 frames:

| Case | quads | GPU hud |
|---|---|---|
| play HUD before [ui-1] (crosshair, mode panel, hints, fps) | 149 | 0.01 ms |
| play HUD of [ui-1] (minimap, vitals, hotbar; this PC's Intel(R) Graphics) | 245 | 0.01 ms |
| pause menu (dim in present) | 71 | 0.01 ms |
| pause menu with a full-screen dim quad (first version) | 223 | 0.17 ms |
| `--no-hud` | 0 | 0.00 ms |

The map's quads ([map-1], map.md "Costs and their measurement"; this PC's Intel(R) Graphics, not the UHD 620, fixed
camera, 2026-12-04): GPU `hud` 0.01 ms with the minimap and 0.05 ms with the full map open.

`GPU present` stayed at 0.42-0.43 ms with the dim. CPU cost of building the HUD is an estimate
(a few hundred `push_back`s and a 2-8 KiB copy): well under 0.02 ms; not measured separately.

## Font

Hand-drawn 5 x 9 bitmap font in `src/core/internal/HudFont.inc` (ASCII 32..126, rows of `.` /
`#`, parsed by a `consteval` function: a malformed glyph is a compile error). Capitals and digits
use rows 0..6, descenders rows 7..8. Advance 6 cells, line height 11 cells. Non-ASCII bytes
draw '?'. **Deviation:** the design proposed font8x8_basic; it was not on disk and a font drawn
for the engine has no licence question.

`Measure(text, scale) = {(longest line * 6 - 1) * scale, (lines * 11 - 2) * scale}`.

## Tests (GPU-free, ctest)

- `BitmapFont`: every glyph non-empty, distinct and inside the grid; shapes; non-ASCII -> '?';
  `Measure` with newlines and scale.
- `HudLayout`: all nine anchors with margins give exact rects; odd sizes are floored; `Contains`.
- `HudCanvas`: rect -> one solid quad; invisible / empty rects add nothing; text -> one quad per
  visible character, pixel-floored, advance and line height; alignment; shadow first; crosshair
  centred; overflow cap; `DimBackground`.
- `HudMenu`: layout centred and stacked; Up / Down wrap; Enter activates the focused item;
  Escape = Back (wins over anything else); hover focuses; click on an item activates it; click
  outside does nothing; a hidden cursor never hovers; a resting pointer does not override the
  keyboard; a stale pointer after `Open()` neither hovers nor clicks; `MenuInput::From` edges,
  `mouseMoved` and UI capture; `Draw` uses the backdrop dim, not a full-screen quad.
- `Input.RawQueriesIgnoreUiCapture`: `KeyDownRaw` / `MouseDownRaw` ignore ImGui capture.
- `CursorCapture`: every row of the table above, edges fire once, focus loss while paused keeps
  the pause, headless never captures, the capture starts only with the pointer inside, and the
  click that starts it (held, or pressed a frame later) is not a shot.
- Graphics contract: `u_Hud` binding, `hud` pipeline resources, `hud.frag` writes one float colour,
  `VxHudQuad` layout == `HudQuad`, `VX_HUD_CELLS_X/Y` == font grid.
- `GameSettings.RoundTripsAndRefusesBadValues` (format, parse, each bad value refused with `line N:` and nothing
  changed, the file saved into a new folder and read back), `GameSettings.UnknownKeysAndCommentsAreSkipped`,
  `GraphicsPresets.LowIsTheDefaultAndEachPresetRoundTrips`, `SettingsPage.ActivatingCyclesThePresets`,
  `SettingsPage.TabsAreClickedAndTheControlsListIsDrawn`, `SettingsPage.BackClosesThePage`.
- [ui-1]: `RadialPicker.SectorsGoClockwiseFromTheTopWithADeadZone`,
  `RadialPicker.ThePointerIsClampedTheEdgeHasHysteresisAndTheMiddleCancels`, `HudMenu.ReservedHeaderAndBodyWidenThePanel`,
  `HudMenu.InputReadsTheArrowsAndTheTabKeys`.
- Headless: the game run logs `HUD: N quads drawn on the last frame` (245 in the default run since [ui-1]) and
  its screenshot shows the HUD; `--pause-menu` starts with the menu open (screenshot of the
  menu: Resume, Settings, Controls, Quit); `--settings-menu` with the settings page open; `--settings-tab NAME`
  (graphics, controls, audio, gameplay) on that tab; `--spell-wheel N` with the spell wheel held open, sector N lit;
  `--view-chunks N` sets the offline window (even, 40..80 chunks: measuring the view distance); `--no-hud` draws nothing
  (`HUD: 0 quads`, screenshot differs).

## Stages

| ID | Stage | Acceptance |
|---|---|---|
| `[ui-1]` | The hotbar and the spell wheel, the clean HUD, the tabbed settings page with graphics presets | GPU-free tests (`RadialPicker.*`, `GraphicsPresets.*`, `SettingsPage.*`, `HudMenu.*`); headless screenshots of the wheel, the play HUD and each tab; the presets' measured cost ("Graphics presets and their cost"). **Built** (windowed feel: owner check 60) |

## Out of scope

- Textured / skinned widgets, TTF fonts, Unicode, localisation, gamepad navigation, key rebinding and sliders
  (the settings page cycles presets), scaling DPI beyond the integer scale, in-game chat (M1 networking), confined
  (not locked) cursor modes.

## Owner checks

The windowed checks (1-15 and 18-19: the cursor lock, the pause menu, the editor and overlay, the network session,
the present path and the settings page) and their
results live in the game's [docs/owner-checks.md](../../../docs/owner-checks.md); an assistant cannot run them.
