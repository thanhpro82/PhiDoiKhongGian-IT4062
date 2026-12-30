/*
 * Runs the protocol engine (common/stp.c) over simulated networks in virtual time. The engine knows neither sockets nor
 * clocks, so a transfer of one minute over a bad line is checked in a millisecond, and a seed always gives the same run.
 * Built and used by test_archive.py.
 *
 * Usage: stp_simulation Networks
 */
#include "stp.h"

#include <stdio.h>
#include <stdlib.h>

typedef struct {
    double delay, jitter;                   /* One way, ms */
    double loss, repeat, damage, late;      /* Probabilities; a late packet is overtaken by the next ones */
    double rate;                            /* Bytes per ms, 0 = unlimited */
    int queue;                              /* Packets that may wait in front of a slow line; the others are dropped */
} Network;

typedef struct {
    double at;
    long number;
    int to_receiver;
    size_t size;
    uint8_t data[STP_PACKET_MAX];
} Flight;

static Flight g_flights[4096];
static int g_flying;
static long g_number;
static double g_line_free[2];
static unsigned long long g_seed;

static double chance(void) {
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 7;
    g_seed ^= g_seed << 17;
    return (double)(g_seed >> 11) / 9007199254740992.0;
}

static void check(int ok, const char *problem, unsigned long long seed) {
    if (ok) return;
    printf("FAILED with seed %llu: %s\n", seed, problem);
    exit(1);
}

static void put_on_line(const Network *net, int to_receiver, double now, const uint8_t *packet, size_t size) {
    double *line_free = &g_line_free[to_receiver];
    if (net->rate > 0) {
        if (*line_free < now) *line_free = now;
        if ((*line_free - now) * net->rate > net->queue * (double)STP_PACKET_MAX) return;
        *line_free += (double)size / net->rate;
        now = *line_free;
    }
    if (chance() < net->loss) return;
    for (int copies = chance() < net->repeat ? 2 : 1; copies > 0 && g_flying < 4096; --copies) {
        Flight *f = &g_flights[g_flying++];
        f->at = now + net->delay + chance() * net->jitter + (chance() < net->late ? chance() * 100 : 0);
        f->number = g_number++;
        f->to_receiver = to_receiver;
        f->size = size;
        memcpy(f->data, packet, size);
        if (chance() < net->damage) f->data[(size_t)(chance() * (double)size)] ^= 1 << (int)(chance() * 8);
    }
}

static int next_arrival(void) {
    int first = -1;
    for (int i = 0; i < g_flying; ++i) {
        const Flight *a = &g_flights[i], *b = &g_flights[first < 0 ? i : first];
        if (first < 0 || a->at < b->at || (a->at == b->at && a->number < b->number)) first = i;
    }
    return first;
}

/* One transfer from start to end; returns its duration in virtual milliseconds */
static double transfer(const Network *net, uint32_t size, unsigned long long seed, uint32_t *resent) {
    static char source[STP_MAX_FILE], target[STP_MAX_FILE];
    static StpSender s;
    static StpReceiver r;
    uint8_t packet[STP_PACKET_MAX];
    double now = 0;
    int length;
    g_seed = seed * 7919 + 1;
    g_flying = 0;
    g_line_free[0] = g_line_free[1] = 0;
    for (uint32_t i = 0; i < size; ++i) source[i] = (char)(chance() * 256);
    memset(target, 0, size);
    stp_sender_start(&s, 77, (StpStore){ .memory = source, .file = STP_NO_FILE }, size);
    stp_receiver_start(&r, 77, (StpStore){ .memory = target, .file = STP_NO_FILE }, size);

    while (!stp_sender_done(&s)) {
        while ((length = stp_sender_next(&s, (long long)now, packet)) > 0) put_on_line(net, 1, now, packet, (size_t)length);
        long long wake = stp_sender_wake(&s);
        int first = next_arrival();
        check(wake > (long long)now, "the sender asks to be called again at once but sends nothing", seed);
        check(first >= 0 || wake < 1000000000, "nothing is on the way and nobody will send again", seed);
        check(now < 600000, "no end after ten minutes", seed);
        if (first < 0 || (double)wake < g_flights[first].at) {
            now = (double)wake;
            continue;
        }
        static Flight f;
        StpPacket p;
        f = g_flights[first];
        g_flights[first] = g_flights[--g_flying];
        now = f.at;
        if (!stp_unpack(f.data, f.size, &p)) continue;
        if (!f.to_receiver) {
            stp_sender_ack(&s, &p, (long long)now);
        } else {
            check(stp_receiver_take(&r, &p) >= 0, "the receiver cannot store a block", seed);
            if (r.ack_due) put_on_line(net, 0, now, packet, stp_receiver_ack(&r, packet));
        }
    }
    check(stp_receiver_done(&r) && stp_receiver_intact(&r), "the sender stopped before the receiver had everything", seed);
    check(memcmp(source, target, size) == 0, "the copy differs from the original", seed);
    *resent = s.resent;
    return now;
}

