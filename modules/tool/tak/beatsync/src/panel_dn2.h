#ifndef TAK_BEATSYNC_PANEL_DN2_H
#define TAK_BEATSYNC_PANEL_DN2_H

// DN2 1.12 logical keys. Only temporary pulses in the UI task. The
// sequencer keeps its own base colors and regains them on expiry/close.
enum { TEMPO_LED = 9, FIRST_TRIG_LED = 26, LED_TTL = 30, LED_RENEW = 8 };
enum { DARK = 0x01, RED = 0x11, GREEN = 0x21, YELLOW = 0x41, BLUE = 0x51,
       PURPLE = 0x61, WHITE = 0x71 };
static uint8_t led_last[17];
static int leds_ok;

#ifdef __m68k__
static int panel_supported(void)
{
    if (!bs_target_ok() || bs_read32(0x40132240) != 0x4feffff0 ||
        bs_read32(0x40132244) != 0x48d7003c || bs_read32(0x4013224e) != 0x401f3a14 ||
        bs_read32(0x40132276) != 0x446243c8 || bs_read32(0x40132298) != 0x466b848c ||
        bs_read32(0x401322a2) != 0x466b8456 || bs_read32(0x401322ca) != 0x4ef94000)
        return 0;
    for (unsigned key = FIRST_TRIG_LED; key < FIRST_TRIG_LED + 16; ++key)
        if (bs_read32(0x401f3a14 + 4 * key) != key - 1)
            return 0;
    return bs_read32(0x401f3a14 + 4 * TEMPO_LED) == TEMPO_LED - 1;
}
static uint32_t remaining(unsigned key)
{
    return bs_read32(0x446243c8 + 4 * (key - 1));
}
static uint8_t pulse_color(unsigned key)
{
    return *(const volatile uint8_t *)(uintptr_t)(0x466b8456 + key - 1);
}
static void pulse(unsigned key, unsigned duration, unsigned color)
{
    typedef void (*pulse_fn)(uint32_t, uint32_t, uint32_t);
    ((pulse_fn)(uintptr_t)0x40132240)(key, duration, color);
}
#else
// Host model of the stock pulse layer. No device addresses on the host.
static uint32_t led_time[54];
static uint8_t led_color[54];
static int panel_supported(void) { return 1; }
static uint32_t remaining(unsigned key) { return led_time[key]; }
static uint8_t pulse_color(unsigned key) { return led_color[key]; }
static void pulse(unsigned key, unsigned duration, unsigned color)
{
    led_time[key] = duration;
    led_color[key] = color;
}
#endif

// Slot 0 is TEMPO, slots 1..16 are the trigs. Zero releases an overlay,
// DARK masks the underlying light. Allow the stock red beat to flash.
static void light(unsigned slot, uint8_t color)
{
    if (!leds_ok || (!color && !led_last[slot]))
        return;
    unsigned key = slot ? FIRST_TRIG_LED + slot - 1 : TEMPO_LED;
    uint32_t left = remaining(key);
    uint8_t current = left ? pulse_color(key) : 0;
    if (!color) {
        if (current == led_last[slot])
            pulse(key, 0, DARK);
    } else if (!slot && current == RED) {
        return;
    } else if (current != color || left <= LED_RENEW) {
        pulse(key, LED_TTL, color);
    }
    led_last[slot] = color;
}
static void release_trigs(void)
{
    for (unsigned i = 1; i <= 16; ++i)
        light(i, 0);
}
#endif
