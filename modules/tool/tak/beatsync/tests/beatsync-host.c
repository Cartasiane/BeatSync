#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define BS_CLOCK_TEST
#include "../src/module.c"

static uint32_t rate = 14400, mode = 1, compatible = 1, writes = 0;
static uint8_t step_value;
static bs_pattern_state pattern;
static bs_pattern_state bs_read_pattern(void)
{
    return pattern;
}
static uint32_t transport, launches;
static int bs_launch_ok(void)
{
    return compatible;
}
static uint32_t bs_transport(void)
{
    return transport;
}
static void bs_start(void)
{
    assert(!transport && compatible && mode == 1 && follow.armed);
    ++launches;
    transport = 1;
}
static int bs_target_ok(void)
{
    return compatible;
}
static uint32_t bs_rate(void)
{
    return rate;
}
static uint8_t bs_step(void)
{
    return step_value;
}
static uint32_t bs_internal(void)
{
    return mode == 1;
}
static void bs_set_rate(uint32_t v)
{
    assert(mode == 1 && compatible && v >= 3600 && v <= 36000);
    ++writes;
    rate = v;
}

// Drive the registered interrupt and UI callbacks using a synthetic 1.12 reply.
static unsigned alerts;
int32_t dk_ui_toast(dk_ui *handle, const char *message)
{
    assert(handle && background && message && strlen(message) <= DK_UI_TOAST);
    ++alerts;
    return DK_OK;
}
static dk_ui_settings_open_fn *open_screen;
static dk_shortcuts_action_fn *open_combo;
int32_t dk_shortcuts_open(dk_module_ctx *ctx, dk_shortcuts **out)
{
    *out = (dk_shortcuts *)ctx;
    return DK_OK;
}
int32_t dk_shortcuts_bind(dk_shortcuts *sc, const dk_shortcut_def *def, dk_shortcuts_action_fn *on,
                          dk_shortcuts_action_fn *off, void *arg)
{
    assert(sc && !strcmp(def->label, "Open BeatSync") && on && !off && !arg);
    open_combo = on;
    return DK_OK;
}
static dk_ui_view_desc screen;
static void (*receive)(const volatile uint16_t *);
static int defer_close, attaches, fail_open;
static uint32_t clock_blocks;
static uint16_t reply[0xacc / 2];

uint32_t dk_time_blocks(void)
{
    return clock_blocks;
}
int32_t dk_ui_open(dk_module_ctx *ctx, dk_ui **out)
{
    *out = (dk_ui *)ctx;
    return DK_OK;
}
int32_t dk_dsp_link_open(dk_module_ctx *ctx, dk_dsp_link **out)
{
    *out = (dk_dsp_link *)ctx;
    return DK_OK;
}
int32_t dk_dsp_link_set_tick(dk_dsp_link *dl, uint8_t *fn)
{
    assert(dl);
    if (fn)
        ++attaches;
    receive = (void (*)(const volatile uint16_t *))fn;
    return DK_OK;
}
int32_t dk_ui_settings_row(dk_ui *handle, const char *name, dk_ui_settings_open_fn *fn, void *arg)
{
    assert(handle && !strcmp(name, "BEATSYNC") && !arg);
    open_screen = fn;
    return DK_OK;
}
dk_ui_view *dk_ui_view_open(dk_ui *handle, const dk_ui_view_desc *desc)
{
    if (fail_open)
        return NULL;
    screen = *desc;
    return (dk_ui_view *)handle;
}
void dk_ui_view_close(dk_ui_view *v)
{
    assert(v);
    if (!defer_close)
        screen.closed(NULL);
}

static void write_sample(int frame, int channel, int value)
{
    // Overwitch USB audio offsets 134 and 137, less the 56-byte SSI prefix.
    uint8_t *p = (uint8_t *)reply + 0x1c + frame * 84 + (134 - 56) + channel * 3;
    p[0] = (uint16_t)value >> 8;
    p[1] = (uint8_t)value;
    p[2] = 0x53;
}

static void feed(int bpm, unsigned blocks, int left, int right, int omit)
{
    const double tau = 6.283185307179586;
    unsigned seed = 7;
    for (unsigned b = 0; b < blocks; ++b) {
        for (int i = 0; i < 32; ++i) {
            double t = (b * 32 + i) / 48000.0;
            double beats = t * bpm / 60.0;
            double since = bpm ? (beats - floor(beats)) * 60 / bpm : 0;
            seed = seed * 1664525u + 1013904223u;
            double noise = (int)(seed >> 16) - 32768;
            double kick = 0;
            if (bpm && (!omit || (int)beats % 7 != 5))
                kick = 19000 * exp(-since * 22) * sin(tau * 64 * t);
            double hat = bpm ? 0.18 * exp(-fmod(beats + 0.5, 1.0) * 45) : 0;
            int sample = (int)(kick + noise * (0.0004 + hat));
            write_sample(i, 0, left * sample);
            write_sample(i, 1, right * sample);
        }
        receive(reply);
        ++clock_blocks;
        if (b % 32 == 0)
            dk_module.tick(NULL);
    }
    dk_module.tick(NULL);
}

// Exercise the adaptive filter outside the main stress suite's 55 Hz case.
static void test_background_and_random_hits(void)
{
    const double tau = 6.283185307179586;
    for (int mode = 0; mode < 3; ++mode) {
        screen.key(NULL, DK_KEY_YES, DK_UI_KEY_DOWN);
        uint32_t next = 0, start = 0, seed = 4129;
        for (uint32_t b = 0; b < 20 * BS_RATE; ++b) {
            if (b == next) {
                start = b;
                seed = seed * 1664525u + 1013904223u;
                next += mode == 2 ? 330 + seed % 840 : 750;
            }
            for (int j = 0; j < BS_SAMPLES; ++j) {
                double t = (b + j / 4.0) / BS_RATE;
                double age = t - (double)start / BS_RATE;
                double sample = 16000 * exp(-age * 24) * sin(tau * 71 * age);
                if (mode == 0)
                    sample += 8000 * sin(tau * 49 * t);
                if (mode == 1) {
                    double offbeat = age - 0.25;
                    if (offbeat >= 0)
                        sample += 9500 * exp(-offbeat * 18) * sin(tau * 93 * offbeat);
                }
                write_sample(j * 8, 0, (int)sample);
                write_sample(j * 8, 1, -(int)sample);
            }
            receive(reply);
            ++clock_blocks;
            if (b % 30 == 29) {
                dk_module.tick(NULL);
                if (mode == 2)
                    assert(!detector.bpm10);
                else if (b >= 5 * BS_RATE)
                    assert(detector.bpm10 >= 1195 && detector.bpm10 <= 1205);
            }
        }
    }
}

// Software plant for long runs. The coupled PCM test measures the actual
// firmware, including offsets that this idealized cursor cannot model.
static void follow_run(int bpm, int seconds)
{
    enum { QUARTER = 21600000 };
    uint32_t pos = 9250000;
    uint32_t ref = 0;
    uint32_t since = 0;
    int measured = 0;
    unsigned quarter = 0;
    double worst = 0;
    screen.key(NULL, DK_KEY_YES, DK_UI_KEY_DOWN);
    screen.key(NULL, DK_KEY_UP, DK_UI_KEY_DOWN);
    assert(follow.armed);
    transport = 1;
    for (int b = 0; b < seconds * BS_RATE; ++b) {
        step_value = (1 + 4 * quarter + (pos + QUARTER / 24) / (QUARTER / 4)) % 16;
        for (int i = 0; i < BS_SAMPLES; ++i) {
            double t = (since * BS_SAMPLES + i) / 6000.;
            int sample = t < .15 ? (int)(16000 * exp(-24 * t) * sin(6.28318530718 * 60 * t)) : 0;
            write_sample(i * 8, 0, sample);
            write_sample(i * 8, 1, -sample);
        }
        ++clock_blocks;
        receive(reply);
        if (b % 24 == 23)
            dk_module.tick(NULL);
        // Cross repeated pattern wraps while hidden. The time and the
        // pending blocks must survive both changes of view.
        if (b == 10 * BS_RATE || b == 25 * BS_RATE) {
            assert(follow.owned && follow.armed);
            screen.key(NULL, DK_KEY_NO, DK_UI_KEY_DOWN);
            assert(background && !view && receive);
        }
        if (b == 20 * BS_RATE || b == seconds * BS_RATE - 1) {
            assert(background && follow.owned && follow.armed);
            int before = attaches;
            uint32_t time = detector.time, pending = produced - consumed, current = rate;
            open_screen(NULL);
            assert(view && !background && receive && attaches == before);
            assert(time == detector.time && pending == produced - consumed && current == rate);
        }
        ref += 240 * bpm;
        pos += rate * 2;
        ++since;
        if (ref >= QUARTER) {
            ref -= QUARTER;
            since = 0;
        }
        if (pos >= QUARTER) {
            pos -= QUARTER;
            quarter = (quarter + 1) % 4;
            if (b > BS_RATE * 15) {
                double offset = remainder((double)ref, QUARTER) * 60000. / ((double)bpm * QUARTER);
                worst = fmax(worst, fabs(offset));
                ++measured;
            }
        }
    }
    dk_module.tick(NULL);
    printf("Software clock %d BPM, %d s, %d measured beats, worst %.3f ms\n", bpm, seconds,
           measured, worst);
    assert(follow.owned && worst < 10 && abs(measured - (seconds - 15) * bpm / 60) <= 1);
    screen.key(NULL, DK_KEY_DOWN, DK_UI_KEY_DOWN);
    transport = step_value = 0;
    assert(rate == 14400 && !follow.armed);
}

