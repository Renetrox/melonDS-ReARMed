#ifndef LIBRETRO_CORE_OPTIONS_H__
#define LIBRETRO_CORE_OPTIONS_H__

#include <stdlib.h>
#include <string.h>

#include <libretro.h>
#include "jit_defaults.h"
#include <retro_inline.h>

#ifndef HAVE_NO_LANGEXTRA
#include "libretro_core_options_intl.h"
#endif

/*
 ********************************
 * VERSION: 2.0
 ********************************
 *
 * - 2.0: Add support for core options v2 interface
 * - 1.3: Move translations to libretro_core_options_intl.h
 *        - libretro_core_options_intl.h includes BOM and utf-8
 *          fix for MSVC 2010-2013
 *        - Added HAVE_NO_LANGEXTRA flag to disable translations
 *          on platforms/compilers without BOM support
 * - 1.2: Use core options v1 interface when
 *        RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION is >= 1
 *        (previously required RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION == 1)
 * - 1.1: Support generation of core options v0 retro_core_option_value
 *        arrays containing options with a single value
 * - 1.0: First commit
*/

#ifdef __cplusplus
extern "C" {
#endif

/*
 ********************************
 * Core Option Definitions
 ********************************
*/

/* RETRO_LANGUAGE_ENGLISH */

/* Default language:
 * - All other languages must include the same keys and values
 * - Will be used as a fallback in the event that frontend language
 *   is not available
 * - Will be used as a fallback for any missing entries in
 *   frontend language definition */

struct retro_core_option_v2_category option_cats_us[] = {
   {
      "system",
      "System",
      "Change system settings."
   },
   {
      "video",
      "Video",
      "Change video settings."
   },
   {
      "audio",
      "Audio",
      "Change audio settings."
   },
   {
      "screen",
      "Screen",
      "Change screen settings."
   },
#ifdef JIT_ENABLED
   {
      "cpu",
      "CPU Emulation",
      "Change CPU emulation settings."
   },
#endif
   { NULL, NULL, NULL },
};

struct retro_core_option_v2_definition option_defs_us[] = {
   {
      "melonds_rearmed_console_mode",
      "Console Mode",
      NULL,
      "Choose the emulated Nintendo DS or DSi hardware. DSi mode requires suitable BIOS and firmware files. Restart content after changing console type.",
      NULL,
      "system",
      {
         { "DS",  NULL },
         { "DSi", NULL },
         { NULL, NULL },
      },
      "DS"
   },
   {
      "melonds_rearmed_boot_directly",
      "Boot Game Directly",
      NULL,
      "Boot straight into the game. Disable to start through the console firmware menu (requires suitable BIOS and firmware). Restart content after changing.",
      NULL,
      "system",
      {
         { "disabled", NULL },
         { "enabled",  NULL },
         { NULL, NULL },
      },
      "enabled"
   },
   {
      "melonds_rearmed_use_fw_settings",
      "Use Firmware Settings",
      NULL,
      "Use the language and username stored in the DS firmware instead of the core or frontend settings.",
      NULL,
      "system",
      {
         { "disabled", NULL },
         { "enabled",  NULL },
         { NULL, NULL },
      },
      "disabled"
   },
   {
      "melonds_rearmed_language",
      "Language",
      NULL,
      "Language reported to the game when Use Firmware Settings is disabled. A game may still use its own language selection.",
      NULL,
      "system",
      {
         { "Japanese", NULL },
         { "English",  NULL },
         { "French",   NULL },
         { "German",   NULL },
         { "Italian",  NULL },
         { "Spanish",  NULL },
         { NULL, NULL },
      },
      "English"
   },
   {
      "melonds_rearmed_randomize_mac_address",
      "Randomize MAC Address",
      NULL,
      "Generate a random emulated wireless MAC address instead of using the configured address. Applies when initializing the console.",
      NULL,
      "system",
      {
         { "disabled", NULL },
         { "enabled",  NULL },
         { NULL, NULL },
      },
      "disabled"
   },
   {
      "melonds_rearmed_dsi_sdcard",
      "Enable DSi SD Card",
      NULL,
      "Enable the emulated DSi SD card in DSi mode. Has no effect in DS mode.",
      NULL,
      "system",
      {
         { "disabled", NULL },
         { "enabled",  NULL },
         { NULL, NULL },
      },
      "disabled"
   },
   {
      "melonds_rearmed_frameskip", "Frameskip", NULL,
      "Software renderer only. Fixed omits drawing on a repeating schedule; Adaptive omits drawing only when emulation is over budget. CPU, timing and audio continue running. Enable Experimental 3D Frameskip to also omit unneeded 3D raster work.",
      NULL, "video",
      { { "disabled", "Disabled" }, { "fixed", "Fixed" }, { "adaptive", "Adaptive" }, { NULL, NULL } },
      "disabled"
   },
   {
      "melonds_rearmed_frameskip_limit", "Frameskip Limit", NULL,
      "In fixed mode, omit N frames per drawn frame. If a repeating multi-frame display pattern is detected, omit N whole periods per drawn period to refresh all display phases. Adaptive limits consecutive omissions to N individual frames. Larger values may look less smooth.",
      NULL, "video",
      { { "1", NULL }, { "2", NULL }, { "3", NULL }, { "4", NULL }, { "5", NULL }, { NULL, NULL } },
      "1"
   },
   {
      "melonds_rearmed_frameskip_safe", "Safe Frameskip", NULL,
      "Compatibility guard for general frameskip when both experimental 3D skip modes are off: refuse skips when capture or display FIFO/DMA is active at frame start. This may reduce or prevent performance gains. When experimental 3D skipping is active, scanline-level capture protections apply instead.",
      NULL, "video",
      { { "enabled", "Enabled" }, { "disabled", "Disabled" }, { NULL, NULL } },
      "enabled"
   },
   {
      "melonds_rearmed_experimental_3d_frameskip", "Experimental 3D Frameskip", NULL,
      "With general frameskip enabled, defer or omit software 3D rasterization on skipped frames when no current 3D pixels are needed; render on demand for display capture. Does not intentionally discard capture writes. May save little in capture-heavy scenes.",
      NULL, "video",
      { { "disabled", "Disabled" }, { "enabled", "Enabled" }, { NULL, NULL } },
      "disabled"
   },
   {
      "melonds_rearmed_3d_frameskip_mode", "Independent 3D Frameskip (Experimental)", NULL,
      "Software renderer only. Reuse the last completed 3D image while still drawing current 2D graphics; can run without general frameskip. Fixed requests reuse on a schedule, Adaptive when over budget. Required 3D capture reads override reuse. Reuse is paused when alternating display phases are detected.",
      NULL, "video",
      { { "disabled", "Disabled" }, { "fixed", "Fixed" }, { "adaptive", "Adaptive" }, { NULL, NULL } },
      "disabled"
   },
   {
      "melonds_rearmed_3d_frameskip_limit", "Independent 3D Frameskip Limit", NULL,
      "Maximum consecutive requests to reuse the previous 3D raster when Independent 3D Frameskip is enabled. Larger values can make 3D motion less smooth; required capture reads may still trigger rasterization.",
      NULL, "video",
      { { "1", NULL }, { "2", NULL }, { "3", NULL }, { "4", NULL }, { "5", NULL }, { NULL, NULL } },
      "1"
   },
   {
      "melonds_rearmed_experimental_simd_rasterizer", "Experimental SIMD Rasterizer", NULL,
      "Use NEON on supported ARM64 builds or SSE2 on supported x86 builds for selected software 3D raster operations. May improve performance; disable for compatibility or comparison. Separate from Experimental ARM64 NEON.",
      NULL, "video",
      { { "disabled", "Disabled" }, { "enabled", "Enabled" }, { NULL, NULL } },
      "disabled"
   },
   {
      "melonds_rearmed_raster_workers", "3D Raster Workers (Experimental)", NULL,
      "Split software 3D rasterization into horizontal bands across 1, 2 or 4 workers. 1 uses the original single-raster path. Scenes requiring the serial path (such as shadows) fall back automatically. More workers can cost synchronization time; compare 1 and 2 on slower CPUs.",
      NULL, "video",
      { { "1", "1 (Original)" }, { "2", NULL }, { "4", NULL }, { NULL, NULL } },
      "1"
   },
   {
      "melonds_rearmed_decoded_texture_cache", "Decoded Texture Cache (Experimental)", NULL,
      "Cache decoded color and alpha for frequently reused 3D textures (up to 8 MiB). Software renderer only. Helps repeated textures but decoding and cache misses may cost time. Disable for comparison or if performance regresses.",
      NULL, "video",
      { { "disabled", "Disabled" }, { "enabled", "Enabled" }, { NULL, NULL } },
      "disabled"
   },
   {
      "melonds_rearmed_frameskip_diagnostics", "Frameskip Diagnostics", NULL,
      "Log skip requests, effective skips, display period, capture reads, raster waits and CPU/render timings once per second. Interpreter CPU times exclude JIT execution. For testing only; logging may affect performance.",
      NULL, "video",
      { { "disabled", "Disabled" }, { "enabled", "Enabled" }, { NULL, NULL } },
      "disabled"
   },
#if defined(__aarch64__) && defined(__ARM_NEON)
   {
      "melonds_rearmed_experimental_neon", "Experimental ARM64 NEON", NULL,
      "Use ARM64 NEON for selected software 2D blending, master brightness and framebuffer conversion operations. Separate from Experimental SIMD Rasterizer (3D). Disable for compatibility or comparison.",
      NULL, "video",
      { { "disabled", "Disabled" }, { "enabled", "Enabled" }, { NULL, NULL } },
      "disabled"
   },
#endif
#ifdef HAVE_THREADS
   {
      "melonds_rearmed_threaded_renderer",
      "Threaded Software Renderer",
      NULL,
      "Run the software 3D rasterizer on a separate thread so emulation and drawing can overlap. Separate from 3D Raster Workers. May improve performance on multicore CPUs; disable when troubleshooting synchronization or stability.",
      NULL,
      "video",
      {
         { "disabled", NULL },
         { "enabled",  NULL },
         { NULL, NULL },
      },
      "disabled"
   },
#endif
#ifdef HAVE_OPENGL
   {
      "melonds_rearmed_opengl_renderer",
      "OpenGL Renderer (Restart)",
      NULL,
      "Use the hardware OpenGL renderer instead of the software rasterizer. Requires a supported graphics context and a restart. Software-only frameskip and raster optimizations do not apply.",
      NULL,
      "video",
      {
         { "disabled", NULL },
         { "enabled",  NULL },
         { NULL, NULL },
      },
      "disabled"
   },
   {
      "melonds_rearmed_opengl_resolution",
      "OpenGL Internal Resolution",
      NULL,
      "Scale the internal OpenGL 3D rendering resolution above the native 256x192 per screen. Higher values increase GPU work and memory use; this is not a software-renderer option.",
      NULL,
      "video",
      {
         { "1x native (256x192)",   NULL },
         { "2x native (512x384)",   NULL },
         { "3x native (768x576)",   NULL },
         { "4x native (1024x768)",  NULL },
         { "5x native (1280x960)",  NULL },
         { "6x native (1536x1152)", NULL },
         { "7x native (1792x1344)", NULL },
         { "8x native (2048x1536)", NULL },
         { NULL, NULL },
      },
      "1x native (256x192)"
   },
   {
      "melonds_rearmed_opengl_better_polygons",
      "OpenGL Improved Polygon Splitting",
      NULL,
      "Use improved polygon splitting in the OpenGL renderer for more accurate rendering of some polygons; may increase graphics work.",
      NULL,
      "video",
      {
         { "disabled", NULL },
         { "enabled",  NULL },
         { NULL, NULL },
      },
      "disabled"
   },
   {
      "melonds_rearmed_opengl_filtering",
      "OpenGL Filtering",
      NULL,
      "Choose nearest (sharp pixels) or linear (smoothed) filtering for OpenGL output.",
      NULL,
      "video",
      {
         { "nearest", NULL },
         { "linear",  NULL },
         { NULL, NULL },
      },
      "nearest"
   },
#endif
   {
      "melonds_rearmed_mic_input",
      "Microphone Input",
      NULL,
      "Choose the synthetic microphone input: blowing noise or white noise.",
      NULL,
      "audio",
      {
         { "Blow Noise",  NULL },
         { "White Noise", NULL },
         { NULL, NULL },
      },
      "Blow Noise"
   },
   {
      "melonds_rearmed_audio_bitrate",
      "Audio Bitrate",
      NULL,
      "Choose the emulated audio output bit depth automatically or force 10-bit or 16-bit processing. This changes audio quantization, not video performance.",
      NULL,
      "audio",
      {
         { "Automatic", NULL },
         { "10-bit",    NULL },
         { "16-bit",    NULL },
         { NULL, NULL },
      },
      "Automatic"
   },
   {
      "melonds_rearmed_audio_interpolation",
      "Audio Interpolation",
      NULL,
      "Choose how audio samples are interpolated. Linear, Cosine and Cubic can smooth the sound at additional processing cost; None avoids interpolation.",
      NULL,
      "audio",
      {
         { "None",   NULL },
         { "Linear", NULL },
         { "Cosine", NULL },
         { "Cubic",  NULL },
         { NULL, NULL },
      },
      "None"
   },
   {
      "melonds_rearmed_touch_mode",
      "Touch Mode",
      NULL,
      "Choose mouse, touchscreen, joystick, combined mouse and joystick, or disabled stylus input. With joystick input, move the stylus with the configured stick and press the configured Touch Button.",
      NULL,
      "screen",
      {
         { "Mouse",    NULL },
         { "Touch",    NULL },
         { "Joystick", NULL },
         { "Mouse + Joystick", NULL },
         { "disabled", NULL },
         { NULL, NULL },
      },
      "Mouse + Joystick"
   },
   {
      "melonds_rearmed_touch_stick",
      "Touch Analog Stick",
      NULL,
      "Choose the analog stick used for joystick stylus movement. If the left stick also controls DS directions through RetroArch Analog to Digital, disable that mapping to avoid conflicts.",
      NULL,
      "screen",
      {
         { "Right", NULL },
         { "Left", NULL },
         { "Both", NULL },
         { NULL, NULL },
      },
      "Right"
   },
   {
      "melonds_rearmed_touch_click",
      "Touch Button",
      NULL,
      "Choose which stick click presses the stylus in joystick touch mode. L3 or Either replaces the close-lid action on L3.",
      NULL,
      "screen",
      {
         { "R3", NULL },
         { "L3", NULL },
         { "Either", NULL },
         { NULL, NULL },
      },
      "R3"
   },
   {
      "melonds_rearmed_swapscreen_mode",
      "Swap Screen Mode",
      NULL,
      "Toggle swaps screens until the next press. Hold swaps screens only while the swap button is held.",
      NULL,
      "screen",
      {
         { "Toggle", NULL },
         { "Hold",   NULL },
         { NULL, NULL },
      },
      "Toggle"
   },
   {
      "melonds_rearmed_screen_layout",
      "Screen Layout",
      NULL,
      "Choose the order and arrangement of the two DS screens, a single screen, or a hybrid layout with one enlarged screen.",
      NULL,
      "screen",
      {
         { "Top/Bottom",    NULL },
         { "Bottom/Top",    NULL },
         { "Left/Right",    NULL },
         { "Right/Left",    NULL },
         { "Top Only",      NULL },
         { "Bottom Only",   NULL },
         { "Hybrid Top",    NULL },
         { "Hybrid Bottom", NULL },
         { NULL, NULL },
      },
      "Top/Bottom"
   },
   {
      "melonds_rearmed_screen_gap",
      "Screen Gap",
      NULL,
      "Set the spacing between screens in layouts that show both. Does not change the DS graphics resolution.",
      NULL,
      "screen",
      {
         { "0",   NULL },
         { "1",   NULL },
         { "2",   NULL },
         { "3",   NULL },
         { "4",   NULL },
         { "5",   NULL },
         { "6",   NULL },
         { "7",   NULL },
         { "8",   NULL },
         { "9",   NULL },
         { "10",  NULL },
         { "11",  NULL },
         { "12",  NULL },
         { "13",  NULL },
         { "14",  NULL },
         { "15",  NULL },
         { "16",  NULL },
         { "17",  NULL },
         { "18",  NULL },
         { "19",  NULL },
         { "20",  NULL },
         { "21",  NULL },
         { "22",  NULL },
         { "23",  NULL },
         { "24",  NULL },
         { "25",  NULL },
         { "26",  NULL },
         { "27",  NULL },
         { "28",  NULL },
         { "29",  NULL },
         { "30",  NULL },
         { "31",  NULL },
         { "32",  NULL },
         { "33",  NULL },
         { "34",  NULL },
         { "35",  NULL },
         { "36",  NULL },
         { "37",  NULL },
         { "38",  NULL },
         { "39",  NULL },
         { "40",  NULL },
         { "41",  NULL },
         { "42",  NULL },
         { "43",  NULL },
         { "44",  NULL },
         { "45",  NULL },
         { "46",  NULL },
         { "47",  NULL },
         { "48",  NULL },
         { "49",  NULL },
         { "50",  NULL },
         { "51",  NULL },
         { "52",  NULL },
         { "53",  NULL },
         { "54",  NULL },
         { "55",  NULL },
         { "56",  NULL },
         { "57",  NULL },
         { "58",  NULL },
         { "59",  NULL },
         { "60",  NULL },
         { "61",  NULL },
         { "62",  NULL },
         { "63",  NULL },
         { "64",  NULL },
         { "65",  NULL },
         { "66",  NULL },
         { "67",  NULL },
         { "68",  NULL },
         { "69",  NULL },
         { "70",  NULL },
         { "71",  NULL },
         { "72",  NULL },
         { "73",  NULL },
         { "74",  NULL },
         { "75",  NULL },
         { "76",  NULL },
         { "77",  NULL },
         { "78",  NULL },
         { "79",  NULL },
         { "80",  NULL },
         { "81",  NULL },
         { "82",  NULL },
         { "83",  NULL },
         { "84",  NULL },
         { "85",  NULL },
         { "86",  NULL },
         { "87",  NULL },
         { "88",  NULL },
         { "89",  NULL },
         { "90",  NULL },
         { "91",  NULL },
         { "92",  NULL },
         { "93",  NULL },
         { "94",  NULL },
         { "95",  NULL },
         { "96",  NULL },
         { "97",  NULL },
         { "98",  NULL },
         { "99",  NULL },
         { "100", NULL },
         { "101", NULL },
         { "102", NULL },
         { "103", NULL },
         { "104", NULL },
         { "105", NULL },
         { "106", NULL },
         { "107", NULL },
         { "108", NULL },
         { "109", NULL },
         { "110", NULL },
         { "111", NULL },
         { "112", NULL },
         { "113", NULL },
         { "114", NULL },
         { "115", NULL },
         { "116", NULL },
         { "117", NULL },
         { "118", NULL },
         { "119", NULL },
         { "120", NULL },
         { "121", NULL },
         { "122", NULL },
         { "123", NULL },
         { "124", NULL },
         { "125", NULL },
         { "126", NULL },
         { NULL, NULL },
      },
      "0"
   },
   {
      "melonds_rearmed_hybrid_small_screen",
      "Hybrid Small Screen Mode",
      NULL,
      "Choose which screen occupies the small area of a hybrid layout, or Duplicate to show both screens there. Has no effect in non-hybrid layouts.",
      NULL,
      "screen",
      {
         { "Bottom",    NULL },
         { "Top",       NULL },
         { "Duplicate", NULL },
         { NULL, NULL },
      },
      "Bottom"
   },
#ifdef HAVE_OPENGL
   {
      "melonds_rearmed_hybrid_ratio",
      "Hybrid Ratio (OpenGL Only)",
      NULL,
      "Choose the size ratio between the enlarged and small screens in an OpenGL hybrid layout.",
      NULL,
      "screen",
      {
         { "2", NULL },
         { "3", NULL },
         { NULL, NULL },
      },
      "2"
   },
#endif
#ifdef JIT_ENABLED
   {
      "melonds_rearmed_jit_enable",
      "JIT Enable (Restart)",
      NULL,
      "Use dynamic recompilation for the emulated ARM CPUs instead of the interpreter. Usually faster. Disable for troubleshooting or compatibility testing; restart content after changing.",
      NULL,
      "cpu",
      {
         { "disabled", NULL },
         { "enabled",  NULL },
         { NULL, NULL },
      },
      "enabled"
   },
   {
      "melonds_rearmed_jit_block_size",
      "JIT Block Size",
      NULL,
      "Maximum number of guest instructions in a JIT block. Larger blocks may reduce dispatch overhead but can increase compilation cost. Only applies with JIT enabled.",
      NULL,
      "cpu",
      {
         { "1",  NULL },
         { "2",  NULL },
         { "3",  NULL },
         { "4",  NULL },
         { "5",  NULL },
         { "6",  NULL },
         { "7",  NULL },
         { "8",  NULL },
         { "9",  NULL },
         { "10", NULL },
         { "11", NULL },
         { "12", NULL },
         { "13", NULL },
         { "14", NULL },
         { "15", NULL },
         { "16", NULL },
         { "17", NULL },
         { "18", NULL },
         { "19", NULL },
         { "20", NULL },
         { "21", NULL },
         { "22", NULL },
         { "23", NULL },
         { "24", NULL },
         { "25", NULL },
         { "26", NULL },
         { "27", NULL },
         { "28", NULL },
         { "29", NULL },
         { "30", NULL },
         { "31", NULL },
         { "32", NULL },
         { NULL, NULL },
      },
      "32"
   },
   {
      "melonds_rearmed_jit_branch_optimisations",
      "JIT Branch Optimisations",
      NULL,
      "Allow the JIT to optimize branch handling. May reduce dispatch overhead. Disable for compatibility testing; only applies with JIT enabled.",
      NULL,
      "cpu",
      {
         { "disabled", NULL },
         { "enabled",  NULL },
         { NULL, NULL },
      },
      "enabled"
   },
   {
      "melonds_rearmed_jit_literal_optimisations",
      "JIT Literal Optimisations",
      NULL,
      "Allow the JIT to optimize loads from literal pools. May reduce memory-access overhead. Disable for compatibility testing; only applies with JIT enabled.",
      NULL,
      "cpu",
      {
         { "disabled", NULL },
         { "enabled",  NULL },
         { NULL, NULL },
      },
      "enabled"
   },
   {
      "melonds_rearmed_jit_fast_memory",
      "JIT Fast Memory (Experimental)",
      NULL,
      "Direct memory mapping for the JIT. Disabled by default on ARM64 due to a confirmed native KMS/TTY startup problem on Orange Pi 4A. JIT remains enabled without it. Enable only for testing; restart content after changing this option.",
      NULL,
      "cpu",
      {
         { "disabled", NULL },
         { "enabled",  NULL },
         { NULL, NULL },
      },
      MELONDS_REARMED_FAST_MEMORY_DEFAULT_STRING
   },
#endif
   { NULL, NULL, NULL, NULL, NULL, NULL, {{0}}, NULL },
};

struct retro_core_options_v2 options_us = {
   option_cats_us,
   option_defs_us
};

/*
 ********************************
 * Language Mapping
 ********************************
*/

#ifndef HAVE_NO_LANGEXTRA
struct retro_core_options_v2 *options_intl[RETRO_LANGUAGE_LAST] = {
   &options_us, /* RETRO_LANGUAGE_ENGLISH */
   NULL,        /* RETRO_LANGUAGE_JAPANESE */
   NULL,        /* RETRO_LANGUAGE_FRENCH */
   NULL,        /* RETRO_LANGUAGE_SPANISH */
   NULL,        /* RETRO_LANGUAGE_GERMAN */
   NULL,        /* RETRO_LANGUAGE_ITALIAN */
   NULL,        /* RETRO_LANGUAGE_DUTCH */
   NULL,        /* RETRO_LANGUAGE_PORTUGUESE_BRAZIL */
   NULL,        /* RETRO_LANGUAGE_PORTUGUESE_PORTUGAL */
   NULL,        /* RETRO_LANGUAGE_RUSSIAN */
   NULL,        /* RETRO_LANGUAGE_KOREAN */
   NULL,        /* RETRO_LANGUAGE_CHINESE_TRADITIONAL */
   NULL,        /* RETRO_LANGUAGE_CHINESE_SIMPLIFIED */
   NULL,        /* RETRO_LANGUAGE_ESPERANTO */
   NULL,        /* RETRO_LANGUAGE_POLISH */
   NULL,        /* RETRO_LANGUAGE_VIETNAMESE */
   NULL,        /* RETRO_LANGUAGE_ARABIC */
   NULL,        /* RETRO_LANGUAGE_GREEK */
   NULL,        /* RETRO_LANGUAGE_TURKISH */
   NULL,        /* RETRO_LANGUAGE_SLOVAK */
   NULL,        /* RETRO_LANGUAGE_PERSIAN */
   NULL,        /* RETRO_LANGUAGE_HEBREW */
   NULL,        /* RETRO_LANGUAGE_ASTURIAN */
   NULL,        /* RETRO_LANGUAGE_FINNISH */
   NULL,        /* RETRO_LANGUAGE_INDONESIAN */
   NULL,        /* RETRO_LANGUAGE_SWEDISH */
   NULL,        /* RETRO_LANGUAGE_UKRAINIAN */
   NULL,        /* RETRO_LANGUAGE_CZECH */
   NULL,        /* RETRO_LANGUAGE_CATALAN_VALENCIA */
   NULL,        /* RETRO_LANGUAGE_CATALAN */
};
#endif

/*
 ********************************
 * Functions
 ********************************
*/

/* Handles configuration/setting of core options.
 * Should be called as early as possible - ideally inside
 * retro_set_environment(), and no later than retro_load_game()
 * > We place the function body in the header to avoid the
 *   necessity of adding more .c files (i.e. want this to
 *   be as painless as possible for core devs)
 */

static INLINE void libretro_set_core_options(retro_environment_t environ_cb,
      bool *categories_supported)
{
   unsigned version  = 0;
#ifndef HAVE_NO_LANGEXTRA
   unsigned language = 0;
#endif

   if (!environ_cb || !categories_supported)
      return;

   *categories_supported = false;

   if (!environ_cb(RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION, &version))
      version = 0;

   if (version >= 2)
   {
#ifndef HAVE_NO_LANGEXTRA
      struct retro_core_options_v2_intl core_options_intl;

      core_options_intl.us    = &options_us;
      core_options_intl.local = NULL;

      if (environ_cb(RETRO_ENVIRONMENT_GET_LANGUAGE, &language) &&
          (language < RETRO_LANGUAGE_LAST) && (language != RETRO_LANGUAGE_ENGLISH))
         core_options_intl.local = options_intl[language];

      *categories_supported = environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL,
            &core_options_intl);
#else
      *categories_supported = environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2,
            &options_us);
#endif
   }
   else
   {
      size_t i, j;
      size_t option_index              = 0;
      size_t num_options               = 0;
      struct retro_core_option_definition
            *option_v1_defs_us         = NULL;
#ifndef HAVE_NO_LANGEXTRA
      size_t num_options_intl          = 0;
      struct retro_core_option_v2_definition
            *option_defs_intl          = NULL;
      struct retro_core_option_definition
            *option_v1_defs_intl       = NULL;
      struct retro_core_options_intl
            core_options_v1_intl;
#endif
      struct retro_variable *variables = NULL;
      char **values_buf                = NULL;

      /* Determine total number of options */
      while (true)
      {
         if (option_defs_us[num_options].key)
            num_options++;
         else
            break;
      }

      if (version >= 1)
      {
         /* Allocate US array */
         option_v1_defs_us = (struct retro_core_option_definition *)
               calloc(num_options + 1, sizeof(struct retro_core_option_definition));

         /* Copy parameters from option_defs_us array */
         for (i = 0; i < num_options; i++)
         {
            struct retro_core_option_v2_definition *option_def_us = &option_defs_us[i];
            struct retro_core_option_value *option_values         = option_def_us->values;
            struct retro_core_option_definition *option_v1_def_us = &option_v1_defs_us[i];
            struct retro_core_option_value *option_v1_values      = option_v1_def_us->values;

            option_v1_def_us->key           = option_def_us->key;
            option_v1_def_us->desc          = option_def_us->desc;
            option_v1_def_us->info          = option_def_us->info;
            option_v1_def_us->default_value = option_def_us->default_value;

            /* Values must be copied individually... */
            while (option_values->value)
            {
               option_v1_values->value = option_values->value;
               option_v1_values->label = option_values->label;

               option_values++;
               option_v1_values++;
            }
         }

#ifndef HAVE_NO_LANGEXTRA
         if (environ_cb(RETRO_ENVIRONMENT_GET_LANGUAGE, &language) &&
             (language < RETRO_LANGUAGE_LAST) && (language != RETRO_LANGUAGE_ENGLISH) &&
             options_intl[language])
            option_defs_intl = options_intl[language]->definitions;

         if (option_defs_intl)
         {
            /* Determine number of intl options */
            while (true)
            {
               if (option_defs_intl[num_options_intl].key)
                  num_options_intl++;
               else
                  break;
            }

            /* Allocate intl array */
            option_v1_defs_intl = (struct retro_core_option_definition *)
                  calloc(num_options_intl + 1, sizeof(struct retro_core_option_definition));

            /* Copy parameters from option_defs_intl array */
            for (i = 0; i < num_options_intl; i++)
            {
               struct retro_core_option_v2_definition *option_def_intl = &option_defs_intl[i];
               struct retro_core_option_value *option_values           = option_def_intl->values;
               struct retro_core_option_definition *option_v1_def_intl = &option_v1_defs_intl[i];
               struct retro_core_option_value *option_v1_values        = option_v1_def_intl->values;

               option_v1_def_intl->key           = option_def_intl->key;
               option_v1_def_intl->desc          = option_def_intl->desc;
               option_v1_def_intl->info          = option_def_intl->info;
               option_v1_def_intl->default_value = option_def_intl->default_value;

               /* Values must be copied individually... */
               while (option_values->value)
               {
                  option_v1_values->value = option_values->value;
                  option_v1_values->label = option_values->label;

                  option_values++;
                  option_v1_values++;
               }
            }
         }

         core_options_v1_intl.us    = option_v1_defs_us;
         core_options_v1_intl.local = option_v1_defs_intl;

         environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL, &core_options_v1_intl);
#else
         environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS, option_v1_defs_us);
