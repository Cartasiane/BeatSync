// Included in detector.c so both the SDK and standalone host use the same DSP.
// Stereo envelopes at 100 Hz. No floating point or FFT in the guest.
#ifndef BS_MUSIC_H
#define BS_MUSIC_H
enum { MASK = BS_RING - 1, HOP = 15, SLICE = 31 };
_Static_assert(BS_RING > BS_WINDOW + BS_LAGS && !(BS_RING & MASK), "autocorrelation history");
_Static_assert(HOP *SLICE >= BS_LAGS, "cover every lag");
static uint32_t lower(uint32_t r)
{
    return r == BS_HIGH ? 1600 : r == BS_FAST ? 1200 : r == BS_CLUB ? 1000 : 800;
}
static uint32_t upper(uint32_t r)
{
    return r == BS_SMART || r == BS_HIGH ? 2100 : r == BS_CLUB ? 1550 : 1800;
}

// Subtract the outgoing product from the sliding sum. Each band is
// bounded by +/-127, so |ACF| <= 10,322,560 even at full scale.
static void correlation(bs_music *m, uint32_t first)
{
    uint32_t now = m->head, old = now - BS_WINDOW;
    int a = m->envelope[now & MASK][0], b = m->envelope[now & MASK][1];
    int c = m->envelope[old & MASK][0], e = m->envelope[old & MASK][1];
    int u = m->onset[now & MASK], v = m->onset[old & MASK];
    for (uint32_t k = first; k < first + SLICE && k < BS_LAGS; k++) {
        const int8_t *x = m->envelope[(now - k) & MASK], *y = m->envelope[(old - k) & MASK];
        m->acf[k][0] += a * x[0] - c * y[0];
        m->acf[k][1] += b * x[1] - e * y[1];
        m->acf[k][2] += u * m->onset[(now - k) & MASK] - v * m->onset[(old - k) & MASK];
    }
}
static int norm(const bs_music *m, uint32_t k)
{
    return ((m->acf[k][0] >> 4) * (int)m->scale[0] + (m->acf[k][1] >> 4) * (int)m->scale[1]) >> 10;
}

// Six beat multiples discriminate a real pulse from a syncopated subdivision.
// Linear interpolation gives sub-frame lag resolution. One candidate per block.
// Keep the extended search open. When 3:2 or 4:3 subdivisions are
// nearly tied, prefer the central dance range during acquisition.
static int preference(const bs_music *m, uint32_t bpm, int score)
{
    if (m->range != BS_SMART || score <= 0)
        return score;
    if (bpm < 1190 || bpm > 1810)
        return score - score / 5;
    return score;
}

static int music_score(const bs_music *m, uint32_t bpm10)
{
    uint32_t p = (60000u * 256 + bpm10 / 2) / bpm10;
    int total = 0;
    for (uint32_t n = 1; n <= 6; n++) {
        uint32_t lag = n * p, k = lag >> 8;
        int f = lag & 255;
        int a = norm(m, k), b = k + 1 < BS_LAGS ? norm(m, k + 1) : a;
        total += ((256 - f) * a + f * b) >> 8;
    }
    return preference(m, bpm10, total);
}

// A clear upper-band pulse can survive a bass dropout. The energy
// floor is measured over the same window as the normalized correlation.
static int strong_edges(const bs_music *m)
{
    return m->acf[0][1] > BS_WINDOW * 300;
}

// Resolve a broad tempo peak between 10 ms lag bins. Interpolate only
// when the sixth multiple forms a local maximum near the winning tempo.
// The normalized correlation is bounded by 1,290,320, so the numerator
// of the fractional correction fits in signed 32 bits.
static uint32_t refine_tempo(const bs_music *m)
{
    uint32_t bpm = m->best;
    if (!strong_edges(m) || m->score <= 2400)
        return bpm;
    uint32_t k = (360000 + bpm / 2) / bpm;
    if (k + 1 >= BS_LAGS || k >= m->frames)
        return bpm;
    int a = norm(m, k - 1), b = norm(m, k), c = norm(m, k + 1);
    int curvature = 2 * b - a - c;
    if (b < a || b < c || curvature <= 18)
        return bpm;
    int lag = 256 * (int)k + (c - a) * 128 / curvature;
    uint32_t refined = (360000 * 256 + lag / 2) / lag;
    if (refined < lower(m->range) || refined > upper(m->range) ||
        magnitude((int)refined - (int)bpm) > 7)
        return bpm;
    return refined;
}

static int bass_light(const bs_music *m)
{
    return (m->score < 3500 && strong_edges(m) && m->acf[0][0] < (m->acf[0][1] >> 1)) ||
           (m->acf[0][1] > BS_WINDOW * 200 && m->acf[0][0] < (m->acf[0][1] >> 5));
}

// Stationary tones and hiss can produce short-lag correlations. Check
// the last second in 25 groups of 40 ms, only while seeking a first fit.
// A weak fit also needs support from treble changes or repeated onsets.
static int music_dynamics(const bs_music *m)
{
    int fast = m->score < 1600;
    int lo = 1024, hi = 0, total = 0, edges = 0;
    for (int k = 0; k < 100; k += 4) {
        uint32_t i = m->head - k;
        int energy = m->level[i & MASK] + m->level[(i - 1) & MASK] + m->level[(i - 2) & MASK] +
                     m->level[(i - 3) & MASK];
        total += energy;
        if (fast)
            for (int j = 0; j < 4; ++j)
                edges += (int)magnitude(m->envelope[(i - j) & MASK][1]);
        if (energy < lo)
            lo = energy;
        if (energy > hi)
            hi = energy;
    }
    // A dense mix can have little level contrast. Accept the lower
    // threshold when both bands vary and onsets reinforce the tempo.
    int bass = m->acf[0][0], treble = m->acf[0][1];
    int dense = bass > treble / 2 && bass < 4 * treble && m->score >= 512 && m->fast_score >= 750 &&
                edges * 10 > total && total > 3 * hi;
    if (!fast || dense)
        return (hi - lo) * 8 > hi;
    int onsets = m->fast_score >= 1800 || (m->fast_score >= 1000 && total < 10 * hi);
    return 4 * lo + 4 < 3 * hi && total > 3 * hi && (edges * 10 > total || onsets);
}

