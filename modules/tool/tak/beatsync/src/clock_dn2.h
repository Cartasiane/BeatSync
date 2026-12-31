#ifndef TAK_BEATSYNC_CLOCK_DN2_H
#define TAK_BEATSYNC_CLOCK_DN2_H

#include <stdint.h>

// Only compare the active pattern pointer. Never dereference or modify it.
typedef struct {
    uint32_t id, tempo;
    uint16_t mutes;
} bs_pattern_state;

// Narrow adapter for the stock DN2 OS 1.12 clock. No project/pattern writes.
// The SDK has no tempo setter. Check the stock setter, source selector and
// audio ISR operands before allowing its use on this port. The setter checks
// the selected source again, and the zero notification argument avoids UI work.
#if defined(__m68k__)
static inline uint32_t bs_read32(uint32_t address)
{
    return *(const volatile uint32_t *)(uintptr_t)address;
}
static int bs_target_ok(void)
{
    return bs_read32(0x4013734c) == 0x2039402a && bs_read32(0x40137350) == 0x133004c0 &&
           bs_read32(0x4013735c) == 0x4feffff4 && bs_read32(0x40137380) == 0x132c23c2 &&
           bs_read32(0x40137384) == 0x402a132c && bs_read32(0x40027ac0) == 0x2039402a &&
           bs_read32(0x40027ac4) == 0x132c2639 && bs_read32(0x400d9c3c) == 0x42c5b964 &&
           // Active pattern, stored tempo, 16-bit mute mask and the stock
           // edit path that publishes the mask before restoring that tempo.
           bs_read32(0x400da87c) == 0x42c5b9a0 && bs_read32(0x400257b0) == 0x40287c3c &&
           bs_read32(0x4002581c) == 0x4058f888 && bs_read32(0x4003fb5e) == 0x40025816 &&
           bs_read32(0x4003fb76) == 0x4002578e;
}
static inline bs_pattern_state bs_read_pattern(void)
{
    return (bs_pattern_state){.id = bs_read32(0x42c5b9a0),
                              .tempo = bs_read32(0x40287c3c),
                              .mutes = *(const volatile uint16_t *)(uintptr_t)0x4058f888};
}
static inline uint32_t bs_internal(void)
{
    return bs_read32(0x402a1330) == 1;
}
static inline uint32_t bs_rate(void)
{
    return bs_read32(0x402a132c);
}
static inline uint8_t bs_step(void)
{
    return *(const volatile uint8_t *)(uintptr_t)0x42c5b964;
}
static void bs_set_rate(uint32_t rate)
{
    typedef void (*set_clock_fn)(uint32_t source, uint32_t tempo, uint32_t notify);
    ((set_clock_fn)(uintptr_t)0x4013735c)(0, rate, 0);
}
// OS 1.12 TransportView uses start(0) for ordinary play from stop.
// This private call is optional. Verify it independently of tempo follow.
// Never write either transport word, inject a key or invoke this from ISR.
static int bs_launch_ok(void)
{
    return bs_target_ok() && bs_read32(0x400d806a) == 0x4fefffa4 &&
           bs_read32(0x400d806e) == 0x48d77cfc && bs_read32(0x400d82ec) == 0x23c342c5 &&
           bs_read32(0x400d82f0) == 0xb99423c3 && bs_read32(0x400d8474) == 0x23c142c5 &&
           bs_read32(0x400d8478) == 0xb9184eb9 && bs_read32(0x400d86c0) == 0x203942c5 &&
           bs_read32(0x400d86c4) == 0xb99480b9 && bs_read32(0x400d86c8) == 0x42c5b918;
}
static uint32_t bs_transport(void)
{
    return bs_read32(0x42c5b994) | bs_read32(0x42c5b918);
}
static void bs_start(void)
{
    typedef void (*play_fn)(uint32_t);
    ((play_fn)(uintptr_t)0x400d806a)(0);
}
#elif defined(BS_CLOCK_TEST)
static bs_pattern_state bs_read_pattern(void);
static int bs_launch_ok(void);
static uint32_t bs_transport(void);
static void bs_start(void);
static int bs_target_ok(void);
static uint32_t bs_internal(void);
static uint32_t bs_rate(void);
static uint8_t bs_step(void);
static void bs_set_rate(uint32_t rate);
#else
static bs_pattern_state bs_read_pattern(void)
{
    return (bs_pattern_state){0};
}
static int bs_launch_ok(void)
{
    return 0;
}
static uint32_t bs_transport(void)
{
    return 0;
}
static void bs_start(void)
{
}
static int bs_target_ok(void)
{
    return 0;
}
static uint32_t bs_internal(void)
{
    return 0;
}
static uint32_t bs_rate(void)
{
    return 0;
}
static uint8_t bs_step(void)
{
    return 0;
}
static void bs_set_rate(uint32_t rate)
{
    (void)rate;
}
#endif

// On a normal 16-step DN2 track, the running cursor wraps 15, 0, 1.
// The follower uses 1..16 and reserves zero for an idle cursor. Check
// the transport only at zero, before the audio block enters the queue.
static inline uint8_t bs_pattern_step(void)
{
    uint8_t raw = bs_step();
    return !raw && bs_transport() == 1 ? 16 : raw;
}
#endif
