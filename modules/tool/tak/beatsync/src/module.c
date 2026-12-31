#include <dk/core/module.h>
#include <dk/platform/dsp_link.h>
#include <dk/platform/ui.h>
#include "detector.h"
#include "live.h"
#include "panel_dn2.h"
#include <dk/platform/shortcuts.h>
#ifdef __m68k__
#include "module_ids.h"
#else
static const dk_shortcut_def DK_SHORTCUT_BEATSYNC = {.label = "Open BeatSync"};
#endif

#ifdef __m68k__
#pragma GCC optimize("no-jump-tables")
#endif

enum { QUEUE = 256, MAX_PER_TICK = 96 };
static dk_ui *ui;
static dk_ui_view *view;
// The UI owns the session. Only an explicit NO during playback can hide it.
// Latch even a brief stop between two UI ticks without claiming panel keys.
static int hide_on_close;
static volatile uint8_t background, stop_seen;
static dk_dsp_link *link;
static bs_detector detector;
static bs_follow follow;
static volatile uint8_t cursor[QUEUE];
static int unavailable, refused, help;
// Keep the reason for an unexpected release through the next open.
// Normal STOP, DOWN and NO never generate a warning.
static const char *issue;

static void report_issue(const char *reason)
{
    issue = reason;
    if (background)
        dk_ui_toast(ui, reason);
}
static bs_bar bar;
static unsigned quantize;
static volatile bs_block queue[QUEUE];
static volatile uint32_t produced, consumed, overflow;
static uint32_t last_overflow, last_block, now;
static uint32_t source;
static uint32_t range = BS_SMART;
static uint32_t vinyl = BS_AUTO;

// DN2 OS 1.12 only. The 28-byte header precedes 32 rows of 28 packed
// big-endian s24 samples. Read just the high 16 bits from each input.
// The block interrupt is the sole producer. A full queue drops new data.
static void capture(const volatile uint16_t *reply)
{
    if (background && !bs_transport())
        stop_seen = 1;
    if (!reply) {
        ++overflow; // A missing block also breaks the sample clock.
        return;
    }
    uint32_t seq = produced;
    if (seq - consumed >= QUEUE) {
        ++overflow;
        return;
    }
    volatile bs_block *block = &queue[seq % QUEUE];
    uint8_t step = follow.armed ? bs_pattern_step() : 0;
    cursor[seq % QUEUE] = step;
    // A mute can reapply the saved tempo at any step. The count measures
    // duration only. It never authorizes a clock write.
    if (step && bs_rate() == follow.saved) {
        if (follow.restored < MAX_PER_TICK)
            ++follow.restored;
    } else
        follow.restored = 0;
    const volatile uint8_t *bytes = (const volatile uint8_t *)reply;
    for (uint32_t i = 0; i < BS_SAMPLES; ++i) {
        const volatile uint8_t *p = bytes + 28 + i * (32 / BS_SAMPLES) * 84 + 26 * 3;
        block->sample[i][0] = (int16_t)((p[0] << 8) | p[1]);
        block->sample[i][1] = (int16_t)((p[3] << 8) | p[4]);
    }
    produced = seq + 1;
}

static void reset(void)
{
    bs_release(&follow);
    unavailable = refused = 0;
    bar = (bs_bar){0};
    consumed = produced;
    last_overflow = overflow;
    bs_reset(&detector, source);
    detector.music.range = range;
    detector.music.vinyl = range ? vinyl : BS_FIXED;
}

static void end_session(void)
{
    light(0, 0);
    dk_dsp_link_set_tick(link, 0);
    background = stop_seen = 0;
    hide_on_close = 0;
    bs_release(&follow);
}

static int running(void)
{
    return follow.armed && !stop_seen && bs_transport();
}

static int valid_input(void);

static int locked(void)
{
    const bs_guard *g = &follow.guard;
    return follow.armed && follow.moving && !follow.hold_rate && !g->coast &&
           !g->returning && follow.measured && valid_input() && follow.error_ms >= -20 &&
           follow.error_ms <= 20 && (!range || follow.classic || (g->centre && g->phase >= 3));
}