static void music_vote(bs_detector *d)
{
    bs_music *m = &d->music;
    int treble_only = (!d->period || m->weak) && strong_edges(m) &&
                      m->acf[0][0] < (m->acf[0][1] >> 5);
    // Alternating kick/snare accents can make every other beat louder.
    // Compare the double-time explanation at the same instant. Require
    // bass at odd lags too. After 16 s, an established double-time grid
    // may carry through missing kicks if its correlation still holds.
    if (m->range == BS_SMART && m->best >= 800 && m->best <= 1050 && m->score > 0) {
        uint32_t fast = m->best * 2;
        int score = music_score(m, fast);
        uint32_t p = (60000 * 256 + fast / 2) / fast;
        int odd = 0;
        for (uint32_t i = 1; i <= 5; i += 2) {
            uint32_t lag = i * p, k = lag >> 8;
            int f = lag & 255;
            odd += (256 - f) * (m->acf[k][0] >> 8) + f * (m->acf[k + 1][0] >> 8);
        }
        int acquired = d->period && magnitude((int)d->bpm10 - (int)fast) < 20;
        if (score > 700 && (odd > 0 || (acquired && m->steady >= 6 && m->frames >= 1600)) &&
            score * (acquired ? 4 : 3) >= m->score) {
            m->best = fast;
            m->score = score;
        }
    }
    if (m->acquiring && !d->period && !music_dynamics(m)) {
        m->votes = 0;
        return;
    }
    int provisional = m->fast_mode && d->period;
    // Short attacks can carry the beat before a bass pattern appears.
    // Usually require three agreeing scans. Limit this fallback to startup
    // and let the normal two-band fit take over once it has enough history.
    int acquiring = !d->period ? m->frames <= 650 : provisional && m->frames <= 1000;
    if (acquiring && !treble_only && m->score < 1600 && (d->period || m->score >= 100) &&
        m->fast_score >= (d->period ? 450 : 500) && m->silent <= 30) {
        m->fast_mode = 1;
        m->best = m->fast_best;
    } else if (m->score < (treble_only ? 850 : 1128) || m->silent > 30) {
        m->votes = 0;
        return;
    } else
        m->fast_mode = 0;
    if (!m->fast_mode && !provisional && d->period && magnitude((int)m->best - (int)d->bpm10) > 15) {
        int prior = music_score(m, d->bpm10);
        // A provisional double-time estimate must yield to a much stronger
        // half-time fit. The six-vote rule below still applies.
        int half = m->acquiring && magnitude((int)(m->best * 2) - (int)d->bpm10) < 20 &&
                   m->score > prior * 2;
        if (prior > 640 && m->score < prior + 1550 && !half)
            m->best = d->bpm10;
    }
    uint32_t bpm = refine_tempo(m);
    if (magnitude((int)bpm - (int)m->candidate) <= 10) {
        if (m->votes < 6)
            m->votes++;
    } else
        m->votes = 1;
    m->candidate = bpm;
    uint32_t need = m->fast_mode && !d->period ? 3 : 2;
    if (m->range == BS_SMART && m->fast_mode && m->fast_score >= 1250)
        need = 2;
    if (d->period && ((!m->fast_mode && magnitude((int)bpm - (int)d->bpm10) > 18) ||
                      (m->range == BS_SMART && magnitude((int)bpm - (int)d->bpm10) > 50)))
        need = 6;
    if (m->range == BS_SMART && !d->period && !m->fast_mode && m->frames < 200 &&
        m->frames >= 150 && m->score >= 1600 && !treble_only)
        need = 1;
    if (m->votes < need)
        return;
    if (d->period && magnitude((int)bpm - (int)d->bpm10) <= 10 &&
        !m->fast_mode && m->frames > 400 && !provisional)
        bpm = (2 * d->bpm10 + bpm + 1) / 3;

    if (provisional && !m->fast_mode)
        m->weak = 1;
    if (!m->fast_mode && m->frames <= 400 && !provisional) {
        m->steady = 0;
        m->weak = bass_light(m);
    }
    // On a steady digital source reject small changes in the rounded
    // tempo. Keep phase tracking live and let a sustained change through.
    if (m->range == BS_SMART && d->period && m->steady >= 6 &&
        !m->moving && !m->fast_mode && m->vinyl != BS_VINYL &&
        magnitude((int)m->candidate - (int)d->bpm10) <= 3) {
        int drift = (int)m->candidate - (int)d->bpm10;
        m->bias = m->bias * 3 / 4 + drift;
        if (magnitude(m->bias) < 6)
            bpm = d->bpm10;
        else
            m->bias = 0;
    } else
        m->bias = 0;
    m->phase_bpm = bpm;
    m->phase_at = m->head;
    m->phase_bin = 0;
    m->phase_count = (60000 + bpm / 2) / bpm;
    m->peak = m->nearby = -1000000;
    // Map the last accepted beat to the same 10 ms bins as the new scan.
    m->expected = 0;
    if (d->period && magnitude((int)bpm - (int)d->bpm10) <= 10) {
        uint32_t age = (d->time - d->phase_origin) % d->period;
        m->expected = (age + d->period - m->part - (HOP - 4)) % d->period / HOP;
    } else {
        // Treat phase acquired from a bass-light break as provisional.
        m->weak = bass_light(m);
        m->steady = 0;
        m->correction_votes = 0;
    }
}

