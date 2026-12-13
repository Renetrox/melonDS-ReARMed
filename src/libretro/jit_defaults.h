#ifndef MELONDS_REARMED_LIBRETRO_JIT_DEFAULTS_H
#define MELONDS_REARMED_LIBRETRO_JIT_DEFAULTS_H

// Orange Pi 4A: JIT works in native KMS/TTY with Fast Memory disabled.
// Keep explicit opt-in available; the underlying incompatibility is unresolved.
#if defined(__aarch64__) || defined(_M_ARM64)
#define MELONDS_REARMED_FAST_MEMORY_DEFAULT 0
#define MELONDS_REARMED_FAST_MEMORY_DEFAULT_STRING "disabled"
#else
#define MELONDS_REARMED_FAST_MEMORY_DEFAULT 1
#define MELONDS_REARMED_FAST_MEMORY_DEFAULT_STRING "enabled"
#endif

#endif
