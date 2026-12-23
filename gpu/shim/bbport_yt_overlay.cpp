// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// bbport: Yharnam Together's co-op screens (docs/YT-COOP.md), drawn by this port's overlay. The
// screens themselves are Yharnam Together's code, taken out of its overlay unchanged
// (yt/yt_overlay_parts.inc, tools/yt_ui.py); this file gives them what they found around them
// there (the overlay's state, its fonts, the embedded art) and runs them each frame, as its
// Render did. They call the co-op through bbcoop.h (bbport_coop_bridge.cpp).

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include <SDL3/SDL.h>
#include "imgui.h"
#include "imgui_internal.h"

#include "bbnetyt/vendor/bbport/gpu/bbcoop.h"
#include "bbnetyt/vendor/bbport/gpu/bbcoop/lobby_rows.h"
#include "bbnetyt/vendor/bbport/gpu/shim/bbport_coop_art.h"
#include "bbnetyt/vendor/bbport/gpu/shim/bbport_game_art.h"
#include "bbnetyt/vendor/bbport/gpu/shim/bbport_key_guide.h"
#include "bbnetyt/vendor/bbport/gpu/shim/bbport_menu_focus.h"
#include "bbnetyt/vendor/bbport/gpu/shim/bbport_overlay_input.h"
#include "bbnetyt/vendor/bbport/gpu/shim/bbport_party_icons.h"
#include "bbnetyt/vendor/bbport/gpu/shim/bbport_party_layout.h"
#include "bbnetyt/vendor/bbport/gpu/shim/bbport_prompts.h"
#include "bbgpu.h"
#include "common/types.h"
#include "bbport_settings.h"
#include "bbport_yt_overlay.h"
#include "yt/yt_map_charts.h"

// The co-op screens' art and party death's icons (Yharnam Together's art/*.bin, vendored).
asm(".section .rodata\n"
    ".balign 16\n"
    ".hidden bb_party_icons\n"
    ".global bb_party_icons\n"
    "bb_party_icons:\n"
    ".incbin \"" BB_YT_PARTY_ICONS_PATH "\"\n"
    ".hidden bb_party_icons_end\n"
    ".global bb_party_icons_end\n"
    "bb_party_icons_end:\n"
    ".previous\n");
extern "C" const unsigned char bb_party_icons[];
extern "C" const unsigned char bb_party_icons_end[];
asm(".section .rodata\n"
    ".balign 16\n"
    ".hidden bb_coop_art\n"
    ".global bb_coop_art\n"
    "bb_coop_art:\n"
    ".incbin \"" BB_YT_COOP_ART_PATH "\"\n"
    ".hidden bb_coop_art_end\n"
    ".global bb_coop_art_end\n"
    "bb_coop_art_end:\n"
    ".previous\n");
extern "C" const unsigned char bb_coop_art[];
extern "C" const unsigned char bb_coop_art_end[];

// The overlay's serif (the menus' text where the game's own font did not load) and Yharnam
// Together's Thai font, its marks placed for a renderer without shaping (SIL OFL 1.1).
asm(".section .rodata\n"
    ".balign 16\n"
    ".hidden bb_yt_serif_ttf\n"
    ".global bb_yt_serif_ttf\n"
    "bb_yt_serif_ttf:\n"
    ".incbin \"" BB_YT_SERIF_FONT_PATH "\"\n"
    ".hidden bb_yt_serif_ttf_end\n"
    ".global bb_yt_serif_ttf_end\n"
    "bb_yt_serif_ttf_end:\n"
    ".previous\n");
extern "C" const unsigned char bb_yt_serif_ttf[];
extern "C" const unsigned char bb_yt_serif_ttf_end[];
asm(".section .rodata\n"
    ".balign 16\n"
    ".hidden bb_yt_thai_ttf\n"
    ".global bb_yt_thai_ttf\n"
    "bb_yt_thai_ttf:\n"
    ".incbin \"" BB_YT_THAI_FONT_PATH "\"\n"
    ".hidden bb_yt_thai_ttf_end\n"
    ".global bb_yt_thai_ttf_end\n"
    "bb_yt_thai_ttf_end:\n"
    ".previous\n");
extern "C" const unsigned char bb_yt_thai_ttf[];
extern "C" const unsigned char bb_yt_thai_ttf_end[];