// A louder offbeat hat can pull the folded peak ahead of the kick.
// Look for a coherent broadband attack within two bins. Compensate
// only if it is on or after the peak and the opposite click dominates.
// Bounded to 14..24 blocks (9..16 ms) before phase smoothing. Manual
// trim belongs to the sequencer and remains independent.
static uint32_t onset_delay(const bs_music *m)
{
    if (m->fast_mode || !strong_edges(m) || m->peak_contrast >= 0)
        return 0;
    int best = 0, shift = 0;
    for (int step = -2; step <= 2; ++step) {
        int bin = m->peak_pos - step;
        if (bin < 0)
            bin += (int)m->phase_count;
        if (bin >= (int)m->phase_count)
            bin -= (int)m->phase_count;
        if (m->attack[bin] > best) {
            best = m->attack[bin];
            shift = step;
        }
    }
    if (best < 360 || shift < 0 || m->peak_contrast >= -best / 3)
        return 0;
    return (uint32_t)(14 + shift * 5);
}

// A pitched kick starts in the mid band, then settles into the bass.
// Compare it with the other eighth note. Hats can mark either subdivision.
// Scan a single phase bin per block, folding up to 16 preceding beats.
static void music_phase(bs_detector *d)
{
    bs_music *m = &d->music;
    uint32_t bpm = m->phase_bpm;
    uint32_t period = (60000u * 256 + bpm / 2) / bpm;
    int score = 0, attack = 0, contrast = 0;
    int trans = 0;
    for (uint32_t beat = 1; beat <= 16; beat++) {
        uint32_t back = m->phase_bin + ((beat * period + 128) >> 8);
        if (back + 6 >= m->frames)
            break;
        uint32_t i = m->phase_at - back;
        int before = m->envelope[(i - 1) & MASK][0] + m->envelope[(i - 2) & MASK][0];
        int click = m->envelope[i & MASK][1] + m->envelope[(i + 1) & MASK][1] -
                    m->envelope[(i - 1) & MASK][1] - m->envelope[(i - 2) & MASK][1];
        uint32_t j = i - (m->phase_count + 1) / 2;
        int opposite = m->envelope[j & MASK][1] + m->envelope[(j + 1) & MASK][1] -
                       m->envelope[(j - 1) & MASK][1] - m->envelope[(j - 2) & MASK][1];
        int lead = m->mid[i & MASK] + m->mid[(i + 1) & MASK] -
                   m->mid[(i - 2) & MASK] - m->mid[(i - 1) & MASK];
        int body = m->mid[(i + 2) & MASK] + m->mid[(i + 3) & MASK];
        int decay = m->mid[(i + 4) & MASK] + m->mid[(i + 6) & MASK];
        int other = m->mid[(j - 2) & MASK] + m->mid[j & MASK] +
                    m->mid[(j + 2) & MASK] + m->mid[(j + 4) & MASK];
        int low = m->envelope[(i + 2) & MASK][0] + m->envelope[(i + 3) & MASK][0];
        int rise = m->envelope[i & MASK][0] + m->envelope[(i + 1) & MASK][0];
        int late = m->envelope[(i + 11) & MASK][0] + m->envelope[(i + 13) & MASK][0];
        int off = m->envelope[j & MASK][0] + m->envelope[(j + 3) & MASK][0];
        attack += m->level[i & MASK] + m->level[(i + 1) & MASK] -
                  m->level[(i - 1) & MASK] - m->level[(i - 2) & MASK];
        contrast += click - opposite;
        trans += m->onset[i & MASK] * 2 + m->onset[(i - 1) & MASK] + m->onset[(i + 1) & MASK];
        // Zero DC gain per band. Weights are fixed across BPM ranges and tracks.
        score += 10 * click + 9 * opposite + 8 * (lead + body) + 4 * decay - 6 * other +
                 3 * (late + off - 2 * low) + before - rise;
    }
    // With a clear attack use the transient itself. Keep the pitched
    // kick score for very quiet material and break ties for isolated hats.
    if (m->fast_mode && m->acf[0][0] + m->acf[0][1] > BS_WINDOW * 12)
        score = 12 * trans;
    else if (m->weak && m->acf[0][0] < (m->acf[0][1] >> 5))
        score += 2 * trans;
    // At most 16 differences of two pairs of bytes, hence |attack| <= 8160.
    m->attack[m->phase_bin] = (int16_t)attack;
    if (score > m->peak) {
        m->peak = score;
        m->peak_pos = (int)m->phase_bin;
        m->peak_contrast = contrast;
    }
    uint32_t dist = magnitude((int)m->phase_bin - (int)m->expected);
    if ((dist <= 3 || dist + 3 >= m->phase_count) && score > m->nearby) {
        m->nearby = score;
        m->near_pos = (int)m->phase_bin;
        m->near_contrast = contrast;
    }
    if (++m->phase_bin < m->phase_count)
        return;
    m->phase_bpm = 0;
    if (m->peak < 64 || m->silent > 30)
        return;
    uint32_t p = (900000 + bpm / 2) / bpm;
    // While the bass is missing, preserve a credible nearby pulse.
    // An unconfirmed phase may move immediately when the kick returns.
    int returning = m->weak && m->score > 4200 &&
                    m->acf[0][0] > (m->acf[0][1] >> 3);
    // During acquisition, let a returning bass line resolve a provisional
    // eighth-note choice. After eight seconds retain normal hysteresis.
    int resolve = m->frames <= 800 && m->weak && m->acf[0][0] > (m->acf[0][1] >> 1);
    // A user-requested phase search takes the next complete folded peak.
    // Retain the tempo, the audio history and the running transport.
    int relock = m->relock && d->time - m->relock <= 2 * BS_RATE && d->period;
    m->relock = 0;
    if (relock) {
        m->steady = m->correction_votes = m->opposite_votes = 0;
        m->moving = m->since = 0;
        p = d->period;
        bpm = d->bpm10;
    }
    if (!relock && (m->steady >= 8 || (m->weak && m->steady)) &&
        m->nearby * 100 >= m->peak * (returning ? 93 : resolve ? 100 : 70)) {
        m->peak_pos = m->near_pos;
        m->peak_contrast = m->near_contrast;
    }
    uint32_t age = (m->head - m->phase_at + (uint32_t)m->peak_pos) * HOP +
                   m->part + HOP - 4;
    age -= onset_delay(m);
    uint32_t origin = d->time - age;
    if (!relock && d->period && magnitude((int)bpm - (int)d->bpm10) <= 10) {
        // Keep phase continuous through offbeat accents and short breaks.
        uint32_t elapsed = d->time - d->phase_origin;
        int delta = (int)(elapsed % p) - (int)(age % p);
        if (delta > (int)p / 2)
            delta -= (int)p;
        if (delta < -(int)p / 2)
            delta += (int)p;
        int change = delta / 3;
        // A short fill must not flip the beat. Require persistent evidence
        // at the same displaced position before abandoning a running grid.
        if (magnitude(delta) >= p / 5) {
            int diff = (int)magnitude(delta - m->correction);
            if (diff > (int)p / 2)
                diff = (int)p - diff;
            if (diff > (int)p / 12)
                m->correction_votes = 0;
            m->correction = delta;
            int early = m->weak || (m->fast_mode && m->steady < 4) || m->frames <= 450;
            uint32_t required = early ? 1 : m->steady >= 8 ? 22 : 6;
            if (++m->correction_votes >= required) {
                m->steady = 0;
                change = delta;
                m->correction_votes = 0;
            } else
                change = 0;
        } else {
            m->correction_votes = 0;
            if (m->steady < 8)
                m->steady++;
        }
        origin = d->time - (elapsed % p) + (uint32_t)change;
        if (change > 0 && (uint32_t)change > elapsed % p)
            origin -= p;
    }
    if (m->score > 4200 && m->acf[0][0] > (m->acf[0][1] >> 2))
        m->weak = 0;
    d->period = p;
    d->phase_origin = origin;
    d->bpm10 = bpm;
    d->confidence = 75 + (m->score > 6000 ? 25 : (uint32_t)m->score / 240);
    m->last_fit = d->time;
}
// In an edited break, a sample can repeat on eighth notes without any kick.
// Look for two different loop lengths sharing one unambiguous eighth grid.
// Search only during acquisition, never in the interrupt. One mono point
// per audio block and a short history of waveform shapes bound the work.
static void loop_pair(bs_detector *d, uint32_t start, uint32_t lag)
{
    bs_music *m = &d->music;
    if (!m->loop_lag || start - m->loop_start > 6 * BS_RATE) {
        m->loop_lag = lag;
        m->loop_start = start;
        return;
    }
    if (magnitude((int)lag - (int)m->loop_lag) < 4)
        return;
    uint32_t bpm = 0, span = lag + m->loop_lag;
    // Odd eighth-note lengths of at least three rule out most simple
    // subdivisions. Reject multiple plausible tempos in the selected range.
    for (uint32_t n = 3; n <= 9; n += 2) {
        uint32_t other = (m->loop_lag * n + lag / 2) / lag;
        if (other < 3 || other > 9 || !(other & 1) ||
            magnitude((int)(other * lag) - (int)(n * m->loop_lag)) > n + other)
            continue;
        uint32_t candidate = (450000 * (n + other) + span / 2) / span;
        if (candidate < lower(m->range) || candidate > upper(m->range))
            continue;
        if (bpm)
            return;
        bpm = candidate;
    }
    if (!bpm || m->frames < 300 || m->score >= 600 || m->fast_score >= 600)
        return;
    uint32_t period = (900000 + bpm / 2) / bpm;
    // The original cut and the next splice must independently agree.
    uint32_t phase = (start + lag - m->loop_start) % period;
    if (phase > period / 16 && period - phase > period / 16)
        return;
    d->period = period;
    d->phase_origin = start + lag;
    m->loop_verified = d->time;
    d->bpm10 = bpm;
    d->confidence = BS_MIN_CONFIDENCE;
    m->last_fit = d->time;
    m->weak = 1;
}