static void test_pattern_cursor(void)
{
    assert(!follow.armed && !transport);
    step_value = 0;
    assert(bs_pattern_step() == 0);
    assert(bs_arm(&follow));
    uint32_t before = writes;
    for (int i = 0; i <= 17; ++i) {
        transport = i != 0;
        step_value = i % 16;
        receive(reply);
        uint8_t expected = i == 16 ? 16 : i % 16;
        assert(cursor[(produced - 1) % QUEUE] == expected);
    }
    // A stop after the interrupt must not change the queued last step.
    transport = step_value = 0;
    receive(reply);
    assert(!cursor[(produced - 1) % QUEUE] && cursor[(produced - 3) % QUEUE] == 16);
    assert(writes == before);
    reset();
}

static void restore_tests(void)
{
    // The temporary correction is allowed in either direction. A weak
    // input must continue to hold the musical rate, without learning it
    // from the temporarily boosted clock. No changes in the ISR.
    bs_detector silent = {0};
    silent.music.range = BS_SMART;
    for (int start = 90; start <= 210; start += 120) {
        for (int samples = 0; samples <= MAX_PER_TICK; ++samples) {
            rate = (uint32_t)start * 120;
            bs_follow f = {.saved = rate,
                           .written = 21600,
                           .armed = 1,
                           .owned = 1,
                           .previous = 16,
                           .restored = (uint8_t)samples};
            f.guard.centre = f.guard.nominal = 21600;
            int span = samples > 0 ? samples - 1 : 0;
            int change = (21600 - (int)rate) * span / (1500 - span);
            if (change > 432)
                change = 432;
            if (change < -432)
                change = -432;
            for (int i = 0; i < 5; ++i) {
                bs_follow_block(&f, &silent, (uint8_t)(1 + 4 * (i % 4)));
                assert(f.owned && f.armed && rate == f.written);
                assert(bs_musical_rate(&f) == 21600);
                assert(f.guard.nominal == 21600);
                assert(f.wrapped == (i < 3 ? 2 - i : 0));
                assert(bs_dist(rate, 21600) <= 648);
                if (!i)
                    assert((int)rate == 21600 + change);
                if (i == 3)
                    assert(bs_dist(rate, 21600) < 250);
                if (i == 4)
                    assert(rate == 21600 && !f.applied_recovery);
            }
            bs_release(&f);
            assert(rate == (uint32_t)start * 120);
            assert(!f.wrapped && !f.restored && !f.recovery && !f.applied_recovery);
        }
    }
    // The duration counter saturates, clears on another value and
    // measures a possible mute reset outside step 1 without writing.
    rate = 14400;
    writes = 0;
    reset();
    assert(bs_arm(&follow));
    step_value = 1;
    for (int i = 1; i < 112; ++i) {
        receive(reply);
        assert(follow.restored == (i > MAX_PER_TICK ? MAX_PER_TICK : i));
        assert(!writes);
    }
    rate = 14401;
    receive(reply);
    assert(!follow.restored);
    rate = 14400;
    step_value = 2;
    receive(reply);
    assert(follow.restored == 1 && !writes);
    reset();
    step_value = 0;
}

static void clock_tests(void)
{
    assert(!writes);
    compatible = 0;
    assert(!bs_arm(&follow));
    compatible = 1;
    mode = 2;
    assert(!bs_arm(&follow));
    mode = 1;
    test_pattern_cursor();
    follow_run(128, 1800);
    follow_run(85, 40);
    follow_run(174, 40);
    bs_detector signal = {
        .time = 10000, .phase_origin = 9900, .bpm10 = 1280, .period = 703, .confidence = 100};
    // The guest reasserts the stored tempo at pattern wrap. A different
    // tempo even on step one is still an override. Elsewhere, so is the
    // original tempo. A continuing cursor cannot mask an input dropout.
    assert(bs_arm(&follow));
    bs_follow_block(&follow, &signal, 12);
    bs_follow_block(&follow, &signal, 13);
    assert(follow.owned && rate != 14400);
    bs_follow_block(&follow, &signal, 16);
    // Step 16 is still in the audio queue, but the hardware is already
    // on step 1. Only an exact restore at this edge may be reasserted.
    rate = 14400;
    step_value = 1;
    bs_follow_block(&follow, &signal, 16);
    assert(follow.armed && follow.wrapped && rate == follow.written && rate != 14400);
    bs_follow_block(&follow, &signal, 1);
    assert(follow.owned && follow.armed && rate != 14400);
    rate = 14400;
    bs_follow_block(&follow, &signal, 1);
    assert(follow.armed && rate == follow.written && rate != 14400);
    rate = 14401;
    bs_follow_block(&follow, &signal, 1);
    assert(!follow.armed && rate == 14401 && !follow.wrapped);
    rate = 14400;
    step_value = 16;
    assert(bs_arm(&follow));
    bs_follow_block(&follow, &signal, 12);
    bs_follow_block(&follow, &signal, 13);
    bs_follow_block(&follow, &signal, 16);
    assert(follow.owned && rate != 14400);
    rate = 14400;
    bs_follow_block(&follow, &signal, 16);
    assert(!follow.armed && rate == 14400);
    step_value = 0;
    for (int i = 0; i < 8; i++) {
        rate = 14400;
        assert(bs_arm(&follow));
        bs_follow_block(&follow, &signal, 4);
        bs_follow_block(&follow, &signal, 5);
        assert(rate != 14400 && follow.owned);
        if (i == 0) {
            rate = 16200;
            bs_follow_block(&follow, &signal, 6);
            assert(rate == 16200);
        } else if (i == 1) {
            mode = 2;
            uint32_t before = writes;
            bs_follow_block(&follow, &signal, 6);
            assert(writes == before);
            mode = 1;
        } else if (i == 2) {
            screen.key(NULL, DK_KEY_STOP, DK_UI_KEY_DOWN);
        } else if (i == 3) {
            receive(NULL);
            dk_module.tick(NULL);
        } else if (i == 4) {
            signal.time += BS_RATE;
            bs_follow_block(&follow, &signal, 5);
            signal.time -= BS_RATE;
        } else if (i == 5) {
            rate = 14400;
            bs_follow_block(&follow, &signal, 6);
        } else if (i == 6) {
            signal.phase_origin -= 2 * BS_RATE;
            bs_follow_block(&follow, &signal, 6);
            signal.phase_origin += 2 * BS_RATE;
        } else {
            screen.key(NULL, DK_KEY_NO, DK_UI_KEY_DOWN);
            open_screen(NULL);
        }
        assert(!follow.armed && !follow.owned);
        if (i > 1)
            assert(rate == 14400);
    }
}