namespace BbYtOverlay {
namespace {

const unsigned char* const bb_serif_ttf = bb_yt_serif_ttf;
const unsigned char* const bb_serif_ttf_end = bb_yt_serif_ttf_end;
const unsigned char* const bb_thai_ttf = bb_yt_thai_ttf;
const unsigned char* const bb_thai_ttf_end = bb_yt_thai_ttf_end;

// What the screens read of Yharnam Together's settings (its bbport_settings.h), by the same
// names: these shadow this port's own BbSettings inside this file. The menus' language follows
// this port's menu (Sync); the co-op's own choices are Yharnam Together's defaults, kept in
// bbport.ini under its keys (LoadCoopSettings).
namespace BbSettings {
enum class MenuLanguage {
    English,
    Russian,
#define BB_MENU_LANG(name, ...) name,
#include "bbnetyt/vendor/bbport/gpu/shim/bbport_menu_texts.inc"
#undef BB_MENU_LANG
};
inline constexpr int MenuLanguageCount = int(MenuLanguage::Th) + 1;
enum CompassPosition : int { CompassTop = 0, CompassBottom = 1, CompassReticle = 2, CompassPositionCount };
enum Map3d { Map3dOff, Map3dPrerendered, Map3dLive, Map3dCount };

struct Values {
    std::atomic<MenuLanguage> menu_language{MenuLanguage::English};
    std::atomic<bool> compass{true};
    std::atomic<int> compass_position{CompassTop};
    std::atomic<bool> bloodstains{true};
    std::atomic<bool> team_pings{true};
    std::atomic<int> map_3d{Map3dOff};
    std::atomic<bool> map_fog{true};
};
Values& Get() {
    static Values values;
    return values;
}

const char* const language_codes[] = {
    "en",
    "ru",
#define BB_MENU_LANG(name, code, ...) code,
#include "bbnetyt/vendor/bbport/gpu/shim/bbport_menu_texts.inc"
#undef BB_MENU_LANG
};
const char* LanguageCode(MenuLanguage language) {
    return language_codes[std::size_t(language)];
}

constexpr int TableLanguages = MenuLanguageCount - 2;
struct TableText {
    const char* english;
    const char* texts[TableLanguages];
};
constexpr TableText table_texts[] = {
#define BB_MENU_TEXT(english, ...) {english, __VA_ARGS__},
#include "bbnetyt/vendor/bbport/gpu/shim/bbport_menu_texts.inc"
#undef BB_MENU_TEXT
};

/// Yharnam Together's translation of `english` (its menus' table), in the language this port's
/// menu speaks; this port's own table first for the languages it has.
const char* Translate(MenuLanguage language, const char* english, const char* russian) {
    if (language == MenuLanguage::English) {
        return english;
    }
    if (language == MenuLanguage::Russian) {
        return russian;
    }
    static const std::unordered_map<std::string_view, const TableText*> by_english = [] {
        std::unordered_map<std::string_view, const TableText*> map;
        for (const TableText& text : table_texts) {
            map.emplace(text.english, &text);
        }
        return map;
    }();
    const auto found = by_english.find(english);
    const int column = int(language) - 2;
    if (found == by_english.end() || column < 0 || column >= TableLanguages) {
        return english;
    }
    const char* text = found->second->texts[column];
    return text ? text : english;
}
const char* MenuText(const char* english, const char* russian) {
    return Translate(Get().menu_language, english, russian);
}

/// This port's settings into Yharnam Together's names: the menu language, by its code, in its list;
/// the co-op's own choices (bbport.ini under its keys, this port's menu's Co-op section).
void Sync() {
    const auto& mine = ::BbSettings::Get();
    Get().compass = mine.coop_compass.load();
    Get().compass_position = std::clamp(mine.coop_compass_position.load(), 0, CompassPositionCount - 1);
    Get().bloodstains = mine.coop_bloodstains.load();
    Get().team_pings = mine.coop_team_pings.load();
    Get().map_fog = mine.coop_map_fog.load();
    Get().map_3d = std::clamp(mine.coop_map_3d.load(), int(Map3dOff), int(Map3dPrerendered));
    const auto own = mine.menu_language.load();
    const char* code = ::BbSettings::MenuLanguageCodes[std::size_t(own)];
    for (int l = 0; l < MenuLanguageCount; ++l) {
        if (std::string_view(code) == language_codes[l]) {
            Get().menu_language = MenuLanguage(l);
            return;
        }
    }
    Get().menu_language = MenuLanguage::English;
}
} // namespace BbSettings

// Yharnam Together's game menu (bbport_game_menu.cpp) words the co-op server's sign-in problem;
// the team screen shows them. The same words, here (its SignInNotice, in the menus' language).
namespace BbGameMenu {
struct SignInWords {
    std::string what;
    std::string check;
};
bool SignInNotice(SignInWords& words, bool /*game_language*/) {
    char server[96] = {};
    char reason[128] = {};
    const int problem = bbcoop_sign_in_problem(server, sizeof(server), reason, sizeof(reason));
    if (problem == BBCOOP_SIGN_IN_OK) {
        return false;
    }
    const auto T = [](const char* english, const char* russian) { return BbSettings::MenuText(english, russian); };
    const char* what = nullptr;
    const char* check = nullptr;
    switch (problem) {
    case BBCOOP_SIGN_IN_REFUSED:
        words.what = reason;
        words.check = T("Update the game and the server to the same release, then start the game again.",
                        "Обновите игру и сервер до одной версии и запустите игру снова.");
        return true;
    case BBCOOP_SIGN_IN_NO_ANSWER:
        what = T("Can't reach the co-op server at %s", "Нет связи с кооп-сервером %s");
        check = T("The server may not be started, a firewall may be blocking it, or the address is wrong. "
                  "Fix it, then start the game again.",
                  "Возможно, сервер не запущен, его блокирует брандмауэр или адрес неверен. "
                  "Исправьте это и запустите игру снова.");
        break;
    case BBCOOP_SIGN_IN_WRONG_LOGIN:
        what = T("The co-op server at %s did not accept your login or password",
                 "Кооп-сервер %s не принял ваш логин или пароль");
        check = T("Check them in the launcher's co-op settings, then start the game again.",
                  "Проверьте их в настройках кооператива в лаунчере и запустите игру снова.");
        if (reason[0]) {
            words.what = reason;
            words.check = check;
            return true;
        }
        break;
    default:
        what = T("Could not sign in to the co-op server at %s", "Не удалось войти на кооп-сервер %s");
        check = T("Start the game again. If it stays, update the game and the server to the same release.",
                  "Запустите игру снова. Если не поможет, обновите игру и сервер до одной версии.");
        break;
    }
    char line[256];
    std::snprintf(line, sizeof(line), what, server);
    words.what = line;
    words.check = check;
    return true;
}
} // namespace BbGameMenu

// The map's live 3D view (Yharnam Together's bbport_map_3d.cpp: the areas' models drawn with its
// own Vulkan pass) is not in this port: the map shows its pictures from above, or the prerendered
// 3D ones, and the live view's setting is not offered.
namespace BbMap3d {
struct Camera {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float cx = 0, cy = 0, cz = 0;
    float yaw = 0, pitch = 0, zoom = 1;
};
void Upload(std::uint32_t, const std::shared_ptr<const BbYtMapArt::AreaMesh>&,
            const std::shared_ptr<const BbYtMapArt::Chart>&, float, float) {}
bool Has(std::uint32_t) {
    return false;
}
void Clear() {}
ImTextureRef Request(const Camera&, ImVec2&) {
    return {};
}
} // namespace BbMap3d

// Yharnam Together's controls (its runtime_pad.c) name the key bound to an input; this port's
// controls are its own: the screens draw the game's key guide icon instead.
void runtime_pad_binding_text(int /*input*/, int /*pad*/, char* out, size_t size) {
    if (size) {
        out[0] = 0;
    }
}


// What Yharnam Together's overlay keeps for its screens (its bbport_overlay.cpp, BbOverlay's
// own state): the menu scale, its fonts, and what else is open.
bool initialized = false; // Init ran (the co-op is on)
float base_scale = 1.0f;
ImFont* sans_font = nullptr;
ImFont* serif_font = nullptr;
std::atomic<bool> menu_open{false};
std::atomic<bool> quit_open{false};
std::atomic<bool> loading_cover{false};

#include "yt/yt_overlay_parts.inc"

/// What is open over the game (Yharnam Together's OpenScreens).
BbOverlayInput::Screens OpenScreens() {
    return {.menu = menu_open,
            .quit = quit_open,
            .prompt = false,
            .team = Team::open,
            .joining = Joining::open,
            .map = Map::open,
            .travel = TeamTravel::Asking()};
}

/// The ping key: BB_COOP_PING_KEY, else bbport.ini's ping_key (T by default).
const char* ping_key_override = nullptr;
const char* PingKey() {
    if (ping_key_override) {
        return ping_key_override;
    }
    const int key = std::clamp(::BbSettings::Get().coop_ping_key.load(), 0, ::BbSettings::CoopPingKeyCount - 1);
    return ::BbSettings::CoopPingKeyNames[key];
}

/// One setting's row of the menu's Co-op section: what it says when pointed at.
/// Yharnam Together's texts name a button as {Square} (its menu draws the icon): here its name.
void Explain(const char* text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort) || ImGui::IsItemFocused()) {
        std::string plain;
        for (const char* c = text; *c; ++c) {
            if (*c != '{' && *c != '}') {
                plain += *c;
            }
        }
        ImGui::SetItemTooltip("%s", plain.c_str());
    }
}
bool Toggle(const char* label, std::atomic<bool>& value, const char* text) {
    bool on = value.load();
    const bool changed = ImGui::Checkbox(label, &on);
    if (changed) {
        value = on;
    }
    Explain(text);
    return changed;
}

} // namespace

