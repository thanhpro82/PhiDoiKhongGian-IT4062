#include "live_match.h"
#include "compat.h"

#include <stdio.h>
#include <string.h>

LiveMatch *live_find(LiveMatch table[LIVE_SLOTS], unsigned long id) {
    for (int i = 0; i < LIVE_SLOTS; ++i)
        if (table[i].id == id) return &table[i];
    return NULL;
}

static LiveShip *find_ship(LiveMatch *m, const char *pilot) {
    for (int i = 0; i < 2 * m->size; ++i)
        if (strcmp(m->ships[i].pilot, pilot) == 0) return &m->ships[i];
    return NULL;
}

int live_parse_state(const char *fields, LiveMatch *m) {
    int used = 0, shields = 0;
    long long left = 0;
    memset(m, 0, sizeof(*m));
    for (int side = 0; side < 2; ++side) {
        int size = 0;
        if (sscanf(fields, "%31s %d%n", m->team[side], &size, &used) != 2) return 0;
        if (size < 1 || size > MAX_TEAM_MEMBERS || (side == 1 && size != m->size)) return 0;
        m->size = size;
        fields += used;
        for (int i = 0; i < size; ++i, fields += used) {
            LiveShip *s = &m->ships[side * size + i];
            if (sscanf(fields, "%31s %d %d%n", s->pilot, &s->hp, &s->armor, &used) != 3) return 0;
        }
    }
    if (sscanf(fields, " TURN %u %31s %lld MATCH %lu %d SHIELDS %d%n",
               &m->turn, m->pilot, &left, &m->id, &m->turn_ms, &shields, &used) != 6) return 0;
    m->deadline = now_ms() + left;
    for (fields += used; shields > 0; --shields, fields += used) {
        char pilot[NAME_LEN];
        int points = 0;
        if (sscanf(fields, "%31s %d%n", pilot, &points, &used) != 2) return 0;
        LiveShip *s = find_ship(m, pilot);
        if (!s) return 0;
        s->shield = points;
    }
    return m->id != 0;
}

void live_format_state(const LiveMatch *m, char buf[LIVE_STATE_LEN]) {
    size_t used = 0;
    int shields = 0;
#define APPEND(...) used += (size_t)snprintf(buf + used, LIVE_STATE_LEN - used, __VA_ARGS__)
    for (int i = 0; i < 2 * m->size; ++i) {
        const LiveShip *s = &m->ships[i];
        if (i % m->size == 0) APPEND(" %s %d", m->team[i / m->size], m->size);
        APPEND(" %s %d %d", s->pilot, s->hp, s->armor);
        shields += s->shield > 0;
    }
    long long left = m->deadline - now_ms();
    APPEND(" TURN %u %s %lld MATCH %lu %d", m->turn, m->pilot, left > 0 ? left : 0, m->id, m->turn_ms);
    APPEND(" SHIELDS %d", shields);
    for (int i = 0; i < 2 * m->size; ++i)
        if (m->ships[i].shield > 0) APPEND(" %s %d", m->ships[i].pilot, m->ships[i].shield);
#undef APPEND
}

int live_apply_turn(LiveMatch *m, const char *fields) {
    char pilot[NAME_LEN];
    unsigned turn;
    long long left;
    if (sscanf(fields, "%u %31s %lld", &turn, pilot, &left) != 3) return 0;
    m->turn = turn;
    memcpy(m->pilot, pilot, sizeof(m->pilot));
    m->deadline = now_ms() + left;
    LiveShip *s = find_ship(m, pilot);
    if (s) s->shield = 0;       /* Khien chi giu toi luot ke tiep cua chinh nguoi bat */
    return 1;
}

int live_apply_log(LiveMatch *m, const char *fields, LiveEvent *event) {
    int used = 0;
    memset(event, 0, sizeof(*event));
    if (sscanf(fields, "%u %d %7s %31s%n", &event->turn, &event->at_ms, event->kind, event->actor, &used) != 4)
        return 0;
    fields += used;
    if (strcmp(event->kind, "DEFEND") == 0) {
        LiveShip *s = find_ship(m, event->actor);
        if (!s || sscanf(fields, "%d", &event->shield) != 1) return 0;
        s->shield = event->shield;
    } else if (strcmp(event->kind, "HIT") == 0) {
        if (sscanf(fields, "%31s %11s %d %d %d %d %d %d", event->target, event->weapon, &event->damage,
                   &event->shield, &event->armor_lost, &event->hp_lost, &event->hp, &event->armor) != 8) return 0;
        LiveShip *s = find_ship(m, event->target);
        if (!s) return 0;
        s->hp = event->hp;
        s->armor = event->armor;
        s->shield -= event->shield;
    }
    return 1;
}