static uint8_t tempo_color(void)
{
    if (issue || unavailable || refused || now - last_block > BS_RATE / 2)
        return PURPLE;
    if (!follow.armed)
        return WHITE;
    if (follow.hold_rate || (follow.guard.coast && !follow.guard.returning))
        return YELLOW;
    return locked() ? GREEN : BLUE;
}

static void panel(void)
{
    if (!leds_ok || (!view && !background))
        return;
    light(0, tempo_color());
    if (!view)
        return;
    int fresh = valid_input();
    int moving = follow.armed && follow.moving;
    int nudge = moving && !follow.hold_rate && fresh;
    int live = range && !follow.classic;
    int tap = range && detector.period && detector.time - detector.music.last_fit <= BS_RATE &&
              produced - consumed < QUEUE && overflow == last_overflow;
    light(1, range == BS_SMART ? WHITE : GREEN);
    light(2, follow.trim_ms < 0 ? GREEN : WHITE);
    light(3, follow.trim_ms > 0 ? GREEN : WHITE);
    light(4, follow.flip ? GREEN : DARK);
    light(5, !range ? DARK : vinyl == BS_AUTO ? WHITE : GREEN);
    light(6, tap ? WHITE : DARK);
    int can_hold = moving && ((follow.guard.nominal && follow.owned) || fresh);
    light(7, follow.hold_rate ? GREEN : can_hold ? WHITE : DARK);
    light(8, follow.nudge < 0 ? GREEN : nudge ? WHITE : DARK);
    light(9, follow.nudge > 0 ? GREEN : nudge ? WHITE : DARK);
    light(10, range && fresh ? WHITE : DARK);
    light(11, follow.safe ? GREEN : DARK);
    light(12, bar.manual ? GREEN : fresh ? WHITE : DARK);
    light(13, quantize ? GREEN : DARK);
    light(14, live ? GREEN : DARK);
    light(15, live && moving && fresh ? WHITE : DARK);
    light(16, help ? GREEN : WHITE);
}

static void tick(dk_module_ctx *ctx)
{
    (void)ctx;
    if (!view && !background)
        return;
    if (background && !running()) {
        end_session();
        return;
    }
    now = dk_time_blocks();
    // A lost link must also release an invisible follower that never got
    // its first valid block. Discard queued audio when the clock is lost.
    if (last_overflow != overflow ||
        (now - last_block > BS_RATE / 2 && (detector.time || background || follow.armed))) {
        if (follow.armed)
            report_issue(last_overflow != overflow ? "AUDIO GAP" : "AUDIO TIMEOUT");
        reset();
        if (background)
            end_session();
        else
            panel();
        return;
    }
    detector.music.acquiring = !follow.classic && !follow.guard.anchored;
    // Do not second-guess a manually chosen subdivision.
    detector.music.manual_phase = follow.flip || follow.trim_ms;
    uint32_t end = produced;
    if (consumed != end)
        bs_service_mutes(&follow);
    for (uint32_t i = 0; i < MAX_PER_TICK && consumed != end; ++i) {
        uint32_t seq = consumed;
        bs_block block = queue[seq % QUEUE];
        uint8_t step = cursor[seq % QUEUE];
        consumed = seq + 1;
        bs_process(&detector, &block);
        if (detector.time % 15 == 0)
            bs_bar_tick(&bar, &detector);
        int armed = follow.armed;
        bs_follow_block(&follow, &detector, step);
        if (armed && !follow.armed && !stop_seen) {
            if (!bs_internal())
                report_issue("EXTERNAL CLOCK");
            else if (bs_rate() != follow.saved)
                report_issue("TEMPO CHANGED");
            else if (bs_transport())
                report_issue("SYNC LOST");
        }
        last_block = now;
        if (background && (!follow.armed || stop_seen)) {
            end_session();
            return;
        }
    }
    if (follow.pending &&
        (overflow != last_overflow || produced - consumed >= 32 ||
         !bs_service_cue(&follow, &detector, &bar, detector.time + (produced - consumed)))) {
        follow.pending = 0;
        refused = 1;
    }
    panel();
}