bool Enabled() {
    // YT's co-op, not the shadNet module's WebAPI summons, which set the same variable on an own
    // server (scripts/online.py): run.sh sets it for BB_NET_BACKEND=yt.
    static const bool on = [] {
        const char* coop = std::getenv("SHADPS4_BLOODBORNE_SEAMLESS_COOP");
        const char* backend = std::getenv("BB_NET_BACKEND");
        return coop && coop[0] == '1' && backend && std::string_view(backend) == "yt";
    }();
    return on;
}

void Init(ImFont* sans) {
    if (!Enabled() || initialized) {
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    sans_font = sans;
    ImFontConfig serif_config;
    serif_config.FontDataOwnedByAtlas = false;
    serif_font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(bb_serif_ttf),
                                                int(bb_serif_ttf_end - bb_serif_ttf), 18.0f, &serif_config);
    if (const char* key = std::getenv("BB_COOP_PING_KEY"); key && *key) {
        ping_key_override = key;
    }
    initialized = true;
    std::printf("Overlay: Yharnam Together's co-op screens ready\n");
}

bool Read(bool own_menu_open) {
    if (!initialized) {
        return false;
    }
    menu_open = own_menu_open;
    BbSettings::Sync();
    // The free camera's setting, every frame (switched off: back at once), as Yharnam Together's
    // overlay sets it.
    bbcoop_set_free_camera(::BbSettings::Get().coop_free_camera ? 1 : 0);
    FreeCamera::flying = bbcoop_free_camera_on() != 0;
    const bool party = Party::Read(); // every frame, whatever else is drawn
    const bool pings = Pings::Read(); // before the compass, which shows them too
    const bool compass = Compass::Read();
    const bool skip_vote = SkipVote::Read();
    const bool invasion = Invasion::Read();
    const bool rot = Party::ReadRot();
    const bool team_travel = TeamTravel::Read();
    const bool was_team = Team::open;
    Team::open = bbcoop_team_screen() != 0 && bbcoop_lobby_view(&Team::lobby) != 0;
    Team::Board::Poll();
    if (!Team::open) {
        Team::friends.open = false; // the team screen opens on the team, not where it was left
        Team::friends.online_typing = false;
        Team::settings.open = false;
    }
    Joining::open = bbcoop_team_load_view(&Joining::load) != 0;
    loading_cover = Joining::open;
    // The map screen (the co-op's: M in the world, or the game's own map button), as Yharnam
    // Together's overlay reads it; shut, which map is asked every two seconds so its picture is
    // drawn ahead.
    Map::was_open = Map::open;
    Map::open = bbcoop_map_screen() != 0;
    if (Map::open || Map::was_open || ++Map::shut_reads % 120 == 0) {
        bbcoop_map_view(&Map::view, Map::open ? 1 : 0);
        if (!Map::open && Map::view.in_world && Map::view.map != 0) {
            BbMapCharts::Get(Map::view.map);
        }
    }
    if (Map::open && !Map::was_open) {
        Map::state.fresh = true;
        Map::rebuild = true;
    }
    if (Team::open && !was_team) {
        Team::focus.fresh = true;
    }
    return party || pings || compass || skip_vote || invasion || rot || team_travel || Team::open ||
           Joining::open || Map::open || FreeCamera::flying;
}

