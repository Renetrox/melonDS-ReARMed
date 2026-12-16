#include <chrono>
#include "FrameskipDiagnostics.h"
#include "FrameskipCadence.h"
#include <ctime>
#include <string>
#include <vector>

#include <libretro.h>
#include <libretro_core_options.h>
#include <streams/file_stream.h>
#include <streams/file_stream_transforms.h>
#include <file/file_path.h>
#include <compat/strl.h>

#include "Config.h"
#include "Platform.h"
#include "NDS.h"
#include "NDSCart_SRAMManager.h"
#include "GPU.h"
#include "GPU2D_Soft.h"
#include "GPU3D_RasterSIMD.h"
#include "GPU3D_Soft.h"
#include "SPU.h"
#include "AudioProfile.h"
#include "version.h"
#include "frontend/FrontendUtil.h"
#include "frontend/mic_blow.h"

#include "input.h"
#include "opengl.h"
#include "screenlayout.h"
#include "utils.h"

char retro_base_directory[4096];
static char retro_saves_directory[4096];

struct retro_log_callback logging;

retro_audio_sample_batch_t audio_cb;
retro_environment_t environ_cb;
retro_input_poll_t input_poll_cb;
retro_input_state_t input_state_cb;
retro_log_printf_t log_cb;
retro_video_refresh_t video_cb;

std::string save_path;

// What the game was loaded from, as NDS::Reset() wipes the cart and
// retro_reset() has to load it again
static const u8* rom_data = nullptr;
static size_t rom_size = 0;
static std::vector<u8> owned_rom;
static std::string rom_path;
static bool nds_initialized = false;
static bool content_loaded = false;

GPU::RenderSettings video_settings;

bool libretro_supports_bitmasks = false;
bool enable_opengl = false;
bool using_opengl = false;
bool opengl_linear_filtering = false;
bool refresh_opengl = true;
bool swapped_screens = false;
bool toggle_swap_screen = false;
bool swap_screen_toggled = false;

const int SLOT_1_2_BOOT = 1;

static bool libretro_supports_option_categories = false;
#ifdef HAVE_OPENGL
static bool opengl_options = true;
#endif
static bool hybrid_options = true;
#ifdef JIT_ENABLED
static bool jit_options = true;
#endif

static void Mic_FeedNoise();
static u8 micNoiseType;

enum CurrentRenderer
{
   None,
   Software,
   OpenGLRenderer,
};

static CurrentRenderer current_renderer = CurrentRenderer::None;

enum class FrameskipMode { Disabled, Fixed, Adaptive };
static FrameskipMode frameskip_mode = FrameskipMode::Disabled;
static unsigned frameskip_limit = 1;
static bool frameskip_safe = true;
static unsigned skipped_frames = 0;
static bool recoverFull = false, recover3D = false;
static bool frameskip_has_frame = false;
static FixedFrameskip fixed_cadence;
static AdaptiveDisplayRecovery adaptive_display_recovery;
static unsigned display_period = 1;
static FrameskipCadence adaptive_cadence;
static double presentedMs, skippedMs;
static bool cachedPresentation;
static FrameskipMode independent_3d_mode = FrameskipMode::Disabled;
static unsigned independent_3d_limit = 1;
static unsigned skipped_3d_frames = 0;
static bool coupled_3d_skip = false;

static void fallback_log(enum retro_log_level level, const char *fmt, ...);

static struct
{
   FrameskipDiagnostics::Clock::time_point start{};
   FrameskipDiagnostics::Clock::duration emulation{};
   unsigned frames = 0;
   unsigned skipped = 0;
   unsigned blocked = 0;
} diagnostics;

static void reset_frameskip_diagnostics()
{
   diagnostics = {};
   FrameskipDiagnostics::Avoided2DLines = 0;
   FrameskipDiagnostics::Skipped3DFrames = 0;
   FrameskipDiagnostics::Parallel = FrameskipDiagnostics::Serial = 0;
   FrameskipDiagnostics::Stats = {};
   FrameskipDiagnostics::Reused3DFrames = 0;
   FrameskipDiagnostics::Early3DFrames = 0;
   FrameskipDiagnostics::TextureCacheHits.exchange(0, std::memory_order_relaxed);
   FrameskipDiagnostics::TextureCacheDecodes.exchange(0, std::memory_order_relaxed);
   FrameskipDiagnostics::TextureCacheFallbacks.exchange(0, std::memory_order_relaxed);
   FrameskipDiagnostics::LateWaitNs.exchange(0, std::memory_order_relaxed);
   FrameskipDiagnostics::Wait3DNs.exchange(0, std::memory_order_relaxed);
   FrameskipDiagnostics::ARM9InterpreterNs.exchange(0, std::memory_order_relaxed);
   FrameskipDiagnostics::ARM7InterpreterNs.exchange(0, std::memory_order_relaxed);
   FrameskipDiagnostics::Render2DNs.exchange(0, std::memory_order_relaxed);
   FrameskipDiagnostics::Render3DNs.exchange(0, std::memory_order_relaxed);
}