static void meter(const dk_canvas *c, int32_t y, const char *name, uint32_t peak)
{
    c->text(2, y, name);
    c->frame_rect(24, y, 124, y + 5, 1);
    // Ten positions per octave with interpolation. Keep the last few
    // pixels for peaks near full scale and show quiet line inputs.
    int32_t width = 0;
    if (peak) {
        width = 1;
        while (peak >= 64) {
            width += 10;
            peak >>= 1;
        }
        if (peak >= 32)
            width += (int32_t)(peak - 32) * 10 / 32;
    }
    if (width > 99)
        width = 99;
    if (width)
        c->fill_rect(25, y + 1, 24 + width, y + 4, 1);
}

static void signed_ms(char *text, int value)
{
    text[0] = value < 0 ? '-' : '+';
    if (value < 0)
        value = -value;
    text[1] = '0' + value / 100;
    text[2] = '0' + (value / 10) % 10;
    text[3] = '0' + value % 10;
}

// The left badge describes the current state. The right side is a hint,
// never an instruction to press PLAY again while the pattern runs.
static void footer(const dk_canvas *c, const char *state, const char *hint)
{
    int width = c->text_width(state);
    c->text(2, 56, state);
    c->invert_rect(0, 55, width + 3, 63);
    c->text(126 - c->text_width(hint), 56, hint);
}

static void status_line(const dk_canvas *c)
{
    const bs_guard *g = &follow.guard;
    if (now - last_block > BS_RATE / 2)
        footer(c, "NO AUDIO", "CHECK LINK");
    else if (unavailable)
        footer(c, "CLOCK", "USE INTERNAL");
    else if (issue)
        footer(c, issue, "UP RETRY");
    else if (refused) {
        if (quantize == BS_BAR && !bs_bar_ready(&bar))
            footer(c, "NO BAR", "12 ALIGN");
        else
            footer(c, "CUE CANCELED", "CHECK BEAT");
    } else if (follow.pending)
        footer(c, "WAIT PLAY", "STOP CANCEL");
    else if (follow.hold_rate)
        footer(c, "HOLD", "7 RESUME");
    else if (g->returning)
        footer(c, "KICK RETURN", "NO HIDE");
    else if (g->coast)
        footer(c, "AUTO HOLD", "15 NEW BPM");
    else if (follow.nudge)
        footer(c, follow.nudge > 0 ? "NUDGE +" : "NUDGE -", "NO HIDE");
    else if (follow.armed && !bs_transport())
        footer(c, "ARMED", "PLAY TO START");
    else if (locked())
        footer(c, g->centre ? "LOCK 3%" : "LOCK", "NO HIDE DOWN OFF");
    else if (follow.armed)
        footer(c, bs_fresh(&detector) && follow.moving ? "FOLLOW" : "ARMED", "NO HIDE DOWN OFF");
    else
        footer(c, "LISTEN", "UP SYNC  NO EXIT");
}

static const char *input_hint(void)
{
    uint32_t left = detector.channel[0].peak, right = detector.channel[1].peak;
    if (detector.time >= BS_RATE) {
        if (source == BS_LEFT && !left && right)
            return "RIGHT ONLY";
        if (source == BS_RIGHT && left && !right)
            return "LEFT ONLY";
        if (!left && !right)
            return "NO INPUT";
    }
    return "LISTENING";
}

