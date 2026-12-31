// SPDX-License-Identifier: AGPL-3.0-or-later
// BeatSync UI-task preview. The same detector and controller run on a simulated
// straight, 16-step transport. The browser has no instrument memory or audio sink.
#include <stdint.h>
#include <stddef.h>
#define BS_CLOCK_TEST 1
#include "live.h"

void *memset(void *dst, int ch, size_t n)
{
    unsigned char *a = dst;
    while (n--) *a++ = (unsigned char)ch;
    return dst;
}
void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *a = dst;
    const unsigned char *b = src;
    while (n--) *a++ = *b++;
    return dst;
}

enum { Q = 21600000, TICK = 24, BLOCKS = 1500 * 120, ROWS = 640 };
static bs_detector detector;
static bs_follow follow;
static bs_bar bar;
static uint32_t rate, pos, elapsed;
static uint8_t step, cursors[TICK];
static bs_block input[BLOCKS];
static int32_t events[ROWS][8];

static uint32_t bs_rate(void) { return rate; }
static void bs_set_rate(uint32_t bpm) { rate = bpm; }
static int bs_target_ok(void) { return 1; }
static bs_pattern_state bs_read_pattern(void) { return (bs_pattern_state){0}; }
static uint32_t bs_internal(void) { return 1; }
static uint8_t bs_step(void) { return step; }
static int bs_launch_ok(void) { return 0; }
static uint32_t bs_transport(void) { return 1; }
static void bs_start(void) {}

uintptr_t samples(void) { return (uintptr_t)input; }
uintptr_t output(void) { return (uintptr_t)events; }

// Subsequent pages may only begin on a full UI interval. The 120-second
// pages contain exactly 7500 such intervals, including the very last block.
unsigned advance(unsigned blocks)
{
    if (!blocks || blocks > BLOCKS || elapsed % TICK || !rate) return 0;
    unsigned count = 0;
    for (unsigned n = 0; n < blocks; ++n) {
        // The running DN2 reports 15, 0, 1 across the pattern boundary.
        step = (1 + ((pos + Q / 24) % (4 * Q)) / (Q / 4)) % 16;
        cursors[n % TICK] = bs_pattern_step();
        if ((n + 1) % TICK == 0) {
            detector.music.acquiring = !follow.classic && !follow.guard.anchored;
            detector.music.manual_phase = follow.flip || follow.trim_ms;
            for (unsigned j = n + 1 - TICK; j <= n; ++j) {
                // No pattern recalls in this model. Use the captured cursor
                // at each input block, exactly as in module.c.
                uint8_t cursor = cursors[j % TICK];
                bs_process(&detector, &input[j]);
                if (detector.time % 15 == 0) bs_bar_tick(&bar, &detector);
                bs_follow_block(&follow, &detector, cursor);
            }
        }
        unsigned last = pos / Q;
        pos = (pos + 2 * rate) % (4 * Q);
        if (pos / Q != last) {
            if (count == ROWS) return 0;
            int32_t *row = events[count++];
            row[0] = elapsed + n + 1 + 5;
            row[1] = rate;
            row[2] = follow.owned;
            row[3] = follow.guard.centre;
            row[4] = follow.guard.coast;
            row[5] = detector.bpm10;
            row[6] = follow.error_ms;
            row[7] = follow.guard.nominal;
        }
    }
    elapsed += blocks;
    return count;
}

unsigned simulate(unsigned blocks, unsigned range, unsigned tracking)
{
    if (!blocks || blocks > BLOCKS || range == BS_PULSE ||
        range >= BS_RANGES || tracking > BS_AUTO) return 0;
    bs_reset(&detector, BS_STEREO);
    detector.music.range = range;
    detector.music.vinyl = tracking;
    follow = (bs_follow){0};
    bar = (bs_bar){0};
    rate = 14400; // 120 BPM
    pos = 9250000;
    step = elapsed = 0;
    if (!bs_arm(&follow)) return 0;
    return advance(blocks);
}
