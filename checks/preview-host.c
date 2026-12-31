// SPDX-License-Identifier: AGPL-3.0-or-later
#include <stdlib.h>
// Host-only clock response model. Firmware rendering is verified separately.
#define main module_test_main
#include "beatsync-host.c"
#undef main
int main(int argc, char **argv)
{
    int ctx;
    assert(dk_module.init((dk_module_ctx *)&ctx) == DK_OK);
    assert(argc == 3);
    range=(uint32_t)strtoul(argv[1],NULL,10);
    vinyl=(uint32_t)strtoul(argv[2],NULL,10);
    assert(range>BS_PULSE && range<BS_RANGES && vinyl<=BS_AUTO);
    open_screen(NULL);
    assert(detector.music.range==range && detector.music.vinyl==vinyl);
    screen.key(NULL, DK_KEY_UP, DK_UI_KEY_DOWN);
    transport=1;
    enum { Q = 21600000 };
    uint32_t pos = 9250000;
    unsigned count = 0;
    int16_t pcm[8];
    while (fread(pcm, sizeof pcm, 1, stdin) == 1) {
        step_value = (1 + ((pos + Q/24) % (4*Q))/(Q/4)) % 16;
        for (int j = 0; j < 4; ++j) {
            write_sample(j*8, 0, pcm[2*j]);
            write_sample(j*8, 1, pcm[2*j+1]);
        }
        ++clock_blocks;
        receive(reply);
        ++count;
        if (count % 24 == 0) {
            // The UI task may run just before or after a simulated downbeat.
            // Compare every actual control change, including those between beats.
            uint32_t previous_rate = rate, prior_writes = writes;
            dk_module.tick(NULL);
            assert(writes - prior_writes <= 1);
            if (follow.guard.centre) {
                assert(bs_dist(rate, previous_rate) <= previous_rate / 50);
                assert(bs_dist(rate,follow.guard.centre) <= follow.guard.centre*3/100);
            }
        }
        unsigned last = pos/Q;
        pos = (pos + 2*rate) % (4*Q);
        if (pos/Q != last)
            printf("%u,%u,%d,%u,%u,%u,%d,%u\n", count + 5, rate, follow.owned,
                follow.guard.centre,follow.guard.coast,detector.bpm10,follow.error_ms,follow.guard.nominal);
    }
    assert(!overflow && !ferror(stdin));
    dk_module.fini(NULL);
    return 0;
}
