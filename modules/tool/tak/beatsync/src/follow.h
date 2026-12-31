#ifndef TAK_BEATSYNC_FOLLOW_H
#define TAK_BEATSYNC_FOLLOW_H

#include "clock_dn2.h"
#include "guard.h"

// The audio ISR observes the track cursor and counts blocks at the saved
// tempo. Only the UI task can write to the clock. Units are 1/120 BPM.
typedef struct {
    volatile uint32_t saved;
    uint32_t written, last_step;
    bs_pattern_state pattern;
    uint8_t previous, moving, owned, flip, wrapped;
    int32_t applied_recovery, recovery;
    volatile uint8_t restored;
    int32_t trim_ms, error_ms, nudge;
    uint32_t hold_rate, deadline, cue_period;
    bs_guard guard;
    uint8_t safe, measured, pending, classic;
    volatile uint8_t armed;
} bs_follow;

static void bs_release(bs_follow *f)
{
    f->armed = 0;
    f->restored = 0;
    f->applied_recovery = f->recovery = 0;
    if (f->owned && bs_internal() && bs_rate() == f->written)
        bs_set_rate(f->saved);
    f->guard = (bs_guard){0};
    f->pending = f->measured = 0;
    f->nudge = f->hold_rate = 0;
    f->owned = 0;
    f->moving = f->wrapped = 0;
    f->previous = 0;
}

static int bs_arm(bs_follow *f)
{
    if (f->armed)
        return 1;
    if (!bs_target_ok() || !bs_internal())
        return 0;
    uint32_t rate = bs_rate();
    if (rate < 30 * 120 || rate > 300 * 120)
        return 0;
    f->saved = f->written = rate;
    f->pattern = bs_read_pattern();
    f->armed = 1;
    return 1;
}

// The normal-speed cursor changes one 24th of a beat before the step.
// Sample it at the same block as the detector. Close the shortest phase
// error by slewing the clock, with headroom to acquire from either side.
static int32_t bs_phase_error(const bs_follow *f, const bs_detector *d)
{
    int32_t period = (int32_t)d->period;
    int32_t phase = (int32_t)((d->time - d->phase_origin) % d->period);
    // The rendered transient follows the sequencer step by about five
    // 32-sample blocks on the coupled DN2 (including the audio pipeline).
    phase += bs_cursor_lead((uint32_t)period);
    // Positive trim delays the output. Choose the shortest circular path.
    phase -= f->trim_ms * 3 / 2;
    if (f->flip)
        phase -= period / 2;
    phase = (phase + period * 2 + period / 2) % period - period / 2;
    return phase;
}

// Keep temporary compensation for a saved-tempo restore out of the
// fractional tempo estimator. The actual clock is still f->written.
static uint32_t bs_musical_rate(const bs_follow *f)
{
    return (uint32_t)((int32_t)f->written - f->applied_recovery);
}

// A wrap or pattern mute can briefly restore the pattern tempo. N captured
// blocks at that tempo span N-1 known intervals. Repay the measured
// phase difference over three quarters, leaving the next wrap clear.
// The ISR caps the count at 96, much less than three quarters at 300 BPM.
static void bs_reapply_rate(bs_follow *f)
{
    if (!f->owned || f->written == f->saved || !bs_internal() || bs_rate() != f->saved)
        return;
    enum { QUARTERS = 3 };
    unsigned samples = f->restored;
    unsigned gap = samples ? samples - 1 : 0;
    unsigned span = (QUARTERS * BS_RATE * 60u * 120u + f->written / 2) / f->written;
    int32_t difference = (int32_t)f->written - (int32_t)f->saved;
    f->recovery = difference * (int32_t)gap / (int32_t)(span - gap);
    f->wrapped = QUARTERS;
    bs_set_rate(f->written);
}

// OS 1.12 republishes the stored BPM when editing pattern mutes, at
// any step. Observe one edge per UI pass, including edits with no reset.
// A held mute can never authorize a later manual tempo change.
static inline void bs_service_mutes(bs_follow *f)
{
    if (!f->armed)
        return;
    bs_pattern_state prior = f->pattern;
    f->pattern = bs_read_pattern();
    if (prior.mutes != f->pattern.mutes && prior.id && prior.id == f->pattern.id &&
        prior.tempo == f->saved && f->pattern.tempo == f->saved &&
        f->moving && bs_transport() == 1)
        bs_reapply_rate(f);
}