#endif
      }
      else
      {
         /* Allocate arrays */
         variables  = (struct retro_variable *)calloc(num_options + 1,
               sizeof(struct retro_variable));
         values_buf = (char **)calloc(num_options, sizeof(char *));

         if (!variables || !values_buf)
            goto error;

         /* Copy parameters from option_defs_us array */
         for (i = 0; i < num_options; i++)
         {
            const char *key                        = option_defs_us[i].key;
            const char *desc                       = option_defs_us[i].desc;
            const char *default_value              = option_defs_us[i].default_value;
            struct retro_core_option_value *values = option_defs_us[i].values;
            size_t buf_len                         = 3;
            size_t default_index                   = 0;

            values_buf[i] = NULL;

            if (desc)
            {
               size_t num_values = 0;

               /* Determine number of values */
               while (true)
               {
                  if (values[num_values].value)
                  {
                     /* Check if this is the default value */
                     if (default_value)
                        if (strcmp(values[num_values].value, default_value) == 0)
                           default_index = num_values;

                     buf_len += strlen(values[num_values].value);
                     num_values++;
                  }
                  else
                     break;
               }

               /* Build values string */
               if (num_values > 0)
               {
                  buf_len += num_values - 1;
                  buf_len += strlen(desc);

                  values_buf[i] = (char *)calloc(buf_len, sizeof(char));
                  if (!values_buf[i])
                     goto error;

                  strcpy(values_buf[i], desc);
                  strcat(values_buf[i], "; ");

                  /* Default value goes first */
                  strcat(values_buf[i], values[default_index].value);

                  /* Add remaining values */
                  for (j = 0; j < num_values; j++)
                  {
                     if (j != default_index)
                     {
                        strcat(values_buf[i], "|");
                        strcat(values_buf[i], values[j].value);
                     }
                  }
               }
            }

            variables[option_index].key   = key;
            variables[option_index].value = values_buf[i];
            option_index++;
         }

         /* Set variables */
         environ_cb(RETRO_ENVIRONMENT_SET_VARIABLES, variables);
      }

error:
      /* Clean up */

      if (option_v1_defs_us)
      {
         free(option_v1_defs_us);
         option_v1_defs_us = NULL;
      }

#ifndef HAVE_NO_LANGEXTRA
      if (option_v1_defs_intl)
      {
         free(option_v1_defs_intl);
         option_v1_defs_intl = NULL;
      }
#endif

      if (values_buf)
      {
         for (i = 0; i < num_options; i++)
         {
            if (values_buf[i])
            {
               free(values_buf[i]);
               values_buf[i] = NULL;
            }
         }

         free(values_buf);
         values_buf = NULL;
      }

      if (variables)
      {
         free(variables);
         variables = NULL;
      }
   }
}

#ifdef __cplusplus
}
#endif

#endif