static void loop_scan(bs_detector *d, int value)
{
    bs_music *m = &d->music;
    uint32_t t = d->time;
    m->wave[t & 4095] = (int8_t)value;
    if (d->period && m->loop_verified && t - m->loop_verified < BS_RATE &&
        m->weak && !m->fast_mode && (t % 16 == 0)) {
        int error = 0, energy = 0;
        for (unsigned j = 0; j < 48; j++) {
            int a = m->wave[(t - j) & 4095], b = m->wave[(t - j - m->lag) & 4095];
            error += (a - b) * (a - b);
            energy += a * a + b * b;
        }
        if (energy > 600 && error * 6 < energy)
            m->last_fit = t;
    }
    if (d->period || m->frames < 10 || m->frames > 900)
        return;
    if (m->back) {
        // Locate the splice by walking back one 20 ms window per block.
        uint32_t at = t - m->back;
        int error = 0, energy = 0;
        for (unsigned j = 0; j < 30; j++) {
            int a = m->wave[(at + j) & 4095];
            int b = m->wave[(at + j - m->lag) & 4095];
            error += (a - b) * (a - b);
            energy += a * a + b * b;
        }
        if (error * 3 < energy && m->back + m->lag + 32 < 4096)
            m->back += 31;
        else {
            if (m->back > 240 && error * 3 >= energy && energy > 300)
                loop_pair(d, at + 15 - m->lag, m->lag);
            m->back = 0;
        }
        return;
    }
    // A ten-bit shape only nominates a delay. Verify it against 60
    // waveform differences, then check agreement back to the splice.
    uint32_t key = 0;
    for (unsigned j = 0; j < 110; j += 11)
        key = key * 2 + (m->wave[(t - j) & 4095] > m->wave[(t - j - 4) & 4095]);
    uint32_t prev = m->shape[key];
    m->shape[key] = (uint16_t)t;
    uint32_t lag = (uint16_t)(t - prev);
    if (!prev || lag < 250 || lag > 2400 ||
        (m->loop_lag && magnitude((int)lag - (int)m->loop_lag) <= 2))
        return;
    int error = 0, energy = 0;
    for (unsigned j = 2; j <= 120; j += 2) {
        int a = m->wave[(t - j) & 4095] - m->wave[(t - j - 2) & 4095];
        int b = m->wave[(t - lag - j) & 4095] - m->wave[(t - lag - j - 2) & 4095];
        error += (a - b) * (a - b);
        energy += a * a + b * b;
    }
    if (energy > 600 && error * 5 < energy) {
        m->lag = lag;
        m->back = 31;
    }
}

