#ifndef TAK_BEATSYNC_H
#define TAK_BEATSYNC_H

#include <stdint.h>

enum { BS_STEREO, BS_LEFT, BS_RIGHT, BS_SOURCES };
enum { BS_HISTORY = 18, BS_RATE = 1500, BS_SAMPLES = 4, BS_MIN_CONFIDENCE = 75 };

typedef struct {
    int16_t sample[BS_SAMPLES][2];
} bs_block;

typedef struct {
    int32_t low, bass, prev;
    uint32_t peak;
    int16_t delay[64];
    uint32_t crossing, cycle, stable;
} bs_channel;

enum { BS_PULSE, BS_FAST, BS_CLUB, BS_WIDE, BS_SMART, BS_HIGH, BS_RANGES };
enum { BS_FIXED, BS_VINYL, BS_AUTO };
enum { BS_LAGS = 451, BS_WINDOW = 640, BS_RING = 2048 };
typedef struct {
    int8_t envelope[BS_RING][2];
    uint8_t mid[BS_RING];
    uint32_t mid_sum;
    int32_t acf[BS_LAGS][3];
    int8_t onset[BS_RING];
    int32_t last_level, last_edge, onset_mean;
    uint32_t onset_scale, fast_best, fast_mode;
    int32_t fast_score, bias;
    int8_t wave[4096];
    uint16_t shape[1024];
    uint32_t loop_verified, lag, back, loop_lag, loop_start;
    uint32_t sum[2], mean[2], head, frames, part, silent;
    uint32_t range, candidate, votes, last_fit, next, best, scale[2];
    int32_t score, peak, peak_pos;
    uint8_t flux[2048];
    uint32_t vinyl, fine, prior, moving, local_period, local_origin, local_bpm, since;
    uint32_t opposite_votes, manual_phase, relock, acquiring;
    int32_t energy[4], trend;
    uint32_t slow_period, slow_bpm, slow_origin;
    uint32_t phase_at, phase_bin, phase_count, phase_bpm, correction_votes;
    int32_t correction, nearby, near_pos;
    uint32_t expected, steady, weak;
    int32_t peak_contrast, near_contrast;
    int16_t attack[76]; // 80 BPM gives the longest period, 75 bins at 100 Hz.
    uint32_t level_sum, input_peak, gain;
    uint8_t level[BS_RING];
} bs_music;

typedef struct {
    bs_music music;
    bs_channel channel[2];
    uint32_t time, phase_origin;
    uint32_t fast, slow, reference;
    uint32_t attack, strength, background;
    uint32_t onset[BS_HISTORY], weight[BS_HISTORY];
    uint32_t count, period, bpm10, confidence;
    uint32_t source;
} bs_detector;

void bs_reset(bs_detector *d, uint32_t source);
void bs_process(bs_detector *d, const bs_block *block);
uint32_t bs_phase(const bs_detector *d);
#endif
