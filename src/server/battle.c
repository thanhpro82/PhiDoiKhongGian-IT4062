/* Shared challenge lifecycle and authoritative 50 Hz arena. */
#include <math.h>
#include <stdlib.h>
#include "battle.h"
#include "auth.h"
#include "team.h"
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* === HAM TIEN ICH NOI BO === */

static User *require_logged_in(GameServer *gs, ClientSession *cli) {
    if (cli->user_idx < 0 || cli->user_idx >= gs->user_count) {
        send_to_client(cli, "401 Vui long dang nhap truoc!\n");
        return NULL;
    }
    return &gs->users[cli->user_idx];
}

static int team_valid(const GameServer *gs, int tid) {
    return tid >= 0 && tid < MAX_TEAMS && gs->teams[tid].active;
}

static int team_in_match(const GameServer *gs, int tid) {
    if (!team_valid(gs, tid)) return 0;
    int mid = gs->teams[tid].match_id;
    return mid >= 0 && mid < MAX_MATCHES && gs->matches[mid].active;
}

/* Doi doi dien trong tran (hoac -1 neu doi khong trong tran) */
static int match_opponent(const GameServer *gs, int tid) {
    if (!team_in_match(gs, tid)) return -1;
    const Match *m = &gs->matches[gs->teams[tid].match_id];
    if (m->team_a_id == tid) return m->team_b_id;
    if (m->team_b_id == tid) return m->team_a_id;
    return -1;
}

static int team_has_member(const Team *t, const char *username) {
    for (int i = 0; i < t->member_count; ++i) {
        if (strcmp(t->members[i], username) == 0) return 1;
    }
    return 0;
}

/* So phi thuyen con HP > 0 cua doi */
static int team_alive_count(const GameServer *gs, int tid) {
    if (!team_valid(gs, tid)) return 0;
    const Team *t = &gs->teams[tid];
    int alive = 0;
    for (int i = 0; i < t->member_count; ++i) {
        int uid = auth_find_user(gs, t->members[i]);
        if (uid >= 0 && gs->users[uid].ship.hp > 0) alive++;
    }
    return alive;
}

static int user_is_online(const GameServer *gs, int uid) {
    for (int i = 0; i < gs->client_count; ++i) {
        if (gs->clients[i].user_idx == uid && !gs->clients[i].closing) return 1;
    }
    return 0;
}

static int team_online_count(const GameServer *gs, int tid) {
    if (!team_valid(gs, tid)) return 0;
    const Team *t = &gs->teams[tid];
    int online = 0;
    for (int i = 0; i < t->member_count; ++i) {
        int uid = auth_find_user(gs, t->members[i]);
        if (uid >= 0 && user_is_online(gs, uid)) online++;
    }
    return online;
}

static void notify_team_except(GameServer *gs, int tid, const char *exclude, const char *msg) {
    if (!team_valid(gs, tid)) return;
    const Team *t = &gs->teams[tid];
    for (int i = 0; i < t->member_count; ++i) {
        if (exclude && strcmp(t->members[i], exclude) == 0) continue;
        notify_user(gs, t->members[i], msg);
    }
}

static void append_fmt(char *buf, size_t buf_size, size_t *pos, const char *fmt, ...) {
    if (*pos >= buf_size - 1) return;
    va_list args;
    va_start(args, fmt);
    int written = vsnprintf(buf + *pos, buf_size - *pos, fmt, args);
    va_end(args);
    if (written > 0) {
        size_t avail = buf_size - 1 - *pos;
        *pos += ((size_t)written < avail) ? (size_t)written : avail;
    }
}

/*
 * Loi moi thach dau dang treo tren doi `tid` con hieu luc khong?
 * Het hieu luc neu doi gui da giai tan hoac dang ban tran khac -> tu dong xoa.
 */
static void challenge_drop_if_stale(GameServer *gs, int tid) {
    Team *t = &gs->teams[tid];
    if (!t->pending_challenger[0]) return;
    int from = team_find_by_name(gs, t->pending_challenger);
    if (from < 0 || from == tid || team_in_match(gs, from)) {
        t->pending_challenger[0] = '\0';
    }
}

/* Xoa moi loi moi thach dau lien quan toi doi `tid` (do doi gui hoac doi nhan) */
static void challenge_clear_related(GameServer *gs, int tid) {
    if (!team_valid(gs, tid)) return;
    const char *name = gs->teams[tid].name;
    for (int i = 0; i < MAX_TEAMS; ++i) {
        Team *t = &gs->teams[i];
        if (!t->active) continue;
        if (i == tid || strcmp(t->pending_challenger, name) == 0) {
            t->pending_challenger[0] = '\0';
        }
    }
}

static int match_alloc(GameServer *gs) {
    for (int i = 0; i < MAX_MATCHES; ++i) {
        if (!gs->matches[i].active) return i;
    }
    return -1;
}