// Same lag search as the normal detector with up to eight multiples
// of the onset envelope. Interpolate before scaling. The ten-bit shift
// keeps the product below 661 million, even at the maximum scale of 4096.
static void onset_vote(bs_music *m, int score)
{
    uint32_t period = (60000u * 256 + m->next / 2) / m->next;
    for (uint32_t n = 1; n <= 8; n++) {
        uint32_t lag = n * period, k = lag >> 8;
        if (k + 1 >= BS_LAGS)
            break;
        int f = lag & 255;
        int v = (m->acf[k][2] >> 4) * (256 - f) + (m->acf[k + 1][2] >> 4) * f;
        score += ((v >> 10) * (int)m->onset_scale) >> 8;
    }
    // Avoid switching from a credible quarter-note pulse to a louder
    // dotted subdivision at 4/3 of its tempo when evidence is weak.
    if (m->next >= 1600 && m->score < 1600 &&
        magnitude((int)(4 * m->fast_best) - (int)(3 * m->next)) <= 36)
        score = score * 3 / 4;
    // During a sparse intro the high band often plays subdivisions.
    // Demand stronger transient evidence outside the central octave.
    if (m->range == BS_SMART && (m->next < 1190 || m->next > 1810))
        score = score * 2 / 3;
    if (score > m->fast_score) {
        m->fast_score = score;
        m->fast_best = m->next;
    }
}

// An eighth-note alternative must win on both the initial transient and
// the following bass rise. Compare distinct beats, never raw loudness.
static int kick_evidence(const bs_music *m, uint32_t at)
{
    int bass = 0, onset = 0;
    for (int i = -1; i <= 2; ++i) {
        uint32_t t = at + i;
        int rise = m->envelope[(t + 2) & MASK][0] + m->envelope[(t + 3) & MASK][0]
                   - m->envelope[(t - 1) & MASK][0] - m->envelope[(t - 2) & MASK][0];
        int edge = m->onset[t & MASK];
        if (rise > bass)
            bass = rise;
        if (edge > onset)
            onset = edge;
    }
    return (bass < 12 || onset < 4) ? 0 : bass + onset;
}

// During acquisition a hat can dominate the score while six successive
// bass attacks sit on the other eighth. Require both a quiet interval here
// and a sharp attack there. Each history tap is within the eight-beat guard.
static int bass_alternative(const bs_music *m, uint32_t here, uint32_t other, int *offsets)
{
    int first = 6, click = 0;
    for (int k = -5; k <= 5; ++k) {
        uint32_t a = here + k, b = other + k;
        int low = m->envelope[a & MASK][0];
        if (low >= 8 || low - m->envelope[(a - 2) & MASK][0] >= 16)
            return 0;
        int bass = m->envelope[b & MASK][0];
        if (first == 6 && bass >= 16 && bass - m->envelope[(b - 2) & MASK][0] >= 24)
            first = k;
        if (m->onset[b & MASK] >= 4)
            click = 1;
    }
    if (first == 6 || !click)
        return 0;
    *offsets += first;
    return 1;
}