// Pitched kick plus a competing eighth-note hat and sub. The second
// pass starts with the loud hat already present, so continuity alone
// cannot pass this test. Exercise inverted stereo as well.
static void test_kick_phase(void)
{
    const double tau = 6.28318530718;
    const int tempos[] = {128, 150, 165, 170, 178};
    for (unsigned k = 0; k < sizeof(tempos) / sizeof(tempos[0]); ++k) {
        int bpm = tempos[k];
        double period = 60.0 / bpm;
        for (int cold = 0; cold <= 1; ++cold) {
            bs_detector d;
            bs_reset(&d, BS_STEREO);
            d.music.range = BS_FAST;
            unsigned seed = 41;
            int bad = 0, missed = 0;
            double worst = 0;
            for (int b = 0; b < 42 * BS_RATE; ++b) {
                bs_block block;
                for (int j = 0; j < BS_SAMPLES; ++j) {
                    double t = (b + j / 4.0) / BS_RATE + .073;
                    double beat = fmod(t, period);
                    double off = fmod(t + period / 2, period);
                    double cycles = 55 * beat + 4 * (1 - exp(-beat * 44));
                    double kick = 16000 * sin(tau * cycles) * exp(-beat * 12);
                    seed = seed * 1664525u + 1013904223u;
                    double noise = (int)(seed >> 16) - 32768;
                    double hat = noise * (cold || (t > 10 && t < 34) ? .52 : .03);
                    double bass = 8500 * sin(tau * 49 * off) * exp(-off * 11);
                    int x = (int)(kick + bass + hat * exp(-off * 35));
                    assert(abs(x) <= 32767);
                    block.sample[j][0] = (int16_t)x;
                    block.sample[j][1] = (int16_t)-x;
                }
                bs_process(&d, &block);
                if (b == 7 * BS_RATE / 2) {
                    assert(abs((int)d.bpm10 - bpm * 10) <= 5);
                    assert(d.confidence >= BS_MIN_CONFIDENCE);
                    printf("Startup %d cold %d bpm10 %u\n", bpm, cold, d.bpm10);
                }
                if (b < 6 * BS_RATE || b % 30)
                    continue;
                if (abs((int)d.bpm10 - bpm * 10) > 5)
                    ++missed;
                double dt = remainder(d.phase_origin / (double)BS_RATE + .073, period);
                if (fabs(dt) > .030)
                    ++bad;
                if (fabs(dt) > worst)
                    worst = fabs(dt);
            }
            printf("kick %d cold %d missed %d bad %d worst %.2f ms\n", bpm, cold, missed, bad,
                   worst * 1000);
            assert(!missed && !bad);
        }
    }
}

// The kick drops out for nine seconds, but an accented hi-hat keeps
// the pulse. Check both an established clock and a start inside the break.
static void test_break_phase(void)
{
    const double tau = 6.28318530718;
    for (int bpm = 144; bpm <= 176; bpm += 16) {
        for (int cold = 0; cold <= 1; ++cold) {
            bs_detector d;
            bs_reset(&d, BS_STEREO);
            d.music.range = BS_FAST;
            double p = 60.0 / bpm;
            unsigned seed = 59;
            int missing = 0, bad = 0, provisional = 0;
            double worst = 0;
            for (int b = 0; b < 35 * BS_RATE; ++b) {
                bs_block block;
                for (int j = 0; j < 4; ++j) {
                    double t = (b + j * .25) / BS_RATE + .123;
                    double beat = fmod(t, p);
                    double off = fmod(t + p / 2, p);
                    seed = seed * 1664525u + 1013904223u;
                    double noise = (int)(seed >> 16) - 32768;
                    double hat = noise * (.66 * exp(-off * 26) + .38 * exp(-beat * 38));
                    double pitch = 55 * beat + 4 * (1 - exp(-beat * 44));
                    double kick = 16700 * exp(-beat * 12) * sin(tau * pitch);
                    if (cold ? t < 9 : (t > 12 && t < 21))
                        kick = 0;
                    int sample = (int)(kick + hat);
                    assert(abs(sample) <= 32767);
                    block.sample[j][0] = (int16_t)sample;
                    block.sample[j][1] = (int16_t)-sample;
                }
                bs_process(&d, &block);
                if (d.music.weak)
                    provisional++;
                if (b % 30 || b < (cold ? 13 : 7) * BS_RATE)
                    continue;
                if (abs((int)d.bpm10 - bpm * 10) > 5)
                    missing++;
                double error = fabs(remainder(d.phase_origin / (double)BS_RATE + .123, p));
                if (error > .030)
                    bad++;
                if (error > worst)
                    worst = error;
            }
            printf("Break %d cold %d missing %d bad %d max %.1f ms provisional %d\n", bpm, cold,
                   missing, bad, worst * 1000, provisional);
            assert(!bad && !missing);
            if (cold)
                assert(provisional);
        }
    }
}

// Repeat two sections of an otherwise unmetered signal on a 150 BPM
// grid. One match cannot confirm the splice grid. Reject a second
// repeat displaced by a quarter beat, even with the same loop length.
static void test_splice_lock(void)
{
    enum { PERIOD = 600, LEAD = 300, SIZE = 6400 };
    int16_t samples[SIZE];
    unsigned seed = 195;
    for (int i = 0; i < SIZE; i++) {
        seed = 1664525u * seed + 1013904223u;
        samples[i] = (seed >> 31) ? 2600 : -2600;
    }
    for (int shifted = 0; shifted <= 1; shifted++) {
        bs_detector d;
        bs_reset(&d, BS_STEREO);
        d.music.range = BS_FAST;
        bs_block block = {0};
        for (int i = 0; i < 851; i++)
            bs_process(&d, &block);
        assert(!d.bpm10 && !d.music.frames);
        uint32_t origin = d.time + LEAD;
        int a = LEAD + 3 * PERIOD / 2;
        int b = LEAD + 8 * PERIOD + shifted * PERIOD / 4;
        for (int i = 0; i < SIZE; i++) {
            int j = i;
            if (i >= a && i < a + 600)
                j -= 3 * PERIOD / 2;
            if (i >= b && i < b + 600)
                j -= 5 * PERIOD / 2;
            for (int k = 0; k < BS_SAMPLES; k++)
                block.sample[k][0] = block.sample[k][1] = samples[j];
            bs_process(&d, &block);
            if (i < b || shifted)
                assert(!d.music.loop_verified);
        }
        printf("Splice shifted %d, BPM x10 %u, verified %u, lag %u, initial %u\n", shifted, d.bpm10,
               d.music.loop_verified, d.music.lag, d.music.loop_lag);
        if (!shifted) {
            assert(d.music.loop_verified && d.bpm10 == 1500);
            assert(fabs(remainder(d.phase_origin - origin, PERIOD)) <= 30);
        } else
            assert(!d.bpm10);
    }
}

// An analytic turntable position in seconds. The derivative is the speed.
// Render the drum and the opposite eighth in source time, including pitch.
static double platter(double t)
{
    return t - .05 * cos(.30 * t) - .00085 * cos(3.5 * t);
}