static void log_frameskip_diagnostics(FrameskipDiagnostics::Clock::time_point now)
{
   using namespace FrameskipDiagnostics;
   if (now - diagnostics.start < std::chrono::seconds(1))
      return;

   const auto arm9 = ARM9InterpreterNs.exchange(0, std::memory_order_relaxed);
   const auto arm7 = ARM7InterpreterNs.exchange(0, std::memory_order_relaxed);
   const auto render2D = Render2DNs.exchange(0, std::memory_order_relaxed);
   const auto render3D = Render3DNs.exchange(0, std::memory_order_relaxed);
   const auto late = LateWaitNs.exchange(0, std::memory_order_relaxed);
   const auto wait3D = late + Wait3DNs.exchange(0, std::memory_order_relaxed);
   const auto texHits = TextureCacheHits.exchange(0, std::memory_order_relaxed);
   const auto texDecodes = TextureCacheDecodes.exchange(0, std::memory_order_relaxed);
   const auto texFallbacks = TextureCacheFallbacks.exchange(0, std::memory_order_relaxed);
   using Milliseconds = std::chrono::duration<double, std::milli>;
   fallback_log(RETRO_LOG_INFO,
      "[melonDS] Frameskip: emulated=%u rendered=%u skipped=%u safe_blocked=%u "
      "2D_lines_avoided=%u 3D_skipped=%u 3D_safe_blocked=%u "
      "emulation_avg_ms=%.3f render_2D_ms=%.3f render_3D_ms=%.3f "
       "3D_reused=%u 3D_early=%u 3D_wait_ms=%.3f adaptive_debt_ms=%.3f arm9_interpreter_ms=%.3f arm7_interpreter_ms=%.3f texcache_hits=%u texcache_decodes=%u texcache_fallbacks=%u "
      "3D_capture=%u 3D_latch=%u 3D_fifo=%u 3D_dma=%u 3D_no_buffer=%u "
      "3D_state_sync=%u 3D_line_waits=%u 3D_joins=%u 3D_visible_starts=%u parallel=%u serial=%u requested=%u effective=%u bands_avoided=%u "
      "2D_effective=%u 3D_identical=%u 3D_predicted=%u host_repeats=%u 3D_deferred_wait_ms=%.3f "
      "raw_rows=%u composite_rows=%u rows_128x128=%u rows_256x64=%u rows_256x128=%u rows_256x192=%u display_period=%u\n",
      diagnostics.frames, diagnostics.frames - diagnostics.skipped,
      diagnostics.skipped, diagnostics.blocked, Avoided2DLines,
      Skipped3DFrames, Stats.blocked,
      Milliseconds(diagnostics.emulation).count() / diagnostics.frames,
      Milliseconds(std::chrono::nanoseconds(render2D)).count(),
      Milliseconds(std::chrono::nanoseconds(render3D)).count(), Reused3DFrames, Early3DFrames,
       Milliseconds(std::chrono::nanoseconds(wait3D)).count(), adaptive_cadence.DebtMs(),
      Milliseconds(std::chrono::nanoseconds(arm9)).count(),
      Milliseconds(std::chrono::nanoseconds(arm7)).count(), texHits, texDecodes, texFallbacks,
      Stats.capture, Stats.latch, Stats.fifo, Stats.dma, Stats.missing,
      Stats.sync, Stats.lineWaits, Stats.joins, Stats.starts, Parallel.exchange(0), Serial.exchange(0),
      Stats.requested, Stats.effective, Stats.bands, Stats.skipped2D, Stats.identical,
      Stats.predicted, Stats.repeats, late / 1e6, Stats.rawRows, Stats.compositeRows,
      Stats.sizes[0], Stats.sizes[1], Stats.sizes[2], Stats.sizes[3], display_period);
   diagnostics = {};
   diagnostics.start = now;
   Avoided2DLines = 0;
   Skipped3DFrames = 0;
   Stats = {};
   Reused3DFrames = 0;
   Early3DFrames = 0;
}

static void reset_frameskip()
{
   skipped_frames = 0;
   recoverFull = recover3D = false;
   frameskip_has_frame = false;
   fixed_cadence.Reset();
   adaptive_display_recovery.Reset();
   GPU::ResetDisplayPhaseHistory();
   display_period = 1;
   adaptive_cadence.Reset();
   presentedMs = skippedMs = 0;
   cachedPresentation = false;
   FrameskipDiagnostics::CaptureStreak = 0;
   skipped_3d_frames = 0;
   GPU::Skip3DFrame = false;
   GPU::PreferEarly3D = false;
}

static void fallback_log(enum retro_log_level level, const char *fmt, ...)
{
   (void)level;
   va_list va;
   va_start(va, fmt);
   vfprintf(stderr, fmt, va);
   va_end(va);
}

void retro_init(void)
{
   const char *dir = NULL;
   retro_base_directory[0] = 0;
   retro_saves_directory[0] = 0;

   srand(time(NULL));
   if (environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &dir) && dir)
      strlcpy(retro_base_directory, dir, sizeof(retro_base_directory));

   dir = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &dir) && dir)
      strlcpy(retro_saves_directory, dir, sizeof(retro_saves_directory));

   initialize_screnlayout_data(&screen_layout_data);
   reset_input_state();
}

void retro_deinit(void)
{
#ifdef MELONDS_AUDIO_PROFILE
   AudioProfile::report();
#endif
   free(screen_layout_data.buffer_ptr);
   screen_layout_data.buffer_ptr = nullptr;
   libretro_supports_bitmasks = false;
   libretro_supports_option_categories = false;
}

unsigned retro_api_version(void)
{
   return RETRO_API_VERSION;
}

void retro_get_system_info(struct retro_system_info *info)
{
   memset(info, 0, sizeof(*info));
   info->library_name     = "melonDS-ReARMed";
#ifndef GIT_VERSION
#define GIT_VERSION ""
#endif
   info->library_version  = MELONDS_VERSION GIT_VERSION;
   info->need_fullpath    = false;
   info->valid_extensions = "nds|ids|dsi";
}

void retro_get_system_av_info(struct retro_system_av_info *info)
{
   info->timing.fps            = 32.0f * 1024.0f * 1024.0f / 560190.0f;
   info->timing.sample_rate    = 32.0f * 1024.0f;
   info->geometry.base_width   = screen_layout_data.buffer_width;
   info->geometry.base_height  = screen_layout_data.buffer_height;
   info->geometry.max_width    = screen_layout_data.buffer_width;
   info->geometry.max_height   = screen_layout_data.buffer_height;
   info->geometry.aspect_ratio = (float)screen_layout_data.buffer_width / (float)screen_layout_data.buffer_height;
}

static bool update_option_visibility(void)
{
   struct retro_core_option_display option_display;
   struct retro_variable var;
   bool updated = false;

#ifdef HAVE_OPENGL
   // Show/hide OpenGL core options
   bool opengl_options_prev = opengl_options;

   opengl_options = true;
   var.key = "melonds_rearmed_opengl_renderer";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value && !strcmp(var.value, "disabled"))
      opengl_options = false;

   if (opengl_options != opengl_options_prev)
   {
      option_display.visible = opengl_options;

      option_display.key = "melonds_rearmed_opengl_resolution";
      environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &option_display);

      option_display.key = "melonds_rearmed_opengl_better_polygons";
      environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &option_display);

      option_display.key = "melonds_rearmed_opengl_filtering";
      environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &option_display);

      updated = true;
   }
#endif

   // Show/hide Hybrid screen options
   bool hybrid_options_prev = hybrid_options;

   hybrid_options = true;
   var.key = "melonds_rearmed_screen_layout";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value && (strcmp(var.value, "Hybrid Top") && strcmp(var.value, "Hybrid Bottom")))
      hybrid_options = false;

   if (hybrid_options != hybrid_options_prev)
   {
      option_display.visible = hybrid_options;

      option_display.key = "melonds_rearmed_hybrid_small_screen";
      environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &option_display);

