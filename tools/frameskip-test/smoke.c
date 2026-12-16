/* Headless Libretro test with an original, synthetic DS cartridge. */
#include <assert.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "libretro.h"

#ifndef FRAMES
#define FRAMES 12
#endif
static const char *mode;
static const char *directory;
static bool threaded, neon, safe, experiment, diagnostics, simd, lifecycle, jit, fast_memory;
static unsigned capture;
static unsigned frame_number, options_seen;
static unsigned rtc_offset;
static uint64_t video_hash[FRAMES], audio_hash[FRAMES];
static size_t audio_frames[FRAMES];
static uint32_t arm9_counter[FRAMES], arm7_counter[FRAMES], capture_pixel[FRAMES];

#ifdef MELONDS_TEST_EPOCH
// Export with -rdynamic to give dlopen'ed cores the same RTC and RNG seed.
// Keep steady_clock untouched, including the renderer wait measurements.
time_t time(time_t *out)
{
    time_t now = (time_t)MELONDS_TEST_EPOCH + (rtc_offset + frame_number) / 60;
    if (out) *out = now;
    return now;
}
#endif

static const char *skip_limit(void)
{
    const char *limit = getenv("MELONDS_TEST_LIMIT");
    return limit ? limit : "2";
}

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
            if (!strcmp(def->key, "melonds_rearmed_frameskip"))
            {
                assert(!strcmp(def->default_value, "disabled"));
                assert(!strcmp(def->values[1].value, "fixed"));
                assert(!strcmp(def->values[2].value, "adaptive"));
                options_seen |= 1;
            }
            if (!strcmp(def->key, "melonds_rearmed_frameskip_limit"))
                options_seen |= 2;
            if (!strcmp(def->key, "melonds_rearmed_frameskip_safe"))
                options_seen |= 4;
            if (!strcmp(def->key, "melonds_rearmed_experimental_3d_frameskip"))
            {
                assert(!strcmp(def->default_value, "disabled"));
                options_seen |= 16;
            }
            if (!strcmp(def->key, "melonds_rearmed_experimental_simd_rasterizer"))
            {
                assert(!strcmp(def->default_value, "disabled"));
                options_seen |= 32;
            }
            if (!strcmp(def->key, "melonds_rearmed_experimental_neon"))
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

        if (!strcmp(v->key, "melonds_jit_enable") && jit) v->value = "enabled";
        else if (!strcmp(v->key, "melonds_jit_fast_memory") && fast_memory) v->value = "enabled";
        else if (!strcmp(v->key, "melonds_frameskip")) v->value = mode;
        else if (!strcmp(v->key, "melonds_frameskip_safe")) v->value = safe ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_frameskip_limit")) v->value = skip_limit();
        else if (!strcmp(v->key, "melonds_boot_directly")) v->value = "enabled";
        else if (!strcmp(v->key, "melonds_threaded_renderer")) v->value = threaded ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_experimental_3d_frameskip")) v->value = experiment ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_frameskip_diagnostics")) v->value = diagnostics ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_experimental_simd_rasterizer")) v->value = simd ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_experimental_neon")) v->value = neon ? "enabled" : "disabled";

        if (!strcmp(v->key, "melonds_rearmed_jit_enable")) v->value = jit ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_rearmed_jit_fast_memory")) v->value = fast_memory ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_rearmed_touch_mode") || !strcmp(v->key, "melonds_touch_mode")) v->value = "disabled";
        else if (!strcmp(v->key, "melonds_rearmed_raster_workers")) v->value = getenv("MELONDS_WORKERS") ? getenv("MELONDS_WORKERS") : "1";
        else if (!strcmp(v->key, "melonds_rearmed_frameskip")) v->value = mode;
        else if (!strcmp(v->key, "melonds_rearmed_frameskip_safe")) v->value = safe ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_rearmed_frameskip_limit")) v->value = skip_limit();
        else if (!strcmp(v->key, "melonds_rearmed_boot_directly")) v->value = "enabled";
        else if (!strcmp(v->key, "melonds_rearmed_decoded_texture_cache") && getenv("MELONDS_TEST_CACHE")) v->value = "enabled";
        else if (!strcmp(v->key, "melonds_rearmed_threaded_renderer")) v->value = threaded ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_rearmed_experimental_3d_frameskip")) v->value = experiment ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_rearmed_frameskip_diagnostics")) v->value = diagnostics ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_rearmed_3d_frameskip_mode"))
        {
            const char *independent = getenv("MELONDS_TEST_3D_MODE");
            v->value = independent ? independent : "disabled";
        }
        else if (!strcmp(v->key, "melonds_rearmed_3d_frameskip_limit")) v->value = skip_limit();
        else if (!strcmp(v->key, "melonds_rearmed_experimental_simd_rasterizer")) v->value = simd ? "enabled" : "disabled";
        else if (!strcmp(v->key, "melonds_rearmed_experimental_neon")) v->value = neon ? "enabled" : "disabled";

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