static void resolve_offbeat(bs_detector *d)
{
    bs_music *m = &d->music;
    uint32_t p = d->period;
    if (m->manual_phase || m->silent || m->moving || m->fast_mode || d->time - m->last_fit > BS_RATE ||
        m->frames * HOP < 8 * p) {
        m->opposite_votes = 0;
        return;
    }
    uint32_t age = (d->time - d->phase_origin) % p;
    int wins = 0, kicks = 0, offsets = 0;
    for (unsigned i = 1; i <= 6; ++i) {
        uint32_t a = age + i * p;
        uint32_t at = m->head - (a + 7) / HOP;
        int here = kick_evidence(m, at);
        int other = kick_evidence(m, m->head - (a + p / 2 + 7) / HOP);
        int low = m->envelope[(at + 3) & MASK][0] + m->envelope[(at + 6) & MASK][0];
        int click = 0;
        for (int k = -2; k <= 2; ++k) {
            int v = m->onset[(at + k) & MASK];
            if (v > click)
                click = v;
        }
        uint32_t opposite = m->head - (a + p / 2 + 7) / HOP;
        int body = m->envelope[(opposite + 3) & MASK][0] +
                   m->envelope[(opposite + 6) & MASK][0];
        // A short bright hat may dominate the onset. Only override its
        // veto if the opposite kick also has a sustained bass body.
        int initial = m->envelope[(opposite + 1) & MASK][0] +
                      m->envelope[(opposite + 2) & MASK][0];
        if (m->acquiring && low <= 0 && bass_alternative(m, at, opposite, &offsets))
            ++kicks;
        int sustained = body > 24 && low < -8 && here == 0 && initial > 10;
        wins += low <= 0 && ((other > 3 * here + 55 && click * 5 < other) ||
                             (sustained && other > 42));
    }
    if (wins < 6 && kicks < 6)
        m->opposite_votes = 0;
    else if (++m->opposite_votes >= 4) {
        // The envelope bins end after the attack. Compensate the
        // measured 16 ms bass rise only for the new six-kick fit.
        int correction = kicks == 6 ? offsets * HOP / 6 - 24 : 0;
        d->phase_origin = d->time - (uint32_t)((int)(age + p / 2) - correction) % p;
        m->opposite_votes = m->correction_votes = m->since = 0;
        m->steady = 8;
    }
}

// A push changes phase even when the platter returns to nominal speed.
// Score the last three attacks against the running grid at 2 ms resolution.
// Only re-anchor after two distinct attacks agree and beat the current grid.
static void follow_shift(bs_detector *d)
{
    bs_music *m = &d->music;
    uint32_t p = m->slow_period;
    if (m->silent || m->fast_mode || m->frames < 450 || d->time - m->last_fit > BS_RATE)
        return;
    // Only abandon the local fit for a coherent return to normal speed.
    int release = m->moving && magnitude((int)p - (int)d->period) > 18;
    if (!release)
        p = d->period;
    uint32_t age = (d->time - (release ? m->slow_origin : d->phase_origin)) % p;
    if (age < 135)
        age += p;
    int err[3], strength[3], previous = 0;
    for (int i = 0; i < 3; ++i) {
        int center = (int)(age + i * p + 1) / 3;
        int best = 0, near = 0, pos = 0;
        for (int j = -39; j <= 39; ++j) {
            int edge = m->flux[(m->fine - center - j) & 2047];
            int score = edge * (102 - (int)magnitude(j));
            if (magnitude(j) <= 7 && score > near)
                near = score;
            if (score > best) {
                best = score;
                pos = j;
            }
        }
        err[i] = 3 * (pos + 2);
        strength[i] = best - near;
        if (i == 2)
            previous = best;
        if (i < 2 && best < 350)
            return;
    }
    int slope = err[0] - err[1];
    // A pair of repeated syncopations is not proof of a platter nudge.
    // AUTO also needs a third attack on the extrapolated trajectory.
    if (!release && m->vinyl == BS_AUTO &&
        (previous < 350 || magnitude(err[1] - err[2] - slope) > 17 ||
         strength[0] + strength[1] < 2900))
        return;
    if (!release && (strength[0] + strength[1] < 1100 || magnitude(err[1]) < 20 ||
                     (magnitude(err[0]) < 55 && strength[0] < 600)))
        return;
    if ((!release && magnitude(err[0]) < 32) || magnitude(slope) > 33 ||
        (magnitude(slope) > 12 && (previous < 350 || magnitude(err[1] - err[2] - slope) > 16)))
        return;
    int shift = err[0] + slope / 2;
    if (magnitude(shift) > 126)
        return;
    int anchor = (int)age + shift;
    if (release) {
        int diff = (int)p - (int)d->period;
        if (magnitude(slope) >= 8 || magnitude(diff - slope) <= 14)
            return;
        m->moving = m->since = 0;
        d->bpm10 = m->slow_bpm;
        d->period = p;
    }
    d->phase_origin = d->time - (uint32_t)anchor % p;
}