#ifdef HAVE_OPENGL
      option_display.key = "melonds_rearmed_hybrid_ratio";
      environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &option_display);
#endif

      updated = true;
   }

#ifdef JIT_ENABLED
   // Show/hide JIT core options
   bool jit_options_prev = jit_options;

   jit_options = true;
   var.key = "melonds_rearmed_jit_enable";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value && !strcmp(var.value, "disabled"))
      jit_options = false;

   if (jit_options != jit_options_prev)
   {
      option_display.visible = jit_options;

      option_display.key = "melonds_rearmed_jit_block_size";
      environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &option_display);

      option_display.key = "melonds_rearmed_jit_branch_optimisations";
      environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &option_display);

      option_display.key = "melonds_rearmed_jit_literal_optimisations";
      environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &option_display);

      option_display.key = "melonds_rearmed_jit_fast_memory";
      environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &option_display);

      updated = true;
   }
#endif

   return updated;
}

void retro_set_environment(retro_environment_t cb)
{
   struct retro_vfs_interface_info vfs_iface_info;
   environ_cb = cb;

   libretro_set_core_options(environ_cb, &libretro_supports_option_categories);

   struct retro_core_options_update_display_callback update_display_cb;
   update_display_cb.callback = update_option_visibility;
   environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK, &update_display_cb);

   static const struct retro_system_content_info_override content_overrides[] = {
      {
         "nds|dsi|gba",
         false,
         true
      },
      { NULL, false, false}
   };

   environ_cb(RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE, (void*)content_overrides);

   if (cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &logging))
      log_cb = logging.log;
   else
      log_cb = fallback_log;

   static const struct retro_controller_description controllers[] = {
      { "Nintendo DS", RETRO_DEVICE_JOYPAD },
      { NULL, 0 },
   };

   static const struct retro_controller_info ports[] = {
      { controllers, 1 },
      { NULL, 0 },
   };

   cb(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, (void*)ports);

   if (environ_cb(RETRO_ENVIRONMENT_GET_INPUT_BITMASKS, NULL))
      libretro_supports_bitmasks = true;

   static const struct retro_subsystem_memory_info gba_memory[] = {
      { "srm", 0x101 },
	};

   static const struct retro_subsystem_memory_info nds_memory[] = {
      { "sav", 0x102 },
	};

   static const struct retro_subsystem_rom_info slot_1_2_roms[] {
      { "NDS Rom (Slot 1)", "nds", false, false, true, nds_memory, 0 },
      { "GBA Rom (Slot 2)", "gba", false, false, true, gba_memory, 1 },
      {}
   };

   static const struct retro_subsystem_info subsystems[] = {
		{ "Slot 1/2 Boot", "gba", slot_1_2_roms, 2, SLOT_1_2_BOOT },
      {}
	};

   cb(RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO, (void*)subsystems);

   vfs_iface_info.required_interface_version = FILESTREAM_REQUIRED_VFS_VERSION;
   vfs_iface_info.iface = NULL;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &vfs_iface_info))
      filestream_vfs_init(&vfs_iface_info);
}

void retro_set_audio_sample(retro_audio_sample_t cb)
{
}

void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb)
{
   audio_cb = cb;
}

void retro_set_input_poll(retro_input_poll_t cb)
{
   input_poll_cb = cb;
}

void retro_set_input_state(retro_input_state_t cb)
{
   input_state_cb = cb;
}

void retro_set_video_refresh(retro_video_refresh_t cb)
{
   video_cb = cb;
}

void retro_set_controller_port_device(unsigned port, unsigned device)
{
   log_cb(RETRO_LOG_INFO, "Plugging device %u into port %u.\n", device, port);
}

// A frontend that can't give the game in memory gives its path instead, which
// is read straight into the cart
static bool load_rom()
{
   if (rom_data)
      return NDS::LoadROM(rom_data, rom_size, save_path.c_str(), Config::DirectBoot);
   return !rom_path.empty() && NDS::LoadROM(rom_path.c_str(), save_path.c_str(), Config::DirectBoot);
}

void retro_reset(void)
{
   if (!content_loaded) return;
   reset_frameskip();
   NDS::Reset();
   if (!load_rom())
   {
      content_loaded = false;
      log_cb(RETRO_LOG_ERROR, "[melonDS-ReARMed] Reset failed to reload content\n");
   }
}

static void check_variables(bool init)
{
   struct retro_variable var = {0};

   FrameskipMode mode = FrameskipMode::Disabled;
   var.key = "melonds_rearmed_frameskip";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "fixed")) mode = FrameskipMode::Fixed;
      if (!strcmp(var.value, "adaptive")) mode = FrameskipMode::Adaptive;
   }

   unsigned limit = 1;
   var = {"melonds_rearmed_frameskip_limit", nullptr};
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value &&
       var.value[0] >= '1' && var.value[0] <= '5' && !var.value[1])
      limit = var.value[0] - '0';

   var = {"melonds_rearmed_frameskip_safe", nullptr};
   const bool safe = !environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) ||
      !var.value || strcmp(var.value, "disabled");

   if (init || mode != frameskip_mode || limit != frameskip_limit || safe != frameskip_safe)
      reset_frameskip();
   frameskip_mode = mode;
   frameskip_limit = limit;
   frameskip_safe = safe;

   var = {"melonds_rearmed_experimental_3d_frameskip", nullptr};
   const bool coupled = mode != FrameskipMode::Disabled &&
      environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) &&
      var.value && !strcmp(var.value, "enabled");
   FrameskipMode independent = FrameskipMode::Disabled;
   var = {"melonds_rearmed_3d_frameskip_mode", nullptr};
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "fixed")) independent = FrameskipMode::Fixed;
      if (!strcmp(var.value, "adaptive")) independent = FrameskipMode::Adaptive;
   }
   unsigned limit3d = 1;
   var = {"melonds_rearmed_3d_frameskip_limit", nullptr};
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value &&
       var.value[0] >= '1' && var.value[0] <= '5' && !var.value[1])
      limit3d = var.value[0] - '0';
   if (init || independent != independent_3d_mode || limit3d != independent_3d_limit || coupled != coupled_3d_skip)
      reset_frameskip();
   independent_3d_mode = independent;
   independent_3d_limit = limit3d;
   coupled_3d_skip = coupled;
   GPU::Experimental3DFrameskip = coupled || independent != FrameskipMode::Disabled;

   var = {"melonds_rearmed_experimental_simd_rasterizer", nullptr};
   GPU3D::RasterSIMD::Enabled.store(environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) &&
      var.value && !strcmp(var.value, "enabled"), std::memory_order_relaxed);

   var = {"melonds_rearmed_raster_workers", nullptr};
   int workers = 1;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
      workers = !strcmp(var.value, "4") ? 4 : !strcmp(var.value, "2") ? 2 : 1;
   GPU3D::RasterWorkers.store(workers, std::memory_order_relaxed);

   var = {"melonds_rearmed_decoded_texture_cache", nullptr};
   GPU3D::DecodedTextureCacheEnabled.store(environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) &&
      var.value && !strcmp(var.value, "enabled"), std::memory_order_relaxed);

   var = {"melonds_rearmed_frameskip_diagnostics", nullptr};
   const bool diagnose = environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) &&
      var.value && !strcmp(var.value, "enabled");
   if (init || diagnose != FrameskipDiagnostics::Enabled.load(std::memory_order_relaxed))
   {
      reset_frameskip_diagnostics();
      FrameskipDiagnostics::Enabled.store(diagnose, std::memory_order_relaxed);
   }