static void draw(void *arg, const dk_canvas *c)
{
    (void)arg;
    if (help) {
        c->text(2, 1, "TRIG GUIDE       16 BACK");
        c->text(2, 9, "1 RANGE   2/3 TRIM");
        c->text(2, 17, "4 HALF  5 SPEED  6 TAP");
        c->text(2, 25, "7 HOLD  8/9 NUDGE -/+");
        c->text(2, 33, "10 RELOCK   11 SAFE");
        c->text(2, 41, "12 ALIGN  13 CUE");
        c->text(2, 49, "14 LIVE   15 NEW BPM");
        c->text(2, 57, running() ? "NO HIDE   DOWN OFF" : "NO EXIT   UP SYNC");
        return;
    }
    c->text(2, 1, "BEATSYNC");
    c->text(45, 1,
            range == BS_SMART  ? "80-210"
            : range == BS_FAST ? "120-180"
            : range == BS_CLUB ? "100-155"
            : range == BS_HIGH ? "160-210"
            : range == BS_WIDE ? "80-180"
                               : "PULSE");
    const char *input = source == BS_LEFT ? "LEFT" : source == BS_RIGHT ? "RIGHT" : "STEREO";
    c->text(126 - c->text_width(input), 1, input);
    meter(c, 10, "26L", detector.channel[0].peak);
    meter(c, 18, "27R", detector.channel[1].peak);
    const bs_guard *g = &follow.guard;
    int live = range && !follow.classic;
    uint32_t bpm = follow.hold_rate ? (follow.hold_rate + 6) / 12
                   : (g->coast || g->returning) ? (g->nominal + 6) / 12
                                    : detector.bpm10;
    if (now - last_block > BS_RATE / 2)
        c->text(2, 26, "NO BLOCKS");
    else if (!bpm)
        c->text(2, 26, input_hint());
    else {
        char digits[] = "000.0 BPM";
        digits[0] = bpm >= 1000 ? '0' + bpm / 1000 : ' ';
        digits[1] += (bpm / 100) % 10;
        digits[2] += (bpm / 10) % 10;
        digits[4] += bpm % 10;
        c->text(2, 26, digits);
        char scores[] = "T--- P?";
        if (bs_fresh(&detector)) {
            unsigned score = detector.confidence;
            scores[1] = score == 100 ? '1' : ' ';
            scores[2] = '0' + score / 10 % 10;
            scores[3] = '0' + score % 10;
            if (follow.measured)
                scores[6] = live ? '0' + g->phase : '~';
        }
        c->text(51, 26, scores);
        if (detector.period && !g->coast && !g->returning) {
            int x = 2 + (int)bs_phase(&detector) * 120 / 100;
            c->fill_rect(x, 34, x + 3, 35, 1);
        }
    }
    char beat[] = "BAR ?";
    if (bs_bar_ready(&bar)) {
        beat[4] = '1' + ((bar.count - 1 - bar.best) & 3);
        if (bar.manual)
            beat[3] = '*';
    }
    c->text(94, 26, beat);
    char trim[] = "+000ms";
    signed_ms(trim, follow.trim_ms);
    c->text(2, 38, trim);
    c->text(36, 38, follow.flip ? "HALF" : "BEAT");
    c->text(63, 38,
            !range                  ? "PULSE"
            : vinyl == BS_FIXED     ? "FIX"
            : vinyl == BS_VINYL     ? "VIN"
            : detector.music.moving ? "MOVE"
                                    : "AUTO");
    c->text(92, 38, live ? (follow.safe ? "LIVE S" : "LIVE") : (follow.safe ? "STD S" : "STD"));
    c->text(2, 46, quantize == BS_BAR ? "Q BAR" : quantize == BS_BEAT ? "Q BEAT" : "Q OFF");
    if (follow.measured && bs_fresh(&detector)) {
        char error[] = "+000ms";
        signed_ms(error, follow.error_ms);
        c->text(40, 46, error);
    }
    if (g->coast && detector.bpm10) {
        char raw[] = "IN 000";
        unsigned in = (detector.bpm10 + 5) / 10;
        raw[3] += in / 100;
        raw[4] += in / 10 % 10;
        raw[5] += in % 10;
        c->text(88, 46, raw);
    } else
        c->text(88, 46, "16 HELP");
    status_line(c);
}

static int valid_input(void)
{
    return produced - consumed < QUEUE && overflow == last_overflow &&
           dk_time_blocks() - last_block <= BS_RATE / 2 && bs_fresh(&detector);
}