// Estimate local speed from five consecutive attacks sampled every 2 ms.
// Keep the broad tempo search independent: a fill must not steer its prior.
static void track_attacks(bs_detector *d)
{
    bs_music *m = &d->music;
    uint32_t p = d->period;
    if (!p || m->silent > 10 ||
        m->frames < 200 || m->fast_mode)
        return;
    // A change outside the local capture range belongs to the main detector.
    if (m->moving && (d->time - m->moving >= 2 * BS_RATE ||
                      magnitude((int)m->local_period - (int)p) > p / 12))
        m->moving = m->since = 0;
    int active = m->moving != 0;
    if (!active && d->time - m->last_fit > BS_RATE)
        return;
    uint32_t origin = d->phase_origin;
    int nominal = (int)d->bpm10;
    if (active) {
        p = m->local_period;
        origin = m->local_origin;
        d->phase_origin = origin;
        d->bpm10 = m->local_bpm;
        d->period = p;
    }
    uint32_t age = (d->time - origin) % p;
    if (age < 115)
        age += p;
    if (m->frames * HOP < age + 4 * p + 125)
        return;
    int peak[5];
    for (unsigned i = 0; i < 5; ++i) {
        int center = (age + i * p + 1) / 3;
        int best = 0, pos = 0;
        for (int j = center - 24; j <= center + 24; ++j) {
            int edge = m->flux[(m->fine - j) & 2047];
            edge = edge * (48 - (int)magnitude(j - center));
            if (edge > best) {
                best = edge;
                pos = j;
            }
        }
        peak[i] = best < 120 ? 0 : 3 * (pos + 2) + (int)(m->part % 3);
    }
    // Fit five beats, allowing one missing or displaced accent. Work
    // relative to the predicted grid so residuals stay small.
    int err[5], sum = 0, moment = 0, missing = -1;
    for (int i = 0; i < 5; ++i) {
        if (!peak[i]) {
            if (missing >= 0)
                return;
            missing = i;
            err[i] = 0;
        } else
            err[i] = peak[i] - (int)age - i * (int)p;
        sum += err[i];
        moment += i * err[i];
    }
    int residual = 50000, anchor = 0, slope = 0;
    for (int skip = -1; skip < 5; ++skip) {
        if (missing >= 0 && skip != missing)
            continue;
        // The normal equations omit x=skip (or use all five).
        // With |err| <= 80 and |b| <= 562 the squared sum fits int32.
        int k = skip < 0 ? 0 : skip;
        int count = skip < 0 ? 5 : 4;
        int x = 10 - k, xx = 30 - k * k;
        int y = sum - (skip < 0 ? 0 : err[k]), xy = moment - k * err[k];
        int denom = count * xx - x * x;
        int b = 10 * (count * xy - x * y) / denom;
        int a = (10 * y - x * b) / count;
        if (magnitude(b) > p / 2 || magnitude(a) > 780)
            continue;
        int r = skip < 0 ? 0 : 650;
        for (int i = 0; i < 5; ++i) {
            if (i != skip) {
                int e = 10 * err[i] - a - i * b;
                r += e * e;
            }
        }
        if (r < residual) {
            residual = r;
            slope = (int)p * 10 + b;
            anchor = (int)age + a / 10;
        }
    }
    if (residual > 4200)
        return;
    uint32_t speed = (9000000 + slope / 2) / slope;
    int diff = (int)speed - nominal;
    int delta = (int)age - anchor;
    if (speed < lower(m->range) || speed > upper(m->range))
        return;
    if (m->vinyl == BS_FIXED) {
        if (magnitude(delta) <= 40 && magnitude(diff) <= 8 && residual <= 2000)
            d->phase_origin = d->time - (uint32_t)anchor;
        return;
    }
    int displacement = (int)((d->time - m->slow_origin + 2 * m->slow_period - (uint32_t)anchor +
                              m->slow_period / 2) % m->slow_period) - (int)m->slow_period / 2;
    if (active && (magnitude(delta) > 35 || magnitude(slope - 10 * (int)p) > 160))
        return;
    int automatic = m->vinyl == BS_AUTO;
    // At large changes require the short phase predictor to carry the
    // first correction. A sparse fill can bias a five-attack speed fit.
    if (!active && (!automatic || magnitude(diff) * 45 <= (uint32_t)nominal) &&
        magnitude(diff) >= (automatic ? 9u : 6u) &&
        magnitude(delta) >= (automatic ? 12u : 7u) && residual < (automatic ? 1200 : 2000) &&
        ((diff > 0) == (delta < 0))) {
        if (magnitude(diff - m->trend) > 6 || !m->since || d->time - m->since > 3 * p) {
            m->trend = diff;
            m->since = d->time;
        } else if (d->time - m->since > (automatic ? p * 3 / 4 : p / 2))
            active = 1;
    }
    if (active) {
        if (magnitude(diff) < 6 && magnitude(displacement) < 20) {
            d->period = m->slow_period;
            d->bpm10 = m->slow_bpm;
            m->moving = m->since = 0;
        } else {
            m->moving = d->time;
            m->local_bpm = d->bpm10 = speed;
            m->local_period = d->period = (slope + 5) / 10;
            m->local_origin = d->time - (uint32_t)anchor;
        }
    }
    int stable = magnitude(delta) <= 40 && magnitude(diff) <= 8 && residual <= 2000;
    if (active || (automatic ? stable : magnitude(delta) <= 38))
        d->phase_origin = d->time - (uint32_t)anchor;
}

