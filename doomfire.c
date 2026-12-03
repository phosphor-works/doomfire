// SPDX-FileCopyrightText: 2022-2025 const-void
// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
//
// doomfire: a C port of DOOM-fire-zig (https://github.com/const-void/DOOM-fire-zig,
// commit eb0631b), the DOOM fire of Fabien Sanglard drawn in a terminal with
// 256-color SGR sequences and the upper half block.
//
// The bytes of each frame are those of DOOM-fire-zig with the Zig 0.17 patch
// of the Afterglow benchmark. The program builds each frame in one buffer and
// writes it with one write(). The status line of a frame goes in the same
// write as the next frame, so the byte stream is the same as DOOM-fire-zig's.
//
// Environment:
//   DOOMFIRE_SECONDS  draw for this many seconds, then end (else until a signal)
//   DOOMFIRE_RESULT   with DOOMFIRE_SECONDS: write the frame count to this JSON file
//   DOOMFIRE_SEED     a fixed seed for the random generator (for tests)

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define CSI "\x1b["
#define CURSOR_HOME CSI "1;1H"
#define COLOR_RESET CSI "0m"
#define COLOR_DEF CSI "48;5;0m" CSI "38;5;15m"
#define SCREEN_CLEAR CSI "2J"
#define TERM_ON CSI "?1049h" CSI "?25l" CURSOR_HOME COLOR_DEF SCREEN_CLEAR
#define TERM_OFF CSI "?1049l" CSI "?25h" "\n"
#define FRAME_START CURSOR_HOME CSI "48;5;0m" CSI "38;5;0m"
#define STATUS_COLOR CSI "38;5;0m"
#define PIXEL "\xe2\x96\x80" // U+2580 UPPER HALF BLOCK

#define STR_LEN(s) (sizeof(s) - 1)

#ifndef NOINLINE // a profile build gives __attribute__((noinline))
#define NOINLINE
#endif

// The fire palette of DOOM-fire-zig: a fire value is an index in this table of
// xterm 256-color numbers.
static const unsigned char palette[] = {0,   233, 234, 52,  53,  88,  89,  94,  95,  96,  130, 131, 132,
                                        133, 172, 214, 215, 220, 220, 221, 3,   226, 227, 230, 195, 230};
enum { FIRE_COLORS = sizeof(palette), FIRE_WHITE = FIRE_COLORS - 1 };

// One SGR sequence, padded so that the frame loop copies a fixed size.
enum { SGR_MAX = 16 };
typedef struct {
    char text[SGR_MAX];
    size_t len;
} Sgr;

static Sgr sgr_fg[FIRE_COLORS];
static Sgr sgr_bg[FIRE_COLORS];

// The first signal ends the program after the frame that it writes, so that
// no escape sequence is cut. A second signal also stops that write.
static volatile sig_atomic_t stop_signal;
static volatile sig_atomic_t signal_count;

static void on_signal(int sig) {
    stop_signal = sig;
    if (signal_count < 2)
        signal_count++;
}

// Writes all of @p len bytes. Returns false on an error, or after a second signal.
static bool write_all(int fd, const char *data, size_t len) {
    while (len > 0) {
        ssize_t n = write(fd, data, len);
        if (n < 0) {
            if (errno == EINTR && signal_count < 2)
                continue;
            return false;
        }
        data += n;
        len -= (size_t)n;
    }
    return true;
}

static int64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// The random generator of DOOM-fire-zig: std.Random.DefaultPrng, xoshiro256++
// with a SplitMix64 seed.
static uint64_t rng[4];

static uint64_t splitmix64(uint64_t *s) {
    uint64_t z = (*s += 0x9e3779b97f4a7c15u);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9u;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebu;
    return z ^ (z >> 31);
}

static uint64_t rotl(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }

static uint64_t xoshiro_next(void) {
    uint64_t r = rotl(rng[0] + rng[3], 23) + rng[0];
    uint64_t t = rng[1] << 17;
    rng[2] ^= rng[0];
    rng[3] ^= rng[1];
    rng[1] ^= rng[2];
    rng[0] ^= rng[3];
    rng[2] ^= t;
    rng[3] = rotl(rng[3], 45);
    return r;
}