/* Ket thuc tran dau `mid`: giai phong slot & mo khoa match_id cho ca 2 doi */
static void match_finish(GameServer *gs, int mid, const char *announce) {
    if (mid < 0 || mid >= MAX_MATCHES || !gs->matches[mid].active) return;
    Match *m = &gs->matches[mid];
    int ta = m->team_a_id;
    int tb = m->team_b_id;

    if (announce) {
        notify_team(gs, ta, announce);
        notify_team(gs, tb, announce);
    }

    if (team_valid(gs, ta) && gs->teams[ta].match_id == mid) gs->teams[ta].match_id = -1;
    if (team_valid(gs, tb) && gs->teams[tb].match_id == mid) gs->teams[tb].match_id = -1;
    m->active = 0;
    m->team_a_id = -1;
    m->team_b_id = -1;
    if (gs->match_count > 0) gs->match_count--;

    printf("[BATTLE] Tran #%d ket thuc.\n", mid);
    fflush(stdout);
}

static Pilot *find_pilot(Match *m, int uid) {
    for (int i = 0; i < m->pilot_count; i++)
        if (m->pilots[i].uid == uid) return &m->pilots[i];
    return NULL;
}

static void spawn_team(GameServer *gs, Match *m, int side) {
    Team *t = &gs->teams[side ? m->team_b_id : m->team_a_id];
    for (int i = 0; i < t->member_count; ++i) {
        Pilot *p = &m->pilots[m->pilot_count++];
        p->uid = auth_find_user(gs, t->members[i]);
        p->side = side;
        p->x = side ? 1050 : 150;
        p->y = 640 * (i + 1) / (t->member_count + 1);
        p->aim_x = side ? 0 : 1200;
        p->aim_y = (int)p->y;
        p->weapon = WEAPON_CANNON30;
    }
}

/*
 * Kiem tra chung cho lenh cua Doi truong ngoai tran dau.
 * Tra ve team id cua nguoi goi hoac -1 (da gui phan hoi loi).
 */
static int require_idle_leader(GameServer *gs, ClientSession *cli, User *u, const char *action) {
    if (!team_valid(gs, u->team_id)) {
        send_to_client(cli, "404 Ban chua tham gia doi nao!\n");
        return -1;
    }
    Team *t = &gs->teams[u->team_id];
    if (!team_is_leader(t, u->username)) {
        char resp[160];
        snprintf(resp, sizeof(resp), "403 Chi Doi truong moi co quyen %s!\n", action);
        send_to_client(cli, resp);
        return -1;
    }
    if (team_in_match(gs, u->team_id)) {
        send_to_client(cli, "409 Doi ban dang trong tran dau!\n");
        return -1;
    }
    return u->team_id;
}

/* === API DUNG CHUNG === */

int battle_user_in_match(const GameServer *gs, int user_idx) {
    if (user_idx < 0 || user_idx >= gs->user_count) return 0;
    return team_in_match(gs, gs->users[user_idx].team_id);
}

void battle_on_player_offline(GameServer *gs, int user_idx) {
    if (user_idx < 0 || user_idx >= gs->user_count) return;
    const User *u = &gs->users[user_idx];
    int tid = u->team_id;
    if (!team_in_match(gs, tid)) return;

    int mid = gs->teams[tid].match_id;
    int opp = match_opponent(gs, tid);

    char note[256];
    snprintf(note, sizeof(note),
             "210 BATTLE | Phi cong '%s' (Doi '%s') da roi mang trong tran #%d.\n",
             u->username, gs->teams[tid].name, mid);
    notify_team_except(gs, tid, u->username, note);
    notify_team(gs, opp, note);

    Pilot *pilot = find_pilot(&gs->matches[mid], user_idx);
    if (pilot) {
        pilot->streaming = pilot->dx = pilot->dy = pilot->trigger = pilot->tap = 0;
        pilot->seq = 0;
    }
    if (team_online_count(gs, tid) > 0) return;

    /* Ca doi deu da roi mang -> xu thua (bo cuoc) de khong treo tran dau */
    char announce[320];
    if (team_valid(gs, opp) && team_online_count(gs, opp) == 0) {
        snprintf(announce, sizeof(announce),
                 "210 BATTLE_END | Tran #%d bi huy: ca hai doi deu khong con ai truc tuyen.\n", mid);
    } else if (team_valid(gs, opp)) {
        snprintf(announce, sizeof(announce),
                 "210 BATTLE_END | Tran #%d ket thuc: Doi '%s' bo cuoc (tat ca phi cong roi mang). "
                 "Doi '%s' CHIEN THANG!\n",
                 mid, gs->teams[tid].name, gs->teams[opp].name);
    } else {
        snprintf(announce, sizeof(announce),
                 "210 BATTLE_END | Tran #%d ket thuc: Doi '%s' bo cuoc.\n",
                 mid, gs->teams[tid].name);
    }
    match_finish(gs, mid, announce);
}

void battle_on_team_disband(GameServer *gs, int team_id) {
    if (!team_valid(gs, team_id)) return;
    const char *name = gs->teams[team_id].name;
    for (int i = 0; i < MAX_TEAMS; ++i) {
        Team *t = &gs->teams[i];
        if (!t->active || i == team_id) continue;
        if (strcmp(t->pending_challenger, name) != 0) continue;
        t->pending_challenger[0] = '\0';

        char note[256];
        snprintf(note, sizeof(note),
                 "210 CHALLENGE | Loi moi thach dau cua doi '%s' da bi huy (doi da giai tan).\n", name);
        notify_user(gs, t->leader, note);
    }
}

/* === ISSUE #9: THACH DAU & QUAN LY TRAN DAU === */

