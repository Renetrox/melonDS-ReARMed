#ifndef _INPUT_H
#define _INPUT_H

#include "types.h"

enum TouchMode
{
   Disabled,
   Mouse,
   Touch,
   Joystick,
   MouseJoystick,
};

enum class TouchStick { Right, Left, Both };
enum class TouchClick { R3, L3, Either };

struct InputState
{
   bool touching = false;
   int touch_x = 128, touch_y = 96;
   TouchMode current_touch_mode = TouchMode::Disabled;
   TouchStick touch_stick = TouchStick::Right;
   TouchClick touch_click = TouchClick::R3;

   bool holding_noise_btn = false;
   bool swap_screens_btn = false;
   bool lid_closed = false;
};

extern InputState input_state;

bool cursor_enabled(InputState *state);

extern bool libretro_supports_bitmasks;

void update_input(InputState *state);
void reset_input_state();

#endif
