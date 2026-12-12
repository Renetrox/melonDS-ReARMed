// Exercise the real libretro input.cpp with fake RetroPad and DS callbacks.
#include <cassert>
#include <algorithm>
#include "input.h"
#include "libretro_state.h"
#include "utils.h"

ScreenLayout current_screen_layout = ScreenLayout::TopBottom;
ScreenLayoutData screen_layout_data{};
bool libretro_supports_bitmasks = false;
static int16_t axes[2][2]{};
static uint16_t buttons = 0;
static bool pen = false, lid = false;
static u16 pen_x = 0, pen_y = 0;
static int mouse_x = 0;
static bool mouse_down = false;
static unsigned releases = 0;

static void poll() {}
static int16_t read(unsigned port, unsigned device, unsigned index, unsigned id)
{
    assert(port == 0);
    if (device == RETRO_DEVICE_ANALOG && index < 2 && id < 2) return axes[index][id];
    if (device == RETRO_DEVICE_JOYPAD)
    {
        if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return static_cast<int16_t>(buttons);
        if (id < 16) return !!(buttons & (1u << id));
    }
    if (device == RETRO_DEVICE_MOUSE)
    {
        if (id == RETRO_DEVICE_ID_MOUSE_X) return mouse_x;
        if (id == RETRO_DEVICE_ID_MOUSE_LEFT) return mouse_down;
    }
    return 0;
}
retro_input_poll_t input_poll_cb = poll;
retro_input_state_t input_state_cb = read;
int32_t Clamp(int32_t value, int32_t min, int32_t max)
{
    return std::max(min, std::min(max, value));
}
namespace NDS
{
    void SetKeyMask(u32) {}
    void SetLidClosed(bool closed) { lid = closed; }
    void TouchScreen(u16 x, u16 y) { pen = true; pen_x = x; pen_y = y; }
    void ReleaseScreen() { pen = false; ++releases; }
}
static void tick() { update_input(&input_state); }

static void check(bool bitmask)
{
    reset_input_state();
    libretro_supports_bitmasks = bitmask;
    screen_layout_data.enable_bottom_screen = true;
    screen_layout_data.displayed_layout = ScreenLayout::TopBottom;
    input_state.current_touch_mode = TouchMode::Joystick;
    buttons = 0;
    axes[0][0] = axes[0][1] = axes[1][0] = axes[1][1] = 0;
    pen = lid = false;
    assert(cursor_enabled(&input_state));
    assert(input_state.touch_x == 128 && input_state.touch_y == 96);

    axes[RETRO_DEVICE_INDEX_ANALOG_RIGHT][0] = 32767;
    axes[RETRO_DEVICE_INDEX_ANALOG_RIGHT][1] = 2000;
    tick();
    assert(input_state.touch_x > 128 && input_state.touch_y == 96 && !pen);
    buttons = 1u << RETRO_DEVICE_ID_JOYPAD_R3;
    tick();
    assert(pen && pen_x == input_state.touch_x && pen_y == 96);
    for (int i = 0; i < 40; ++i) tick();
    assert(pen_x == 255);
    buttons = 0;
    unsigned before = releases;
    tick();
    assert(!pen && releases == before + 1);
    tick();
    assert(releases == before + 1);

    input_state.touch_stick = TouchStick::Left;
    input_state.touch_click = TouchClick::L3;
    axes[RETRO_DEVICE_INDEX_ANALOG_LEFT][0] = -32768;
    buttons = 1u << RETRO_DEVICE_ID_JOYPAD_L3;
    tick();
    assert(pen && !lid && pen_x < 255);
    screen_layout_data.enable_bottom_screen = false;
    screen_layout_data.displayed_layout = ScreenLayout::TopOnly;
    tick();
    assert(!pen && !cursor_enabled(&input_state));
    // The configured layout may remain TopOnly after switching the visible screen.
    current_screen_layout = ScreenLayout::TopOnly;
    screen_layout_data.enable_bottom_screen = true;
    screen_layout_data.displayed_layout = ScreenLayout::BottomOnly;
    tick();
    assert(pen && cursor_enabled(&input_state));

    input_state.touch_stick = TouchStick::Both;
    input_state.touch_click = TouchClick::Either;
    input_state.current_touch_mode = TouchMode::MouseJoystick;
    buttons = 0;
    axes[0][0] = axes[1][0] = 0;
    mouse_x = 5; mouse_down = true;
    int x = input_state.touch_x;
    tick();
    assert(pen && pen_x == x + 5);
    mouse_x = 0; mouse_down = false;
    tick();
    assert(!pen);
    input_state.current_touch_mode = TouchMode::Disabled;
    buttons = 1u << RETRO_DEVICE_ID_JOYPAD_L3;
    tick();
    assert(lid && !pen);
    buttons = 0;
    tick();
    assert(!lid);
}
int main() { check(false); check(true); }
