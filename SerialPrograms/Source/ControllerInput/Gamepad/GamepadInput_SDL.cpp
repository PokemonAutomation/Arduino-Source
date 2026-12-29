/*  SDL Gamepad Input
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifdef PA_SDL

#include <algorithm>
#include <cmath>
#include <utility>
#include "GamepadInput_SDL.h"

namespace PokemonAutomation{

// Rescale outside a radial deadzone so centered sticks are exactly neutral,
// while retaining the entire analog range. SDL's positive Y points down.
std::tuple<double, double> gamepad_stick(int x, int y){
    constexpr double joystick_max_negative = -SDL_JOYSTICK_AXIS_MIN;
    constexpr double joystick_max_positive = SDL_JOYSTICK_AXIS_MAX;
    constexpr double deadzone = 0.15;

    //  First normalize to [-1, 1]
    double normalized_x = x / (x < 0 ? joystick_max_negative : joystick_max_positive);
    double normalized_y = y / (y < 0 ? joystick_max_negative : joystick_max_positive);

    //  Then apply a radial deadzone
    double magnitude = std::hypot(normalized_x, normalized_y);
    if (magnitude <= deadzone){
        return {0, 0};
    }

    //  Rescale to the full range outside the deadzone
    double output_magnitude = (std::min(magnitude, 1.0) - deadzone) / (1.0 - deadzone);
    double scale = output_magnitude / magnitude;
    return {normalized_x * scale, -normalized_y * scale};
}

bool gamepad_trigger(int value){
    constexpr double trigger_max = SDL_JOYSTICK_AXIS_MAX;
    constexpr double deadzone = 0.20;

    return value > (trigger_max * deadzone);
}

GamepadInputState read_gamepad(SDL_Gamepad* pad){
    GamepadInputState state;
    static constexpr std::pair<SDL_GamepadButton, GamepadButton> mapping[] = {
        {SDL_GAMEPAD_BUTTON_SOUTH,          GamepadButton::SOUTH},
        {SDL_GAMEPAD_BUTTON_EAST,           GamepadButton::EAST},
        {SDL_GAMEPAD_BUTTON_WEST,           GamepadButton::WEST},
        {SDL_GAMEPAD_BUTTON_NORTH,          GamepadButton::NORTH},
        {SDL_GAMEPAD_BUTTON_BACK,           GamepadButton::BACK},
        {SDL_GAMEPAD_BUTTON_GUIDE,          GamepadButton::GUIDE},
        {SDL_GAMEPAD_BUTTON_START,          GamepadButton::START},
        {SDL_GAMEPAD_BUTTON_LEFT_STICK,     GamepadButton::LEFT_STICK},
        {SDL_GAMEPAD_BUTTON_RIGHT_STICK,    GamepadButton::RIGHT_STICK},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,  GamepadButton::LEFT_SHOULDER},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, GamepadButton::RIGHT_SHOULDER},
        {SDL_GAMEPAD_BUTTON_DPAD_UP,        GamepadButton::DPAD_UP},
        {SDL_GAMEPAD_BUTTON_DPAD_DOWN,      GamepadButton::DPAD_DOWN},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT,      GamepadButton::DPAD_LEFT},
        {SDL_GAMEPAD_BUTTON_DPAD_RIGHT,     GamepadButton::DPAD_RIGHT},
        {SDL_GAMEPAD_BUTTON_MISC1,          GamepadButton::MISC1},
        {SDL_GAMEPAD_BUTTON_LEFT_PADDLE1,   GamepadButton::LEFT_PADDLE1},
        {SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1,  GamepadButton::RIGHT_PADDLE1},
        {SDL_GAMEPAD_BUTTON_LEFT_PADDLE2,   GamepadButton::LEFT_PADDLE2},
        {SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2,  GamepadButton::RIGHT_PADDLE2},
        {SDL_GAMEPAD_BUTTON_TOUCHPAD,       GamepadButton::TOUCHPAD},
    };
    for (const auto& [sdl_button, button] : mapping){
        if (SDL_GetGamepadButton(pad, sdl_button)){
            state.press(button);
        }
    }
    if (gamepad_trigger(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER))){
        state.press(GamepadButton::LEFT_TRIGGER);
    }
    if (gamepad_trigger(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER))){
        state.press(GamepadButton::RIGHT_TRIGGER);
    }

    std::tie(state.left_stick.x, state.left_stick.y) = gamepad_stick(
        SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX),
        SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY)
    );
    std::tie(state.right_stick.x, state.right_stick.y) = gamepad_stick(
        SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX),
        SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY)
    );
    return state;
}


}
#endif
