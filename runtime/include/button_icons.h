#pragma once

#include "input_mapping.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The pictures of keys, mouse buttons and gamepad inputs in the game's style: one sheet, drawn by tools/button-icons/gen.cs
// and built into the program (src/button_icons.inc). Used by the F10 Controls page and by the game's own button pictures,
// which are redrawn with the input that is bound now.
namespace ButtonIcons {

struct Icon { uint16_t x, y, w, h; };  // pixels in the sheet, with a margin for the outline and shadow

const Icon* Find(std::string_view name);
// The picture of an input: "Char 0057", "Key Escape", "Mouse Left", "xbox a", "pad leftx-". wholeStick: the stick itself.
std::string Name(std::string_view device, InputMapping::HostInput input, bool wholeStick = false);
// The words for an input: "W", "Left mouse button", "Cross", "Left trigger".
std::string Label(std::string_view device, InputMapping::HostInput input);

// Sizes are given by the height of a key cap; a mouse is taller, a wide key or a pill wider.
float Width(std::string_view name, float capHeight);
float Height(std::string_view name, float capHeight);
// Lays a picture over straight-alpha RGBA with its middle at (cx, cy).
void Draw(uint8_t* rgba, int width, int height, std::string_view name, float cx, float cy, float capHeight);
// Pictures side by side in a box, as large as capHeight, smaller where they do not fit. align: -1 left, 0 middle, 1 right.
void DrawRow(uint8_t* rgba, int width, int height, std::span<const std::string> names, float x, float y, float w, float h, float capHeight, float gap, int align);

std::span<const uint8_t> Sheet(uint32_t& width, uint32_t& height);
float Margin();     // of an icon, in sheet pixels

// Which device the game's pictures show: "" = keyboard and mouse, else an icon style. [game] button_icons: auto (the
// device used last), keyboard, xbox, playstation, switch, steam, gamecube, wii (the game's own pictures).
std::string Setting();
void SetSetting(const std::string& value);
bool GameArt();
std::string PromptDevice();
// Grows whenever a picture could look different.
uint32_t Generation();

} // namespace ButtonIcons