void cmd_challenge_send(GameServer *gs, ClientSession *cli, const char *target_team) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (!target_team || !target_team[0]) {
        send_to_client(cli, "400 Cu phap: CHALLENGE_SEND <target_team>\n");
        return;
    }
    int my_tid = require_idle_leader(gs, cli, u, "gui loi moi thach dau");
    if (my_tid < 0) return;
    Team *mine = &gs->teams[my_tid];

    int opp_tid = team_find_by_name(gs, target_team);
    if (opp_tid < 0) {
        char resp[160];
        snprintf(resp, sizeof(resp), "404 Khong tim thay doi '%s'!\n", target_team);
        send_to_client(cli, resp);
        return;
    }
    if (opp_tid == my_tid) {
        send_to_client(cli, "400 Khong the thach dau chinh doi cua minh!\n");
        return;
    }

    Team *opp = &gs->teams[opp_tid];
    char resp[256];
    if (team_in_match(gs, opp_tid)) {
        snprintf(resp, sizeof(resp), "409 Doi '%s' dang trong tran dau khac!\n", opp->name);
        send_to_client(cli, resp);
        return;
    }
    if (team_alive_count(gs, my_tid) == 0) {
        send_to_client(cli, "409 Doi ban khong con phi thuyen nao con HP! Hay sua chua tau truoc.\n");
        return;
    }
    if (team_alive_count(gs, opp_tid) == 0) {
        snprintf(resp, sizeof(resp), "409 Doi '%s' khong con phi thuyen nao con HP!\n", opp->name);
        send_to_client(cli, resp);
        return;
    }
    if (mine->member_count != opp->member_count) {
        send_to_client(cli, "409 Squad sizes must match (1v1, 2v2 or 3v3).\n");
        return;
    }

    challenge_drop_if_stale(gs, my_tid);
    if (strcmp(mine->pending_challenger, opp->name) == 0) {
        snprintf(resp, sizeof(resp),
                 "409 Doi '%s' da thach dau doi ban! Dung lenh: CHALLENGE_ACCEPT %s\n",
                 opp->name, opp->name);
        send_to_client(cli, resp);
        return;
    }

    challenge_drop_if_stale(gs, opp_tid);
    if (opp->pending_challenger[0]) {
        if (strcmp(opp->pending_challenger, mine->name) == 0) {
            snprintf(resp, sizeof(resp),
                     "409 Ban da gui loi moi thach dau toi doi '%s' truoc do!\n", opp->name);
        } else {
            snprintf(resp, sizeof(resp),
                     "409 Doi '%s' dang co loi moi thach dau khac cho xu ly!\n", opp->name);
        }
        send_to_client(cli, resp);
        return;
    }

    strncpy(opp->pending_challenger, mine->name, NAME_LEN - 1);
    opp->pending_challenger[NAME_LEN - 1] = '\0';

    char note[320];
    snprintf(note, sizeof(note),
             "210 CHALLENGE | Doi '%s' (Doi truong: %s) thach dau doi '%s'! "
             "Doi truong dung lenh: CHALLENGE_ACCEPT %s hoac CHALLENGE_DECLINE %s\n",
             mine->name, mine->leader, opp->name, mine->name, mine->name);
    notify_team(gs, opp_tid, note);

    snprintf(resp, sizeof(resp),
             "200 Da gui loi moi thach dau toi doi '%s'. Cho Doi truong '%s' tra loi.\n",
             opp->name, opp->leader);
    send_to_client(cli, resp);
}