#if defined(__aarch64__) && defined(__ARM_NEON)
   var = {"melonds_rearmed_experimental_neon", nullptr};
   GPU2D::UseExperimentalNEON = environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) &&
      var.value && !strcmp(var.value, "enabled");
#endif


#ifdef HAVE_OPENGL
   bool gl_update = false;
#endif

   var.key = "melonds_rearmed_console_mode";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "DSi"))
         Config::ConsoleType = 1;
      else
         Config::ConsoleType = 0;
   }

   var.key = "melonds_rearmed_boot_directly";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "disabled"))
         Config::DirectBoot = 0;
      else
         Config::DirectBoot = 1;
   }

   ScreenLayout layout = ScreenLayout::TopBottom;
   var.key = "melonds_rearmed_screen_layout";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "Top/Bottom"))
         layout = ScreenLayout::TopBottom;
      else if (!strcmp(var.value, "Bottom/Top"))
         layout = ScreenLayout::BottomTop;
      else if (!strcmp(var.value, "Left/Right"))
         layout = ScreenLayout::LeftRight;
      else if (!strcmp(var.value, "Right/Left"))
         layout = ScreenLayout::RightLeft;
      else if (!strcmp(var.value, "Top Only"))
         layout = ScreenLayout::TopOnly;
      else if (!strcmp(var.value, "Bottom Only"))
         layout = ScreenLayout::BottomOnly;
      else if (!strcmp(var.value, "Hybrid Top"))
         layout = ScreenLayout::HybridTop;
      else if (!strcmp(var.value, "Hybrid Bottom"))
         layout = ScreenLayout::HybridBottom;
   }

   var.key = "melonds_rearmed_screen_gap";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
        screen_layout_data.screen_gap_unscaled = std::stoi(var.value);
   }

#ifdef HAVE_OPENGL
   var.key = "melonds_rearmed_hybrid_ratio";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value != NULL)
   {
      screen_layout_data.hybrid_ratio = std::stoi(var.value);
   }
#else
   screen_layout_data.hybrid_ratio = 2;
#endif

   var.key = "melonds_rearmed_hybrid_small_screen";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value != NULL)
   {
      SmallScreenLayout old_hybrid_screen_value = screen_layout_data.hybrid_small_screen; // Copy the hybrid screen value
      if (!strcmp(var.value, "Top"))
         screen_layout_data.hybrid_small_screen  = SmallScreenLayout::SmallScreenTop;
      else if (!strcmp(var.value, "Bottom"))
         screen_layout_data.hybrid_small_screen  = SmallScreenLayout::SmallScreenBottom;
      else
         screen_layout_data.hybrid_small_screen  = SmallScreenLayout::SmallScreenDuplicate;

   #ifdef HAVE_OPENGL
      if(old_hybrid_screen_value != screen_layout_data.hybrid_small_screen) {
         gl_update = true;
      }
   #endif
   }

   var.key = "melonds_rearmed_swapscreen_mode";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value != NULL)
   {
      toggle_swap_screen = !strcmp(var.value, "Toggle");
   }

   var.key = "melonds_rearmed_randomize_mac_address";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "enabled"))
         Config::RandomizeMAC = 1;
      else
         Config::RandomizeMAC = 0;
   }

#ifdef HAVE_THREADS
   var.key = "melonds_rearmed_threaded_renderer";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "enabled"))
         video_settings.Soft_Threaded = true;
      else
         video_settings.Soft_Threaded = false;
   }
#endif

   TouchMode new_touch_mode = TouchMode::MouseJoystick;

   var.key = "melonds_rearmed_touch_mode";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "Mouse"))
         new_touch_mode = TouchMode::Mouse;
      else if (!strcmp(var.value, "Touch"))
         new_touch_mode = TouchMode::Touch;
      else if (!strcmp(var.value, "Joystick"))
         new_touch_mode = TouchMode::Joystick;
      else if (!strcmp(var.value, "disabled"))
         new_touch_mode = TouchMode::Disabled;
   }

   input_state.touch_stick = TouchStick::Right;
   var = {"melonds_rearmed_touch_stick", nullptr};
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "Left")) input_state.touch_stick = TouchStick::Left;
      else if (!strcmp(var.value, "Both")) input_state.touch_stick = TouchStick::Both;
   }
   input_state.touch_click = TouchClick::R3;
   var = {"melonds_rearmed_touch_click", nullptr};
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "L3")) input_state.touch_click = TouchClick::L3;
      else if (!strcmp(var.value, "Either")) input_state.touch_click = TouchClick::Either;
   }

#ifdef HAVE_OPENGL
   if(input_state.current_touch_mode != new_touch_mode) // Hide the cursor
      gl_update = true;

   // TODO: Fix the OpenGL software only render impl so you can switch at runtime
   if (init)
   {
      var.key = "melonds_rearmed_opengl_renderer";
      if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
      {
         bool use_opengl = !strcmp(var.value, "enabled");

         if(!init && using_opengl) current_renderer = use_opengl ? CurrentRenderer::OpenGLRenderer : CurrentRenderer::Software;

         enable_opengl = use_opengl;
      }
   }

   // Running the software rendering thread at the same time as OpenGL is used will cause segfaulty on cleanup
   if(enable_opengl) video_settings.Soft_Threaded = false;

   var.key = "melonds_rearmed_opengl_resolution";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      int first_char_val = (int)var.value[0];
      int scaleing = Clamp(first_char_val - 48, 0, 8);

      if(video_settings.GL_ScaleFactor != scaleing)
         gl_update = true;

      video_settings.GL_ScaleFactor = scaleing;
   }
   else
   {
      video_settings.GL_ScaleFactor = 1;
   }

   var.key = "melonds_rearmed_opengl_better_polygons";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      bool enabled = !strcmp(var.value, "enabled");
      gl_update |= enabled != video_settings.GL_BetterPolygons;

      if (enabled)
         video_settings.GL_BetterPolygons = true;
      else
         video_settings.GL_BetterPolygons = false;
   }

   var.key = "melonds_rearmed_opengl_filtering";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      opengl_linear_filtering  = !strcmp(var.value, "linear");
   }

   if((using_opengl && gl_update) || layout != current_screen_layout)
      refresh_opengl = true;