int main(int argc, char *argv[]) {
    /* The limits leave some room; what they exclude are needless repetitions and a window that stays closed */
    static const struct { const char *name; Network net; uint32_t size; double max_ms; uint32_t max_resent; } LINES[] = {
        { "1 ms, no limit",             { .delay = 0.5 },                                           5242880,   100,    0 },
        { "200 ms, no limit",           { .delay = 100 },                                           1048576,  4000,    0 },
        { "40 ms, 1 Mbit/s",            { .delay = 20, .rate = 125, .queue = 100 },                 1048576,  9500,    0 },
        { "... neighbours swapped",     { .delay = 20, .jitter = 15, .rate = 125, .queue = 100 },   1048576,  9500,    0 },
        { "... with a short queue",     { .delay = 20, .rate = 125, .queue = 20 },                  1048576, 10500,   60 },
        { "80 ms, 256 kbit/s",          { .delay = 40, .rate = 32, .queue = 200 },                  1048576, 36000,    0 },
        { "5 ms, 20 Mbit/s, 1 % lost",  { .delay = 2.5, .rate = 2500, .queue = 100, .loss = 0.01 }, 5242880,  3500,  120 },
        { "2 ms, 20 % lost",            { .delay = 1, .loss = 0.2 },                                5242880,  3000, 1400 },
        { "... 5 % damaged, 10 % late", { .delay = 1, .loss = 0.2, .damage = 0.05, .late = 0.1 },   5242880,  5000, 2800 },
    };
    uint32_t resent;
    for (size_t i = 0; i < sizeof(LINES) / sizeof(LINES[0]); ++i) {
        double ms = transfer(&LINES[i].net, LINES[i].size, 1, &resent);
        printf("%-26s %7u bytes in %5.0f ms, %4u of %u blocks sent again\n", LINES[i].name, LINES[i].size, ms, resent,
               (LINES[i].size + STP_PAYLOAD - 1) / STP_PAYLOAD);
        check(ms <= LINES[i].max_ms && resent <= LINES[i].max_resent, "slower or more wasteful than it should be", 1);
    }

    int networks = argc > 1 ? atoi(argv[1]) : 1000;
    double worst = 0;
    for (int seed = 1; seed <= networks; ++seed) {
        g_seed = (unsigned long long)seed * 104729 + 5;
        Network net = { chance() * 100, chance() * 20, chance() * 0.4, chance() * 0.3, chance() * 0.2, chance() * 0.5,
                        chance() < 0.5 ? 0 : 50 + chance() * 5000, 10 + (int)(chance() * 100) };
        uint32_t size = chance() < 0.3 ? (uint32_t)(chance() * 3) * STP_PAYLOAD + (uint32_t)(chance() * 3)
                                       : (uint32_t)(chance() * 200000);
        double ms = transfer(&net, size, (unsigned long long)seed, &resent);
        if (ms > worst) worst = ms;
    }
    printf("%d random networks (up to 40 %% lost, 30 %% repeated, 20 %% damaged, 50 %% late): every copy identical, "
           "slowest %.0f s\n", networks, worst / 1000);
    return 0;
}
