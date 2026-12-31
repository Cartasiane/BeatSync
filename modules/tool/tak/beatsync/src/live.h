#ifndef TAK_BEATSYNC_LIVE_H
#define TAK_BEATSYNC_LIVE_H

#include "follow.h"

enum { BS_FREE, BS_BEAT, BS_BAR };
typedef struct {
    uint32_t anchor, period, count;
    int32_t accents[4];
    uint8_t sampled, best, votes, manual;
} bs_bar;

// Score four possible downbeats only once per beat, after the kick body.
// Equal quarters, 1/3 ties and short fills should leave BAR unavailable.
static void bs_accent(bs_bar *b, const bs_music *m, uint32_t age)
{
    uint32_t at = m->head - (age - m->part + 7) / 15;
    int low = 0, onset = 0, change = 0;
    for (int i = -2; i <= 5; ++i) {
        uint32_t t = (at + i) & (BS_RING - 1);
        int bass = m->envelope[t][0];
        if (bass > low)
            low = bass;
        if (m->onset[t] > onset)
            onset = m->onset[t];
        int rise = m->mid[t] - m->mid[(t - 6) & (BS_RING - 1)];
        if (rise > change)
            change = rise;
    }
    unsigned slot = (b->count - 1) & 3;
    int score = 3 * low + 2 * onset + change;
    b->accents[slot] = b->accents[slot] * 3 / 4 + score;
    if (slot != 3 || b->count < 8)
        return;
    int peak = 0, other = 0;
    unsigned winner = 0;
    for (unsigned i = 0; i < 4; ++i) {
        int x = b->accents[i];
        if (x > peak) {
            other = peak;
            peak = x;
            winner = i;
        } else if (x > other)
            other = x;
    }
    if (winner != b->best)
        b->votes = 0;
    b->best = (uint8_t)winner;
    if (peak < 60 || (peak - other) * 6 < peak)
        b->votes = 0;
    else if (b->votes < 3)
        ++b->votes;
}

static void bs_bar_tick(bs_bar *b, const bs_detector *d)
{
    if (!bs_fresh(d)) {
        if (b->count)
            *b = (bs_bar){0};
        return;
    }
    uint32_t p = d->period, age = (d->time - d->phase_origin) % p;
    uint32_t beat = d->time - age;
    int delta = (int32_t)(beat - b->anchor);
    // A phase refinement can move a just-observed edge back into the future.
    if (b->count && delta < -(int)p * 3 / 4)
        return;
    if (b->count && (p * 10 < b->period * 9 || p * 10 > b->period * 11 || delta < -(int)p / 4 ||
                     delta > (int)p * 5 / 4 || (delta > (int)p / 4 && delta < (int)p * 3 / 4)))
        *b = (bs_bar){0};
    if (!b->count || delta > (int)p / 2) {
        ++b->count;
        b->sampled = 0;
    }
    b->period = p;
    b->anchor = beat;
    if (!b->sampled && !b->manual && age >= 150 && d->music.range) {
        b->sampled = 1;
        bs_accent(b, &d->music, age);
    }
}

static int bs_bar_ready(const bs_bar *b)
{
    return b->count && (b->manual || b->votes >= 2);
}

static int32_t bs_offset(const bs_follow *f, uint32_t period)
{
    return f->trim_ms * 3 / 2 + (f->flip ? (int32_t)period / 2 : 0);
}

static void bs_align(bs_bar *b, const bs_follow *f, uint32_t now)
{
    if (!b->count)
        return;
    int age = (int32_t)(now - b->anchor) - bs_offset(f, b->period);
    int p = (int)b->period;
    int nearest = (age + (age < 0 ? -p : p) / 2) / p;
    b->best = (uint8_t)((b->count - 1 + nearest) & 3);
    b->manual = 1;
}

// One explicit PLAY, one bounded deadline. No delayed launch after a
// dropout, cancellation, manual clock change, lost bar or stalled task.
enum { BS_LEAD = 22, BS_LATE = 40 };
static int bs_cue(bs_follow *f, const bs_detector *d, const bs_bar *b, unsigned mode, uint32_t now)
{
    if ((mode != BS_BEAT && mode != BS_BAR) || !f->armed || f->hold_rate || !bs_fresh(d) ||
        !bs_launch_ok() || !bs_internal() || bs_rate() != f->written || bs_transport() ||
        !b->count || (mode == BS_BAR && !bs_bar_ready(b)))
        return 0;
    uint32_t p = d->period;
    if ((int32_t)(now - b->anchor) > (int32_t)(p + BS_RATE / 5))
        return 0;
    unsigned beats = mode == BS_BAR ? 4 : 1;
    unsigned steps = (b->best - (b->count - 1)) & (beats - 1);
    uint32_t due = b->anchor + steps * p + bs_offset(f, p);
    while ((int32_t)(due - now) < BS_LEAD + 4)
        due += beats * p;
    f->deadline = due - BS_LEAD;
    f->cue_period = p;
    f->pending = (uint8_t)mode;
    return 1;
}

static int bs_service_cue(bs_follow *f, const bs_detector *d, const bs_bar *b, uint32_t now)
{
    if (!f->pending)
        return 1;
    int lag = (int32_t)(now - f->deadline);
    if (!f->armed || f->hold_rate || !bs_fresh(d) || !b->count || !bs_launch_ok() ||
        !bs_internal() || bs_rate() != f->written || bs_transport() || lag > BS_LATE ||
        d->period * 20 < f->cue_period * 19 || d->period * 20 > f->cue_period * 21 ||
        (f->pending == BS_BAR && !bs_bar_ready(b))) {
        f->pending = 0;
        return 0;
    }
    if (lag < 0)
        return 1;
    int beats = f->pending == BS_BAR ? 4 : 1;
    f->pending = 0;
    int p = (int)d->period;
    int slot = (int)((b->best - (b->count - 1)) & (beats - 1));
    int span = p * beats;
    int error = (int32_t)(f->deadline + BS_LEAD - b->anchor) - bs_offset(f, d->period) - slot * p;
    error = (error + span * 3 + span / 2) % span - span / 2;
    if (error > 36 || error < -36)
        return 0;
    bs_start();
    if (bs_transport() != 1 || !bs_internal() || bs_rate() != f->written)
        return 0;
    uint32_t rate = d->bpm10 * 12;
    bs_set_rate(rate);
    f->written = rate;
    if (!f->classic && d->music.range)
        f->guard.nominal = rate;
    f->owned = 1;
    return 1;
}
#endif
