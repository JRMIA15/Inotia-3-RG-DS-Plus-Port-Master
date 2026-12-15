#pragma once

#include "dual_screen.hpp"
#include <SDL.h>

namespace inotia3 {

struct InputState {
    int moveX = 0; // -1, 0, +1
    int moveY = 0; // -1, 0, +1
    float analogX = 0.0f; // Normalized [-1.0, 1.0] for Tactical Radial Wheel
    float analogY = 0.0f;

    bool btnA = false;
    bool btnB = false;
    bool btnX = false;
    bool btnY = false;
    bool btnL1 = false;
    bool btnR1 = false;
    bool btnL2 = false;
    bool btnR2 = false;
    bool btnStart = false;
    bool btnSelect = false;

    // Edge-triggered presses for current frame
    bool btnAPressed = false;
    bool btnBPressed = false;
    bool btnXPressed = false;
    bool btnYPressed = false;
    bool btnL1JustPressed = false;
    bool btnL1JustReleased = false;
    bool btnR1Pressed = false;
    bool btnL2Pressed = false;
    bool btnR2Pressed = false;
    bool btnStartPressed = false;
    bool btnSelectPressed = false;

    bool prevMapPressed = false;
    bool nextMapPressed = false;
    bool quitRequested = false;

    // Lower screen touch / stylus state (1024x768 logical space)
    bool touchDown = false;
    bool touchJustPressed = false;
    bool touchJustReleased = false;
    int touchX = 0;
    int touchY = 0;
};

class InputRgds {
public:
    void init(bool useEvdevTouch = false);
    void shutdown();
    void poll(const DualScreen& screen, InputState& state);

private:
    SDL_GameController* controller_ = nullptr;
    SDL_Joystick* rawJoy_ = nullptr;
    bool hasActiveFinger_ = false;
    SDL_FingerID activeFingerId_ = 0;
    bool prevA_ = false;
    bool prevB_ = false;
    bool prevX_ = false;
    bool prevY_ = false;
    bool prevL1_ = false;
    bool prevR1_ = false;
    bool prevL2_ = false;
    bool prevR2_ = false;
    bool prevStart_ = false;
    bool prevSelect_ = false;

#ifdef __linux__
    int evdevFd_ = -1;
    int evMinX_ = 0;
    int evMaxX_ = 1023;
    int evMinY_ = 0;
    int evMaxY_ = 767;
    int evRawX_ = 0;
    int evRawY_ = 0;
    int evSlot_ = 0;
    bool evHasPos_ = false;
    bool evTouchDown_ = false;
    bool evPrevTouchDown_ = false;
    bool evUsesMt_ = false;

    void openEvdevTouchscreen();
    void pollEvdevTouch(InputState& state);
#endif
};

} // namespace inotia3