static void test_platter(void)
{
    const double tau = 6.28318530718;
    bs_detector d;
    bs_reset(&d, BS_STEREO);
    d.music.range = BS_FAST;
    bs_detector fixed = d;
    d.music.vinyl = BS_VINYL;
    bs_detector automatic = fixed;
    automatic.music.vinyl = BS_AUTO;
    int tracking = 0;
    int baseline = 0, base_phase = 0, tight = 0;
    int total = 0, phase_ok = 0, tempo_ok = 0;
    unsigned seed = 591;
    for (int b = 0; b < 50 * BS_RATE; b++) {
        bs_block block;
        for (int j = 0; j < BS_SAMPLES; j++) {
            double t = platter((b + j / 4.) / BS_RATE) + .14;
            double beat = fmod(t, .4), off = fmod(t + .2, .4);
            seed = seed * 1664525u + 1013904223u;
            double noise = (int)(seed >> 16) - 32768;
            double kick = sin(tau * (55 * beat + 4 * (1 - exp(-beat * 44))));
            int x = (int)(15500 * kick * exp(-beat * 12) + noise * .28 * exp(-off * 40) +
                          noise * .2 * exp(-beat * 95));
            assert(abs(x) <= 32767);
            block.sample[j][0] = block.sample[j][1] = (int16_t)x;
        }
        bs_process(&d, &block);
        bs_process(&fixed, &block);
        bs_process(&automatic, &block);
        tracking += automatic.music.moving != 0;
        if (b < 6 * BS_RATE || b % 30)
            continue;
        total++;
        if (!d.period)
            continue;
        double t = d.time / (double)BS_RATE;
        double speed = 1 + .015 * sin(.30 * t) + .002975 * sin(3.5 * t);
        double dt = .4 * (d.time - d.phase_origin) / d.period;
        phase_ok += fabs(remainder(platter(t) + .14 - dt, .4)) < .030;
        if (fixed.period) {
            double base = .4 * (fixed.time - fixed.phase_origin) / fixed.period;
            base_phase += fabs(remainder(platter(t) + .14 - base, .4)) < .030;
            baseline += fabs(fixed.bpm10 * .1 - 150 * speed) <= 1.;
        }
        tight += fabs(d.bpm10 * .1 - 150 * speed) <= .5;
        tempo_ok += fabs(d.bpm10 * .1 - 150 * speed) <= 1.;
    }
    printf("Platter, %d observations, %d within 30 ms, %d within 1 BPM\n", total, phase_ok,
           tempo_ok);
    fflush(stdout);
    printf("Fixed mode %d phase, %d tempo. Vinyl within 0.5 BPM %d\n", base_phase, baseline, tight);
    // Require a material gain over the same detector with local speed disabled.
    assert(phase_ok * 100 >= total * 95 && phase_ok >= base_phase);
    assert(tempo_ok >= baseline + total / 4 && tight >= total / 3);
    bs_block zero = {0};
    for (int b = 0; b < 3 * BS_RATE; ++b)
        bs_process(&d, &zero);
    assert(d.music.vinyl && !d.period && !d.music.moving);
    assert(tracking > 5 * BS_RATE);
    for (int b = 0; b < 3 * BS_RATE; ++b)
        bs_process(&automatic, &zero);
    assert(automatic.music.vinyl == BS_AUTO && !automatic.period && !automatic.music.moving);
}

// Place the next block on a half-second scan boundary. The previous
// 5 s of history are synthetic so each vote can be isolated precisely.
static bs_detector grid_fixture(unsigned mode)
{
    bs_detector d;
    bs_reset(&d, BS_STEREO);
    d.music.range = BS_FAST;
    d.music.vinyl = mode;
    d.time = 7499;
    d.period = 600;
    d.phase_origin = 7500 - 210;
    d.bpm10 = 1500;
    d.confidence = 100;
    d.music.last_fit = d.time;
    d.music.frames = d.music.head = 499;
    d.music.part = 14;
    d.music.fine = 2499;
    d.music.sum[1] = 16000;
    return d;
}

static void test_local_grid(void)
{
    const bs_block zero = {0};
    for (unsigned opt = 0; opt < 5; ++opt) {
        bs_detector d = grid_fixture(BS_AUTO);
        d.music.opposite_votes = opt == 0 ? 2 : 3;
        d.music.manual_phase = opt == 1;
        for (int i = 1; i <= 6; ++i) {
            int at = 500 - 14 - i * 40 - 20;
            d.music.onset[at] = 32;
            if (opt != 2)
                d.music.envelope[at + 2][0] = d.music.envelope[at + 3][0] = 60;
            if (opt == 3)
                d.music.onset[at + 20] = 50;
        }
        bs_process(&d, &zero);
        assert(d.period == 600 && d.bpm10 == 1500);
        assert((d.time - d.phase_origin) % 600 == (opt == 4 ? 510u : 210u));
        assert(d.music.opposite_votes == (opt == 0 ? 3u : 0u));
    }
    for (unsigned mode = BS_FIXED; mode <= BS_AUTO; ++mode) {
        for (int dir = -1; dir <= 1; dir += 2) {
            for (int hits = 1; hits <= 3; ++hits) {
                bs_detector d = grid_fixture(mode);
                for (int i = 0; i < hits; ++i)
                    d.music.flux[(2500 - 70 - i * 200 - dir * 28 + 2) & 2047] = 190;
                bs_process(&d, &zero);
                int age = (int)((d.time - d.phase_origin) % 600);
                assert(age ==
                       210 +
                           (hits >= (mode == BS_AUTO ? 3 : 2) && mode != BS_FIXED ? dir * 84 : 0));
                assert(d.bpm10 == 1500 && d.music.slow_origin == 7290);
            }
        }
    }
}

static int press(dk_key k)
{
    return screen.key(NULL, k, DK_UI_KEY_DOWN);
}

static void start_mute_case(int hidden, int step, unsigned saved)
{
    assert(!view && !background && !receive && !follow.armed);
    pattern = (bs_pattern_state){.id = 7, .tempo = saved};
    mode = transport = 1;
    rate = saved;
    step_value = step % 16;
    open_screen(NULL);
    press(DK_KEY_UP);
    assert(follow.armed);
    follow.moving = follow.owned = 1;
    follow.previous = step;
    follow.last_step = detector.time;
    rate = follow.written = 18000;
    if (hidden)
        press(DK_KEY_NO);
    assert(receive && !!background == hidden);
}

static void mute_pass(unsigned blocks)
{
    for (unsigned i = 0; i < blocks; ++i) {
        ++clock_blocks;
        receive(reply);
    }
    dk_module.tick(NULL);
}

static void test_pattern_mutes(void)
{
    uint32_t prior_range = range;
    range = BS_SMART; // The pulse-only dropout test leaves its no-signal mode selected.
    // The stock pattern edit publishes a new mask, then writes the stored
    // tempo between UI passes. A real edit can land anywhere in the bar.
    unsigned cases = 0;
    for (int hidden = 0; hidden <= 1; ++hidden) {
        for (int step = 1; step <= 16; ++step) {
            for (int track = 0; track < 16; ++track) {
                unsigned saved = (track & 1 ? 184 : 116) * 120;
                start_mute_case(hidden, step, saved);
                unsigned count = alerts;
                for (int i = 0; i < 2; ++i) {
                    unsigned before = writes;
                    receive(reply); // one queued block predating the edit
                    pattern.mutes ^= 1u << track;
                    rate = saved;
                    mute_pass(i ? 24 : 1);
                    assert(follow.armed && follow.owned && follow.moving && !issue);
                    assert(follow.saved == saved && rate == 18000 && writes == before + 1);
                    assert(follow.pattern.mutes == pattern.mutes && alerts == count);
                    assert(follow.wrapped == 3 && !!background == hidden);
                    if (i)
                        assert((follow.recovery > 0) == (saved < 18000));
                    mute_pass(1);
                    assert(!follow.restored && writes == before + 1);
                    ++cases;
                }
                transport = 0;
                if (hidden)
                    mute_pass(1);
                else {
                    press(DK_KEY_STOP);
                    press(DK_KEY_NO);
                }
                assert(rate == saved && !receive && !follow.armed);
            }
        }
    }
    assert(cases == 1024);
    printf("Pattern mutes, all tracks and steps, hidden and open: %u changes\n", cases);

    // No edit, expired edge, different pattern, changed pattern BPM,
    // manual tempo, external clock, STOP and a pattern with no identity.
    for (int n = 0; n < 8; ++n) {
        start_mute_case(1, 11, 14400);
        unsigned before = writes;
        if (n)
            pattern.mutes = 0x8003;
        if (n == 1)
            mute_pass(1);
        if (n == 2)
            ++pattern.id;
        if (n == 3)
            ++pattern.tempo;
        if (n == 5)
            mode = 2;
        if (n == 6)
            transport = 0;
        if (n == 7)
            pattern.id = follow.pattern.id = 0;
        rate = n == 4 ? 15555 : 14400;
        mute_pass(2);
        assert(!follow.armed && !background && !receive);
        assert(rate == (n == 4 ? 15555u : 14400u) && writes == before);
    }
    pattern = (bs_pattern_state){0};
    range = prior_range;
    mode = 1;
    step_value = transport = 0;
    rate = 14400;
}