// rand.intRangeAtMost(u8, 0, 3) of Zig: the top two bits of the low byte of
// one output. (Lemire's method with a range of 4 never draws again.)
static unsigned rand4(void) { return (unsigned)(xoshiro_next() & 0xff) >> 6; }

static void seed_rng(void) {
    uint64_t seed;
    const char *text = getenv("DOOMFIRE_SEED");
    if (text) {
        seed = strtoull(text, NULL, 0);
    } else {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        seed = (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
    }
    for (int i = 0; i < 4; i++)
        rng[i] = splitmix64(&seed);
}

static void make_sgr(Sgr *sgr, int layer, unsigned color) {
    int n = snprintf(sgr->text, sizeof(sgr->text), CSI "%d;5;%um", layer, color);
    sgr->len = (size_t)n;
}

static unsigned short env_size(const char *name) {
    const char *text = getenv(name);
    if (!text)
        return 0;
    char *end;
    unsigned long n = strtoul(text, &end, 10);
    return *end || n > 4096 ? 0 : (unsigned short)n;
}

// One step of the fire, in the order of DOOM-fire-zig: by column, then by row.
NOINLINE static void spread_fire(unsigned char *fire, size_t width, size_t height) {
    for (size_t x = 0; x < width; x++) {
        for (size_t y = 0; y < height; y++) {
            size_t idx = y * width + x;
            unsigned px = fire[idx];
            if (px == 0 && idx >= width) {
                fire[idx - width] = 0;
                continue;
            }
            unsigned r = rand4();
            // DOOM-fire-zig moves the flame by 1 - r columns: idx - r + 1.
            size_t dst = idx >= r + 1 ? idx - r + 1 : idx;
            if (dst >= width) {
                unsigned decay = r & 1;
                fire[dst - width] = (unsigned char)(px > decay ? px - decay : 0);
            }
        }
    }
}

// The colors of the last cell written. They carry over from cell to cell,
// also from one frame to the next, as in DOOM-fire-zig.
typedef struct {
    unsigned hi, lo;
} Colors;

// Writes the rows of the frame at @p p: each terminal cell is the upper half
// block, its foreground the upper fire row and its background the lower one.
// An SGR sequence comes only where a color changes. Returns the end.
NOINLINE static char *encode_frame(char *p, const unsigned char *fire, size_t width, size_t height, Colors *prev) {
    unsigned prev_hi = prev->hi, prev_lo = prev->lo;
    for (size_t y = 0; y < height; y += 2) {
        const unsigned char *hi_row = fire + y * width;
        const unsigned char *lo_row = hi_row + width;
        for (size_t x = 0; x < width; x++) {
            unsigned hi = hi_row[x], lo = lo_row[x];
            if (lo != prev_lo) {
                memcpy(p, sgr_bg[lo].text, SGR_MAX);
                p += sgr_bg[lo].len;
            }
            if (hi != prev_hi) {
                memcpy(p, sgr_fg[hi].text, SGR_MAX);
                p += sgr_fg[hi].len;
            }
            memcpy(p, PIXEL, STR_LEN(PIXEL));
            p += STR_LEN(PIXEL);
            prev_hi = hi;
            prev_lo = lo;
        }
        *p++ = '\n';
    }
    prev->hi = prev_hi;
    prev->lo = prev_lo;
    return p;
}

int main(void) {
    double run_seconds = 0;
    const char *result_path = NULL;
    const char *seconds_text = getenv("DOOMFIRE_SECONDS");
    if (seconds_text) {
        char *end;
        errno = 0;
        run_seconds = strtod(seconds_text, &end);
        if (errno || end == seconds_text || *end || !isfinite(run_seconds) || run_seconds < 0) {
            fprintf(stderr, "doomfire: DOOMFIRE_SECONDS is not a number of seconds: %s\n", seconds_text);
            return 2;
        }
        result_path = getenv("DOOMFIRE_RESULT");
    }

    // The size of the terminal, read once, as DOOM-fire-zig does. When the
    // output is not a terminal (a measurement into a file), COLUMNS and LINES
    // give the size.
    struct winsize ws = {0};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) < 0 || ws.ws_row == 0 || ws.ws_col == 0) {
        ws.ws_col = env_size("COLUMNS");
        ws.ws_row = env_size("LINES");
    }
    if (ws.ws_row == 0 || ws.ws_col == 0) {
        fprintf(stderr, "doomfire: standard output is not a terminal with a size (or set COLUMNS and LINES)\n");
        return 1;
    }
    const size_t cols = ws.ws_col;
    const size_t rows = ws.ws_row;
    const size_t fire_w = cols;
    const size_t fire_h = rows * 2;

    for (unsigned i = 0; i < FIRE_COLORS; i++) {
        make_sgr(&sgr_fg[i], 38, palette[i]);
        make_sgr(&sgr_bg[i], 48, palette[i]);
    }
    seed_rng();

    // The frame buffer: room for the status line of the previous frame, then
    // the frame with the two SGR sequences and the pixel in each cell.
    enum { STATUS_ROOM = 256 };
    const size_t cell_max = 2 * SGR_MAX + STR_LEN(PIXEL);
    const size_t frame_max = STR_LEN(FRAME_START) + rows * (cols * cell_max + 1);
    char *out = malloc(STATUS_ROOM + frame_max + SGR_MAX);
    unsigned char *fire = calloc(fire_w * fire_h, 1);
    if (!out || !fire) {
        fprintf(stderr, "doomfire: out of memory\n");
        return 1;
    }
    // The last row is white: the source of the fire.
    memset(fire + (fire_h - 1) * fire_w, FIRE_WHITE, fire_w);

    struct sigaction sa = {0};
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);

    static const char setup[] = TERM_ON CURSOR_HOME COLOR_RESET COLOR_DEF SCREEN_CLEAR;
    write_all(STDOUT_FILENO, setup, STR_LEN(setup));

    const int64_t t_start = now_ms();
    uint64_t frames = 0, sz_min = 0, sz_max = 0, sz_avg = 0;
    Colors prev = {0, 0};
    size_t status_len = 0;
    char *const frame = out + STATUS_ROOM;

    while (!stop_signal) {
        spread_fire(fire, fire_w, fire_h);

        char *p = frame;
        memcpy(p, FRAME_START, STR_LEN(FRAME_START));
        p = encode_frame(p + STR_LEN(FRAME_START), fire, fire_w, fire_h, &prev);
        // DOOM-fire-zig counts the last newline in the frame size, but does
        // not write it.
        const uint64_t frame_len = (uint64_t)(p - frame);

        if (!write_all(STDOUT_FILENO, frame - status_len, status_len + (size_t)frame_len - 1))
            break;

        const int64_t t_now = now_ms();
        frames++;
        if (frames == 1) {
            sz_min = sz_max = sz_avg = frame_len;
        } else {
            if (frame_len < sz_min)
                sz_min = frame_len;
            if (frame_len > sz_max)
                sz_max = frame_len;
            sz_avg = sz_avg * (frames - 1) / frames + frame_len / frames;
        }
        const double t_dur = (double)(t_now - t_start) / 1000.0;
        const double fps = (double)frames / t_dur;

        if (run_seconds > 0 && t_dur >= run_seconds) {
            if (result_path) {
                char text[256];
                int n = snprintf(text, sizeof(text),
                                 "{\"frames\": %llu, \"seconds\": %.3f, \"cols\": %zu, \"rows\": %zu, "
                                 "\"bytes_avg\": %llu}\n",
                                 (unsigned long long)frames, t_dur, cols, rows, (unsigned long long)sz_avg);
                int fd = open(result_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
                if (fd >= 0) {
                    write_all(fd, text, (size_t)n);
                    close(fd);
                }
            }
            break;
        }

        // The status line, written before the next frame.
        char status[STATUS_ROOM];
        int n = snprintf(status, sizeof(status), STATUS_COLOR "mem: %llu min / %llu avg / %llu max [ %.2f fps ]",
                         (unsigned long long)sz_min, (unsigned long long)sz_avg, (unsigned long long)sz_max, fps);
        status_len = n > 0 && (size_t)n < sizeof(status) ? (size_t)n : 0;
        memcpy(frame - status_len, status, status_len);
    }

    // Restore the terminal, as the complete() of DOOM-fire-zig does.
    static const char restore[] = TERM_OFF "Complete!\n";
    int sig = stop_signal;
    signal_count = 0;
    write_all(STDOUT_FILENO, restore, STR_LEN(restore));
    free(fire);
    free(out);
    if (sig) {
        signal(sig, SIG_DFL);
        raise(sig);
    }
    return 0;
}
