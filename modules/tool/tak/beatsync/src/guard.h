#ifndef TAK_BEATSYNC_GUARD_H
#define TAK_BEATSYNC_GUARD_H

#include "detector.h"

// Allow the initial subdivision to settle before preferring the running
// grid over contrary accents. Count accepted quarters, never wall time.
enum { BS_SOLID = 48, BS_SETTLED = 192 };

static int bs_cursor_lead(uint32_t period)
{
    return (int)((period + 12) / 24 + 5);
}

// Clock policy. Only sampled at a sequencer quarter, never by the ISR.
// Rates use the firmware's 1/120 BPM unit. The lock centre does not drift.
typedef struct {
    uint32_t centre, nominal, candidate, last_fit;
    uint32_t cruise_q8, start_q8;
    int32_t offset;
    uint8_t solid, settled, returning, challenge, stable, coast, evidence, phase, align, anchored,
        displaced;
} bs_guard;

static int bs_fresh(const bs_detector *d)
{
    return d->period && d->confidence >= BS_MIN_CONFIDENCE &&
           (d->music.range ? d->time - d->music.last_fit <= BS_RATE && d->music.silent < 20
                           : d->time - d->phase_origin <= d->period + 90);
}

static uint32_t bs_dist(uint32_t a, uint32_t b)
{
    return a < b ? b - a : a - b;
}

static uint32_t bs_limit(uint32_t x, uint32_t base, uint32_t delta)
{
    return x > base + delta ? base + delta : x < base - delta ? base - delta : x;
}

// Require an actual transient near the most recent complete beat. A valid
// period carried over from a silent section is not new rhythmic evidence.
static int bs_hit(const bs_detector *d, unsigned back)
{
    const bs_music *m = &d->music;
    unsigned age = (d->time - d->phase_origin) % d->period;
    if (age < 90)
        age += d->period;
    age += back * d->period;
    unsigned lag = (age - m->part + 7) / 15;
    if (lag + 3 >= m->frames)
        return 0;
    unsigned at = m->head - lag;
    int edge = 0, bass = 0;
    for (int i = -3; i <= 4; ++i) {
        unsigned j = (at + i) & (BS_RING - 1);
        int rise = m->envelope[j][0] - m->envelope[(j - 4) & (BS_RING - 1)][0];
        if (m->onset[j] >= 3)
            edge = 1;
        if (rise >= 12 && m->envelope[j][0] >= 6)
            bass = 1;
    }
    return edge + bass;
}

// Before hard locking, look for a kick pattern, not only a periodic intro.
// The lower octave is particularly prone to half-time mistakes.
static int bs_supported(const bs_detector *d)
{
    int hits = 0;
    for (unsigned i = 0; i < 8; ++i)
        hits += bs_hit(d, i) == 2;
    return hits >= (d->bpm10 < 1190 ? 7 : 5);
}

// Measure mid-band rises and strong broadband edges over four
// complete beats. Each envelope frame ends at a multiple of 15 blocks.
static int bs_attacks(const bs_detector *d, int error)
{
    const bs_music *m = &d->music;
    int age = error - bs_cursor_lead(d->period);
    int sum = 0;
    for (int k = 1; k <= 4; ++k) {
        int lag = (age + k * (int)d->period - (int)m->part + 7) / 15;
        if ((unsigned)(lag + 5) >= m->frames)
            break;
        int best = 0;
        for (int i = -1; i <= 2; ++i) {
            unsigned j = m->head - lag + i;
            int rise = m->mid[j & (BS_RING - 1)] - m->mid[(j - 2) & (BS_RING - 1)];
            int edge = m->onset[j & (BS_RING - 1)];
            if (edge >= 24 && edge / 2 > rise)
                rise = edge / 2;
            if (rise > best)
                best = rise;
        }
        sum += best;
    }
    return sum;
}

// During a break the broad tempo fit can be stale for several seconds.
// The moving sequencer predicts when each of the last two kicks was due.
// Use the 2 ms flux history only when both attacks include a bass rise.
static int bs_returning(const bs_music *m, uint32_t rate, int *error)
{
    if (!rate)
        return 0;
    uint32_t p = (BS_RATE * 60u * 120u + rate / 2) / rate;
    if (m->silent >= 35 || m->frames * 15 < 2 * p + 90)
        return 0;
    int recent = 0;
    for (int k = 1; k <= 2; ++k) {
        int age = k * (int)p - bs_cursor_lead(p);
        int centre = (age + 1) / 3 - 2;
        int best = 0, pos = 0;
        for (int j = -22; j <= 22; ++j) {
            int v = m->flux[(m->fine - centre - j) & 2047];
            int score = v * (48 - (j < 0 ? -j : j));
            if (score > best) {
                pos = centre + j;
                best = score;
            }
        }
        if (best < 320)
            return 0;
        int peak = (pos + 2) * 3 + (int)(m->part % 3);
        unsigned at = m->head - (peak - (int)m->part + 7) / 15;
        int bass = m->envelope[(at + 3) & (BS_RING - 1)][0] +
                   m->envelope[(at + 2) & (BS_RING - 1)][0] -
                   m->envelope[(at - 1) & (BS_RING - 1)][0] -
                   m->envelope[(at - 2) & (BS_RING - 1)][0];
        if (bass < 18)
            return 0;
        int delta = peak - age;
        if (k == 1)
            recent = delta;
        else if (delta - recent > 9 || recent - delta > 9)
            return 0;
    }
    *error = recent;
    return 1;
}

