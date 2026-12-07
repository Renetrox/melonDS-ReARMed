/* Headless Libretro test with an original, synthetic DS cartridge. */
#include <assert.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libretro.h"

#define FRAMES 12
static const char *mode;
static const char *directory;
static bool threaded, neon, capture, safe;
static unsigned frame_number, options_seen;
static uint64_t video_hash[FRAMES], audio_hash[FRAMES];
static size_t audio_frames[FRAMES];
static uint32_t arm9_counter[FRAMES], arm7_counter[FRAMES], capture_pixel[FRAMES];

static bool environment(unsigned command, void *data)
{
    switch (command)
    {
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
        *(unsigned *)data = 2;
        return true;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
    {
        const struct retro_core_options_v2 *options = data;
        if (command == RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL)
            options = ((const struct retro_core_options_v2_intl *)data)->us;
        for (const struct retro_core_option_v2_definition *def = options->definitions; def->key; ++def)
        {
            if (!strcmp(def->key, "melonds_frameskip"))
            {
                assert(!strcmp(def->default_value, "disabled"));
                assert(!strcmp(def->values[1].value, "fixed"));
                assert(!strcmp(def->values[2].value, "adaptive"));
                options_seen |= 1;
            }
            if (!strcmp(def->key, "melonds_frameskip_limit"))
                options_seen |= 2;
            if (!strcmp(def->key, "melonds_frameskip_safe"))
                options_seen |= 4;
            if (!strcmp(def->key, "melonds_experimental_neon"))
            {
                assert(!strcmp(def->default_value, "disabled"));
                options_seen |= 8;
            }
        }
        return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE:
    {
        struct retro_variable *v = data;
        if (!strcmp(v->key, "melonds_frameskip")) v->value = mode;
        else if (!strcmp(v->key, "melonds_frameskip_safe")) v->value = safe ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_frameskip_limit")) v->value = "2";
        else if (!strcmp(v->key, "melonds_boot_directly")) v->value = "enabled";
        else if (!strcmp(v->key, "melonds_threaded_renderer")) v->value = threaded ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_experimental_neon")) v->value = neon ? "enabled" : "disabled";
        else return false;
        return true;
    }
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *(const char **)data = directory;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return *(const enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    default:
        return false;
    }
}

static uint64_t hash_bytes(uint64_t hash, const void *data, size_t size)
{
    const uint8_t *bytes = data;
    for (size_t i = 0; i < size; ++i)
        hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    return hash;
}

static void video(const void *pixels, unsigned width, unsigned height, size_t pitch)
{
    assert(pixels && width == 256 && height == 384);
    video_hash[frame_number] = hash_bytes(0, pixels, pitch * height);
}

static size_t audio(const int16_t *samples, size_t count)
{
    audio_frames[frame_number] += count;
    audio_hash[frame_number] = hash_bytes(audio_hash[frame_number], samples, count * 2 * sizeof(*samples));
    return count;
}

static void input_poll(void) {}
static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    (void)port;
    (void)device;
    (void)index;
    (void)id;
    return 0;
}

static void store32(uint8_t *where, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        where[i] = value >> (8 * i);
}

static void install_program(uint8_t *rom, unsigned header, unsigned offset, unsigned address,
                            const uint32_t *program, size_t size)
{
    store32(rom + header, offset);
    store32(rom + header + 4, address);
    store32(rom + header + 8, address);
    store32(rom + header + 12, size);
    for (size_t i = 0; i < size / sizeof(*program); ++i)
        store32(rom + offset + i * sizeof(*program), program[i]);
}

static void make_rom(uint8_t *rom)
{
    // ARM9 changes the backdrop in VBlank and counts those transitions in RAM.
    uint32_t arm9[] = {
        0xe59f0048, 0xe3a01801, 0xe5801000, // DISPCNT = 0x10000
        0xe59f2040, 0xe59f5040, 0xe3a03000, // palette, RAM, count = 0
        0xe59f603c, 0xe59f103c, 0xe1a00000, // load brightness address and build value
        0xe1c610b0,                         // store brightness
        0xe1d040b6, 0xe35400c0, 0x2afffffc, // wait for VCount < 192
        0xe1d040b6, 0xe35400c0, 0x3afffffc, // wait for VCount >= 192
        0xe2833001, 0xe1c230b0, 0xe5853000, 0xeafffff5,
        0x04000000, 0x05000000, 0x02001000, 0x0400006c, 0x00004008,
        // Optional VBlank subroutine: map VRAM A to LCDC, read the last
        // capture pixel and arm another display capture for the next frame.
        0xe59f6020, 0xe3a01080, 0xe5c61000,
        0xe59f6018, 0xe1d610b0, 0xe5851008,
        0xe59f6010, 0xe3a01102, 0xe5861000, 0xeaffffe6,
        0x04000240, 0x06800000, 0x04000064,
    };
    if (capture)
    {
        arm9[19] = 0xea000004; // branch to capture subroutine at word 25
        arm9[24] = 0x8008;     // dim instead of brighten in this fixture
    }

    // ARM7 starts a PSG tone and counts independently throughout the frame.
    const uint32_t arm7[] = {
        0xe59f002c, 0xe59f102c, 0xe5801000, // master sound control
        0xe59f0028, 0xe3a01a0f, 0xe1c010b8, // PSG channel timer
        0xe59f1020, 0xe5801000,             // PSG channel control
        0xe59f001c, 0xe3a01000, 0xe2811001, 0xe5801000, 0xeafffffc,
        0x04000500, 0x0000807f, 0x04000480, 0xe440007f, 0x02001004,
    };
    memcpy(rom, "FRAMESKIP   TSTE01", 18);
    install_program(rom, 0x20, 0x9000, 0x02004000, arm9, sizeof(arm9));
    install_program(rom, 0x30, 0x8000, 0x02008000, arm7, sizeof(arm7));
    store32(rom + 0x80, 0x20000);
    store32(rom + 0x84, 0x4000);
}

int main(int argc, char **argv)
{
    if (argc != 8)
    {
        fprintf(stderr, "Usage: %s CORE SYSTEM_DIRECTORY MODE THREADED NEON CAPTURE SAFE\n", argv[0]);
        return 2;
    }
    directory = argv[2];
    mode = argv[3];
    threaded = atoi(argv[4]);
    neon = atoi(argv[5]);
    capture = atoi(argv[6]);
    safe = atoi(argv[7]);

    void *core = dlopen(argv[1], RTLD_NOW);
    if (!core)
    {
        fprintf(stderr, "%s\n", dlerror());
        return 1;
    }
#define LOAD(name) __typeof__(&retro_##name) name = dlsym(core, "retro_" #name); assert(name)
    LOAD(set_environment);
    LOAD(set_video_refresh);
    LOAD(set_audio_sample_batch);
    LOAD(set_input_poll);
    LOAD(set_input_state);
    LOAD(init);
    LOAD(deinit);
    LOAD(load_game);
    LOAD(unload_game);
    LOAD(run);
    LOAD(get_memory_data);
#undef LOAD

    set_environment(environment);
    assert((options_seen & 7) == 7);
#if defined(__aarch64__) && defined(__ARM_NEON)
    assert(options_seen & 8);
#else
    assert(!(options_seen & 8));
#endif
    set_video_refresh(video);
    set_audio_sample_batch(audio);
    set_input_poll(input_poll);
    set_input_state(input_state);
    init();
    static uint8_t rom[0x20000];
    make_rom(rom);
    const struct retro_game_info game = {"frameskip.nds", rom, sizeof(rom), NULL};
    assert(load_game(&game));
    const uint32_t *counters = (const uint32_t *)((const uint8_t *)get_memory_data(RETRO_MEMORY_SYSTEM_RAM) + 0x1000);
    for (frame_number = 0; frame_number < FRAMES; ++frame_number)
    {
        run();
        arm9_counter[frame_number] = counters[0];
        arm7_counter[frame_number] = counters[1];
        capture_pixel[frame_number] = counters[2];
    }
    unload_game();
    deinit();
    for (unsigned i = 0; i < FRAMES; ++i)
    {
        assert(video_hash[i]);
        if (i) assert(audio_frames[i] && arm9_counter[i] && arm7_counter[i]);
        if (i >= 3 && capture) assert(capture_pixel[i] & 0x8000);
        if (i >= 3) assert(audio_hash[i]);
        printf("frame %u %u %u %u %zu %016llx %016llx\n", i, arm9_counter[i], arm7_counter[i], capture_pixel[i],
               audio_frames[i], (unsigned long long)audio_hash[i], (unsigned long long)video_hash[i]);
    }
    dlclose(core);
}