void BeforeNewFrame(float width, float height) {
    if (!initialized) {
        return;
    }
    // Yharnam Together's menus' scale for this display (the game's 16:9 screen in it).
    float scale = BbPartyLayout::Scale(height);
    if (Team::open) {
        scale = BbPartyLayout::TeamScreenScale(scale, width);
    }
    base_scale = scale;
    // This port's menu moves with ImGui's own keyboard and pad navigation; Yharnam Together's
    // screens move their focus themselves (BbMenuFocus) and its overlay has that navigation off:
    // with it on, Enter took the team screen's search box and every key after typed into it.
    constexpr ImGuiConfigFlags nav = ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    ImGuiIO& io = ImGui::GetIO();
    if (TakesEvents() && !menu_open) {
        io.ConfigFlags &= ~nav;
    } else {
        io.ConfigFlags |= nav;
    }
    if (Party::shown || Joining::open) {
        Party::LoadGauge(); // before NewFrame, which hands new textures to the backend
    }
    if (Team::open || Joining::open || Map::open || Party::shown || SkipVote::shown) {
        MenuArt::Load(); // the same: the game's menu art and font
    }
    MenuArt::LoadLanguage(); // the same: Japanese, Korean or Chinese glyphs once they are needed
    Map::Refresh(); // the same: the area's picture, the members' portraits
    if (Compass::shown) {
        Compass::RefreshPortraits();
    }
}

