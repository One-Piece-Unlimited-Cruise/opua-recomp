#pragma once

#include <SDL3/SDL_events.h>

#include <string>

// The controls part of the F10 settings: the bindings of the keyboard, the mouse and every connected gamepad
// (input_mapping.h), and whose button pictures the game shows (button_icons.h).
namespace ControlsPage {

void Draw();                                  // inside the open menu
bool Capturing();                             // waiting for the input an action gets
bool HandleEvent(const SDL_Event& event);     // true when the event belonged to that
void MarkMenu(float x, float y);              // where the entry in the top bar is, for tests
// Test scripts: "UI_KEY_<scancode name>" sends a key to the window, "UI_<widget>" clicks a widget of this page ("UI_menu",
// "UI_device", "UI_choice.1", "UI_bind.jump.0", "UI_defaults", "UI_icons"); "UI_show.<widget>" scrolls to it first.
void Script(const std::string& token);

} // namespace ControlsPage