static void test_hidden_release(void)
{
    // NO cancels a queued launch synchronously, even when the view's
    // detach callback is deferred until the next UI sweep.
    assert(!transport && !follow.armed);
    press(DK_KEY_UP);
    follow.pending = BS_BEAT;
    defer_close = 1;
    press(DK_KEY_NO);
    assert(!follow.pending && view && !background);
    dk_module.tick(NULL);
    screen.closed(NULL);
    defer_close = 0;
    assert(!receive && !view && !background && !follow.armed);
    open_screen(NULL);
    transport = 1;
    press(DK_KEY_NO); // Listening alone never hides the tool.
    assert(!receive && !background);

    for (int i = 0; i < 10; ++i) {
        unsigned count = alerts;
        mode = transport = 1;
        rate = 14400;
        open_screen(NULL);
        press(DK_KEY_UP);
        follow.owned = 1;
        rate = follow.written = 18000;
        if (i == 0) {
            screen.closed(NULL); // Unexpected removal is not NO.
        } else {
            press(DK_KEY_NO);
            assert(receive && background && !view);
            fail_open = 1;
            open_screen(NULL);
            fail_open = 0;
            assert(background && receive && !view && rate == 18000);
            if (i == 1) {
                transport = 0;
                receive(reply);
                transport = 1; // STOP / PLAY between ticks must disarm.
            } else if (i == 2) {
                rate = 15420;
                receive(reply);
            } else if (i == 3) {
                mode = 2;
                receive(reply);
            } else if (i == 4) {
                receive(NULL);
            } else if (i == 5) {
                for (int n = 0; n <= QUEUE; ++n)
                    receive(reply);
            } else if (i == 6) {
                clock_blocks += BS_RATE;
            } else if (i == 7) {
                transport = 0;
                open_screen(NULL); // Reopen before the next tick.
                assert(view && receive && !follow.armed);
                press(DK_KEY_NO);
            } else if (i == 8) {
                transport = 0;
            } else {
                dk_module.fini(NULL); // Unload with no visible view.
                assert(!receive && !follow.armed && rate == 14400);
            }
            dk_module.tick(NULL);
        }
        assert(!background && !view && !receive && !follow.owned && !follow.armed);
        if (i >= 2 && i <= 6) {
            const char *why[] = {"TEMPO CHANGED", "EXTERNAL CLOCK", "AUDIO GAP", "AUDIO GAP", "AUDIO TIMEOUT"};
            assert(alerts == count + 1 && issue && !strcmp(issue, why[i-2]));
            open_combo(NULL, 0);
            assert(tempo_color() == PURPLE);
            press(DK_KEY_DOWN);
            assert(!issue && tempo_color() == WHITE);
            press(DK_KEY_NO);
        } else
            assert(alerts == count && !issue);
        assert(rate == (i == 2 ? 15420u : i == 3 ? 18000u : 14400u));
    }
    transport = 0;
}

static void test_live(void)
{
    assert(!quantize && !press(DK_KEY_PLAY));
    press(DK_KEY_UP);
    press(DK_KEY_TRIG13);
    assert(press(DK_KEY_PLAY) && !follow.pending && !launches);
    feed(150, 8 * BS_RATE, 1, 1, 0);
    assert(bs_fresh(&detector) && bar.count && !bs_bar_ready(&bar));
    assert(press(DK_KEY_PLAY) && follow.pending && !launches);
    assert(!press(DK_KEY_STOP) && !follow.armed && !follow.pending);
    press(DK_KEY_UP);
    press(DK_KEY_TRIG13);
    assert(quantize == BS_BAR && press(DK_KEY_PLAY) && !follow.pending);
    press(DK_KEY_TRIG12);
    assert(bs_bar_ready(&bar) && bar.manual);
    for (int i = 0; i < 8; ++i) {
        assert(press(DK_KEY_PLAY) && follow.pending == BS_BAR);
        uint32_t t = follow.deadline;
        assert((int32_t)(t - detector.time) > 0 && t - detector.time <= 4 * detector.period + 4);
        assert(bs_service_cue(&follow, &detector, &bar, t - 1) && !launches);
        if (i == 0)
            press(DK_KEY_PLAY);
        if (i == 1)
            press(DK_KEY_DOWN);
        if (i == 2)
            transport = 1;
        if (i == 3)
            mode = 2;
        if (i == 4)
            compatible = 0;
        if (i == 5)
            detector.music.silent = 30;
        if (i == 6)
            rate++;
        bs_service_cue(&follow, &detector, &bar, t + (i == 7 ? BS_LATE + 1 : 0));
        assert(!follow.pending && !launches);
        mode = compatible = 1;
        transport = detector.music.silent = 0;
        rate = 14400;
        press(DK_KEY_UP);
    }
    assert(press(DK_KEY_PLAY) && follow.pending);
    assert(bs_service_cue(&follow, &detector, &bar, follow.deadline));
    assert(!follow.pending && launches == 1 && transport && follow.owned &&
           rate == detector.bpm10 * 12);
    assert(!press(DK_KEY_PLAY));
    bs_follow_block(&follow, &detector, 1);
    bs_follow_block(&follow, &detector, 2);
    assert(follow.moving);
    press(DK_KEY_TRIG7);
    assert(follow.hold_rate);
    uint32_t bpm = detector.bpm10, p = detector.period;
    detector.period = 0;
    bs_follow_block(&follow, &detector, 5);
    assert(rate == bpm * 12 && follow.armed);
    detector.period = p;
    press(DK_KEY_TRIG7);
    assert(!follow.hold_rate);
    press(DK_KEY_TRIG8);
    bs_follow_block(&follow, &detector, 9);
    assert(rate < bpm * 12 && !follow.nudge);
    press(DK_KEY_TRIG9);
    bs_follow_block(&follow, &detector, 13);
    assert(rate > bpm * 12 && !follow.nudge);
    press(DK_KEY_TRIG11);
    uint32_t prior = rate;
    detector.phase_origin -= p / 3;
    bs_follow_block(&follow, &detector, 1);
    assert(follow.safe && abs((int)rate - (int)prior) <= (int)prior / 50);
    press(DK_KEY_TRIG11);
    press(DK_KEY_TRIG10);
    assert(detector.bpm10 == bpm && detector.music.relock && !bar.count);
    press(DK_KEY_DOWN);
    transport = 0;
    feed(150, 2 * BS_RATE, 1, 1, 0);
    assert(!detector.music.relock && abs((int)detector.bpm10 - 1500) < 6);
    assert(bs_phase(&detector) <= 8 || bs_phase(&detector) >= 92);
    assert(rate == 14400 && !follow.armed && launches == 1);
    writes = 0;
    press(DK_KEY_TRIG13);
    assert(!quantize);
    press(DK_KEY_YES);
}

// Exercise each possible downbeat and let the rolling audio clock wrap.
static void test_bars(void)
{
    for (unsigned start = 0; start < 4; ++start) {
        bs_bar b = {0};
        bs_detector d = {.period = 600, .bpm10 = 1500, .confidence = 99};
        d.music.range = BS_SMART;
        uint32_t t = UINT32_MAX - 2650;
        for (unsigned i = 0; i < 20; ++i) {
            d.phase_origin = t + i * 600;
            d.time = d.music.last_fit = d.phase_origin + 150;
            d.music.head = 100 + i * 40;
            d.music.envelope[d.music.head - 10][0] = i % 4 == start ? 90 : 30;
            bs_bar_tick(&b, &d);
            if (i >= 11)
                assert(bs_bar_ready(&b) && b.best == start);
        }
        d.confidence = 0;
        bs_bar_tick(&b, &d);
        assert(!bs_bar_ready(&b));
    }
}

