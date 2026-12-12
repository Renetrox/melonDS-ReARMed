#include <cstdlib>
#include "input.h"
#include "libretro_state.h"
#include "utils.h"

#include "NDS.h"

InputState input_state;
u32 input_mask = 0xFFF;
static bool has_touched = false;

#define ADD_KEY_TO_MASK(key, i, bits) if (bits & (1 << key)) input_mask &= ~(1 << i); else input_mask |= (1 << i);

static bool joystick_enabled(const InputState *state)
{
   return state->current_touch_mode == TouchMode::Joystick ||
          state->current_touch_mode == TouchMode::MouseJoystick;
}

static bool touch_visible()
{
   return screen_layout_data.enable_bottom_screen &&
          screen_layout_data.displayed_layout != ScreenLayout::TopOnly &&
          !(screen_layout_data.displayed_layout == ScreenLayout::HybridTop &&
            screen_layout_data.hybrid_small_screen == SmallScreenLayout::SmallScreenTop);
}

bool cursor_enabled(InputState *state)
{
   return touch_visible() && (state->current_touch_mode == TouchMode::Mouse ||
                             joystick_enabled(state));
}

void reset_input_state()
{
   input_state = InputState{};
   has_touched = false;
   input_mask = 0xFFF;
}

static int axis_delta(int value)
{
   constexpr int deadzone = 4096;
   const int magnitude = std::abs(value);
   if (magnitude <= deadzone) return 0;
   const int speed = 1 + (magnitude - deadzone - 1) * 15 / (32768 - deadzone);
   return value < 0 ? -speed : speed;
}

static int read_axis(const InputState *state, unsigned axis)
{
   int right = 0, left = 0;
   if (state->touch_stick != TouchStick::Left)
      right = input_state_cb(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, axis);
   if (state->touch_stick != TouchStick::Right)
      left = input_state_cb(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, axis);
   return axis_delta(std::abs(left) > std::abs(right) ? left : right);
}

static void move_mouse(InputState *state)
{
   state->touch_x = Clamp(state->touch_x + input_state_cb(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_X), 0, VIDEO_WIDTH - 1);
   state->touch_y = Clamp(state->touch_y + input_state_cb(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_Y), 0, VIDEO_HEIGHT - 1);
   state->touching = !!input_state_cb(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_LEFT);
}

static void move_joystick(InputState *state, u32 buttons)
{
   state->touch_x = Clamp(state->touch_x + read_axis(state, RETRO_DEVICE_ID_ANALOG_X), 0, VIDEO_WIDTH - 1);
   state->touch_y = Clamp(state->touch_y + read_axis(state, RETRO_DEVICE_ID_ANALOG_Y), 0, VIDEO_HEIGHT - 1);
   const bool right_click = state->touch_click != TouchClick::L3 && (buttons & (1u << RETRO_DEVICE_ID_JOYPAD_R3));
   const bool left_click = state->touch_click != TouchClick::R3 && (buttons & (1u << RETRO_DEVICE_ID_JOYPAD_L3));
   state->touching = state->touching || right_click || left_click;
}

