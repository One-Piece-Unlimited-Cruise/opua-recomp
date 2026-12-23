// controls_page.cpp - the controls part of the F10 settings (see controls_page.h).
#include "controls_page.h"

#include "button_icons.h"
#include "input_mapping.h"

#include <aurora/imgui.h>
#include <imgui.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

namespace ControlsPage {
namespace {

using Clock = std::chrono::steady_clock;
constexpr float kIconHeight = 21.0f;   // key cap height
constexpr float kRowHeight = 29.0f;

struct {
    bool active = false, open = false;
    std::string device;
    size_t action = 0, slot = 0;
    Clock::time_point deadline;
} g_capture;
std::string g_device;                   // what the table shows: "" = keyboard and mouse, else an icon style
bool g_devicePicked = false;
std::unordered_map<std::string, ImVec2> g_items;
std::string g_reveal;

void Mark(const std::string& name)
{
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    g_items[name] = ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    if (name == g_reveal) { ImGui::SetScrollFromPosY(a.y - ImGui::GetWindowPos().y); g_reveal.clear(); }
}

// Draws an icon with its left edge and vertical middle at a place; returns its width.
float DrawIcon(ImVec2 at, const std::string& name, float maxWidth)
{
    static ImTextureID texture{};
    static uint32_t width = 0, height = 0;
    if (width == 0) {
        const auto sheet = ButtonIcons::Sheet(width, height);
        if (!sheet.empty()) texture = aurora_imgui_add_texture(width, height, sheet.data());
    }
    const ButtonIcons::Icon* icon = ButtonIcons::Find(name);
    if (!icon || width == 0) return 0;
    float cap = kIconHeight, wide = ButtonIcons::Width(name, cap);
    const float tall = ButtonIcons::Height(name, cap);
    const float fit = std::min({1.0f, maxWidth / wide, (kRowHeight - 3) / tall});
    wide *= fit;
    const float margin = ButtonIcons::Margin(), scale = wide / (icon->w - 2 * margin);
    const ImVec2 low(at.x - margin * scale, at.y - icon->h * scale / 2), high(low.x + icon->w * scale, low.y + icon->h * scale);
    ImGui::GetWindowDrawList()->AddImage(texture, low, high, ImVec2(float(icon->x) / width, float(icon->y) / height),
                                         ImVec2(float(icon->x + icon->w) / width, float(icon->y + icon->h) / height));
    return wide;
}

// A button with an icon and a text. 1 = clicked, -1 = right-clicked.
int BindingButton(const std::string& id, InputMapping::HostInput input, float width)
{
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::Button(("##" + id).c_str(), ImVec2(width, kRowHeight)), cleared = ImGui::IsItemClicked(ImGuiMouseButton_Right);
    Mark(id);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", input ? "Click to change, right-click to clear." : "Click to set.");
    if (!input) return clicked ? 1 : 0;
    const float icon = DrawIcon(ImVec2(at.x + 4, at.y + kRowHeight / 2), ButtonIcons::Name(g_device, input), 62.0f);
    std::string text = ButtonIcons::Label(g_device, input);
    // The overlay's font has only Latin letters; the icon shows the others.
    if (std::any_of(text.begin(), text.end(), [](unsigned char c) { return c >= 0x80; })) text.clear();
    ImGui::PushClipRect(at, ImVec2(at.x + width - 3, at.y + kRowHeight), true);
    ImGui::GetWindowDrawList()->AddText(ImVec2(at.x + icon + 11, at.y + (kRowHeight - ImGui::GetFontSize()) / 2), ImGui::GetColorU32(ImGuiCol_Text), text.c_str());
    ImGui::PopClipRect();
    return clicked ? 1 : cleared ? -1 : 0;
}

int Choice(const char* id, const std::vector<std::string>& choices, size_t current, float width)
{
    int picked = -1;
    ImGui::SetNextItemWidth(width);
    const bool open = ImGui::BeginCombo((std::string("##") + id).c_str(), current < choices.size() ? choices[current].c_str() : "");
    if (!open) { Mark(id); return picked; }
    for (size_t i = 0; i < choices.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::Selectable(choices[i].c_str(), i == current)) picked = static_cast<int>(i);
        Mark("choice." + std::to_string(i));
        ImGui::PopID();
    }
    ImGui::EndCombo();
    return picked;
}

void DrawTable()
{
    const auto actions = InputMapping::Actions();
    // Groups side by side where the window has the room.
    const bool wide = ImGui::GetMainViewport()->Size.x >= 1180.0f;
    std::vector<std::pair<size_t, size_t>> groups;
    for (size_t a = 0; a < actions.size(); ++a) {
        if (a == 0 || std::string_view(actions[a].group) != actions[a - 1].group) groups.push_back({a, a});
        groups.back().second = a + 1;
    }
    const float button = g_device.empty() ? 138.0f : 172.0f;
    for (size_t n = 0; n < groups.size(); ++n) {
        if (n != 0 && wide) ImGui::SameLine(0.0f, 18.0f);
        ImGui::BeginGroup();
        ImGui::TextDisabled("%s", actions[groups[n].first].group);
        if (ImGui::BeginTable(("##actions" + std::to_string(n)).c_str(), 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoHostExtendX | ImGuiTableFlags_RowBg)) {
            for (size_t a = groups[n].first; a < groups[n].second; ++a) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (kRowHeight - ImGui::GetFontSize()) / 2);
                ImGui::TextUnformatted(actions[a].name);
                for (size_t slot = 0; slot < InputMapping::kSlots; ++slot) {
                    ImGui::TableNextColumn();
                    const auto input = InputMapping::Get(g_device, a)[slot];
                    const int did = BindingButton(std::string("bind.") + actions[a].key + "." + std::to_string(slot), input, button);
                    if (did > 0) g_capture = {true, true, g_device, a, slot, Clock::now() + std::chrono::seconds(10)};
                    if (did < 0) InputMapping::Set(g_device, a, slot, {});
                }
            }
            ImGui::EndTable();
        }
        ImGui::EndGroup();
    }
}

