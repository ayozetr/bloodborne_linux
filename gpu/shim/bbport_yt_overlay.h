// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// bbport: Yharnam Together's co-op screens in this port's overlay (bbport_yt_overlay.cpp,
// docs/YT-COOP.md): the team screen, the team loading screen, the party list, the compass, the
// pings, the cutscene vote, invasions, the free camera and the team's travel question. Nothing
// here runs unless the co-op is on (BB_NET_BACKEND=yt with SHADPS4_BLOODBORNE_SEAMLESS_COOP=1, run.sh).
// Called by BbOverlay with its ImGui lock held.
#pragma once

#include <SDL3/SDL.h>

struct ImFont;

namespace BbYtOverlay {

/// The co-op is on for this run.
bool Enabled();
/// Init, after the overlay's own font: the screens' serif and the plain font they merge into.
void Init(ImFont* sans);
/// Every presented frame (BbOverlay::Visible): reads the co-op's views; whether anything of
/// the co-op is drawn this frame. `menu_open`: this port's settings menu.
bool Read(bool menu_open);
/// Before ImGui::NewFrame: the menus' scale for this display and the textures to make.
void BeforeNewFrame(float width, float height);
/// After NewFrame: the screens over the game's frame.
void Draw(float width, float height);

/// A screen with something to choose is open: keys, pad and mouse go to ImGui.
bool TakesEvents();
/// The game gets no input.
bool HoldsGame();
/// The system cursor shows.
bool ShowsCursor();
/// Window thread: a key the co-op answers with the menus shut (the ping key, the map's M is not
/// drawn here yet). True when it was taken.
bool HandleKey(const SDL_KeyboardEvent& key);
/// A team screen with a text box focused wants the system's text input.
bool WantsTextInput(bool box_focused);
/// M in the world opens the co-op's map (Yharnam Together's): asked before the Hunter's Atlas,
/// whose key M is too; true when it took the key.
bool TakesMapKey(const SDL_KeyboardEvent& key);
/// Yharnam Together's map screen is open (it shuts on Escape, M or Circle itself).
bool MapOpen();
/// The menus' language as Yharnam Together's code names it (the map's lamp and area names).
const char* MenuLanguageCode();
/// This port's settings menu: the co-op's section (only with the co-op on); true when a setting
/// changed (saved with the menu's).
bool Settings();

} // namespace BbYtOverlay