void cmd_challenge_accept(GameServer *gs, ClientSession *cli, const char *from_team) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (!from_team || !from_team[0]) {
        send_to_client(cli, "400 Cu phap: CHALLENGE_ACCEPT <from_team>\n");
        return;
    }
    int my_tid = require_idle_leader(gs, cli, u, "chap nhan thach dau");
    if (my_tid < 0) return;
    Team *mine = &gs->teams[my_tid];

    char resp[256];
    if (!mine->pending_challenger[0] || strcmp(mine->pending_challenger, from_team) != 0) {
        snprintf(resp, sizeof(resp), "404 Khong co loi moi thach dau nao tu doi '%s'!\n", from_team);
        send_to_client(cli, resp);
        return;
    }

    int from_tid = team_find_by_name(gs, from_team);
    if (from_tid < 0 || from_tid == my_tid) {
        mine->pending_challenger[0] = '\0';
        snprintf(resp, sizeof(resp), "404 Doi '%s' khong con ton tai! Loi moi da bi huy.\n", from_team);
        send_to_client(cli, resp);
        return;
    }
    Team *from = &gs->teams[from_tid];
    if (team_in_match(gs, from_tid)) {
        mine->pending_challenger[0] = '\0';
        snprintf(resp, sizeof(resp),
                 "409 Doi '%s' dang trong tran dau khac! Loi moi da bi huy.\n", from->name);
        send_to_client(cli, resp);
        return;
    }
    /* Rosters may have changed since the challenge was sent. */
    if (mine->member_count != from->member_count) {
        send_to_client(cli, "409 Squad sizes must match (1v1, 2v2 or 3v3).\n");
        return;
    }
    if (team_alive_count(gs, my_tid) == 0) {
        send_to_client(cli, "409 Doi ban khong con phi thuyen nao con HP! Hay sua chua tau truoc.\n");
        return;
    }
    if (team_alive_count(gs, from_tid) == 0) {
        snprintf(resp, sizeof(resp), "409 Doi '%s' khong con phi thuyen nao con HP!\n", from->name);
        send_to_client(cli, resp);
        return;
    }
    if (team_online_count(gs, from_tid) == 0) {
        snprintf(resp, sizeof(resp),
                 "409 Doi '%s' hien khong co phi cong nao truc tuyen! Thu lai sau.\n", from->name);
        send_to_client(cli, resp);
        return;
    }
    if (team_alive_count(gs, my_tid) != mine->member_count ||
        team_alive_count(gs, from_tid) != from->member_count ||
        team_online_count(gs, my_tid) != mine->member_count ||
        team_online_count(gs, from_tid) != from->member_count) {
        send_to_client(cli, "409 All pilots on both squads must be online and have HP before battle.\n");
        return;
    }

    int mid = match_alloc(gs);
    if (mid < 0) {
        send_to_client(cli, "409 He thong da dat gioi han so tran dau dong thoi! Thu lai sau.\n");
        return;
    }

    Match *m = &gs->matches[mid];
    memset(m, 0, sizeof(*m));
    m->active = 1;
    m->team_a_id = from_tid;    /* Doi gui thach dau */
    m->team_b_id = my_tid;      /* Doi chap nhan */
    static unsigned next_id;
    m->id = ++next_id;
    m->tick = -100;
    m->next_step = now_ms() + BATTLE_STEP_MS;
    spawn_team(gs, m, 0);
    spawn_team(gs, m, 1);
    gs->match_count++;

    from->match_id = mid;
    mine->match_id = mid;
    challenge_clear_related(gs, from_tid);
    challenge_clear_related(gs, my_tid);

    printf("[BATTLE] Tran #%d bat dau: %s vs %s\n", mid, from->name, mine->name);
    fflush(stdout);

    snprintf(resp, sizeof(resp),
             "200 Da chap nhan thach dau! Tran #%d: '%s' vs '%s' bat dau.\n",
             mid, from->name, mine->name);
    send_to_client(cli, resp);

    char note[320];
    snprintf(note, sizeof(note),
             "210 BATTLE_START | Tran #%d: Doi '%s' vs Doi '%s' bat dau! "
             "Dung BATTLE_STATUS de xem tran dau, ATTACK <username> <CANNON30|LASER|MISSILE> de tan cong.\n",
             mid, from->name, mine->name);
    notify_team(gs, from_tid, note);
    notify_team_except(gs, my_tid, u->username, note);
}

void cmd_challenge_decline(GameServer *gs, ClientSession *cli, const char *from_team) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (!from_team || !from_team[0]) {
        send_to_client(cli, "400 Cu phap: CHALLENGE_DECLINE <from_team>\n");
        return;
    }
    if (!team_valid(gs, u->team_id)) {
        send_to_client(cli, "404 Ban chua tham gia doi nao!\n");
        return;
    }
    Team *mine = &gs->teams[u->team_id];
    if (!team_is_leader(mine, u->username)) {
        send_to_client(cli, "403 Chi Doi truong moi co quyen tu choi thach dau!\n");
        return;
    }

    char resp[256];
    if (!mine->pending_challenger[0] || strcmp(mine->pending_challenger, from_team) != 0) {
        snprintf(resp, sizeof(resp), "404 Khong co loi moi thach dau nao tu doi '%s'!\n", from_team);
        send_to_client(cli, resp);
        return;
    }
    mine->pending_challenger[0] = '\0';

    int from_tid = team_find_by_name(gs, from_team);
    if (from_tid >= 0 && from_tid != u->team_id) {
        char note[256];
        snprintf(note, sizeof(note),
                 "210 CHALLENGE | Doi '%s' da tu choi loi moi thach dau cua doi '%s'.\n",
                 mine->name, gs->teams[from_tid].name);
        notify_user(gs, gs->teams[from_tid].leader, note);
    }

    snprintf(resp, sizeof(resp), "200 Da tu choi loi moi thach dau cua doi '%s'.\n", from_team);
    send_to_client(cli, resp);
}

static void append_team_ships(const GameServer *gs, int tid, char *buf, size_t size, size_t *pos) {
    const Team *t = &gs->teams[tid];
    append_fmt(buf, size, pos, " | Doi '%s' (con %d/%d tau): ",
               t->name, team_alive_count(gs, tid), t->member_count);
    for (int i = 0; i < t->member_count; ++i) {
        int uid = auth_find_user(gs, t->members[i]);
        if (uid < 0) continue;
        const Ship *s = &gs->users[uid].ship;
        append_fmt(buf, size, pos, "%s%s[HP %d/%d, Armor %d%s%s]",
                   i > 0 ? ", " : "", t->members[i], s->hp, SHIP_MAX_HP, s->armor,
                   s->hp <= 0 ? ", DA BI HA" : "",
                   user_is_online(gs, uid) ? "" : ", offline");
    }
}