static void music_process(bs_detector *d, const bs_block *block)
{
    bs_music *m = &d->music;
    int mono = 0;
    for (uint32_t ch = 0; ch < 2; ch++) {
        bs_channel *c = &d->channel[ch];
        c->peak -= (c->peak + 511) >> 9;
        for (uint32_t i = 0; i < BS_SAMPLES; i++) {
            int x = block->sample[i][ch];
            uint32_t level = magnitude(x);
            if (level > c->peak)
                c->peak = level;
            if (d->source != BS_STEREO && d->source != ch + 1)
                continue;
            mono += x;
            c->low += (x * 256 - c->low) >> 3;
            c->bass += (c->low - c->bass) >> 3;
            // Reuse the two existing filter stages for a band-pass envelope.
            m->level_sum += level;
            m->mid_sum += magnitude((c->low - c->bass) >> 8);
            m->sum[0] += magnitude(c->bass >> 8);
            m->sum[1] += magnitude(x - c->prev);
            c->prev = x;
        }
    }
    // Leading digital silence must not move the analysis bins.
    if (!m->frames && !m->part && !(m->level_sum | m->sum[1]))
        return;
    loop_scan(d, mono >> (d->source == BS_STEREO ? 11 : 10));
    if (m->part % 3 == 2) {
        // Four adjacent slices compare the attack to the preceding 4 ms.
        uint32_t level = m->sum[1] + (m->level_sum >> 2);
        int x = (int)(level - m->prior) >> ((d->source == BS_STEREO ? 11 : 10) - m->gain);
        m->prior = m->part == HOP - 1 ? 0 : level;
        uint32_t j = ++m->fine;
        int e = x + m->energy[(j - 1) & 3] - m->energy[(j - 2) & 3] - m->energy[(j - 3) & 3];
        m->energy[j & 3] = x;
        m->flux[j & 2047] = (uint8_t)(e < 0 ? 0 : e > 255 ? 255 : e);
    }
    if (++m->part == HOP) {
        m->part = 0;
        m->head++;
        if (m->frames < BS_RING)
            m->frames++;
        // Give a quiet line up to 24 dB more resolution in the detector
        // after four seconds with no fit. Never raise gain during tracking.
        // The input meters, loop waveform and actual audio stay unscaled.
        uint32_t peak = d->source == BS_RIGHT ? 0 : d->channel[0].peak;
        if (d->source != BS_LEFT && d->channel[1].peak > peak)
            peak = d->channel[1].peak;
        if (peak > m->input_peak)
            m->input_peak = peak;
        if (m->frames == 400 && !d->period && m->acquiring && m->input_peak >= 256 &&
            m->input_peak < 6000) {
            while (m->gain < 4 && (m->input_peak << m->gain) < 10000)
                ++m->gain;
        }
        while (m->gain && (peak << m->gain) > 30000)
            --m->gain;
        unsigned shift = (d->source == BS_STEREO ? 14 : 13) - m->gain;
        uint32_t energy = m->level_sum >> shift;
        m->level[m->head & MASK] = (uint8_t)(energy > 255 ? 255 : energy);
        m->level_sum = 0;
        uint32_t mid = m->mid_sum >> shift;
        m->mid[m->head & MASK] = (uint8_t)(mid > 255 ? 255 : mid);
        m->mid_sum = 0;
        if ((m->sum[0] + m->sum[1]) < (1u << (shift - 1))) {
            if (m->silent < 1000)
                m->silent++;
        } else
            m->silent = 0;
        int edge = (int)(m->sum[1] >> (shift - 1));
        int level = (int)m->level[m->head & MASK];
        int rise = edge - m->last_edge;
        int up = level - m->last_level;
        int onset = (rise > 0 ? rise : 0) + (up > 0 ? up / 2 : 0);
        if (m->frames == 1)
            onset = 0;
        if (onset > 127)
            onset = 127;
        m->onset_mean += (onset * 256 - m->onset_mean) >> 5;
        m->onset[m->head & MASK] = (int8_t)(onset - (m->onset_mean >> 8));
        m->last_edge = edge;
        m->last_level = level;
        for (int c = 0; c < 2; c++) {
            int x = (int)(m->sum[c] >> (shift - 8));
            m->sum[c] = 0;
            m->mean[c] += (uint32_t)((x - (int)m->mean[c]) >> 5);
            int v = (x - (int)m->mean[c]) >> 8;
            m->envelope[m->head & MASK][c] = (int8_t)(v > 127 ? 127 : v < -127 ? -127 : v);
        }
    }
    correlation(m, m->part * SLICE);
    if (!m->part && m->frames >= (m->range == BS_SMART ? 100u : 200u) && m->head % 50 == 0) {
        for (int c = 0; c < 2; c++) {
            int e = m->acf[0][c] >> 4;
            m->scale[c] = 1048576u / (uint32_t)(e < 1024 ? 1024 : e);
        }
        int energy = m->acf[0][2] >> 4;
        m->onset_scale = 1048576u / (uint32_t)(energy < 256 ? 256 : energy);
        m->fast_best = m->fast_score = 0;
        m->score = 0;
        m->next = lower(m->range);
    }
    // Restore the underlying long fit only when it is about to be read.
    int update = (!m->part && m->head % 10 == 0) ||
                 (m->next && m->next + (m->range >= BS_WIDE ? 2 : 1) > upper(m->range)) ||
                 (m->phase_bpm && m->phase_bin + 1 >= m->phase_count);
    if (update && m->slow_period) {
        d->period = m->slow_period;
        d->bpm10 = m->slow_bpm;
        d->phase_origin = m->slow_origin;
    }
    if (m->next) {
        int s = music_score(m, m->next);
        if ((!d->period && m->frames <= 900) || (m->fast_mode && m->frames <= 1000))
            onset_vote(m, s);
        if (s > m->score) {
            m->score = s;
            m->best = m->next;
        }
        m->next += (m->range >= BS_WIDE ? 2 : 1);
        if (m->next > upper(m->range)) {
            m->next = 0;
            music_vote(d);
        }
    } else if (m->phase_bpm)
        music_phase(d);

    if (update && d->period) {
        if (!m->part && m->head % 50 == 0)
            resolve_offbeat(d);
        m->slow_period = d->period;
        m->slow_bpm = d->bpm10;
        m->slow_origin = d->phase_origin;
        track_attacks(d);
        if (m->vinyl)
            follow_shift(d);
    }
    if (m->silent == 200 && !m->part) {
        // Discard stale estimates on a disconnected/silent input. Do not
        // repeatedly clear the history during long silence.
        uint32_t r = m->range, vinyl = m->vinyl;
        *m = (bs_music){0};
        m->range = r;
        m->vinyl = vinyl;
        d->period = d->bpm10 = d->confidence = 0;
    }
    if (d->period && (m->silent >= 200 || d->time - m->last_fit > 8 * BS_RATE)) {
        m->moving = m->since = m->slow_period = 0;
        m->opposite_votes = 0;
        d->period = d->bpm10 = d->confidence = m->votes = 0;
    }
}
#endif