#endif

#ifdef JIT_ENABLED
   var.key = "melonds_rearmed_jit_enable";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "enabled"))
         Config::JIT_Enable = true;
      else
         Config::JIT_Enable = false;
   }

   var.key = "melonds_rearmed_jit_block_size";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      Config::JIT_MaxBlockSize = std::stoi(var.value);
   }

   var.key = "melonds_rearmed_jit_branch_optimisations";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "enabled"))
         Config::JIT_BranchOptimisations = true;
      else
         Config::JIT_BranchOptimisations = false;
   }

   var.key = "melonds_rearmed_jit_literal_optimisations";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "enabled"))
         Config::JIT_LiteralOptimisations = true;
      else
         Config::JIT_LiteralOptimisations = false;
   }

   // Fast Memory changes how JIT blocks access guest memory. Apply only
   // when loading content so existing compiled blocks keep a consistent mode.
   if (init)
   {
      Config::JIT_FastMemory = MELONDS_REARMED_FAST_MEMORY_DEFAULT;
      var.key = "melonds_rearmed_jit_fast_memory";
      var.value = nullptr;
      if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
         Config::JIT_FastMemory = !strcmp(var.value, "enabled");
   }
#endif

   var.key = "melonds_rearmed_dsi_sdcard";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "enabled"))
         Config::DSiSDEnable = 1;
      else
         Config::DSiSDEnable = 0;
   }

   var.key = "melonds_rearmed_mic_input";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "Blow Noise"))
         micNoiseType = 1;
      else
         micNoiseType = 0;
   }

   var.key = "melonds_rearmed_audio_bitrate";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "10-bit"))
         Config::AudioBitrate = 1;
      else if (!strcmp(var.value, "16-bit"))
         Config::AudioBitrate = 2;
      else
         Config::AudioBitrate = 0;
   }

   var.key = "melonds_rearmed_audio_interpolation";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "Cubic"))
         Config::AudioInterp = 3;
      else if (!strcmp(var.value, "Cosine"))
         Config::AudioInterp = 2;
      else if (!strcmp(var.value, "Linear"))
         Config::AudioInterp = 1;
      else
         Config::AudioInterp = 0;
   }

   var.key = "melonds_rearmed_use_fw_settings";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "disabled"))
         Config::FirmwareOverrideSettings = true;
      else
         Config::FirmwareOverrideSettings = false;
   }

   var.key = "melonds_rearmed_language";
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value)
   {
      if (!strcmp(var.value, "Japanese"))
         Config::FirmwareLanguage = 0;
      else if (!strcmp(var.value, "English"))
         Config::FirmwareLanguage = 1;
      else if (!strcmp(var.value, "French"))
         Config::FirmwareLanguage = 2;
      else if (!strcmp(var.value, "German"))
         Config::FirmwareLanguage = 3;
      else if (!strcmp(var.value, "Italian"))
         Config::FirmwareLanguage = 4;
      else if (!strcmp(var.value, "Spanish"))
         Config::FirmwareLanguage = 5;
   }

   input_state.current_touch_mode = new_touch_mode;

   update_screenlayout(layout, &screen_layout_data, enable_opengl, swapped_screens);

   update_option_visibility();
}

static void audio_callback(void)
{
   static int16_t buffer[0x1000];
   AUDIO_TIMER(Read);
   const int size = SPU::ReadOutput(buffer, sizeof(buffer) / (2 * sizeof(buffer[0])));
   AUDIO_STOP(Read);
   audio_cb(buffer, size);
}

static void render_frame(void)
{
   if (current_renderer == CurrentRenderer::None)
   {
 #ifdef HAVE_OPENGL
         if (enable_opengl && using_opengl)
         {
            // Try to initialize opengl, if it failed fallback to software
            if (initialize_opengl()) current_renderer = CurrentRenderer::OpenGLRenderer;
            else
            {
               using_opengl = false;
               return;
            }
         }
         else
         {
            if(using_opengl) deinitialize_opengl_renderer();
#endif
            current_renderer = CurrentRenderer::Software;
#ifdef HAVE_OPENGL
         }
#endif
   }
#ifdef HAVE_OPENGL
   if(using_opengl)
   {
      if (current_renderer == CurrentRenderer::Software) render_opengl_frame(true);
      else render_opengl_frame(false);
   }
   else if(!enable_opengl)
   {
   #endif
      if (!screen_layout_data.buffer_ptr)
      {
         log_cb(RETRO_LOG_ERROR, "[melonDS-ReARMed] Software screen buffer unavailable\n");
         return;
      }
      int frontbuf = GPU::FrontBuffer;

      if(screen_layout_data.hybrid)
      {
         unsigned primary = screen_layout_data.displayed_layout == ScreenLayout::HybridTop ? 0 : 1;

         copy_hybrid_screen(&screen_layout_data, GPU::Framebuffer[frontbuf][primary], ScreenId::Primary);

         switch(screen_layout_data.hybrid_small_screen) {
            case SmallScreenLayout::SmallScreenTop:
               copy_hybrid_screen(&screen_layout_data, GPU::Framebuffer[frontbuf][0], ScreenId::Bottom);
               break;
            case SmallScreenLayout::SmallScreenBottom:
               copy_hybrid_screen(&screen_layout_data, GPU::Framebuffer[frontbuf][1], ScreenId::Bottom);
               break;
            case SmallScreenLayout::SmallScreenDuplicate:
               copy_hybrid_screen(&screen_layout_data, GPU::Framebuffer[frontbuf][0], ScreenId::Top);
               copy_hybrid_screen(&screen_layout_data, GPU::Framebuffer[frontbuf][1], ScreenId::Bottom);
               break;
         }

         if(cursor_enabled(&input_state))
            draw_cursor(&screen_layout_data, input_state.touch_x, input_state.touch_y);

         video_cb((uint8_t*)screen_layout_data.buffer_ptr, screen_layout_data.buffer_width, screen_layout_data.buffer_height, screen_layout_data.buffer_width * sizeof(uint32_t));
      }
      else
      {
         if(screen_layout_data.enable_top_screen)
            copy_screen(&screen_layout_data, GPU::Framebuffer[frontbuf][0], screen_layout_data.top_screen_offset);
         if(screen_layout_data.enable_bottom_screen)
            copy_screen(&screen_layout_data, GPU::Framebuffer[frontbuf][1], screen_layout_data.bottom_screen_offset);

         if(cursor_enabled(&input_state))
            draw_cursor(&screen_layout_data, input_state.touch_x, input_state.touch_y);

         video_cb((uint8_t*)screen_layout_data.buffer_ptr, screen_layout_data.buffer_width, screen_layout_data.buffer_height, screen_layout_data.buffer_width * sizeof(uint32_t));
      }
#ifdef HAVE_OPENGL
   }
#endif
}