static uint32_t bs_target(const bs_follow *f, const bs_detector *d)
{
    int32_t period = (int32_t)d->period;
    int32_t phase = bs_phase_error(f, d);
    int32_t nominal = (int32_t)d->bpm10 * 12;
    int32_t correction;
    int automatic = !f->flip && !f->trim_ms;
    if (f->guard.anchored && !f->guard.align && automatic) {
        // A continuous gain curve avoids jumping to full correction when
        // one attack crosses the 26 ms threshold. Preserve fast acquisition.
        nominal = (int32_t)f->guard.nominal;
        if (bs_protected(&f->guard) && !d->music.moving)
            nominal = (3 * (int32_t)bs_cruise(&f->guard) + nominal + 2) / 4;
        correction = phase * 3;
        // A strong kick can resolve a provisional phase more quickly.
        int quick = !bs_protected(&f->guard) && d->confidence >= 95 &&
                    (phase > 39 || phase < -39) && bs_supported(d);
        int gain = quick ? 16 : 4;
        if (phase > 39)
            correction += (phase - 39) * gain;
        if (phase < -39)
            correction += (phase + 39) * gain;
    } else if (d->music.range && f->owned && automatic && phase >= -39 && phase <= 39 &&
               bs_dist(bs_musical_rate(f), (uint32_t)nominal) <= 120)
        correction = phase * 3;
    else
        correction = (nominal * phase * 3) / (period * 5);
    int32_t cap = nominal / (f->safe ? 50 : 12);
    if (f->nudge)
        correction = f->nudge * (nominal / 50);
    if (correction > cap)
        correction = cap;
    if (correction < -cap)
        correction = -cap;
    return (uint32_t)(nominal + correction);
}

static uint32_t bs_clock_limits(const bs_follow *f, uint32_t target, uint32_t previous, int live)
{
    uint32_t centre = f->guard.centre;
    if (live && centre)
        target = bs_limit(target, centre, centre * 3 / 100);
    if (f->safe || (live && f->owned))
        target = bs_limit(target, previous, previous / (f->safe || centre ? 50 : 12));
    return target;
}

static void bs_follow_block(bs_follow *f, const bs_detector *d, uint8_t step)
{
    if (!f->armed)
        return;
    uint32_t current = bs_rate();
    // OS 1.12 also reapplies the stored pattern tempo on loop boundaries.
    // It does so just AFTER the step changes. Reapply immediately instead
    // of running a complete quarter at the stored rate until the next step 5.
    // A UI tick may drain the last step-16 blocks after the device
    // has wrapped. Check the hardware cursor before treating a saved
    // pattern tempo on that edge as a manual override.
    if (f->owned && current == f->saved && current != f->written &&
        (step == 1 || (step == 16 && f->previous == 16 && bs_step() == 1))) {
        bs_reapply_rate(f);
        current = bs_rate();
    }
    if (!bs_internal() || current != f->written) {
        // External clock or manual tempo took ownership. Never overwrite it.
        bs_release(f);
        return;
    }
    int live = !f->classic && d->music.range;
    if ((f->moving && d->time - f->last_step > BS_RATE / 2) ||
        (!live && f->owned && !f->hold_rate &&
         (!d->period || (!d->music.range && d->time - d->phase_origin > 2 * BS_RATE)))) {
        bs_release(f);
        return;
    }
    if (step == f->previous)
        return;
    uint8_t old = f->previous;
    f->previous = step;
    if (!step || !old)
        return;
    f->moving = 1;
    f->last_step = d->time;
    if ((step - 1) % 4 != 0)
        return;
    bs_guard *g = &f->guard;
    int32_t boost = 0;
    if (f->wrapped) {
        --f->wrapped;
        if (live && f->owned && !f->hold_rate && !f->nudge)
            boost = f->recovery;
    }
    uint32_t target = f->hold_rate;
    g->returning = 0;
    f->measured = 0;
    if (!target) {
        int phase = d->period ? bs_phase_error(f, d) : 0;
        if (live && !bs_track(g, d, phase, bs_musical_rate(f))) {
            f->nudge = 0;
            if (!g->nominal || !f->owned)
                return;
            target = g->nominal;
            if (g->anchored && !g->align && !f->flip && !f->trim_ms &&
                (!bs_fresh(d) || (bs_protected(g) && phase >= -60 && phase <= 60)) &&
                bs_returning(&d->music, g->nominal, &phase)) {
                g->coast = 0;
                g->returning = f->measured = 1;
                f->error_ms = phase * 2 / 3;
                target = (uint32_t)((int)g->nominal + phase * 4);
            }
        } else {
            if (!live && (!d->period || d->confidence < BS_MIN_CONFIDENCE ||
                          (!d->music.range && d->time - d->phase_origin > d->period + 90)))
                return;
            f->measured = 1;
            f->error_ms = phase * 2 / 3;
            target = bs_target(f, d);
        }
    }
    f->nudge = 0;
    // The slew limit can take a further beat to unwind a correction.
    // Separate the unassisted musical rate from the actual clock through
    // the entire return to nominal, including the last limited step.
    uint32_t normal = bs_clock_limits(f, target, bs_musical_rate(f), live);
    target = normal;
    if (boost || f->applied_recovery) {
        target = (uint32_t)((int32_t)normal + boost);
        if (!g->centre)
            target = bs_limit(target, normal, normal / 50);
        target = bs_clock_limits(f, target, f->written, live);
    }
    f->applied_recovery = (int32_t)target - (int32_t)normal;
    if (target == f->written)
        return;
    if (bs_internal() && bs_rate() == f->written) {
        bs_set_rate(target);
        f->written = target;
        f->owned = 1;
    }
}
#endif