void Draw(float width, float height) {
    if (!initialized) {
        return;
    }
    const BbPartyLayout::Rect game{0.0f, 0.0f, width, height};
    const bool cover = menu_open || Team::open || Joining::open || Map::open;
    if (Party::shown && !menu_open) {
        Party::game = {game.x, game.y, game.w, game.h};
        Party::Draw();
    } else if (Party::rot_shown && !cover) {
        Party::game = {game.x, game.y, game.w, game.h};
        Party::RotLine(ImGui::GetBackgroundDrawList());
    }
    if (Compass::shown && !cover) {
        Compass::game = {game.x, game.y, game.w, game.h};
        Compass::Draw();
    }
    if (Pings::shown && !cover) {
        Pings::game = {game.x, game.y, game.w, game.h};
        Pings::Draw();
    }
    if (FreeCamera::flying && !cover) {
        FreeCamera::Draw(game.x, game.y, game.w, game.h);
    }
    if (SkipVote::shown && !cover) {
        SkipVote::game = {game.x, game.y, game.w, game.h};
        SkipVote::Draw();
    }
    if (Invasion::shown && !menu_open && !Joining::open && !Map::open) {
        Invasion::game = {game.x, game.y, game.w, game.h};
        Invasion::Draw();
    }
    if (Team::open && !menu_open) {
        Team::Screen();
    }
    if (Joining::open && !menu_open) {
        Joining::Screen();
    }
    if (Map::open && !menu_open && !Team::open && !Joining::open) {
        Map::Screen();
    }
    if (TeamTravel::shown && !cover) {
        TeamTravel::Draw(ImGui::GetIO().DisplaySize);
    }
}

bool TakesEvents() {
    return initialized && BbOverlayInput::TakesEvents(OpenScreens());
}

bool HoldsGame() {
    return initialized && BbOverlayInput::HoldsGame(OpenScreens());
}

bool ShowsCursor() {
    return initialized && BbOverlayInput::ShowsCursor(OpenScreens());
}