// The clock can be trusted earlier on a steady passage with repeated
// attacks. A sparse source must accumulate the full rate history.
static int bs_protected(const bs_guard *g)
{
    return g->settled == BS_SETTLED || g->solid == BS_SOLID;
}

static uint32_t bs_cruise(const bs_guard *g)
{
    return (g->cruise_q8 + 128) / 256;
}

static void bs_forget_rate(bs_guard *g)
{
    g->solid = g->settled = 0;
    g->cruise_q8 = 0;
}

// Average the applied rate, including small corrections, to learn the
// fraction lost when rounding the detector to a tenth of a BPM.
static void bs_learn_rate(bs_guard *g, uint32_t written, uint32_t rate, int solid)
{
    if (!bs_protected(g) && (bs_dist(written, rate) > 120 || bs_dist(bs_cruise(g), rate) > 120))
        bs_forget_rate(g);
    int was_protected = bs_protected(g);
    if (g->solid < BS_SOLID) {
        if (solid)
            ++g->solid;
        else
            g->solid = g->solid > 1 ? g->solid - 2 : 0;
    }
    if (!g->cruise_q8)
        g->cruise_q8 = g->nominal * 256;
    if (g->settled < BS_SETTLED)
        ++g->settled;
    int weight = g->settled < 16 ? 16 : g->settled;
    int diff = (int)(written * 256) - (int)g->cruise_q8;
    g->cruise_q8 = (uint32_t)((int)g->cruise_q8 + diff / weight);
    // At the first strong lock, the running average may still include
    // corrections made during acquisition. Give the smoothed nominal
    // tempo priority if both estimates agree within 0.2 BPM. Once locked,
    // learn the fractional rate from actual clock settings alone.
    if (!was_protected && g->solid == BS_SOLID && bs_dist(bs_cruise(g), g->nominal) <= 24)
        g->cruise_q8 = (g->cruise_q8 + 7 * g->nominal * 256 + 4) / 8;
}

// One detector fit can be visible at several sequencer quarters. Count
// it once. Phase wraps at half a beat, so compare circular distances.
static int bs_agrees(bs_guard *g, const bs_detector *d, int error, uint8_t *count, int need)
{
    int delta = error - g->offset;
    if (delta < 0)
        delta = -delta;
    if (g->anchored && delta > 24 && delta < (int)d->period - 24)
        *count = 0;
    g->offset = error;
    if (g->last_fit != d->music.last_fit && *count < need)
        ++*count;
    return *count >= need;
}

// A stable tempo is not proof that an early eighth-note choice was right.
// Once anchored, require eight consistent fits and stronger attacks.
// Early on, a phase offset may be partway through a correction. After
// strong lock only consider a near half-beat. Leave subdivision changes
// after the full history to the user.
static int bs_displaced(const bs_guard *g, const bs_detector *d, uint32_t phase, int automatic,
                        int kicks, int attacks)
{
    if (!bs_hit(d, 0))
        return 0;
    if (g->anchored) {
        if (!automatic || g->settled == BS_SETTLED ||
            (bs_protected(g) && phase * 5 < d->period * 2) || d->confidence < 90 ||
            (!kicks && attacks < 48))
            return 0;
        int here = bs_attacks(d, 0);
        if (attacks <= (bs_protected(g) ? 2 * here + 12 : here))
            return 0;
    }
    return 1;
}