static void append_ui_team(const GameServer *gs, int tid, char *buf, size_t size, size_t *pos) {
    const Team *t = &gs->teams[tid];
    append_fmt(buf, size, pos, " %s %d", t->name, t->member_count);
    for (int i = 0; i < t->member_count; ++i) {
        int uid = auth_find_user(gs, t->members[i]);
        const Ship *ship = uid >= 0 ? &gs->users[uid].ship : NULL;
        append_fmt(buf, size, pos, " %s %d %d", t->members[i],
                   ship ? ship->hp : 0, ship ? ship->armor : 0);
    }
}

void cmd_battle_status(GameServer *gs, ClientSession *cli, int for_ui) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (!team_valid(gs, u->team_id)) {
        send_to_client(cli, "404 Ban chua tham gia doi nao!\n");
        return;
    }
    if (!team_in_match(gs, u->team_id)) {
        send_to_client(cli, "404 Doi ban hien khong trong tran dau nao!\n");
        return;
    }

    int mid = gs->teams[u->team_id].match_id;
    Match *m = &gs->matches[mid];

    char resp[BUFF_SIZE];
    size_t pos = 0;
    resp[0] = '\0';
    if (for_ui) {
        append_fmt(resp, sizeof(resp) - 1, &pos, "200 BATTLE_STATUS");
        append_ui_team(gs, m->team_a_id, resp, sizeof(resp) - 1, &pos);
        append_ui_team(gs, m->team_b_id, resp, sizeof(resp) - 1, &pos);
        Pilot *p = find_pilot(m, cli->user_idx);
        p->streaming = 1;
        append_fmt(resp, sizeof(resp) - 1, &pos, " ARENA %u %d", m->id, p->seq);
        resp[pos++] = '\n';
        resp[pos] = '\0';
        send_to_client(cli, resp);
        return;
    }
    append_fmt(resp, sizeof(resp) - 1, &pos, "200 BATTLE_STATUS | Tran #%d", mid);
    append_team_ships(gs, m->team_a_id, resp, sizeof(resp) - 1, &pos);
    append_team_ships(gs, m->team_b_id, resp, sizeof(resp) - 1, &pos);
    append_fmt(resp, sizeof(resp) - 1, &pos,
               " | Vu khi cua ban: Phao30mm %d (%d vien), PhaoLaze %d (%d lan ban), TenLua %d",
               u->ship.cannon30_cnt, u->ship.ammo30,
               u->ship.laser_cnt, u->ship.laser_charges, u->ship.missiles);
    resp[pos++] = '\n';
    resp[pos] = '\0';
    send_to_client(cli, resp);
}

/* === ISSUE #10: CO CHE CHIEN DAU VU KHI - GIAP - HP & PHAN DINH THANG THUA === */



static WeaponType parse_weapon(const char *name) {
    if (!name) return WEAPON_NONE;
    if (strcasecmp(name, "CANNON30") == 0) return WEAPON_CANNON30;
    if (strcasecmp(name, "LASER") == 0) return WEAPON_LASER;
    if (strcasecmp(name, "MISSILE") == 0) return WEAPON_MISSILE;
    return WEAPON_NONE;
}

static const char *weapon_name(WeaponType w) {
    switch (w) {
        case WEAPON_CANNON30: return "CANNON30";
        case WEAPON_LASER:    return "LASER";
        case WEAPON_MISSILE:  return "MISSILE";
        default:              return "?";
    }
}

/*
 * Kiem tra & tieu hao dan duoc cho 1 phat ban.
 * Tra ve sat thuong (> 0) hoac 0 neu khong du dieu kien (errmsg duoc dien).
 */
static int weapon_consume(Ship *s, WeaponType w, char *errmsg, size_t errsz) {
    switch (w) {
        case WEAPON_CANNON30:
            if (s->cannon30_cnt <= 0) {
                snprintf(errmsg, errsz, "403 Phi thuyen cua ban khong co phao 30mm!\n");
                return 0;
            }
            if (s->ammo30 <= 0) {
                snprintf(errmsg, errsz, "403 Het dan 30mm! Hay mua them (SHOP_BUY AMMO30).\n");
                return 0;
            }
            s->ammo30--;
            return DAM_CANNON30;
        case WEAPON_LASER:
            if (s->laser_cnt <= 0) {
                snprintf(errmsg, errsz, "403 Phi thuyen cua ban khong co phao laze! (SHOP_BUY LASER)\n");
                return 0;
            }
            if (s->laser_charges <= 0) {
                snprintf(errmsg, errsz, "403 Het nguon laze! Hay mua them (SHOP_BUY POWER).\n");
                return 0;
            }
            s->laser_charges--;
            return DAM_LASER;
        case WEAPON_MISSILE:
            if (s->missiles <= 0) {
                snprintf(errmsg, errsz, "403 Het ten lua! Hay mua them (SHOP_BUY MISSILE).\n");
                return 0;
            }
            s->missiles--;
            return DAM_MISSILE;
        default:
            snprintf(errmsg, errsz, "400 Vu khi khong hop le! Chon CANNON30 | LASER | MISSILE.\n");
            return 0;
    }
}

/*
 * Ap dung sat thuong `dam` vao phi thuyen: Armor hap thu truoc (1 Armor = 1 Dam),
 * phan du tru vao HP (khong am). Tra ve qua tham so: luong giap hap thu & HP mat.
 */