bool HandleKey(const SDL_KeyboardEvent& key) {
    if (!initialized || !key.down || key.repeat || TakesEvents()) {
        return false;
    }
    // Yharnam Together's ping key pings where the camera aims; the game may see it too.
    if (BbSettings::Get().team_pings && key.key == SDL_GetKeyFromName(PingKey())) {
        bbcoop_ping_aim();
        return false;
    }
    // M opens the co-op's map in the world (the screen shuts itself on M), before the Hunter's
    // Atlas sees it (BbYtOverlay::TakesMapKey).
    if (key.key == SDLK_M && Map::view.in_world) {
        bbcoop_map_menu(2);
        return true;
    }
    // F7 takes the camera from the hunter and back, when its setting allows it.
    if (key.key == SDLK_F7 && ::BbSettings::Get().coop_free_camera) {
        bbcoop_free_camera_toggle();
        return true;
    }
    return false;
}

bool TakesMapKey(const SDL_KeyboardEvent& key) {
    return initialized && key.down && !key.repeat && key.key == SDLK_M && Map::view.in_world && !TakesEvents() &&
           HandleKey(key);
}

bool MapOpen() {
    return initialized && Map::open;
}

const char* MenuLanguageCode() {
    return BbSettings::LanguageCode(BbSettings::Get().menu_language.load());
}

bool Settings() {
    if (!initialized) {
        return false;
    }
    auto& s = ::BbSettings::Get();
    const auto T = [](const char* english, const char* russian) { return BbSettings::MenuText(english, russian); };
    bool changed = false;
    ImGui::SeparatorText(T("Co-op", "Кооператив"));
    changed |= Toggle(T("Teammate compass", "Компас союзников"), s.coop_compass,
                      T("A strip turned with the camera shows where each hunter of your party on this map is "
                        "and how far, with their initial. One behind you sits at its end with an arrow.",
                        "Полоса, повёрнутая вместе с камерой, показывает, где каждый охотник вашей группы на "
                        "этой карте и как далеко, с его инициалом. Тот, кто позади, стоит на её краю со стрелкой."));
    const char* places[] = {T("Top", "Сверху"), T("Bottom", "Снизу"), T("Around the middle", "Вокруг центра")};
    int place = std::clamp(s.coop_compass_position.load(), 0, ::BbSettings::CoopCompassPositionCount - 1);
    ImGui::BeginDisabled(!s.coop_compass);
    if (ImGui::Combo(T("Compass position", "Положение компаса"), &place, places, IM_ARRAYSIZE(places))) {
        s.coop_compass_position = place;
        changed = true;
    }
    ImGui::EndDisabled();
    Explain(T("Top or bottom of the screen: a strip. Around the middle: the markers on a ring round "
              "the centre of the screen, ahead at the top.",
              "Сверху или снизу экрана: полоса. Вокруг центра: метки на кольце вокруг середины "
              "экрана, впереди сверху."));
    changed |= Toggle(T("Bloodstains on compass and map", "Пятна крови на компасе и карте"), s.coop_bloodstains,
                      T("Where your echoes lie after a death: on the compass on this map, on the map on "
                        "every map. Only you see your bloodstain.",
                        "Где лежат ваши отголоски после смерти: на компасе на этой карте, на карте на всех "
                        "картах. Ваше пятно крови видите только вы."));
    changed |= Toggle(T("Team pings", "Метки команды"), s.coop_team_pings,
                      T("Mark a spot for your team for 20 seconds: double tap the touchpad or press the ping key "
                        "where you aim (on the enemy you are locked on to), {Square} on the map. Your team sees it "
                        "in the world, on the compass and on the map.",
                        "Отметьте место для команды на 20 секунд: двойное касание сенсорной панели или клавиша "
                        "метки туда, куда вы смотрите (на врага, на котором фиксирован взгляд), {Square} на "
                        "карте. Команда видит метку в мире, на компасе и на карте."));
    int key = std::clamp(s.coop_ping_key.load(), 0, ::BbSettings::CoopPingKeyCount - 1);
    ImGui::BeginDisabled(!s.coop_team_pings || ping_key_override != nullptr);
    if (ImGui::Combo(T("Ping key", "Клавиша метки"), &key, ::BbSettings::CoopPingKeyNames,
                     ::BbSettings::CoopPingKeyCount)) {
        s.coop_ping_key = key;
        changed = true;
    }
    ImGui::EndDisabled();
    Explain(T("The keyboard key that pings where you aim.", "Клавиша, ставящая метку туда, куда вы смотрите."));
    const char* map_3d_names[] = {T("Off", "Выкл."), T("Prerendered", "Заранее нарисованная")};
    int map_3d = std::clamp(s.coop_map_3d.load(), 0, 1);
    if (ImGui::Combo(T("3D map", "3D-карта"), &map_3d, map_3d_names, IM_ARRAYSIZE(map_3d_names))) {
        s.coop_map_3d = map_3d;
        changed = true;
    }
    Explain(T("{L3} on the map shows the place from the game's own models, from an angle. Prerendered: "
              "each area is drawn once, the first time, in the background.",
              "{L3} на карте показывает местность из моделей самой игры под углом. Заранее "
              "нарисованная: каждая область рисуется один раз, при первом показе, в фоне."));
    changed |= Toggle(T("Map fog of war", "Туман на карте"), s.coop_map_fog,
                      T("The map hides what your hunter has not walked near yet. Off shows the whole map.",
                        "Карта скрывает то, рядом с чем ваш охотник ещё не проходил. Выкл. показывает всю карту."));
    changed |= Toggle(T("Free camera hotkey", "Клавиша свободной камеры"), s.coop_free_camera,
                      T("F7, or {Square} while holding {L3}, takes the camera away from your hunter: the left stick or "
                        "WASD flies it, the right stick or the mouse turns it, {R1} and {L1} go up and down, {R2} "
                        "held flies fast and {L2} slow. Your hunter stands still meanwhile; the same key brings the "
                        "camera back.",
                        "F7 или {Square} с зажатым {L3} отделяет камеру от охотника: левый стик или WASD двигают её, "
                        "правый стик или мышь поворачивают, {R1} и {L1} — вверх и вниз, с зажатым {R2} быстрее, с "
                        "{L2} медленнее. Охотник тем временем стоит; та же клавиша возвращает камеру."));
    return changed;
}