void retro_run(void)
{
   if (!content_loaded) return;
   update_input(&input_state);
   bool repeat = false;

   if (input_state.swap_screens_btn != swapped_screens)
   {
      cachedPresentation = false;
      if (toggle_swap_screen)
      {
         if (swapped_screens == false)
         {
            swap_screen_toggled = !swap_screen_toggled;
            update_screenlayout(current_screen_layout, &screen_layout_data, enable_opengl, swap_screen_toggled);
            refresh_opengl = true;
         }

         swapped_screens = input_state.swap_screens_btn; 
      }
      else
      {
         swapped_screens = input_state.swap_screens_btn; 
         update_screenlayout(current_screen_layout, &screen_layout_data, enable_opengl, swapped_screens);
         refresh_opengl = true;
      }
   }

   if (input_state.holding_noise_btn)
   {
      if (micNoiseType)
         Mic_FeedNoise();
      else
      {
         s16 tmp[735];
         for (int i = 0; i < 735; i++) tmp[i] = rand() & 0xFFFF;
         NDS::MicInputFrame(tmp, 735);
      }
   }
   else
   {
      NDS::MicInputFrame(NULL, 0);
   }

   if (current_renderer != CurrentRenderer::None)
   {
      FrameskipDiagnostics::Stats.reported = false;
      const bool software = current_renderer == CurrentRenderer::Software && !enable_opengl;
      // The previous visible line-zero sample is available before scheduling
      // this frame. A single cached 3D image cannot represent alternating scenes.
      display_period = software ? GPU::DisplayPhasePeriod() : 1;
      const bool independentAllowed = display_period == 1;
      const bool want3d = software && frameskip_has_frame && independentAllowed &&
         independent_3d_mode != FrameskipMode::Disabled && skipped_3d_frames < independent_3d_limit &&
         (independent_3d_mode == FrameskipMode::Fixed || (!recover3D && adaptive_cadence.ShouldSkip()));
      const bool fixed = software && frameskip_mode == FrameskipMode::Fixed;
      if (fixed) fixed_cadence.SetPeriod(display_period);
      const bool adaptiveAllowed = adaptive_display_recovery.MaySkip(display_period, skipped_frames != 0);
      const bool wantFull = software && frameskip_has_frame &&
         (fixed ? fixed_cadence.ShouldSkip() : skipped_frames < frameskip_limit && adaptiveAllowed &&
          (frameskip_mode == FrameskipMode::Adaptive && !recoverFull && adaptive_cadence.ShouldSkip()));
      const auto block = (wantFull && frameskip_safe && !GPU::Experimental3DFrameskip)
         ? GPU::FrameSkipBlock() : GPU::SkipBlock::None;
      const bool skip = wantFull && (!frameskip_safe || block == GPU::SkipBlock::None);
      const bool skip3d = want3d;
      if (wantFull && !skip && FrameskipDiagnostics::Enabled.load(std::memory_order_relaxed))
         ++diagnostics.blocked;
      if (wantFull && !skip)
         FrameskipDiagnostics::RecordBlock(block);
      const bool measure = software && (frameskip_mode == FrameskipMode::Adaptive ||
         independent_3d_mode == FrameskipMode::Adaptive);
      using Clock = std::chrono::steady_clock;
      const bool diagnose = FrameskipDiagnostics::Enabled.load(std::memory_order_relaxed);
      const auto start = (measure || diagnose) ? Clock::now() : Clock::time_point{};
      if (diagnose && diagnostics.start == Clock::time_point{})
         diagnostics.start = start;

      GPU::SkipFrameDrawing = skip;
      GPU::Skip3DFrame = skip3d;
      if (fixed) fixed_cadence.Advance(frameskip_limit);
      else fixed_cadence.Reset();
      const bool nextFullMaySkip = fixed ? fixed_cadence.ShouldSkip() :
         frameskip_mode != FrameskipMode::Disabled &&
         (skip ? skipped_frames + 1 : 0) < frameskip_limit;
      const bool next3DMaySkip = independentAllowed && independent_3d_mode != FrameskipMode::Disabled &&
         (skip3d ? skipped_3d_frames + 1 : 0) < independent_3d_limit;
      GPU::PreferEarly3D = software && !nextFullMaySkip && !next3DMaySkip;
      FrameskipDiagnostics::SavedRaster = false;
      FrameskipDiagnostics::CaptureRows = FrameskipDiagnostics::AvoidedThisFrame = 0;
      NDS::RunFrame();
      repeat = skip && cachedPresentation && !cursor_enabled(&input_state);
      const bool saved2D = skip && FrameskipDiagnostics::AvoidedThisFrame != 0;
      const bool saved = FrameskipDiagnostics::SavedRaster;
      recover3D = want3d && !saved;
      recoverFull = wantFull && !skip;
      if (diagnose)
      {
         FrameskipDiagnostics::Stats.skipped2D += saved2D;
         FrameskipDiagnostics::Stats.repeats += repeat;
         FrameskipDiagnostics::Stats.requested += want3d || wantFull;
         FrameskipDiagnostics::Stats.effective += saved || (skip && !coupled_3d_skip);
      }
      GPU::SkipFrameDrawing = false;
      GPU::Skip3DFrame = false;
      GPU::PreferEarly3D = false;

      const auto end = (measure || diagnose) ? Clock::now() : Clock::time_point{};
      if (measure)
      {
         const double ms = std::chrono::duration<double, std::milli>(end - start).count();
         adaptive_cadence.Observe(ms);
         // Compare actual CPU-side frame durations, including raster stalls.
         double& average = skip ? skippedMs : presentedMs;
         average = average ? average + (ms - average) / 8 : ms;
         if (skip && !saved)
            recoverFull = !saved2D || !presentedMs || presentedMs - skippedMs < 0.5;
      }
      adaptive_display_recovery.Observe(skip);
      skipped_frames = skip ? skipped_frames + 1 : 0;
      skipped_3d_frames = skip3d ? skipped_3d_frames + 1 : 0;
      frameskip_has_frame = true;

      if (diagnose)
      {
         ++diagnostics.frames;
         diagnostics.skipped += skip;
         diagnostics.emulation += end - start;
         log_frameskip_diagnostics(end);
      }
   }

   // Repeat the already converted host buffer. Cursor overlays and layout
   // changes require a fresh copy even when the DS front buffer is unchanged.
   if (repeat)
      video_cb(screen_layout_data.buffer_ptr, screen_layout_data.buffer_width,
               screen_layout_data.buffer_height, screen_layout_data.buffer_width * sizeof(uint32_t));
   else
   {
      render_frame();
      cachedPresentation = current_renderer == CurrentRenderer::Software && !enable_opengl &&
         screen_layout_data.buffer_ptr && !cursor_enabled(&input_state);
   }

   audio_callback();

   bool updated = false;
   if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated)
   {
      check_variables(false);

      struct retro_system_av_info updated_av_info;
      retro_get_system_av_info(&updated_av_info);
      environ_cb(RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO, &updated_av_info);
      cachedPresentation = false;
      clean_screenlayout_buffer(&screen_layout_data);
   }

   NDSCart_SRAMManager::Flush();
}

