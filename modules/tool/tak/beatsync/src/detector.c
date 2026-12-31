#include "detector.h"

// 32-sample blocks at 48 kHz. Only called from the UI task.
enum { MIN_PERIOD = 500, MAX_PERIOD = 1125, REFRACTORY = 210, ATTACK = 48 };

void bs_reset(bs_detector *d, uint32_t source)
{
    *d = (bs_detector){.source = source};
}

static uint32_t magnitude(int32_t x)
{
    return (uint32_t)(x < 0 ? -x : x);
}

// Learn a sustained bass cycle from repeated positive crossings (30-150 Hz).
// A kick need not exceed the note's level: detect the change from the previous
// cycle. Keep independent predictors so stereo cancellation cannot hide a kick.
static uint32_t transient(bs_channel *c, uint32_t time)
{
    int32_t sample = c->bass >> 8;
    if (sample > 0 && c->delay[(time - 1) & 63] <= 0) {
        uint32_t span = time - c->crossing;
        c->crossing = time;
        if (span >= 10 && span <= 50 && magnitude((int32_t)span - (int32_t)c->cycle) <= 1) {
            if (c->stable < 3)
                ++c->stable;
        } else {
            c->stable = 0;
        }
        c->cycle = span <= 50 ? span : 0;
    }
    c->delay[time & 63] = (int16_t)sample;
    if (c->stable >= 2 && time - c->crossing <= 50)
        sample -= c->delay[(time - c->cycle) & 63];
    return magnitude(sample);
}

typedef struct {
    uint32_t period256, score, confidence, phase;
} grid;

// Fit recent onsets to a beat grid, allowing a missing kick or an interleaved
// offbeat. Stop at the first incompatible interval so an old tempo can age out.
static grid candidate(const bs_detector *d, uint32_t period, uint32_t stride)
{
    grid none = {0};
    if (period < MIN_PERIOD - 24 || period > MAX_PERIOD + 24)
        return none;
    uint32_t hits = 1, gaps = 0, error = 0;
    uint32_t sx = 0, sy = 0, sxx = 0, sxy = 0, step = 0;
    for (uint32_t i = stride; i < d->count; i += stride) {
        uint32_t delta = d->onset[i - stride] - d->onset[i];
        uint32_t beats = delta > period + period / 2 ? 2 : 1;
        uint32_t age = d->onset[0] - d->onset[i];
        uint32_t x = step + beats;
        uint32_t diff = magnitude((int32_t)age - (int32_t)(x * period));
        if (diff > (hits == 2 ? 48u : 36u))
            break;
        // A single extra hit halfway through a steady beat must not turn
        // the older beats into a sequence of "missing" double-time kicks.
        if (beats == 2 &&
            (stride == 2 || (gaps >= 2 && gaps != hits - 1) || (hits >= 5 && diff > 24)))
            break;
        if (beats == 1 && gaps >= 2 && gaps == hits - 1)
            break;
        if (stride == 2) {
            uint32_t mid = d->onset[i - 2] - d->onset[i - 1];
            if (magnitude((int32_t)mid - (int32_t)(delta / 2)) > 42)
                break;
        }
        ++hits;
        step = x;
        gaps += beats - 1;
        error += diff;
        sx += x;
        sy += age;
        sxx += x * x;
        sxy += x * age;
        period = (age + x / 2) / x;
    }
    uint32_t sparse = gaps == hits - 1;
    if (hits < 5 && !(sparse && hits == 4 && error <= 8))
        return none;
    // Least-squares slope in Q8 blocks. Centering the fit suppresses jitter.
    // Divide before shifting so even 18 hits two beats apart fit in 32 bits.
    uint32_t den = hits * sxx - sx * sx;
    uint32_t num = hits * sxy - sx * sy;
    uint32_t q = (num / den) * 256 + ((num % den) * 256 + den / 2) / den;
    if (q < (MIN_PERIOD - 5) * 256 || q > (MAX_PERIOD + 5) * 256)
        return none;
    if (q < MIN_PERIOD * 256)
        q = MIN_PERIOD * 256;
    if (q > MAX_PERIOD * 256)
        q = MAX_PERIOD * 256;
    int32_t phase = ((int32_t)(sy * 256) - (int32_t)(sx * q)) / (int32_t)(hits * 256);
    // The fitted phase must be at or before the current block.
    if (phase < -ATTACK)
        return none;
    // Five regular hits suffice. Four closely aligned hits on a sparse
    // grid span six beat intervals, providing similar evidence.
    uint32_t penalty = error / (hits - 1) + (sparse ? 2 : 4 * gaps);
    // A short regular fragment after erratic hits can occur by chance.
    // Require more evidence on acquisition, without slowing a tempo change
    // on a track we already follow.
    if (!d->period) {
        uint32_t unmatched = d->count - 1 - (hits - 1) * stride;
        penalty += 4 * (unmatched < 6 ? unmatched : 6);
    }
    uint32_t evidence = 16 * hits + (hits == 4 ? 16 : 0);
    if (evidence < BS_MIN_CONFIDENCE + penalty)
        return none;
    uint32_t confidence = evidence - penalty;
    if (confidence > 100)
        confidence = 100;
    return (grid){q, hits * 100 - penalty, confidence, d->onset[0] - (uint32_t)phase};
}