bool WantsTextInput(bool box_focused) {
    return initialized && BbOverlayInput::WantsTextInput(OpenScreens(), box_focused);
}

} // namespace BbYtOverlay

// Yharnam Together's runtime_pad.c, the co-op's part of its sample(): the same calls in the same
// order, the buttons in the PS4's bits.
extern "C" void bbgpu_coop_pad(int captured, uint32_t* buttons, uint8_t* sticks, uint8_t* l2, uint8_t* r2) {
    if (!BbYtOverlay::Enabled()) {
        return;
    }
    constexpr uint32_t Options = 0x8, Circle = 0x2000;
    uint32_t autoplay_buttons = 0;
    uint8_t autoplay_sticks[4] = {128, 128, 128, 128};
    if (captured) {
        bbcoop_autoplay_pad(&autoplay_buttons, autoplay_sticks); // the rig's steps go on, outside the game
        if (bbcoop_cutscene_skip()) {
            *buttons = Options; // a cutscene under the team's loading screen skips by itself
        }
        if (bbcoop_team_menu_back()) {
            *buttons |= Circle; // the team menu closed as the loading screen came: the game's page too
        }
        return;
    }
    if (bbcoop_autoplay_pad(&autoplay_buttons, autoplay_sticks)) {
        *buttons |= autoplay_buttons;
        for (int i = 0; i < 4; i += 2) {
            if (autoplay_sticks[i] != 128 || autoplay_sticks[i + 1] != 128) {
                sticks[i] = autoplay_sticks[i];
                sticks[i + 1] = autoplay_sticks[i + 1];
            }
        }
    }
    bbcoop_party_death_pad(buttons, sticks, l2, r2);
    bbcoop_free_camera_pad(buttons, sticks, l2, r2);
    const int vote = bbcoop_cutscene_vote_pad((*buttons & Options) != 0);
    if (vote == 1) {
        *buttons &= ~Options;
    } else if (vote == 2) {
        *buttons |= Options;
    }
    if (bbcoop_cutscene_skip()) {
        *buttons |= Options;
    }
    if (bbcoop_team_menu_back()) {
        *buttons |= Circle;
    }
}

extern "C" int bbgpu_coop_camera_mouse(float dx, float dy) {
    return BbYtOverlay::Enabled() && bbcoop_camera_mouse(dx, dy) != 0;
}