void Mic_FeedNoise()
{
    int sample_len = sizeof(mic_blow) / sizeof(u16);
    static int sample_pos = 0;

    s16 tmp[735];

    for (int i = 0; i < 735; i++)
    {
        tmp[i] = mic_blow[sample_pos];
        sample_pos++;
        if (sample_pos >= sample_len) sample_pos = 0;
    }

    NDS::MicInputFrame(tmp, 735);
}

static bool _handle_load_game(unsigned type, const struct retro_game_info *info)
{
   if (!info || (info->data ? (!info->size || info->size > 0x80000000u) : !info->path))
      return false;

   std::vector <std::string> required_roms = {"bios7.bin", "bios9.bin", "firmware.bin"};
   std::vector <std::string> missing_roms;

   // Check if any of the bioses / firmware files are missing
   for(std::string& rom : required_roms)
   {
      if(!Platform::LocalFileExists(rom.c_str()))
      {
         missing_roms.push_back(rom);
      }
   }

   // Abort if there are any of the required roms are missing
   if(!missing_roms.empty())
   {
      std::string msg = "Missing bios/firmware in system directory. Using FreeBIOS.";

      int i = 0;
      int len = missing_roms.size();
      for (auto missing_rom : missing_roms)
      {
         msg.append(missing_rom);
         if(len - 1 > i) msg.append(", ");
         i ++;
      }

      msg.append("\n");

      log_cb(RETRO_LOG_ERROR, msg.c_str());
   }

   strcpy(Config::BIOS7Path, "bios7.bin");
   strcpy(Config::BIOS9Path, "bios9.bin");
   strcpy(Config::FirmwarePath, "firmware.bin");
   strcpy(Config::DSiBIOS7Path, "dsi_bios7.bin");
   strcpy(Config::DSiBIOS9Path, "dsi_bios9.bin");
   strcpy(Config::DSiFirmwarePath, "dsi_firmware.bin");
   strcpy(Config::DSiNANDPath, "dsi_nand.bin");
   strcpy(Config::DSiSDPath, "dsi_sd_card.bin");

   const char *retro_username = nullptr;
   if (environ_cb(RETRO_ENVIRONMENT_GET_USERNAME, &retro_username) && retro_username)
      strlcpy(Config::FirmwareUsername, retro_username, sizeof(Config::FirmwareUsername));
   else
      strcpy(Config::FirmwareUsername, "melonDS");

   struct retro_input_descriptor desc[] = {
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT,  "Left" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP,    "Up" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN,  "Down" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "Right" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, "A" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B, "B" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT, "Select" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Start" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R, "R" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L, "L" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X, "X" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y, "Y" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2, "Make microphone noise" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2, "Swap screens" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L3, "Close lid / Touch (optional)" },
      { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R3, "Touch (press stylus)" },
       { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Touch left stick X (optional)" },
       { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Touch left stick Y (optional)" },
      { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Touch joystick X" },
      { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Touch joystick Y" },
      { 0 },
   };

   environ_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, desc);

   enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_XRGB8888;
   if (!environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt))
   {
      log_cb(RETRO_LOG_INFO, "XRGB8888 is not supported.\n");
      return false;
   }

   check_variables(true);

   log_cb(RETRO_LOG_INFO, "[melonDS-ReARMed] decoded texture cache=%d\n",
      static_cast<int>(GPU3D::DecodedTextureCacheEnabled.load(std::memory_order_relaxed)));
   log_cb(RETRO_LOG_INFO, "[melonDS-ReARMed] startup: frameskip=%d 3D_skip=%d SIMD3D=%d threaded=%d\n",
      static_cast<int>(frameskip_mode), static_cast<int>(GPU::Experimental3DFrameskip),
      static_cast<int>(GPU3D::RasterSIMD::Enabled.load(std::memory_order_relaxed)),
      static_cast<int>(video_settings.Soft_Threaded));
#if defined(__aarch64__) && defined(__ARM_NEON)
   log_cb(RETRO_LOG_INFO, "[melonDS-ReARMed] ARM64 NEON2D=%d\n", static_cast<int>(GPU2D::UseExperimentalNEON));
#endif
#ifdef JIT_ENABLED
   log_cb(RETRO_LOG_INFO, "[melonDS-ReARMed] JIT=%d fast_memory=%d\n",
      static_cast<int>(Config::JIT_Enable), static_cast<int>(Config::JIT_FastMemory));
#endif

   if (!enable_opengl && !screen_layout_data.buffer_ptr)
   {
      log_cb(RETRO_LOG_ERROR, "[melonDS-ReARMed] Could not allocate screen buffer\n");
      return false;
   }

   // Initialize the opengl state if needed
#ifdef HAVE_OPENGL
   if (enable_opengl)
      initialize_opengl();
#endif

   log_cb(RETRO_LOG_INFO, "[melonDS-ReARMed] Initializing NDS\n");
   if(!NDS::Init())
   {
      log_cb(RETRO_LOG_ERROR, "[melonDS-ReARMed] NDS initialization failed\n");
      return false;
   }

   nds_initialized = true;
   char game_name[256];
   strlcpy(game_name, info->path && *info->path ? path_basename(info->path) : "content", sizeof(game_name));
   path_remove_extension(game_name);

   save_path = std::string(retro_saves_directory) + std::string(1, PLATFORM_DIR_SEPERATOR) + std::string(game_name) + ".sav";

   log_cb(RETRO_LOG_INFO, "[melonDS-ReARMed] Initializing software renderer\n");
   GPU::InitRenderer(false);
   GPU::SetRenderSettings(false, video_settings);
   SPU::SetInterpolation(Config::AudioInterp);
   NDS::SetConsoleType(Config::ConsoleType);
   log_cb(RETRO_LOG_INFO, "[melonDS-ReARMed] Loading BIOS and firmware\n");
   Frontend::LoadBIOS();
   if (info->data)
   {
      const auto *data = static_cast<const u8*>(info->data);
      const struct retro_game_info_ext *extended = nullptr;
      if (environ_cb(RETRO_ENVIRONMENT_GET_GAME_INFO_EXT, &extended) && extended &&
          extended->persistent_data && extended->data == data && extended->size == info->size)
         rom_data = data;
      else
      {
         owned_rom.assign(data, data + info->size);
         rom_data = owned_rom.data();
      }
      rom_size = info->size;
   }
   rom_path = info->path ? info->path : "";
   log_cb(RETRO_LOG_INFO, "[melonDS-ReARMed] Loading content\n");
   if (!load_rom())
   {
      log_cb(RETRO_LOG_ERROR, "Couldn't load %s\n", rom_path.c_str());
      retro_unload_game();
      return false;
   }
   
   if (type == SLOT_1_2_BOOT)
   {
      char gba_game_name[256];
      std::string gba_save_path;
      strlcpy(gba_game_name, info[1].path && *info[1].path ? path_basename(info[1].path) : "slot2", sizeof(gba_game_name));
      path_remove_extension(gba_game_name);

      gba_save_path = std::string(retro_saves_directory) + std::string(1, PLATFORM_DIR_SEPERATOR) + std::string(gba_game_name) + ".srm";

      bool gba_loaded = false;
      if (info[1].data)
         gba_loaded = NDS::LoadGBAROM((u8*)info[1].data, info[1].size, gba_game_name, gba_save_path.c_str());
      else if (info[1].path)
         gba_loaded = NDS::LoadGBAROM(info[1].path, gba_save_path.c_str());
      if (!gba_loaded)
      {
         log_cb(RETRO_LOG_ERROR, "Couldn't load %s\n", info[1].path ? info[1].path : gba_game_name);
         retro_unload_game();
         return false;
      }
   }

   content_loaded = true;
   log_cb(RETRO_LOG_INFO, "[melonDS-ReARMed] Content initialized\n");
   return true;
}

bool retro_load_game(const struct retro_game_info *info)
{
   return _handle_load_game(0, info);
}

void retro_unload_game(void)
{
   content_loaded = false;
   if (nds_initialized) NDS::DeInit();
   reset_input_state();
   nds_initialized = false;
   current_renderer = CurrentRenderer::None;
   reset_frameskip();
   rom_data = nullptr;
   rom_size = 0;
   std::vector<u8>().swap(owned_rom);
   rom_path.clear();
}

unsigned retro_get_region(void)
{
   return RETRO_REGION_NTSC;
}

bool retro_load_game_special(unsigned type, const struct retro_game_info *info, size_t num)
{
   if (type != SLOT_1_2_BOOT || num != 2 || !info)
      return false;
   if (info[1].data && (info[1].size < 0xC0 || info[1].size > 0x2000000))
      return false;
   return _handle_load_game(type, info);
}

#define MAX_SERIALIZE_TEST_SIZE 16 * 1024 * 1024 // The current savestate is around 7MiB so 16MiB should be enough for now

size_t retro_serialize_size(void)
{
   if (!content_loaded || NDS::ConsoleType != 0) return 0;
   void* data = malloc(MAX_SERIALIZE_TEST_SIZE);
   if (!data) return 0;
   size_t size = 0;
   {
      Savestate state(data, MAX_SERIALIZE_TEST_SIZE, true);
      if (!state.Error && NDS::DoSavestate(&state) && !state.Error)
      {
         const size_t offset = state.GetOffset();
         if (state.Finish()) size = offset;
      }
   }
   free(data);
   return size;
}

bool retro_serialize(void *data, size_t size)
{
   if (!content_loaded || NDS::ConsoleType != 0 || !data || size < 16)
      return false;
   memset(data, 0, size);
   Savestate state(data, size, true);
   return !state.Error && NDS::DoSavestate(&state) && !state.Error &&
      state.GetOffset() == size && state.Finish();
}

bool retro_unserialize(const void *data, size_t size)
{
   if (!content_loaded) return false;
   if (NDS::ConsoleType == 0)
   {
      if (!data || size < 16)
         return false;
      Savestate savestate(const_cast<void*>(data), size, false);
      if (savestate.Error || !NDS::DoSavestate(&savestate) || savestate.Error)
         return false;
      reset_frameskip();

      return true;
   }
   else
   {
      log_cb(RETRO_LOG_WARN, "Savestates unsupported in DSi mode.\n");
      return false;
   }
}

void *retro_get_memory_data(unsigned type)
{
   if (type == RETRO_MEMORY_SYSTEM_RAM)
      return NDS::MainRAM;
   else
      return NULL;
}

size_t retro_get_memory_size(unsigned type)
{
   if (type == RETRO_MEMORY_SYSTEM_RAM)
      return 0x400000;
   else
      return 0;
}

void retro_cheat_reset(void)
{}

void retro_cheat_set(unsigned index, bool enabled, const char *code)
{
   if (!enabled)
      return;
   ARCode curcode;
   std::string str(code);
   char * pch =  &*str.begin();
   memcpy(curcode.Name, code, 128);
   curcode.Enabled=enabled;
   curcode.CodeLen=0;
   pch = strtok(pch, " +");
   while (pch != NULL)
   {
    curcode.Code[curcode.CodeLen]=(u32)strtol(pch, NULL, 16);
    log_cb(RETRO_LOG_INFO, "Adding Code %s (%d) \n",pch, curcode.Code[curcode.CodeLen]);
    curcode.CodeLen++;
    pch = strtok(NULL, " +");
   }
   AREngine::RunCheat(curcode);
}