void update_input(InputState *state)
{
   u32 joypad_bits;
   int i;

   input_poll_cb();

   if (libretro_supports_bitmasks)
   {
      joypad_bits = input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_MASK);
   }
   else
   {
      joypad_bits = 0;
      for (i = 0; i < (RETRO_DEVICE_ID_JOYPAD_R3 + 1); i++)
         joypad_bits |= input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, i) ? (1 << i) : 0;
   }
   
   ADD_KEY_TO_MASK(RETRO_DEVICE_ID_JOYPAD_A,      0,  joypad_bits);
   ADD_KEY_TO_MASK(RETRO_DEVICE_ID_JOYPAD_B,      1,  joypad_bits);
   ADD_KEY_TO_MASK(RETRO_DEVICE_ID_JOYPAD_SELECT, 2,  joypad_bits);
   ADD_KEY_TO_MASK(RETRO_DEVICE_ID_JOYPAD_START,  3,  joypad_bits);
   ADD_KEY_TO_MASK(RETRO_DEVICE_ID_JOYPAD_RIGHT,  4,  joypad_bits);
   ADD_KEY_TO_MASK(RETRO_DEVICE_ID_JOYPAD_LEFT,   5,  joypad_bits);
   ADD_KEY_TO_MASK(RETRO_DEVICE_ID_JOYPAD_UP,     6,  joypad_bits);
   ADD_KEY_TO_MASK(RETRO_DEVICE_ID_JOYPAD_DOWN,   7,  joypad_bits);
   ADD_KEY_TO_MASK(RETRO_DEVICE_ID_JOYPAD_R,      8,  joypad_bits);
   ADD_KEY_TO_MASK(RETRO_DEVICE_ID_JOYPAD_L,      9,  joypad_bits);
   ADD_KEY_TO_MASK(RETRO_DEVICE_ID_JOYPAD_X,      10, joypad_bits);
   ADD_KEY_TO_MASK(RETRO_DEVICE_ID_JOYPAD_Y,      11, joypad_bits);

   NDS::SetKeyMask(input_mask);

   const bool l3_is_touch = joystick_enabled(state) && state->touch_click != TouchClick::R3;
   bool lid_closed_btn = !l3_is_touch && (joypad_bits & (1u << RETRO_DEVICE_ID_JOYPAD_L3));
   if(lid_closed_btn != state->lid_closed)
   {
      NDS::SetLidClosed(lid_closed_btn);
      state->lid_closed = lid_closed_btn;
   }

   state->holding_noise_btn = !!input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2);
   state->swap_screens_btn = !!input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2);

   state->touching = false;
   if(touch_visible())
   {
      switch(state->current_touch_mode)
      {
         case TouchMode::Disabled:
            state->touching = false;
            break;
         case TouchMode::Mouse:
            move_mouse(state);
            break;
         case TouchMode::MouseJoystick:
            move_mouse(state);
            move_joystick(state, joypad_bits);
            break;
         case TouchMode::Touch:
            if(input_state_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED))
            {
               int16_t pointer_x = input_state_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X);
               int16_t pointer_y = input_state_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y);

               unsigned int touch_scale = screen_layout_data.displayed_layout == ScreenLayout::HybridBottom ? screen_layout_data.hybrid_ratio : 1;

               unsigned int x = ((int)pointer_x + 0x8000) * screen_layout_data.buffer_width / 0x10000 / touch_scale;
               unsigned int y = ((int)pointer_y + 0x8000) * screen_layout_data.buffer_height / 0x10000 / touch_scale;

               if ((x >= screen_layout_data.touch_offset_x) && (x < screen_layout_data.touch_offset_x + screen_layout_data.screen_width) &&
                     (y >= screen_layout_data.touch_offset_y) && (y < screen_layout_data.touch_offset_y + screen_layout_data.screen_height))
               {
                  state->touching = true;

                  state->touch_x = Clamp((x - screen_layout_data.touch_offset_x) * VIDEO_WIDTH / screen_layout_data.screen_width, 0, VIDEO_WIDTH - 1);
                  state->touch_y = Clamp((y - screen_layout_data.touch_offset_y) * VIDEO_HEIGHT / screen_layout_data.screen_height, 0, VIDEO_HEIGHT - 1);
               }
            }
            else if(state->touching)
            {
               state->touching = false;
            }

            break;
         case TouchMode::Joystick:
            move_joystick(state, joypad_bits);
            break;
      }
   }
   else
   {
      state->touching = false;
   }

   if(state->touching)
   {
      NDS::TouchScreen(state->touch_x, state->touch_y);
      has_touched = true;
   }
   else if(has_touched)
   {
      NDS::ReleaseScreen();
      has_touched = false;
   }
}