void DrawPrompt()
{
    if (g_capture.open) { ImGui::OpenPopup("New input"); g_capture.open = false; }
    if (!ImGui::BeginPopupModal("New input", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    if (!g_capture.active) {
        ImGui::CloseCurrentPopup();
    } else {
        ImGui::TextUnformatted(InputMapping::Actions()[g_capture.action].name);
        ImGui::TextUnformatted(g_capture.device.empty() ? "Press a key or a mouse button, or turn the mouse wheel."
                                                        : "Press a button or a trigger, or push a stick on the gamepad.");
        const float left = std::chrono::duration<float>(g_capture.deadline - Clock::now()).count();
        ImGui::TextDisabled("F10 cancels. Nothing changes in %d seconds.", std::max(0, static_cast<int>(std::ceil(left))));
        if (left <= 0) g_capture.active = false;
    }
    ImGui::EndPopup();
}

} // namespace

bool Capturing() { return g_capture.active; }

bool HandleEvent(const SDL_Event& event)
{
    if (!g_capture.active) return false;
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_F10) { g_capture.active = false; return true; }
    const InputMapping::HostInput input = InputMapping::FromEvent(event);
    if (!input || input.Pad() == g_capture.device.empty()) return false;
    if (input.Pad()) {
        // Only the kind of pad the table shows.
        const auto which = event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION ? event.gaxis.which : event.gbutton.which;
        const auto pads = InputMapping::Pads();
        if (std::none_of(pads.begin(), pads.end(), [&](const auto& pad) { return pad.id == which && pad.style == g_capture.device; })) return false;
    }
    InputMapping::Set(g_capture.device, g_capture.action, g_capture.slot, input);
    // The click or the wheel was meant for the binding: it must not close or scroll the menu behind the prompt.
    if (input.kind == InputMapping::HostInput::Kind::MouseButton || input.kind == InputMapping::HostInput::Kind::Wheel) ImGui::GetIO().ClearEventsQueue();
    g_capture.active = false;
    return true;
}

void Draw()
{
    const ImVec2 menu = g_items["menu"];
    g_items.clear();
    g_items["menu"] = menu;
    const auto pads = InputMapping::Pads();
    if (!g_devicePicked) g_device = InputMapping::ActiveDevice();

    ImGui::SeparatorText("Button pictures in the game");
    static constexpr const char* kSettings[] = {"auto", "keyboard", "xbox", "playstation", "switch", "steam", "gamecube", "wii"};
    const std::string setting = ButtonIcons::Setting();
    const auto current = std::find(std::begin(kSettings), std::end(kSettings), setting);
    const int icons = Choice("icons", {"Automatic (device used last)", "Keyboard and mouse", "Xbox", "PlayStation", "Nintendo Switch", "Steam Controller", "GameCube", "Wii (original pictures)"},
                             current == std::end(kSettings) ? 0 : static_cast<size_t>(current - std::begin(kSettings)), 320.0f);
    if (icons >= 0) ButtonIcons::SetSetting(kSettings[icons]);

    ImGui::SeparatorText("Controls");
    std::vector<std::string> names{"Keyboard and mouse"}, styles{""};
    for (const auto& pad : pads) {
        if (std::find(styles.begin(), styles.end(), pad.style) != styles.end()) continue;  // pads of one kind share their bindings
        names.push_back(pad.name);
        styles.push_back(pad.style);
    }
    auto shown = std::find(styles.begin(), styles.end(), g_device);
    if (shown == styles.end()) { shown = styles.begin(); g_device.clear(); }
    if (const int picked = Choice("device", names, static_cast<size_t>(shown - styles.begin()), 320.0f); picked >= 0) {
        g_device = styles[static_cast<size_t>(picked)];
        g_devicePicked = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Restore defaults")) InputMapping::RestoreDefaults(g_device);
    Mark("defaults");
    ImGui::TextDisabled("Click an input and press the new one. If another action needs the same input at the same time, the input moves to the new place.");
    if (pads.empty()) ImGui::TextDisabled("No gamepad connected. If yours is missing, set it up below.");
    DrawTable();
    DrawPrompt();
}

void MarkMenu(float x, float y) { g_items["menu"] = ImVec2(x, y); }

void Script(const std::string& token)
{
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    const SDL_WindowID window = windows && count > 0 ? SDL_GetWindowID(windows[0]) : 0;
    SDL_free(windows);
    const std::string name = token.substr(3);
    SDL_Event event{};
    if (name.rfind("KEY_", 0) == 0) {
        event.key.windowID = window;
        event.key.scancode = SDL_GetScancodeFromName(name.c_str() + 4);
        event.key.key = SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false);
        for (const bool down : {true, false}) {
            event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            event.key.down = down;
            SDL_PushEvent(&event);
        }
        return;
    }
    if (name.rfind("show.", 0) == 0) { g_reveal = name.substr(5); return; }
    const auto item = g_items.find(name);
    if (item == g_items.end()) { SDL_Log("controls page: no widget \"%s\"", name.c_str()); return; }
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.windowID = window;
    event.motion.x = item->second.x;
    event.motion.y = item->second.y;
    SDL_PushEvent(&event);
    event = {};
    event.button.windowID = window;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.clicks = 1;
    event.button.x = item->second.x;
    event.button.y = item->second.y;
    for (const bool down : {true, false}) {
        event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        event.button.down = down;
        SDL_PushEvent(&event);
    }
}

} // namespace ControlsPage