static void live_control(dk_key k)
{
    follow.pending = 0;
    if (k == DK_KEY_TRIG7 && follow.armed) {
        if (follow.hold_rate)
            follow.hold_rate = 0;
        else if (follow.moving && follow.guard.nominal && follow.owned) {
            follow.hold_rate = follow.guard.nominal;
            follow.nudge = follow.measured = 0;
        } else if (follow.moving && valid_input()) {
            follow.hold_rate = follow.safe ? follow.written : detector.bpm10 * 12;
            follow.nudge = follow.measured = 0;
        }
    } else if ((k == DK_KEY_TRIG8 || k == DK_KEY_TRIG9) && follow.armed && follow.moving &&
               !follow.hold_rate && valid_input()) {
        follow.nudge = k == DK_KEY_TRIG9 ? 1 : -1;
    } else if (k == DK_KEY_TRIG10 && range && valid_input()) {
        detector.music.relock = detector.time;
        follow.guard.align = 32;
        follow.hold_rate = follow.nudge = 0;
        bar = (bs_bar){0};
    } else if (k == DK_KEY_TRIG11)
        follow.safe = !follow.safe;
    else if (k == DK_KEY_TRIG12 && valid_input())
        bs_align(&bar, &follow, detector.time + (produced - consumed));
    else if (k == DK_KEY_TRIG13)
        quantize = (quantize + 1) % 3;
    else if (k == DK_KEY_TRIG14 && range && !follow.armed) {
        follow.classic = !follow.classic;
        // Keep a sensitivity boost out of STD, including its ACF history.
        if (follow.classic && detector.music.gain)
            reset();
    } else if (k == DK_KEY_TRIG15 && range && !follow.classic && follow.armed && follow.moving &&
               valid_input()) {
        // Explicit change of source tempo without disarming the sequencer.
        follow.guard = (bs_guard){.nominal = detector.bpm10 * 12};
        follow.hold_rate = follow.nudge = follow.measured = 0;
        bar = (bs_bar){0};
    }
}

static int32_t key(void *arg, dk_key k, uint32_t flags)
{
    (void)arg;
    if (flags & DK_UI_KEY_DOWN)
        refused = 0;
    if (k == DK_KEY_PLAY && quantize && follow.armed) {
        if (!(flags & DK_UI_KEY_DOWN))
            return 1;
        if (follow.pending) {
            follow.pending = 0;
            return 1;
        }
        if (bs_launch_ok() && bs_transport())
            return 0;
        refused = !valid_input() || !bs_cue(&follow, &detector, &bar, quantize,
                                            detector.time + (produced - consumed));
        return 1;
    }
    if (k == DK_KEY_TRIG16 || (k >= DK_KEY_TRIG7 && k <= DK_KEY_TRIG15)) {
        if (flags & DK_UI_KEY_DOWN) {
            if (k == DK_KEY_TRIG16)
                help = !help;
            else
                live_control(k);
        }
        return 1;
    }
    if ((flags & DK_UI_KEY_DOWN) && k >= DK_KEY_TRIG1 && k <= DK_KEY_TRIG6)
        follow.pending = 0;
    if (k == DK_KEY_STOP && (flags & DK_UI_KEY_DOWN))
        bs_release(&follow);
    if (k == DK_KEY_TRIG5 || k == DK_KEY_TRIG6) {
        // In PULSE both options are dark. Consume both edges so tapping
        // a disabled option cannot trigger a voice or edit a step.
        if (!range || !(flags & DK_UI_KEY_DOWN))
            return 1;
        if (k == DK_KEY_TRIG5) {
            vinyl = vinyl == BS_AUTO ? BS_VINYL : vinyl == BS_VINYL ? BS_FIXED : BS_AUTO;
            reset();
        } else if (detector.period && detector.time - detector.music.last_fit <= BS_RATE &&
                   produced - consumed < QUEUE && overflow == last_overflow) {
            // The key event may arrive before this tick drains the audio queue.
            // Use the nearest half-beat plus an even millisecond trim. A tap
            // changes neither the detector nor transport ownership.
            int p = (int)detector.period;
            int age = (int)((detector.time + (produced - consumed) - detector.phase_origin) %
                            detector.period);
            if (age > p / 2)
                age -= p;
            follow.guard.align = 32;
            follow.flip = age > p / 4 || age < -p / 4;
            if (follow.flip)
                age += age < 0 ? p - p / 2 : -p / 2;
            follow.trim_ms = 2 * ((age + (age < 0 ? -1 : 1)) / 3);
        }
        return 1;
    }
    if (k >= DK_KEY_TRIG1 && k <= DK_KEY_TRIG4) {
        if (flags & DK_UI_KEY_DOWN) {
            if (k == DK_KEY_TRIG4)
                follow.guard.align = 32;
            if (k == DK_KEY_TRIG1) {
                range = range == BS_SMART   ? BS_FAST
                        : range == BS_WIDE  ? BS_PULSE
                        : range == BS_PULSE ? BS_HIGH
                        : range == BS_HIGH  ? BS_SMART
                                            : range + 1;
                reset();
            } else if (k == DK_KEY_TRIG2 && follow.trim_ms > -188)
                follow.trim_ms -= 2;
            else if (k == DK_KEY_TRIG3 && follow.trim_ms < 188)
                follow.trim_ms += 2;
            else if (k == DK_KEY_TRIG4)
                follow.flip = !follow.flip;
        }
        return 1;
    }
    if (k != DK_KEY_LEFT && k != DK_KEY_RIGHT && k != DK_KEY_NO && k != DK_KEY_YES &&
        k != DK_KEY_UP && k != DK_KEY_DOWN)
        return 0;
    if (flags & DK_UI_KEY_DOWN) {
        if (k == DK_KEY_NO) {
            // Close is deferred on the device. Never service a cue in the
            // interval before the UI retires the view.
            hide_on_close = !follow.pending && running();
            follow.pending = 0;
            dk_ui_view_close(view);
        } else if (k == DK_KEY_UP) {
            issue = 0;
            unavailable = !bs_arm(&follow);
        } else if (k == DK_KEY_DOWN) {
            bs_release(&follow);
            issue = 0;
            unavailable = 0;
        } else {
            issue = 0;
            if (k == DK_KEY_YES) {
                follow.trim_ms = 0;
                follow.flip = 0;
            }
            if (k == DK_KEY_LEFT)
                source = (source + BS_SOURCES - 1) % BS_SOURCES;
            if (k == DK_KEY_RIGHT)
                source = (source + 1) % BS_SOURCES;
            reset();
        }
    }
    return 1;
}