static void apply_damage(Ship *s, int dam, int *absorbed, int *hp_lost) {
    int armor = s->armor > 0 ? s->armor : 0;
    int a = dam < armor ? dam : armor;
    s->armor = armor - a;
    if (s->armor == 0) s->armor_layers = 0;

    int rest = dam - a;
    int hp = s->hp > 0 ? s->hp : 0;
    int h = rest < hp ? rest : hp;
    s->hp = hp - h;

    *absorbed = a;
    *hp_lost = h;
}

void cmd_attack(GameServer *gs, ClientSession *cli, const char *target_user, const char *weapon) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (!target_user || !target_user[0] || !weapon || !weapon[0]) {
        send_to_client(cli, "400 Cu phap: ATTACK <target_username> <CANNON30|LASER|MISSILE>\n");
        return;
    }
    WeaponType w = parse_weapon(weapon);
    if (w == WEAPON_NONE) {
        send_to_client(cli, "400 Vu khi khong hop le! Chon CANNON30 | LASER | MISSILE.\n");
        return;
    }
    if (!team_valid(gs, u->team_id)) {
        send_to_client(cli, "404 Ban chua tham gia doi nao!\n");
        return;
    }
    int my_tid = u->team_id;
    if (!team_in_match(gs, my_tid)) {
        send_to_client(cli, "409 Doi ban hien khong trong tran dau nao!\n");
        return;
    }
    if (u->ship.hp <= 0) {
        send_to_client(cli, "403 Phi thuyen cua ban da bi ha, khong the tan cong!\n");
        return;
    }

    char resp[BUFF_SIZE];
    int target_idx = auth_find_user(gs, target_user);
    if (target_idx < 0) {
        snprintf(resp, sizeof(resp), "404 Khong tim thay phi cong '%s'!\n", target_user);
        send_to_client(cli, resp);
        return;
    }
    if (target_idx == cli->user_idx || team_has_member(&gs->teams[my_tid], target_user)) {
        send_to_client(cli, "400 Khong the tan cong phi thuyen cung doi!\n");
        return;
    }
    int mid = gs->teams[my_tid].match_id;
    int opp_tid = match_opponent(gs, my_tid);
    if (!team_valid(gs, opp_tid) || !team_has_member(&gs->teams[opp_tid], target_user)) {
        snprintf(resp, sizeof(resp),
                 "404 Phi cong '%s' khong thuoc doi doi phuong trong tran #%d!\n", target_user, mid);
        send_to_client(cli, resp);
        return;
    }

    User *target = &gs->users[target_idx];
    if (target->ship.hp <= 0) {
        snprintf(resp, sizeof(resp), "409 Phi thuyen '%s' da bi ha, hay chon muc tieu khac!\n",
                 target->username);
        send_to_client(cli, resp);
        return;
    }

    /* CLI compatibility: aim once at the current position. Shots can miss. */
    Match *m = &gs->matches[mid];
    Pilot *p = find_pilot(m, cli->user_idx);
    Pilot *other = find_pilot(m, target_idx);
    if (p->ready > m->tick || p->tap) {
        send_to_client(cli, "409 Weapon cooling down or launch countdown active.\n");
        return;
    }
    Ship check = u->ship;
    if (!weapon_consume(&check, w, resp, sizeof(resp))) {
        send_to_client(cli, resp);
        return;
    }
    p->aim_x = (int)other->x;
    p->aim_y = (int)other->y;
    p->weapon = w;
    p->tap = 1;
    send_to_client(cli, "200 ATTACK queued.\n");
}

void cmd_input(GameServer *gs, ClientSession *cli, const char *line) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;
    if (!team_in_match(gs, u->team_id)) {
        send_to_client(cli, "409 No active match.\n");
        return;
    }
    if (u->ship.hp <= 0) {
        send_to_client(cli, "403 Ship disabled.\n");
        return;
    }
    Match *m = &gs->matches[gs->teams[u->team_id].match_id];
    Pilot *p = find_pilot(m, cli->user_idx);
    long v[8];
    const char *cursor = line;
    while (*cursor == ' ' || *cursor == '\t') ++cursor;
    cursor += 5;
    for (int i = 0; i < 8; i++) {
        char *end;
        if (*cursor != ' ' && *cursor != '\t') goto invalid;
        v[i] = strtol(cursor, &end, 10);
        if (end == cursor || v[i] < -1 || v[i] >= INT_MAX) goto invalid;
        cursor = end;
    }
    if (*cursor || v[2] > 1 || v[3] > 1 || v[4] < 0 || v[4] > 1200 ||
        v[5] < 0 || v[5] > 640 || v[6] < 1 || v[6] > 3 || v[7] < 0 || v[7] > 1) goto invalid;
    if ((unsigned)v[0] != m->id || v[1] <= p->seq) {
        send_to_client(cli, "409 Stale input.\n");
        return;
    }
    p->seq = (int)v[1];
    p->dx = (int)v[2];
    p->dy = (int)v[3];
    p->aim_x = (int)v[4];
    p->aim_y = (int)v[5];
    p->weapon = (WeaponType)v[6];
    /* Preserve a quick click even if release arrives before the next tick. */
    if (!p->trigger && v[7] && p->ready <= m->tick) p->tap = 1;
    p->trigger = (int)v[7];
    p->expires = m->tick + 15;
    send_to_client(cli, "200 INPUT\n");
    return;