// Exercise the same quarter-note callback used by the host clock plant.
// A missing estimate is musical silence. A missing link is a transport fault.
static void test_guard(void)
{
    assert(!follow.armed && !follow.classic && rate == 14400);
    press(DK_KEY_TRIG14);
    assert(follow.classic);
    press(DK_KEY_TRIG14);
    press(DK_KEY_UP);
    press(DK_KEY_TRIG14);
    assert(!follow.classic);
    bs_detector d = {.time = UINT32_MAX - 6000, .period = 600, .bpm10 = 1500, .confidence = 100};
    d.music.range = BS_SMART;
    d.music.frames = BS_RING;
    for (unsigned i = 0; i < BS_RING; ++i) {
        d.music.envelope[i][0] = i % 40 == 0 ? 30 : 0;
        d.music.onset[i] = i % 40 == 0 ? 18 : 0;
    }
    for (unsigned i = 0; i < 32; ++i) {
        d.time += 600;
        d.phase_origin = d.time - 570;
        d.music.head = 38 + i * 40;
        d.music.last_fit = d.time;
        bs_follow_block(&follow, &d, 4);
        bs_follow_block(&follow, &d, 5);
    }
    assert(follow.guard.centre == 18000 && follow.guard.anchored && follow.guard.phase == 4);
    assert(rate == 18000 && follow.owned);
    d.period = d.bpm10 = 0;
    for (unsigned i = 0; i < 50; ++i) {
        d.time += 600;
        bs_follow_block(&follow, &d, 4);
        bs_follow_block(&follow, &d, 5);
        assert(rate == 18000 && follow.armed && follow.guard.coast);
    }
    press(DK_KEY_TRIG7);
    assert(follow.hold_rate == 18000);
    press(DK_KEY_TRIG7);
    // Half tempo, out of band, half-beat slip, then two new consistent beats.
    for (int i = 0; i < 22; ++i) {
        d.time += 600;
        d.bpm10 = i < 5 ? 750 : i < 10 ? 1570 : 1500;
        d.period = 900000 / d.bpm10;
        d.phase_origin = d.time - (i >= 10 && i < 20 ? 270 : 570);
        d.music.last_fit = d.time;
        d.music.head += 40;
        d.music.onset[(d.music.head - 38) & (BS_RING - 1)] = 18;
        bs_follow_block(&follow, &d, 4);
        bs_follow_block(&follow, &d, 5);
        assert(rate == 18000 && follow.owned && follow.armed);
        assert(!!follow.guard.coast == (i < 21));
    }
    // Manually choose a different target without an intermediate restore.
    bs_detector saved = detector;
    detector = d;
    detector.bpm10 = 1600;
    detector.period = 563;
    press(DK_KEY_TRIG15);
    assert(!follow.guard.centre && follow.guard.nominal == 19200 && rate == 18000);
    detector = saved;
    press(DK_KEY_DOWN);
    assert(!follow.guard.nominal && rate == 14400);
    // A manual change during an automatic hold must win permanently.
    press(DK_KEY_UP);
    bs_follow_block(&follow, &d, 4);
    bs_follow_block(&follow, &d, 5);
    d.period = 0;
    bs_follow_block(&follow, &d, 9);
    assert(follow.guard.coast);
    rate = 16800;
    bs_follow_block(&follow, &d, 10);
    assert(!follow.armed && rate == 16800);
    rate = 14400;
    writes = 0;
}

// Record a pair of bass-backed attacks at a controlled distance from
// the held clock. The two slots must be separate beats, even at wrap.
static void test_break_return(void)
{
    bs_detector d = {.time = 50000, .period = 600, .bpm10 = 1500, .confidence = 100};
    bs_music *m = &d.music;
    m->range = BS_SMART;
    m->head = m->fine = 1;
    m->frames = BS_RING;
    int error = 0;
    assert(!bs_returning(m, 18000, &error));
    for (int k = 1; k <= 2; ++k) {
        int age = k * 600 - 30 + 6;
        m->flux[(m->fine - age / 3 + 2) & 2047] = 30;
        assert(!bs_returning(m, 18000, &error));
        m->envelope[(m->head - (age + 7) / 15 + 2) & (BS_RING - 1)][0] = 40;
    }
    assert(bs_returning(m, 18000, &error) && error == 6);
    m->silent = 35;
    assert(!bs_returning(m, 18000, &error));
    m->silent = 0;
    m->frames = 40;
    assert(!bs_returning(m, 18000, &error));
    m->frames = BS_RING;
    bs_guard g = {.centre = 18000, .nominal = 17940, .cruise_q8 = 18000 * 256,
                  .anchored = 1, .settled = BS_SETTLED};
    m->last_fit = d.time;
    // A strong but unsupported quarter-beat accent cannot drag the phase.
    for (int i = 0; i < 10; ++i) {
        assert(!bs_track(&g, &d, 150, 18000));
        assert(g.coast && g.nominal == 18000);
    }
    assert(!g.challenge);
    // Sustained new mid-band attacks, each on a distinct fit, may realign.
    for (int k = 1; k <= 4; ++k) {
        unsigned at = m->head - (600 * k - 30 + 150) / 15;
        m->mid[at & (BS_RING - 1)] = 30;
    }
    d.time = m->last_fit = d.time + 600;
    for (int i = 0; i < 10; ++i)
        assert(!bs_track(&g, &d, 150, 18000));
    assert(g.challenge == 1);
    for (int i = 0; i < 5; ++i) {
        d.time = m->last_fit = d.time + 600;
        bs_track(&g, &d, 150, 18000);
    }
    assert(g.align);
    // A hard lock cannot be declared while still slewing from outside 3%.
    g = (bs_guard){.stable = 24, .nominal = 18000};
    assert(bs_track(&g, &d, 0, 16800) && !g.centre);
    assert(bs_track(&g, &d, 0, 18000) && g.centre == 18000);
}

// A fit held over several sequencer callbacks is one vote. Offsets wrap
// at half a beat, including when the input's block counter rolls over.
static void test_clock_protection(void)
{
    bs_detector d = {.period = 600, .bpm10 = 1500, .confidence = 100};
    bs_music *m = &d.music;
    m->range = BS_SMART;
    m->frames = BS_RING;
    d.time = UINT32_MAX - 1900;
    bs_guard g = {.nominal = 18000, .centre = 18000, .anchored = 1};
    for (int k = 0; k < BS_SOLID; ++k) {
        assert(!bs_protected(&g));
        bs_learn_rate(&g, 18006, 18000, 1);
    }
    // At the first strong lock ignore most of the acquisition slew,
    // then converge toward the actual applied fractional rate.
    assert(bs_protected(&g) && bs_dist(bs_cruise(&g), 18000) <= 1);
    for (int k = BS_SOLID; k < BS_SETTLED; ++k)
        bs_learn_rate(&g, 18006, 18000, 1);
    assert(bs_dist(bs_cruise(&g), 18006) <= 2);
    // A large new tempo should not inherit a learned rate from the old one.
    bs_forget_rate(&g);
    assert(!bs_cruise(&g) && !bs_protected(&g) && g.centre == 18000);
    for (int k = 0; k < BS_SETTLED; ++k) {
        assert(!bs_protected(&g));
        bs_learn_rate(&g, 17994, 18000, 0);
    }
    assert(bs_protected(&g) && !g.solid && bs_dist(bs_cruise(&g), 17994) <= 2);
    g.offset = -299;
    g.challenge = 1;
    m->last_fit = d.time;
    assert(!bs_agrees(&g, &d, 299, &g.challenge, 6) && g.challenge == 2);
    g.last_fit = m->last_fit;
    assert(!bs_agrees(&g, &d, 299, &g.challenge, 6) && g.challenge == 2);
    ++m->last_fit;
    assert(!bs_agrees(&g, &d, 235, &g.challenge, 6) && g.challenge == 1);
    // A sustained half-beat with simultaneous strong mid and bass attacks.
    // No correction after full settlement, with manual trim, or on weak data.
    g.challenge = 0;
    m->head = 4;
    for (int k = 0; k < 8; ++k) {
        unsigned at = (m->head - 18 - k * 40) & (BS_RING - 1);
        m->onset[at] = 50;
        m->mid[at] = 45;
        m->envelope[at][0] = 40;
    }
    for (int k = 0; k < 12; ++k) {
        d.time = m->last_fit = d.time + 600;
        d.phase_origin = d.time - 270;
        assert(!bs_track(&g, &d, 300, 18000) && !g.align && !g.displaced);
    }
    g.settled = 60;
    g.solid = BS_SOLID;
    for (int k = 0; k < 10; ++k) {
        d.time = m->last_fit = d.time + 600;
        d.phase_origin = d.time - 270;
        m->manual_phase = k < 5;
        d.confidence = k < 5 ? 100 : 89;
        assert(!bs_track(&g, &d, 300, 18000) && !g.displaced);
    }
    d.confidence = 100;
    for (int k = 0; k < 8; ++k) {
        d.time = m->last_fit = d.time + 600;
        d.phase_origin = d.time - 270;
        bs_track(&g, &d, k % 2 ? 299 : -299, 18000);
        assert(!!g.align == (k == 7));
    }
    assert(g.centre == 18000 && !bs_protected(&g));
    d.bpm10 = 1515;
    d.period = 594;
    m->frames = 490;
    assert(!bs_track(&g, &d, 0, 18000) && g.coast);
    m->frames = BS_RING;
    d.bpm10 = 1546;
    d.period = 582;
    assert(!bs_track(&g, &d, 0, 18000) && g.coast && g.centre == 18000);
}

