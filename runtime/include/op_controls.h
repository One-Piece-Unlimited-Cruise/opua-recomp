#pragma once

#include "input_mapping.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

// The actions of the One Piece Unlimited games (Cruise 1 and 2, Adventure) and the Wii Remote and Nunchuk input they
// make. The keyboard and mouse layout is the one of the Play app (programs/apps); the gamepad layout is our own.
namespace OpControls {

enum Act : uint8_t {
    MoveUp, MoveDown, MoveLeft, MoveRight, WalkToggle, CameraUp, CameraDown, CameraLeft, CameraRight,
    Jump, Dodge, Attack, Shake, Skill1, Skill2, LockOn, TargetNext, Struggle, Interact, Look, CharSelect,
    Item1, Item2, Item3, ItemPage, Pause,
    MenuConfirm, MenuBack, MenuC, MenuMinus, MenuPlus, Back, DpadUp, DpadDown, DpadLeft, DpadRight, Home,
    kActCount
};

struct Sample {
    uint32_t hold = 0;                // KPAD buttons
    float sx = 0, sy = 0;             // Nunchuk stick
    bool shake = false;               // the Remote swings as long as this holds
    bool shakePulse = false;          // one swing
    bool nunchukShake = false;
    bool toolKey = false;             // the shake input held on the field: with a tool in the hand its drag swings it
    bool padShake = false;            // the same from a gamepad
    bool cast = false, hookEdge = false, quitEdge = false;  // fishing
    double lookX = 0, lookY = 0;      // mouse movement and camera stick this frame, in pixels
    bool stickCamera = false;         // the camera stick is part of it
};

// One 60 Hz frame. ui: a menu or a window is open. script: inputs a test script holds.
Sample Read(bool ui, std::span<const InputMapping::HostInput> script);
bool Held(Act act);                   // as of the last Read
bool Pressed(Act act);

// What a picture of a Wii button stands for, by the names tools/pcart_gen uses ("attack", "interact", "A", "C", "move" ...):
// the inputs of the device in use now, one after the other. A stick that does all four directions is one Whole input.
struct PromptInput {
    InputMapping::HostInput input;
    bool wholeStick = false;          // input is one direction of a stick that does all of them
};
std::vector<PromptInput> Prompt(std::string_view name, std::string_view device);

} // namespace OpControls