invalid:
    send_to_client(cli, "400 INPUT match seq dx dy aimX aimY weapon fire\n");
}

static double clamp(double n, double low, double high) {
    return n < low ? low : n > high ? high : n;
}

static int fire(Match *m, int index, Ship *ship) {
    Pilot *p = &m->pilots[index];
    double dx = p->aim_x - p->x, dy = p->aim_y - p->y;
    double distance = sqrt(dx * dx + dy * dy);
    if (distance < 1 || m->shot_count == MAX_SHOTS || m->tick < p->ready) return 0;
    char error[160];
    int damage = weapon_consume(ship, p->weapon, error, sizeof(error));
    if (!damage) return 0;
    /* Velocity in pixels per tick. Additional laser mounts share the power pool. */
    static const int speed[] = {0, 20, 36, 13};
    int delay = 6;
    if (p->weapon == WEAPON_LASER) delay = 22 - 4 * (int)clamp(ship->laser_cnt - 1, 0, 2);
    if (p->weapon == WEAPON_MISSILE) delay = 55;
    p->ready = m->tick + delay;
    double scale = speed[p->weapon] / distance;
    m->shots[m->shot_count++] = (Shot){index, damage, p->weapon, p->x, p->y, dx * scale, dy * scale};
    return 1;
}

/* Find the first opposing hull crossed by the entire swept segment. */
static int collision(const GameServer *gs, const Match *m, const Shot *shot) {
    double best = 2;
    int victim = -1;
    double length2 = shot->vx * shot->vx + shot->vy * shot->vy;
    double radius = shot->weapon == WEAPON_MISSILE ? 31 : 26;
    for (int i = 0; i < m->pilot_count; i++) {
        const Pilot *p = &m->pilots[i];
        if (p->side == m->pilots[shot->owner].side || gs->users[p->uid].ship.hp <= 0) continue;
        double dx = p->x - shot->x, dy = p->y - shot->y;
        double dot = dx * shot->vx + dy * shot->vy;
        double disc = dot * dot - length2 * (dx * dx + dy * dy - radius * radius);
        if (disc < 0) continue;
        double start = (dot - sqrt(disc)) / length2;
        if (start > 1 || (dot + sqrt(disc)) < 0) continue;
        if (start < best) {
            best = start;
            victim = i;
        }
    }
    return victim;
}

static void broadcast_frame(GameServer *gs, Match *m) {
    char line[MAX_RESPONSE_LEN];
    size_t len = 0;
    append_fmt(line, sizeof(line), &len, "210 FRAME %u %d", m->id, m->tick);
    for (int i = 0; i < m->pilot_count; ++i) {
        Pilot *p = &m->pilots[i];
        Ship *s = &gs->users[p->uid].ship;
        append_fmt(line, sizeof(line), &len, " %d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d",
                   (int)p->x, (int)p->y, p->dx, p->dy, p->aim_x, p->aim_y, s->hp, s->armor,
                   s->ammo30, s->laser_cnt ? s->laser_charges : 0, s->missiles, p->seq, p->ready);
    }
    append_fmt(line, sizeof(line), &len, " |");
    for (int i = 0; i < m->shot_count; ++i) {
        Shot *s = &m->shots[i];
        append_fmt(line, sizeof(line), &len, " %d,%d,%d,%d,%d,%d", s->owner, s->weapon,
                   (int)s->x, (int)s->y, (int)(10*s->vx), (int)(10*s->vy));
    }
    append_fmt(line, sizeof(line), &len, "\n");
    for (int i = 0; i < m->pilot_count; ++i)
        if (m->pilots[i].streaming) notify_user(gs, gs->users[m->pilots[i].uid].username, line);
}