// Hold the musical rate when the input is stale, the tempo is outside
// the lock or the proposed correction lacks independent attack evidence.
static int bs_track(bs_guard *g, const bs_detector *d, int error, uint32_t written)
{
    uint32_t rate = d->bpm10 * 12;
    uint32_t phase = (uint32_t)(error < 0 ? -error : error);
    int fresh = d->period && d->confidence >= BS_MIN_CONFIDENCE && d->music.silent < 35 &&
                d->time - d->music.last_fit <= BS_RATE;
    int automatic = !g->align && !d->music.manual_phase;
    int trusted = bs_protected(g);
    int speed = bs_dist(rate, g->nominal) > 120;
    int outside = g->centre && bs_dist(rate, g->centre) * 100 > g->centre * 3;
    int kicks = fresh && bs_supported(d);
    int attacks = fresh && g->anchored ? bs_attacks(d, error) : 0;

    // After a dropout the broad estimator restarts on a short history.
    // Its first few provisional fits must not drag an established clock.
    if (g->anchored && speed && (d->music.frames < 500 || (d->confidence < 90 && !kicks)))
        outside = 1;
    // Before hard lock, do not give a weak offbeat after a dropout
    // priority over the previous grid at the same tempo.
    if (g->coast && !g->centre && g->start_q8 && automatic && !speed && !kicks &&
        d->confidence < 88 && phase * 10 > d->period * 3)
        outside = 1;
    if (trusted && automatic && !kicks && attacks < 32)
        fresh = 0;

    int shifted = g->centre && !g->align && phase * 10 > d->period * 3;
    if (fresh && !outside && trusted && automatic && !shifted && (phase > 24 || speed)) {
        // Beyond 16 ms or one BPM, repetition alone is insufficient.
        // Accept a stronger pulse or a speed that the kick tracker has
        // independently reached. Keep the original 3% centre throughout.
        shifted = 1;
        if (bs_agrees(g, d, error, &g->challenge, 6) && d->confidence >= 87 &&
            (attacks > bs_attacks(d, 0) * 2 + 12 ||
             (speed && bs_dist(rate, written) <= 60 && d->confidence >= 95 && phase <= 60 &&
              kicks))) {
            shifted = 0;
            g->align = 16;
            if (speed) {
                bs_forget_rate(g);
                g->nominal = rate;
            }
        }
    } else
        g->challenge = 0;
    if (g->align)
        --g->align;
    if (fresh && !outside && shifted && bs_displaced(g, d, phase, automatic, kicks, attacks)) {
        if (bs_agrees(g, d, error, &g->displaced, g->anchored ? 8 : 4)) {
            bs_forget_rate(g);
            g->align = 32;
            g->displaced = 0;
            shifted = 0;
        }
    } else
        g->displaced = 0;
    if (!fresh || outside || shifted) {
        if (!g->centre && g->start_q8)
            g->nominal = (g->start_q8 + 128) / 256;
        if (trusted)
            g->nominal = bs_cruise(g);
        g->coast = !!g->nominal;
        g->evidence = g->phase = g->stable = 0;
        g->last_fit = d->music.last_fit;
        return 0;
    }
    if (g->coast) {
        if (!g->evidence || bs_dist(rate, g->candidate) * 100 > rate) {
            g->candidate = rate;
            g->evidence = 0;
        }
        if (!bs_hit(d, 0)) {
            g->evidence = 0;
            return 0;
        }
        if (g->last_fit != d->music.last_fit) {
            g->last_fit = d->music.last_fit;
            ++g->evidence;
        }
        if (g->evidence < 2)
            return 0;
        g->coast = g->evidence = 0;
    }
    g->last_fit = d->music.last_fit;
    if (!g->nominal || (!g->centre && bs_dist(g->nominal, rate) * 100 > rate)) {
        g->nominal = rate;
        g->stable = 0;
    }
    g->nominal = (7 * g->nominal + rate + 4) / 8;
    if (phase <= 30) {
        if (g->phase < 4)
            ++g->phase;
        if (!d->music.relock)
            g->align = 0;
    } else
        g->phase = 0;
    if (g->anchored && !g->align && !d->music.manual_phase && bs_dist(written, rate) <= 480)
        bs_learn_rate(g, written, rate,
                      phase <= 15 && bs_dist(written, rate) <= 90 && d->confidence >= 88 &&
                          (kicks || attacks >= 32));
    if (!g->centre) {
        // While acquiring, use the applied clock for short interruptions
        // once four consecutive quarters agree. Keep acquisition unbounded.
        if (bs_dist((g->start_q8 + 128) / 256, rate) > 120)
            g->start_q8 = 0;
        if (automatic && g->phase == 4 && bs_dist(written, rate) < 120) {
            if (!g->start_q8)
                g->start_q8 = g->nominal * 256;
            g->start_q8 = (31 * g->start_q8 + written * 256 + 16) / 32;
        }
        // Do not advertise a lock while the slew limiter is still
        // catching up from outside the permitted band.
        unsigned need = d->bpm10 < 1190 ? 20 : 12;
        if (phase * 8 > d->period || d->music.fast_mode)
            g->stable = 0;
        else if (g->stable < 32)
            ++g->stable;
        if (g->stable >= need && bs_dist(written, g->nominal) * 100 <= g->nominal * 3 &&
            ((d->confidence >= 88 && kicks) ||
             (g->stable >= 24 && d->confidence >= 97 && d->bpm10 >= 1190 && !d->music.weak)))
            g->centre = g->nominal;
    }
    if (g->centre && !g->anchored && g->phase >= 4 && kicks)
        g->anchored = 1;
    return 1;
}
#endif