static void closed(void *arg)
{
    (void)arg;
    release_trigs();
    view = 0;
    quantize = BS_FREE;
    help = 0;
    if (hide_on_close && running()) {
        hide_on_close = 0;
        background = 1;
    } else {
        end_session();
    }
}

static void open_monitor(void *arg)
{
    (void)arg;
    if (view)
        return;
    const dk_ui_view_desc desc = {.draw = draw, .key = key, .closed = closed};
    view = dk_ui_view_open(ui, &desc);
    if (!view)
        return;
    if (background) {
        // Reuse the callback, pending blocks, tempo ownership and phase.
        background = 0;
        if (running())
            return;
        end_session();
    }
    reset();
    now = last_block = dk_time_blocks();
    if (dk_dsp_link_set_tick(link, (uint8_t *)capture) != DK_OK)
        dk_ui_view_close(view);
}

static void shortcut(void *arg, uint32_t index)
{
    (void)index;
    open_monitor(arg);
}

static int32_t init(dk_module_ctx *ctx)
{
    int32_t rc = dk_ui_open(ctx, &ui);
    if (rc != DK_OK)
        return rc;
    rc = dk_dsp_link_open(ctx, &link);
    if (rc != DK_OK)
        return rc;
    dk_shortcuts *keys;
    rc = dk_shortcuts_open(ctx, &keys);
    if (rc != DK_OK)
        return rc;
    rc = dk_shortcuts_bind(keys, &DK_SHORTCUT_BEATSYNC, shortcut, 0, 0);
    if (rc != DK_OK)
        return rc;
    issue = 0;
    leds_ok = panel_supported();
    return dk_ui_settings_row(ui, "BEATSYNC", open_monitor, 0);
}

static void fini(dk_module_ctx *ctx)
{
    (void)ctx;
    release_trigs();
    if (view || background)
        end_session();
    view = 0;
}

const dk_module_def dk_module = {.init = init, .fini = fini, .tick = tick};