#ifdef AUDIO_BENCH
#ifdef WALL_BENCH
#define BENCH_CLOCK CLOCK_MONOTONIC
#else
#define BENCH_CLOCK CLOCK_PROCESS_CPUTIME_ID
#endif
static uint64_t cpu_ns(void)
{
    struct timespec t;
    assert(clock_gettime(BENCH_CLOCK, &t) == 0);
    return t.tv_sec * UINT64_C(1000000000) + t.tv_nsec;
}
static uint64_t elapsed, hashing;
#endif

static void video(const void *pixels, unsigned width, unsigned height, size_t pitch)
{
    if (lifecycle && !pixels) return;
    assert(pixels && width == 256 && height == 384);
#ifdef AUDIO_BENCH
    uint64_t start = cpu_ns();
#endif
    if (getenv("MELONDS_SNAPSHOTS") && !(frame_number % 120)) {
        char name[1024];
        snprintf(name, sizeof(name), "%s/%05u.bgra", directory, frame_number);
        FILE *snapshot = fopen(name, "wb");
        assert(snapshot && fwrite(pixels, pitch, height, snapshot) == height);
        fclose(snapshot);
    }
    video_hash[frame_number] = hash_bytes(0, pixels, pitch * height);
#ifdef AUDIO_BENCH
    hashing += cpu_ns() - start;
#endif
}

static size_t audio(const int16_t *samples, size_t count)
{
    audio_frames[frame_number] += count;
#ifdef AUDIO_BENCH
    uint64_t start = cpu_ns();
#endif
    audio_hash[frame_number] = hash_bytes(audio_hash[frame_number], samples, count * 2 * sizeof(*samples));
#ifdef AUDIO_BENCH
    hashing += cpu_ns() - start;
#endif
    return count;
}