static void test_provisional_clock(void)
{
    bs_guard g = {0};
    bs_detector d = {.period = 600, .bpm10 = 1500, .confidence = 82};
    d.music.range = BS_SMART;
    d.music.frames = BS_RING;
    for (int i = 0; i < 12; ++i) {
        d.time = d.music.last_fit = d.time + 600;
        assert(bs_track(&g, &d, 0, 18000));
        assert(!!g.start_q8 == (i >= 3));
    }
    assert(!g.centre && g.start_q8 == 18000 * 256);
    d.music.silent = 100;
    g.nominal = 17940;
    assert(!bs_track(&g, &d, 0, 18000) && g.nominal == 18000);
    d.music.silent = 0;
    d.music.head = 38;
    d.music.onset[0] = 24;
    for (int i = 0; i < 12; ++i) {
        d.time = d.music.last_fit = d.time + 600;
        d.phase_origin = d.time - 270;
        d.music.onset[20] = 24;
        assert(!bs_track(&g, &d, 300, 18000));
        assert(g.coast && !g.evidence && !g.centre);
    }
    // A new compatible pulse resumes in two new fits.
    for (int i = 0; i < 2; ++i) {
        d.time = d.music.last_fit = d.time + 600;
        d.phase_origin = d.time - 570;
        assert(bs_track(&g, &d, 0, 18000) == i);
    }
    // Do not stick to a provisional rate after a true change.
    d.time = d.music.last_fit = d.time + 600;
    d.period = 500;
    d.bpm10 = 1800;
    assert(bs_track(&g, &d, 0, 18000));
    assert(!g.start_q8 && g.nominal == 21600);
}

static void test_live_input(void)
{
    bs_detector d;
    bs_block in = {0};
    for (int side = BS_STEREO; side <= BS_RIGHT; ++side) {
        bs_reset(&d, side);
        d.music.range = BS_SMART;
        d.music.acquiring = 1;
        // A low-level sustained tone can be boosted, but must never
        // acquire. Its real level must stay visible on the input meters.
        for (int k = 0; k < 9000; ++k) {
            for (int j = 0; j < BS_SAMPLES; ++j) {
                int16_t tone = (int16_t)(750 * sin((k * 4 + j) * 2 * 3.14159265 / 120));
                in.sample[j][0] = side == BS_RIGHT ? 31000 : tone;
                in.sample[j][1] = side == BS_LEFT ? 31000 : tone;
            }
            bs_process(&d, &in);
            assert(!d.period);
        }
        assert(d.music.gain == 4 && d.channel[side == BS_RIGHT].peak <= 750);
        // A sudden full scale signal sheds the boost at the next 10 ms bin.
        for (int j = 0; j < BS_SAMPLES; ++j)
            in.sample[j][0] = in.sample[j][1] = INT16_MIN;
        for (int k = 0; k < 30; ++k)
            bs_process(&d, &in);
        assert(!d.music.gain && d.music.level[d.music.head & (BS_RING - 1)] == 240);
    }
}

static void test_panel(void)
{
    assert(open_combo && !view && !receive && !background);
    open_combo(NULL, 0);
    int count = attaches;
    open_combo(NULL, 0);
    assert(view && receive && attaches == count);
    uint32_t old_range = range, old_vinyl = vinyl;
    bs_follow old = follow;
    range = BS_PULSE;
    assert(press(DK_KEY_TRIG5) && press(DK_KEY_TRIG6));
    assert(screen.key(NULL, DK_KEY_TRIG5, 0) && screen.key(NULL, DK_KEY_TRIG6, 0));
    assert(vinyl == old_vinyl);
    detector.time = BS_RATE;
    detector.channel[0].peak = detector.channel[1].peak = 0;
    assert(!strcmp(input_hint(), "NO INPUT"));
    source = BS_LEFT;
    detector.channel[1].peak = 1;
    assert(!strcmp(input_hint(), "RIGHT ONLY"));
    source = BS_RIGHT;
    detector.channel[0].peak = 1;
    detector.channel[1].peak = 0;
    assert(!strcmp(input_hint(), "LEFT ONLY"));
    source = BS_STEREO;
    range = BS_SMART;
    vinyl = BS_AUTO;
    follow = (bs_follow){0};
    reset();
    now = last_block = clock_blocks;
    panel();
    assert(led_color[TEMPO_LED] == WHITE);
    const uint8_t expected[16] = { WHITE, WHITE, WHITE, DARK, WHITE, DARK, DARK, DARK,
                                   DARK, DARK, DARK, DARK, DARK, GREEN, DARK, WHITE };
    for (unsigned i = 0; i < 16; ++i) {
        assert(led_time[FIRST_TRIG_LED + i] == LED_TTL);
        assert(led_color[FIRST_TRIG_LED + i] == expected[i]);
    }
    press(DK_KEY_TRIG4);
    press(DK_KEY_TRIG11);
    press(DK_KEY_TRIG13);
    press(DK_KEY_TRIG16);
    panel();
    assert(led_color[29] == GREEN && led_color[36] == GREEN &&
           led_color[38] == GREEN && led_color[41] == GREEN);
    press(DK_KEY_TRIG16);
    press(DK_KEY_UP);
    assert(tempo_color() == BLUE);
    transport = 1;
    detector.period = 600;
    detector.confidence = 100;
    detector.music.last_fit = detector.time;
    follow.moving = follow.owned = follow.measured = 1;
    follow.guard.centre = follow.guard.nominal = 18000;
    follow.guard.phase = 2;
    assert(tempo_color() == BLUE);
    follow.guard.phase = 4;
    assert(tempo_color() == GREEN);
    follow.error_ms = -21;
    assert(tempo_color() == BLUE);
    follow.error_ms = 0;
    follow.guard.coast = 1;
    assert(tempo_color() == YELLOW);
    follow.guard.coast = 0;
    press(DK_KEY_TRIG7);
    panel();
    assert(led_color[TEMPO_LED] == YELLOW && led_color[32] == GREEN);
    press(DK_KEY_TRIG7);
    follow.measured = 1;
    panel();
    assert(led_color[TEMPO_LED] == GREEN);
    led_time[TEMPO_LED] = LED_RENEW;
    panel();
    assert(led_time[TEMPO_LED] == LED_TTL);
    press(DK_KEY_NO);
    assert(background && !view);
    panel();
    for (unsigned i = 0; i < 16; ++i)
        assert(!led_time[FIRST_TRIG_LED + i]);
    assert(led_color[TEMPO_LED] == GREEN);
    pulse(TEMPO_LED, 3, RED); // Don't erase the instrument's own beat flash.
    panel();
    assert(led_color[TEMPO_LED] == RED && led_time[TEMPO_LED] == 3);
    led_time[TEMPO_LED] = 0;
    panel();
    assert(led_color[TEMPO_LED] == GREEN);
    open_combo(NULL, 0);
    assert(view && !background && attaches == count);
    unavailable = 1;
    assert(tempo_color() == PURPLE);
    transport = 0;
    press(DK_KEY_DOWN);
    press(DK_KEY_NO);
    assert(!led_time[TEMPO_LED] && !receive && !view);
    range = old_range;
    vinyl = old_vinyl;
    follow = old;
}