static void onset(bs_detector *d)
{
    if (d->count < BS_HISTORY)
        ++d->count;
    for (uint32_t i = d->count - 1; i > 0; --i) {
        d->onset[i] = d->onset[i - 1];
        d->weight[i] = d->weight[i - 1];
    }
    d->onset[0] = d->time - ATTACK;
    // Phase interference with a sustained note can imitate alternating
    // accents. Use amplitude for octave decisions only after a quiet lead-in.
    uint32_t gap = d->count > 1 ? d->onset[0] - d->onset[1] : 0;
    d->weight[0] = gap < MIN_PERIOD - 24 || d->background * 16 < d->strength ? d->strength : 0;
    if (d->count < 4)
        return;

    // Consistently alternating accents indicate subdivisions. Use the
    // stronger pulse as the phase reference, never a lone loud hit.
    uint32_t lo[2] = {65536, 65536}, hi[2] = {0, 0};
    for (uint32_t i = 0; i < d->count && i < 9; ++i) {
        uint32_t accent = d->weight[i], side = i & 1;
        if (accent < lo[side])
            lo[side] = accent;
        if (accent > hi[side])
            hi[side] = accent;
    }
    uint32_t pair = d->onset[0] - d->onset[2];
    uint32_t alternating =
        pair <= MAX_PERIOD + 24 && magnitude((int32_t)gap - (int32_t)(pair / 2)) <= 42;
    if (!lo[0] || !lo[1])
        alternating = 0;
    if (alternating && lo[1] * 8 > hi[0] * 9)
        return;
    grid best = candidate(d, pair, 2);
    if (!alternating || lo[0] * 8 <= hi[1] * 9) {
        grid normal = candidate(d, gap, 1);
        grid double_time = {0};
        if (gap > MAX_PERIOD + 5)
            double_time = candidate(d, (gap + 1) / 2, 1);
        if (normal.score > best.score)
            best = normal;
        if (double_time.score > best.score)
            best = double_time;
    }
    if (!best.score)
        return;
    d->period = (best.period256 + 128) / 256;
    d->bpm10 = (600 * BS_RATE * 256 + best.period256 / 2) / best.period256;
    d->phase_origin = best.phase;
    d->confidence = best.confidence;
}

#include "music.h"

void bs_process(bs_detector *d, const bs_block *block)
{
    ++d->time;
    if (d->music.range) {
        music_process(d, block);
        return;
    }
    uint32_t bass = 0, level_peak = 0;
    for (uint32_t side = 0; side < 2; ++side) {
        bs_channel *c = &d->channel[side];
        c->peak -= (c->peak + 511) >> 9;
        for (uint32_t i = 0; i < BS_SAMPLES; ++i) {
            int32_t sample = block->sample[i][side];
            uint32_t level = magnitude(sample);
            if (level > c->peak)
                c->peak = level;
            c->low += (sample * 256 - c->low) >> 3;
            c->bass += (c->low - c->bass) >> 3;
        }
        if (d->source == BS_STEREO || d->source == side + 1) {
            uint32_t level = magnitude(c->bass) >> 8;
            if (level > level_peak)
                level_peak = level;
            uint32_t energy = transient(c, d->time);
            if (energy > bass)
                bass = energy;
        }
    }
    d->fast += bass;
    d->fast -= (d->fast + 7) >> 3;
    d->slow += bass;
    d->slow -= (d->slow + 127) >> 7;
    d->reference -= (d->reference + 2047) >> 11;
    if (d->fast > d->reference)
        d->reference = d->fast;
    uint32_t age = d->time - d->attack;
    if (d->count && age > 4 * BS_RATE)
        d->count = 0;
    if (d->period) {
        uint32_t since_fit = d->time - d->phase_origin;
        if (since_fit > 4 * BS_RATE) {
            d->period = d->bpm10 = d->confidence = 0;
        } else if (since_fit > d->period + 90 && d->confidence && !(since_fit & 63)) {
            --d->confidence;
        }
    }
    if (d->strength) {
        if (level_peak > d->strength)
            d->strength = level_peak;
        if (age == ATTACK) {
            onset(d);
            d->strength = 0;
        }
    } else if ((!d->count || age >= REFRACTORY) && d->fast > 7 * 72 && d->fast * 4 > d->reference &&
               d->fast * 8 > d->slow) {
        d->attack = d->time;
        d->strength = level_peak + 1;
        d->background = 0;
        for (uint32_t side = 0; side < 2; ++side) {
            if (d->source != BS_STEREO && d->source != side + 1)
                continue;
            for (uint32_t j = 24; j < 56; ++j) {
                uint32_t level = magnitude(d->channel[side].delay[(d->time - j) & 63]);
                if (level > d->background)
                    d->background = level;
            }
        }
    }
}

uint32_t bs_phase(const bs_detector *d)
{
    if (!d->period)
        return 0;
    return ((d->time - d->phase_origin) % d->period) * 100 / d->period;
}