static void input_poll(void) {}
static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    if (!port && device == RETRO_DEVICE_JOYPAD && getenv("MELONDS_KART_INPUT") &&
        frame_number > 230 && frame_number < 1750 && frame_number % 30 < 5)
        return id == RETRO_DEVICE_ID_JOYPAD_MASK ? (1 << RETRO_DEVICE_ID_JOYPAD_A) : id == RETRO_DEVICE_ID_JOYPAD_A;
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
        0xe59f0048, 0xe3a01801, 0xeb000022, // call 3D setup (word 38)
        0xe59f2040, 0xe59f5040, 0xe3a03000, // palette, RAM, count = 0
        0xe59f603c, 0xe59f103c, 0xe1a00000, // load brightness address and build value
        0xe1c610b0,                         // store brightness
        0xe1d040b6, 0xe35400c0, 0x2afffffc, // wait for VCount < 192
        0xe1d040b6, 0xe35400c0, 0x3afffffc, // wait for VCount >= 192
        0xe2833001, 0xeb000037, 0xe5853000, 0xeafffff5, // call color update (word 74)
        0x04000000, 0x05000000, 0x02001000, 0x0400006c, 0x00004008,
        // Optional VBlank subroutine: map VRAM A to LCDC, read the last
        // capture pixel and arm another display capture for the next frame.
        0xe59f6020, 0xe3a01080, 0xe5c61000,
        0xe59f6018, 0xe1d610b0, 0xe5851008,
        0xe59f6010, 0xe59f10cc, 0xe5861000, 0xeaffffe6,
        0x04000240, 0x06800000, 0x04000064,
        // Word 38. Enable 3D on BG0, set the viewport and submit a green triangle.
        0xe3811008, 0xe3811c01, 0xe5801000,
        0xe59f6034, 0xe59f1034, 0xe1c610b0, // POWCNT1
        0xe59f6030, 0xe59f1030, 0xe5861000, // viewport 0,0 to 255,191
        0xe59f602c, 0xe28f702c, 0xe3a0800d, // GXFIFO, data pointer and word count
        0xe4971004, 0xe5861000, 0xe2588001, 0x1afffffb,
        0xe12fff1e, 0xe1a00000,
        0x04000304, 0x0000820f, 0x04000580, 0xbfff0000, 0x04000400,
        0x40292000, 0x03e0, 0x001f00c0, 0,
        0x41232323, 0xf800f800, 0, 0xf8000800, 0, 0x08000000, 0,
        0x50, 0,
        // Word 74. Change the opaque clear color on odd VBlanks only,
        // so a discarded changed frame can be followed by an identical one.
        0xe1c230b0, 0xe3130001, 0x012fff1e,
        0xe59f6010, 0xe59f1010, 0xe1811003, 0xe5861000, 0xe12fff1e,
        0xe1a00000, 0x04000350, 0x001f0000, 0x81300000,
        // Wait until VCount 0 before arming a 3D-only display capture.
        0xe1d040b6, 0xe3540000, 0x1afffffc, 0xe5861000, 0xeaffffae,
        // Word 91. Optional alternate-screen fixture: update the backdrop
        // and change POWCNT1 bit 15 at each VBlank, keeping both engines on.
        0xe1a0900e, 0xebffffec, // save caller LR; call original color update (word 74)
        0xe59f6010, 0xe59f1010, 0xe3130001,
        0x13811902, 0xe1c610b0, 0xe12fff19, // return via saved r9
        0x04000304, 0x0000020f,
    };
    if (getenv("MELONDS_TEST_PHASE_SWAP"))
        arm9[17] = 0xeb000048; // BL from word 17 to word 91
    if (capture)
    {
        arm9[19] = 0xea000004; // branch to capture subroutine at word 25
        if (capture == 2)
            arm9[33] = 0xea000033; // branch to late capture at word 86
        // Exercise short captures and the source selector independently.
        if (capture == 3) arm9[85] = 0x80100000; // composited A, 64 rows
        if (capture == 4) arm9[85] = 0xa1100000; // B only, ignore raw A bit
        if (capture == 5) arm9[85] = 0xc1200010; // raw A blended with B, 128 rows
        if (capture == 6) {
            arm9[85] = 0x80200000; // composited A without 3D
            arm9[38] = 0xe1a00000; // leave BG0 in 2D mode
        }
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
    if (argc < 8 || argc > 10)
    {
        fprintf(stderr, "Usage: %s CORE SYSTEM_DIRECTORY MODE THREADED NEON CAPTURE SAFE [EXPERIMENTAL_3D [SIMD]]\n", argv[0]);
        return 2;
    }
    directory = argv[2];
    mode = argv[3];
    threaded = atoi(argv[4]);
    neon = atoi(argv[5]);
    capture = atoi(argv[6]);
    safe = atoi(argv[7]);
    lifecycle = getenv("MELONDS_TEST_CYCLES") != NULL;
    fast_memory = getenv("MELONDS_TEST_FAST_MEMORY") != NULL;
    jit = fast_memory || getenv("MELONDS_TEST_JIT") != NULL;
    diagnostics = argc >= 9;
    simd = argc == 10 && atoi(argv[9]);
    experiment = diagnostics && atoi(argv[8]);

    void *core = dlopen(argv[1], RTLD_NOW);
    if (!core)
    {
        fprintf(stderr, "%s\n", dlerror());
        return 1;
    }
#define LOAD(name) __typeof__(&retro_##name) name = dlsym(core, "retro_" #name); assert(name)
    LOAD(get_system_info);
    struct retro_system_info identity = {0};
    get_system_info(&identity);
    assert(identity.library_name && !strcmp(identity.library_name, "melonDS-ReARMed"));
    LOAD(set_environment);
    LOAD(set_video_refresh);
    LOAD(set_audio_sample_batch);
    LOAD(set_input_poll);
    LOAD(set_input_state);
    LOAD(init);
    LOAD(deinit);
    LOAD(load_game);
    LOAD(unload_game);
    LOAD(load_game_special);
    LOAD(reset);
    LOAD(serialize_size);
    LOAD(serialize);
    LOAD(unserialize);
    LOAD(run);
    LOAD(get_memory_data);
#undef LOAD

    set_environment(environment);
    if (!lifecycle) assert((options_seen & 55) == 55);
#if defined(__aarch64__) && defined(__ARM_NEON)
    if (!lifecycle) assert(options_seen & 8);
#else
    assert(!(options_seen & 8));
#endif
    set_video_refresh(video);
    set_audio_sample_batch(audio);
    set_input_poll(input_poll);
    set_input_state(input_state);
    static uint8_t rom[0x20000];
    make_rom(rom);
    if (lifecycle)
    {
        const char *path = getenv("MELONDS_TEST_ROM");
        const char *baseline = getenv("MELONDS_TEST_ORIGINAL");
        int cycles = atoi(getenv("MELONDS_TEST_CYCLES"));
        assert(cycles > 0);
        for (int cycle = 0; cycle < cycles; ++cycle)
        {
            set_environment(environment);
            init();
            if (!baseline)
            {
                const struct retro_game_info truncated = {"short.nds", rom, 8, NULL};
                assert(!load_game(&truncated));
                assert(!load_game_special(1, &truncated, 1));
            }

            FILE *file = path ? fopen(path, "rb") : NULL;
            assert(!path || file);
            size_t length = sizeof(rom);
            if (file)
            {
                assert(fseek(file, 0, SEEK_END) == 0);
                long file_size = ftell(file);
                assert(file_size > 0);
                length = (size_t)file_size;
                rewind(file);
            }
            uint8_t *transient = malloc(length);
            assert(transient);
            if (file)
            {
                assert(fread(transient, 1, length, file) == length);
                fclose(file);
            }
            else
                memcpy(transient, rom, length);
            const struct retro_game_info content = {path ? path : "frameskip.nds", transient, length, NULL};
            assert(load_game(&content));
            if (!baseline)
            {
                free(transient);
                reset();
            }
#ifdef AUDIO_BENCH
            if (!getenv("MELONDS_COLD_BOOT")) {
                const char *state_path = getenv("AUDIO_STATE");
                assert(state_path);
                if (getenv("AUDIO_PREPARE"))
                {
                    // Warm up once, keeping callback indices inside their arrays.
                    for (rtc_offset = 0; rtc_offset < 1350; ++rtc_offset) run();
                    size_t bytes = serialize_size();
                    void *state = malloc(bytes);
                    assert(bytes && state && serialize(state, bytes));
                    FILE *save = fopen(state_path, "wb");
                    assert(save && fwrite(state, 1, bytes, save) == bytes);
                    fclose(save);
                    free(state);
                    unload_game();
                    deinit();
                    return 0;
                }
                FILE *save = fopen(state_path, "rb");
                assert(save && !fseek(save, 0, SEEK_END));
                long bytes = ftell(save);
                assert(bytes > 0);
                rewind(save);
                void *state = malloc(bytes);
                assert(state && fread(state, 1, bytes, save) == (size_t)bytes);
                fclose(save);
                rtc_offset = 1350;
                assert(unserialize(state, bytes));
                free(state);
            }
            hashing = elapsed = 0;
#endif
            for (frame_number = 0; frame_number < FRAMES; ++frame_number)
            {
                audio_frames[frame_number] = 0;
                audio_hash[frame_number] = 0;
                video_hash[frame_number] = 0;
#ifdef AUDIO_BENCH
                uint64_t start = cpu_ns();
#endif
                run();
#ifdef AUDIO_BENCH
                elapsed += cpu_ns() - start;
                if (frame_number + 1 == FRAMES)
                    fprintf(stderr, BENCH_CLOCK == CLOCK_MONOTONIC ? "wall_ns %llu\n" : "cpu_ns %llu\n", (unsigned long long)(elapsed - hashing));
#endif
                printf("cycle %d frame %u %zu %016llx %016llx\n", cycle, frame_number,
                       audio_frames[frame_number], (unsigned long long)audio_hash[frame_number],
                       (unsigned long long)video_hash[frame_number]);
            }
            unload_game();
            if (baseline) free(transient);
            deinit();
        }
        dlclose(core);
        return 0;
    }
    init();
    const struct retro_game_info game = {"frameskip.nds", rom, sizeof(rom), NULL};
    assert(load_game(&game));
    const bool probe_serialize = getenv("MELONDS_TEST_SERIALIZE") != NULL;
    const bool roundtrip = getenv("MELONDS_TEST_ROUNDTRIP") != NULL;
    void *saved = NULL;
    size_t saved_size = 0;
    uint32_t saved9 = 0, saved7 = 0;
    const uint32_t *counters = (const uint32_t *)((const uint8_t *)get_memory_data(RETRO_MEMORY_SYSTEM_RAM) + 0x1000);
    for (frame_number = 0; frame_number < FRAMES; ++frame_number)
    {
        if (diagnostics && frame_number == FRAMES - 1)
            nanosleep(&(struct timespec){.tv_sec = 1}, NULL);
        run();
        if (probe_serialize && frame_number == 3)
        {
            const size_t size = serialize_size();
            void *state = malloc(size);
            assert(size && state && serialize(state, size));
            free(state);
            const uint8_t invalid[16] = {0};
            assert(!unserialize(invalid, sizeof(invalid)));
        }
        if (roundtrip && frame_number == 3)
        {
            saved_size = serialize_size();
            saved = malloc(saved_size);
            assert(saved_size && saved && serialize(saved, saved_size));
            saved9 = counters[0]; saved7 = counters[1];
        }
        if (roundtrip && frame_number == 4)
        {
            assert(counters[0] != saved9 && counters[1] != saved7);
            assert(unserialize(saved, saved_size));
            assert(counters[0] == saved9 && counters[1] == saved7);
            free(saved); saved = NULL;
            audio_frames[frame_number] = 0;
            audio_hash[frame_number] = 0;
            video_hash[frame_number] = 0;
            run();
            assert(counters[0] != saved9 && counters[1] != saved7);
        }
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
        if (i >= 3 && capture == 4) assert(capture_pixel[i] == 0);
        else if (i >= 3 && capture) assert(capture_pixel[i] & 0x8000);
        if (i >= 3) assert(audio_hash[i]);
        printf("frame %u %u %u %u %zu %016llx %016llx\n", i, arm9_counter[i], arm7_counter[i], capture_pixel[i],
               audio_frames[i], (unsigned long long)audio_hash[i], (unsigned long long)video_hash[i]);
    }
    dlclose(core);
}