static void simulate(GameServer *gs, int mid) {
    Match *m = &gs->matches[mid];
    if (++m->tick < 0) {
        if (m->tick % 2 == 0) broadcast_frame(gs, m);
        return;
    }
    Ship before[MAX_PILOTS];
    int coins[MAX_PILOTS], changed = 0;
    for (int i = 0; i < m->pilot_count; ++i) {
        Pilot *p = &m->pilots[i];
        User *u = &gs->users[p->uid];
        before[i] = u->ship;
        coins[i] = u->coins;
        if (u->ship.hp <= 0) continue;
        if (m->tick > p->expires) p->dx = p->dy = p->trigger = 0;
        double speed = p->dx && p->dy ? 6.0 / sqrt(2) : 6.0;
        p->x = clamp(p->x + speed*p->dx, 36 + 600*p->side, 564 + 600*p->side);
        p->y = clamp(p->y + speed*p->dy, 48, 592);
        if (p->trigger || p->tap) changed |= fire(m, i, &u->ship);
        p->tap = 0;
    }

    char hits[MAX_SHOTS][320];
    int hit_count = 0, kept = 0;
    for (int i = 0; i < m->shot_count; ++i) {
        Shot shot = m->shots[i];
        int index = collision(gs, m, &shot);
        if (index < 0) {
            shot.x += shot.vx;
            shot.y += shot.vy;
            if (shot.x >= 0 && shot.x <= 1200 && shot.y >= 0 && shot.y <= 640)
                m->shots[kept++] = shot;
            continue;
        }
        const User *attacker = &gs->users[m->pilots[shot.owner].uid];
        User *target = &gs->users[m->pilots[index].uid];
        int armor, hp;
        apply_damage(&target->ship, shot.damage, &armor, &hp);
        snprintf(hits[hit_count++], sizeof(hits[0]),
                 "210 BATTLE_HIT | %s %s %s %d %d %d\n", attacker->username, target->username,
                 weapon_name(shot.weapon), armor, hp, target->ship.hp);
        changed = 1;
    }
    m->shot_count = kept;
    int hp[2] = {0}, online[2] = {0}, armed = 0;
    for (int i = 0; i < m->pilot_count; ++i) {
        Pilot *p = &m->pilots[i];
        Ship *s = &gs->users[p->uid].ship;
        if (s->hp <= 0) continue;
        hp[p->side] += s->hp;
        if (!user_is_online(gs, p->uid)) continue;
        online[p->side]++;
        if ((s->cannon30_cnt && s->ammo30) || (s->laser_cnt && s->laser_charges) || s->missiles)
            armed = 1;
    }
    int eliminated = !hp[0] || !hp[1];
    int forfeit = !eliminated && (!online[0] || !online[1]);
    int finished = eliminated || forfeit || (!armed && !kept);
    int winner = hp[0] == hp[1] ? -1 : hp[1] > hp[0];
    if (forfeit) winner = online[0] ? 0 : online[1] ? 1 : -1;
    int reward = eliminated && winner >= 0;
    if (reward) {
        for (int i = 0; i < m->pilot_count; ++i) {
            Pilot *p = &m->pilots[i];
            if (p->side != winner) continue;
            User *u = &gs->users[p->uid];
            u->coins = coins[i] > INT_MAX - REWARD_BATTLE_WIN ? INT_MAX : coins[i] + REWARD_BATTLE_WIN;
        }
    }
    /* Commit all ammo, damage and rewards for this tick before advertising hits. */
    if (changed && !auth_save_accounts(gs)) {
        for (int i = 0; i < m->pilot_count; ++i) {
            User *u = &gs->users[m->pilots[i].uid];
            u->ship = before[i];
            u->coins = coins[i];
        }
        match_finish(gs, mid, "210 BATTLE_END | Save failed. Match cancelled.\n");
        return;
    }
    for (int i = 0; i < hit_count; i++) {
        notify_team(gs, m->team_a_id, hits[i]);
        notify_team(gs, m->team_b_id, hits[i]);
    }
    if (finished || m->tick % 2 == 0) broadcast_frame(gs, m);
    if (!finished) return;
    char line[320], verdict[96] = "DRAW";
    const char *reason = eliminated ? "ELIMINATION" : forfeit ? "bo cuoc" : "AMMO";
    if (winner >= 0)
        snprintf(verdict, sizeof(verdict), "Doi '%s' CHIEN THANG!",
                 gs->teams[winner ? m->team_b_id : m->team_a_id].name);
    snprintf(line, sizeof(line), "210 BATTLE_END | Tran #%d %s HP %d-%d | %s%s\n",
             mid, reason, hp[0], hp[1], verdict, reward ? " +1000 coin" : "");
    match_finish(gs, mid, line);
}

void battle_tick(GameServer *gs) {
    if (!gs->match_count) return;
    long long now = now_ms();
    for (int i = 0; i < MAX_MATCHES; ++i) {
        Match *m = &gs->matches[i];
        if (!m->active) continue;
        if (m->next_step < now - 100) m->next_step = now - 100;
        while (m->active && m->next_step <= now) {
            m->next_step += BATTLE_STEP_MS;
            simulate(gs, i);
        }
    }
}

void cmd_battle_surrender(GameServer *gs, ClientSession *cli) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (!team_valid(gs, u->team_id)) {
        send_to_client(cli, "404 Ban chua tham gia doi nao!\n");
        return;
    }
    int my_tid = u->team_id;
    if (!team_in_match(gs, my_tid)) {
        send_to_client(cli, "409 Doi ban hien khong trong tran dau nao!\n");
        return;
    }
    if (!team_is_leader(&gs->teams[my_tid], u->username)) {
        send_to_client(cli, "403 Chi Doi truong moi co quyen dau hang!\n");
        return;
    }

    int mid = gs->teams[my_tid].match_id;
    int opp_tid = match_opponent(gs, my_tid);

    char resp[256];
    snprintf(resp, sizeof(resp), "200 Doi ban da dau hang. Tran #%d ket thuc.\n", mid);
    send_to_client(cli, resp);

    char announce[320];
    if (team_valid(gs, opp_tid)) {
        snprintf(announce, sizeof(announce),
                 "210 BATTLE_END | Tran #%d ket thuc: Doi '%s' dau hang. Doi '%s' CHIEN THANG! "
                 "(Thang do doi phuong dau hang khong duoc thuong coin.)\n",
                 mid, gs->teams[my_tid].name, gs->teams[opp_tid].name);
    } else {
        snprintf(announce, sizeof(announce),
                 "210 BATTLE_END | Tran #%d ket thuc: Doi '%s' dau hang.\n",
                 mid, gs->teams[my_tid].name);
    }
    printf("[BATTLE] Tran #%d: doi '%s' dau hang.\n", mid, gs->teams[my_tid].name);
    fflush(stdout);
    match_finish(gs, mid, announce);
}