int main(void)
{
    test_live_input();
    test_provisional_clock();
    test_clock_protection();
    test_break_return();
    test_local_grid();
    test_platter();
    test_splice_lock();
    test_kick_phase();
    test_break_phase();
    int ctx;
    assert(dk_module.init((dk_module_ctx *)&ctx) == DK_OK);
    assert(open_screen && !receive);
    test_panel();
    open_screen(NULL);
    assert(receive && screen.key && screen.draw);
    assert(range == BS_SMART && detector.music.range == BS_SMART);
    test_live();
    test_bars();
    test_guard();
    assert(detector.music.vinyl == BS_AUTO);
    feed(165, BS_RATE * 12, 1, -1, 0);
    assert(abs((int)detector.bpm10 - 1650) <= 5);
    uint32_t original = detector.bpm10;
    // A musical gap with signal must not immediately release the tempo.
    for (int b = 0; b < BS_RATE * 4; b++) {
        for (int j = 0; j < 4; j++) {
            int sample = (int)(3000 * sin(6.28318530718 * 55 * (b * 4 + j) / 6000.));
            write_sample(j * 8, 0, sample);
            write_sample(j * 8, 1, sample);
        }
        receive(reply);
        ++clock_blocks;
        if (b % 30 == 29)
            dk_module.tick(NULL);
    }
    assert(abs((int)detector.bpm10 - (int)original) <= 5);
    feed(0, BS_RATE * 3, 0, 0, 0);
    assert(!detector.period && !detector.bpm10);
    detector.period = 750;
    detector.bpm10 = 1200;
    detector.phase_origin = detector.time - 714;
    assert(bs_target(&follow, &detector) == 14400);
    // Do not move the tempo by a full BPM for a small peak shift
    // after acquisition. Large corrections must still reach the slew cap.
    bs_follow settled = {.owned = 1, .written = 14400};
    detector.music.last_fit = detector.time;
    for (int period = 500; period <= 1125; period += 25) {
        detector.period = (uint32_t)period;
        for (int age = 0; age < period; ++age) {
            detector.phase_origin = detector.time - (uint32_t)age;
            assert(screen.key(NULL, DK_KEY_TRIG6, DK_UI_KEY_DOWN));
            int trim = follow.trim_ms * 3 / 2 + follow.flip * (period / 2);
            assert(abs(follow.trim_ms) <= 188);
            assert(fabs(remainder(age - trim, period)) <= 1);
        }
    }
    detector.period = 750;
    detector.phase_origin = detector.time - 714;
    follow.flip = follow.trim_ms = 0;
    detector.phase_origin -= 24;
    assert(bs_target(&settled, &detector) == 14472);
    assert(bs_target(&follow, &detector) > 14520);
    detector.phase_origin -= 150;
    assert(bs_target(&settled, &detector) == 15600);
    detector.phase_origin += 174;
    assert(screen.key(NULL, DK_KEY_TRIG3, DK_UI_KEY_DOWN));
    assert(bs_target(&follow, &detector) < 14400);
    screen.key(NULL, DK_KEY_TRIG4, DK_UI_KEY_DOWN);
    assert(bs_target(&follow, &detector) > 14400);
    screen.key(NULL, DK_KEY_TRIG4, DK_UI_KEY_DOWN);
    assert(follow.trim_ms == 2);
    for (int j = 0; j < 100; j++)
        screen.key(NULL, DK_KEY_TRIG2, DK_UI_KEY_DOWN);
    assert(follow.trim_ms == -188);
    screen.key(NULL, DK_KEY_TRIG4, DK_UI_KEY_DOWN);
    assert(follow.flip);
    screen.key(NULL, DK_KEY_YES, DK_UI_KEY_DOWN);
    assert(!follow.flip && !follow.trim_ms);
    screen.key(NULL, DK_KEY_UP, DK_UI_KEY_DOWN);
    screen.key(NULL, DK_KEY_TRIG1, DK_UI_KEY_DOWN);
    assert(range == BS_FAST && !follow.armed);
    screen.key(NULL, DK_KEY_TRIG1, DK_UI_KEY_DOWN);
    assert(range == BS_CLUB && !follow.armed);
    assert(screen.key(NULL, DK_KEY_TRIG5, DK_UI_KEY_DOWN));
    assert(detector.music.vinyl == BS_VINYL && !follow.armed);
    screen.key(NULL, DK_KEY_YES, DK_UI_KEY_DOWN);
    assert(detector.music.vinyl);
    screen.key(NULL, DK_KEY_TRIG5, DK_UI_KEY_DOWN);
    assert(detector.music.vinyl == BS_FIXED);
    screen.key(NULL, DK_KEY_TRIG5, DK_UI_KEY_DOWN);
    assert(detector.music.vinyl == BS_AUTO);
    feed(110, BS_RATE * 12, 1, 1, 0);
    assert(abs((int)detector.bpm10 - 1100) <= 5);
    screen.key(NULL, DK_KEY_TRIG1, DK_UI_KEY_DOWN);
    assert(range == BS_WIDE);
    feed(93, BS_RATE * 12, 1, 1, 0);
    assert(abs((int)detector.bpm10 - 930) <= 5);
    screen.key(NULL, DK_KEY_TRIG1, DK_UI_KEY_DOWN);
    assert(range == BS_PULSE);
    assert(press(DK_KEY_UP));
    assert(press(DK_KEY_TRIG1));
    assert(range == BS_HIGH && detector.music.range == BS_HIGH && !follow.armed);
    feed(200, BS_RATE * 12, 1, 1, 0);
    assert(abs((int)detector.bpm10 - 2000) <= 5);
    assert(press(DK_KEY_TRIG1));
    assert(range == BS_SMART && !detector.period);
    for (int i = 0; i < 4; ++i)
        assert(press(DK_KEY_TRIG1));
    assert(range == BS_PULSE);
    receive(NULL);
    memset(reply, 0xff, sizeof reply);
    write_sample(0, 0, -32768);
    write_sample(0, 1, 32767);
    receive(reply);
    assert(queue[(produced - 1) % QUEUE].sample[0][0] == -32768 &&
           queue[(produced - 1) % QUEUE].sample[0][1] == 32767);

    feed(0, BS_RATE * 5, 1, 1, 0);
    assert(!detector.bpm10);
    const int bpms[] = {80, 90, 120, 123, 128, 135, 145, 160, 174, 180};
    for (unsigned i = 0; i < sizeof bpms / sizeof *bpms; ++i) {
        screen.key(NULL, DK_KEY_YES, DK_UI_KEY_DOWN);
        feed(bpms[i], BS_RATE * 10, 1, -1, 1);
        printf("target %d, estimated %u tenths BPM\n", bpms[i], detector.bpm10);
        assert(fabs((double)detector.bpm10 - bpms[i] * 10) <= 5);
        assert(bs_phase(&detector) < 100);
        assert(detector.confidence >= BS_MIN_CONFIDENCE && detector.confidence <= 100);
    }
    uint32_t confidence = detector.confidence;
    feed(0, BS_RATE * 2, 0, 0, 0);
    assert(detector.confidence < confidence);
    assert(detector.bpm10);
    feed(0, BS_RATE * 3, 0, 0, 0);
    assert(!detector.bpm10 && !detector.confidence);
    feed(120, BS_RATE * 2, 1, 1, 0);
    assert(!detector.bpm10 && !detector.confidence);
    feed(120, BS_RATE * 2, 1, 1, 0);
    assert(detector.bpm10 == 1200 && detector.confidence >= BS_MIN_CONFIDENCE);
    screen.key(NULL, DK_KEY_RIGHT, DK_UI_KEY_DOWN);
    feed(128, BS_RATE * 6, 0, 1, 0);
    assert(!detector.bpm10 && detector.channel[1].peak && !detector.channel[0].peak);
    screen.key(NULL, DK_KEY_RIGHT, DK_UI_KEY_DOWN);
    feed(128, BS_RATE * 6, 0, 1, 0);
    assert(detector.bpm10 >= 1275 && detector.bpm10 <= 1285);
    feed(145, BS_RATE * 9, 0, 1, 0);
    assert(detector.bpm10 >= 1445 && detector.bpm10 <= 1455);
    screen.key(NULL, DK_KEY_LEFT, DK_UI_KEY_DOWN);
    feed(120, BS_RATE * 6, 1, 0, 0);
    assert(detector.bpm10 == 1200 && !detector.channel[1].peak);
    clock_blocks += BS_RATE;
    dk_module.tick(NULL);
    assert(!detector.bpm10 && !detector.channel[0].peak);
    feed(120, BS_RATE * 6, 1, 0, 0);
    assert(detector.bpm10 == 1200);
    receive(NULL);
    dk_module.tick(NULL);
    assert(!detector.bpm10);
    feed(120, BS_RATE * 6, 1, 0, 0);
    assert(detector.bpm10 == 1200);
    for (int i = 0; i <= QUEUE; ++i)
        receive(reply);
    dk_module.tick(NULL);
    assert(!detector.bpm10 && consumed == produced);
    test_background_and_random_hits();
    restore_tests();
    clock_tests();
    test_hidden_release();
    int reload;
    assert(dk_module.init((dk_module_ctx *)&reload) == DK_OK);
    test_pattern_mutes();
    open_screen(NULL);
    screen.key(NULL, DK_KEY_NO, DK_UI_KEY_DOWN);
    assert(!receive);
    open_screen(NULL);
    dk_module.fini(NULL);
    assert(!receive);
    return 0;
}
