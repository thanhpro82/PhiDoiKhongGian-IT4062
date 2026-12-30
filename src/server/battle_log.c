#include "battle_log.h"
#include "parse.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

const char *weapon_name(WeaponType w) {
    switch (w) {
        case WEAPON_CANNON30: return "CANNON30";
        case WEAPON_LASER:    return "LASER";
        case WEAPON_MISSILE:  return "MISSILE";
        default:              return "?";
    }
}

static const char *event_name(EventKind kind) {
    switch (kind) {
        case EVENT_HIT:     return "HIT";
        case EVENT_DEFEND:  return "DEFEND";
        case EVENT_PASS:    return "PASS";
        case EVENT_TIMEOUT: return "TIMEOUT";
        case EVENT_SKIP:    return "SKIP";
        case EVENT_OFFLINE: return "OFFLINE";
        default:            return "ONLINE";
    }
}

/* Dang trong giao thuc: <luot> <ms> <loai> <phi cong> [...], xem docs/PROTOCOL.md */
static void format_event(const GameServer *gs, const BattleEvent *e, char *buf, size_t size) {
    int n = snprintf(buf, size, "%u %d %s %s", e->turn, e->at_ms, event_name(e->kind),
                     gs->users[e->actor].username);
    if (n < 0 || (size_t)n >= size) return;
    if (e->kind == EVENT_HIT) {
        snprintf(buf + n, size - (size_t)n, " %s %s %d %d %d %d %d %d", gs->users[e->target].username,
                 weapon_name(e->weapon), e->damage, e->shield, e->armor_lost, e->hp_lost, e->hp, e->armor);
    } else if (e->kind == EVENT_DEFEND) {
        snprintf(buf + n, size - (size_t)n, " %d", e->shield);
    }
}

void battle_feed(GameServer *gs, const Match *m, const char *format, ...) {
    char line[BUFF_SIZE];
    int used = 0;
    for (int i = 0; i < gs->client_count; ++i) {
        if (!gs->clients[i].watching) continue;
        if (!used) {
            used = snprintf(line, sizeof(line), "210 FEED %lu ", m->id);
            va_list args;
            va_start(args, format);
            vsnprintf(line + used, sizeof(line) - (size_t)used - 1, format, args);
            va_end(args);
            strcat(line, "\n");
        }
        send_to_client(&gs->clients[i], line);
    }
}

void battle_log_add(GameServer *gs, Match *m, BattleEvent event) {
    event.turn = m->turn_number;
    event.at_ms = (int)(now_ms() - m->started_at);
    /* Co tinh ra vao lien tuc khong duoc day nhung phat ban ra khoi nhat ky */
    unsigned run = 0;
    while (run < MAX_PRESENCE_RUN && run < m->event_count &&
           m->events[(m->event_count - 1 - run) % MAX_BATTLE_EVENTS].kind >= EVENT_OFFLINE) ++run;
    if (run < MAX_PRESENCE_RUN || event.kind < EVENT_OFFLINE) m->events[m->event_count++ % MAX_BATTLE_EVENTS] = event;

    char text[160];
    format_event(gs, &event, text, sizeof(text));
    battle_feed(gs, m, "LOG %s", text);
}

/* === BAO CAO === */

static void write_event(FILE *f, const GameServer *gs, const BattleEvent *e) {
    const char *actor = gs->users[e->actor].username;
    fprintf(f, "[%02d:%02d.%d] Luot %-3u %s ", e->at_ms / 60000, e->at_ms / 1000 % 60, e->at_ms / 100 % 10,
            e->turn, actor);
    switch (e->kind) {
        case EVENT_HIT:
            fprintf(f, "ban %s bang %s: sat thuong %d (khien chan %d, giap chan %d, HP -%d) -> con HP %d, giap %d%s\n",
                    gs->users[e->target].username, weapon_name(e->weapon), e->damage, e->shield, e->armor_lost,
                    e->hp_lost, e->hp, e->armor, e->hp == 0 ? " | DA BI HA" : "");
            break;
        case EVENT_DEFEND:  fprintf(f, "phong thu (khien %d)\n", e->shield); break;
        case EVENT_PASS:    fprintf(f, "bo qua luot\n"); break;
        case EVENT_TIMEOUT: fprintf(f, "het gio\n"); break;
        case EVENT_SKIP:    fprintf(f, "mat luot (dang mat mang)\n"); break;
        case EVENT_OFFLINE: fprintf(f, "mat ket noi\n"); break;
        case EVENT_ONLINE:  fprintf(f, "da ket noi lai\n"); break;
    }
}

static const char *local_time(long long epoch, char *buf, size_t size) {
    time_t t = (time_t)epoch;
    const struct tm *tm = localtime(&t);
    if (!tm || !strftime(buf, size, "%Y-%m-%d %H:%M:%S", tm)) snprintf(buf, size, "%lld", epoch);
    return buf;
}

static void write_report(FILE *f, const GameServer *gs, const Match *m, const MatchRecord *r) {
    static const char *const REASONS[] = {
        "ha toan bo phi thuyen doi phuong", "doi phuong dau hang", "doi phuong bo cuoc", "tran bi huy"
    };
    char start[32], end[32];
    fprintf(f, "TRAN #%lu | %dv%d | %s vs %s\n", r->id, r->size, r->size, r->team[0], r->team[1]);
    fprintf(f, "Bat dau : %s\n", local_time(r->ended_at - r->duration_ms / 1000, start, sizeof(start)));
    fprintf(f, "Ket thuc: %s (%lld.%lld giay, %u luot)\n", local_time(r->ended_at, end, sizeof(end)),
            r->duration_ms / 1000, r->duration_ms / 100 % 10, r->turns);
    fprintf(f, "Di truoc: %s\n", r->team[r->first_side]);
    fprintf(f, "Ket qua : %s%s (%s)\n\n", r->winner < 0 ? "KHONG CO DOI THANG" : r->team[r->winner],
            r->winner < 0 ? "" : " THANG", REASONS[r->outcome]);

    fprintf(f, "%-31s %-31s %10s %7s\n", "Phi cong", "Doi", "Sat thuong", "HP cuoi");
    for (int i = 0; i < r->pilot_count; ++i) {
        const MatchPilot *p = &r->pilots[i];
        fprintf(f, "%-31s %-31s %10lld %7d\n", p->user, r->team[p->side], p->damage, p->hp);
    }

    unsigned first = m->event_count > MAX_BATTLE_EVENTS ? m->event_count - MAX_BATTLE_EVENTS : 0;
    fprintf(f, "\nDien bien (%u su kien", m->event_count);
    if (first) fprintf(f, ", %u su kien dau da luoc bo", first);
    fprintf(f, "):\n");
    for (unsigned i = first; i < m->event_count; ++i) write_event(f, gs, &m->events[i % MAX_BATTLE_EVENTS]);
}

/* Tran vua ra khoi mot danh sach: xoa bao cao cua no neu khong con danh sach nao nhac toi */
static void drop_report(const RecordStore *rs, unsigned long id) {
    if (id + REPORTS_KEPT > rs->last_id || records_is_listed(rs, id)) return;
    char path[64];
    snprintf(path, sizeof(path), REPORT_DIR "/%lu.log", id);
    remove(path);
}

void battle_log_report(const GameServer *gs, const Match *m, const MatchRecord *result) {
    char path[64], temp[72];
    snprintf(path, sizeof(path), REPORT_DIR "/%lu.log", result->id);
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    /* Ghi ra file tam roi doi ten: dich vu ARCHIVE khong bao gio doc phai bao cao dang ghi do */
    FILE *f = fopen(temp, "wb");
    if (!f) {
        fprintf(stderr, "[BATTLE] Khong ghi duoc bao cao tran #%lu\n", result->id);
        return;
    }
    write_report(f, gs, m, result);
    int ok = !ferror(f);
    if (fclose(f) != 0 || !ok || !replace_file(temp, path)) {
        remove(temp);
        fprintf(stderr, "[BATTLE] Khong ghi duoc bao cao tran #%lu\n", result->id);
        return;
    }
    const RecordStore *rs = &gs->records;
    if (result->id > REPORTS_KEPT) drop_report(rs, result->id - REPORTS_KEPT);
    for (int i = 0; i < result->pilot_count; ++i) {
        const PilotStats *pilot = records_find(rs, result->pilots[i].user);
        const MatchRecord *oldest = pilot ? records_last(pilot, HISTORY_MAX_REPLY) : NULL;
        if (oldest) drop_report(rs, oldest->id);
    }
}

/* === LENH === */

/* Tran dang dau, hoac tran vua ket thuc neu vi tri cua no chua bi tran khac dung lai */
static const Match *team_match(const GameServer *gs, int team_id) {
    if (team_id < 0 || !gs->teams[team_id].active) return NULL;
    const Team *t = &gs->teams[team_id];
    if (t->match_id >= 0) return &gs->matches[t->match_id];
    for (int i = 0; t->last_match && i < MAX_MATCHES; ++i)
        if (gs->matches[i].id == t->last_match) return &gs->matches[i];
    return NULL;
}

void cmd_battle_log(GameServer *gs, ClientSession *cli, const char *count) {
    if (cli->user_idx < 0) {
        send_to_client(cli, "401 Vui long dang nhap truoc!\n");
        return;
    }
    long wanted = BATTLE_LOG_REPLY;
    if (count[0] && !parse_number(count, 1, BATTLE_LOG_REPLY, &wanted)) {
        send_to_client(cli, "400 Cu phap: BATTLE_LOG [so su kien 1-50]\n");
        return;
    }
    int tid = gs->users[cli->user_idx].team_id;
    unsigned long last = tid >= 0 ? gs->teams[tid].last_match : 0;
    const Match *m = team_match(gs, tid);
    if (!m) {               /* RAM chi giu MAX_MATCHES tran gan day nhat cua ca server */
        char gone[128];
        snprintf(gone, sizeof(gone),
                 "404 Nhat ky tran #%lu khong con tren server. Hay tai bao cao cua tran qua ARCHIVE.\n", last);
        send_to_client(cli, last ? gone : "404 Doi ban chua co tran dau nao de xem lai!\n");
        return;
    }

    if (wanted > (long)m->event_count) wanted = (long)m->event_count;
    char resp[MAX_RESPONSE_LEN], text[160];
    int used = snprintf(resp, sizeof(resp), "200 BATTLE_LOG %lu %u", m->id, m->event_count);
    for (unsigned i = m->event_count - (unsigned)wanted; i < m->event_count; ++i) {
        format_event(gs, &m->events[i % MAX_BATTLE_EVENTS], text, sizeof(text));
        used += snprintf(resp + used, sizeof(resp) - (size_t)used, " | %s", text);
    }
    snprintf(resp + used, sizeof(resp) - (size_t)used, "\n");
    send_to_client(cli, resp);
}
