/*
 * MODULE: THACH DAU & CHIEN DAU THEO DOI (CHALLENGE & BATTLE)
 * Phu trach: Khanh (Issue #9  - Thach dau & Quan ly tran dau,
 *                   Issue #10 - Co che Vu khi / Giap / HP & Phan dinh thang thua,
 *                   Issue #18 - Phong thu, chon doi di truoc, dong bo dong ho, nhat ky tran dau,
 *                   Issue #20 - Luu ket qua & Dau lai)
 * Tham khao dac ta lenh trong docs/PROTOCOL.md (muc 5)
 *
 * Luat chien dau:
 *   - Moi luot dung mot hanh dong: ban, phong thu hoac bo qua. Hai doi luan phien, thanh vien xoay vong.
 *   - Sat thuong va thoi gian luot duoc dinh nghia trong protocol.h.
 *   - Doi di truoc do server chon ngau nhien; khi dau lai thi doi vua di sau duoc di truoc.
 *   - DEFEND bat khien DEFEND_SHIELD diem toi luot ke tiep cua chinh phi cong do, khong duoc dung trong
 *     hai luot lien tiep. Khien hap thu sat thuong truoc giap.
 *   - Moi 1 diem Armor hap thu (va bi tieu hao) 1 diem Dam; sat thuong du tru vao HP (HP >= 0).
 *     Khi Armor ve 0, so lop giap duoc reset de phi cong co the mua lai giap.
 *   - Phi thuyen HP == 0 la "da bi ha": khong the ban va khong the bi nham ban.
 *   - Doi nao bi ha toan bo phi thuyen truoc se thua; tran dau duoc giai phong (match_id = -1).
 *   - Doi truong co the dau hang (BATTLE_SURRENDER): doi phuong thang ngay lap tuc.
 *   - Du thang bang cach nao, moi thanh vien doi thang deu duoc thuong theo sat thuong ca doi da gay ra, toi da
 *     REWARD_BATTLE_WIN. Dau hang ngay truoc phat ban cuoi vi vay khong lam doi thang mat trang, con ha mot con
 *     tau chi moi sua 1 HP thi duoc 1 coin.
 *   - Phi cong mat mang duoc giu cho RECOVERY_MS; trong luc do luot cua ho van chay du thoi gian, nhu voi nguoi khong
 *     bam nut. Da thoat hoac het han giu cho thi luot cua ho mat ngay. Dong doi khong danh thay: neu duoc danh thay
 *     thi chi can phi cong yeu co tinh rot mang la nguoi manh nhat duoc ban moi luot cua doi.
 *   - Doi khong con phi cong song nao truc tuyen hoac dang duoc giu cho thi bi xu thua.
 *   - Moi tran ket thuc qua match_finish(): noi duy nhat ghi lich su, bao cao va thong ke.
 */

#include "battle.h"
#include "auth.h"
#include "battle_log.h"
#include "credentials.h"
#include "decoder.h"
#include "parse.h"
#include "team.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static void battle_feed_state(GameServer *gs, const Match *m, ClientSession *cli);

/* === HAM TIEN ICH NOI BO === */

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

int battle_is_challenged(const Team *t, int from) {
    return t->challenge_until[from] && !t->challenge_refused[from];
}

void battle_cancel_challenges(GameServer *gs, int tid, const char *reason) {
    const char *name = gs->teams[tid].name;
    for (int i = 0; i < MAX_TEAMS; ++i) {
        Team *mine = &gs->teams[tid], *other = &gs->teams[i];
        int received = battle_is_challenged(mine, i), sent = battle_is_challenged(other, tid);
        mine->challenge_until[i] = other->challenge_until[tid] = 0;
        if (!received && !sent) continue;
        char note[256];
        snprintf(note, sizeof(note), "210 CHALLENGE | Loi thach dau cua doi '%s' gui doi '%s' da bi huy: doi '%s' %s.\n",
                 sent ? name : other->name, sent ? other->name : name, name, reason);
        notify_team(gs, i, note);
    }
}

/* === TRAN DAU: HAI BEN, LUOT CHOI, KET THUC === */

/* Dung lai vi tri cua tran ket thuc lau nhat, de nhat ky cac tran gan day con xem lai duoc */
static int match_alloc(const GameServer *gs) {
    int best = -1;
    for (int i = 0; i < MAX_MATCHES; ++i) {
        if (gs->matches[i].active) continue;
        if (best < 0 || gs->matches[i].id < gs->matches[best].id) best = i;
    }
    return best;
}

static Team *side_team(GameServer *gs, const Match *m, int side) {
    return &gs->teams[side ? m->team_b_id : m->team_a_id];
}

static void notify_match(GameServer *gs, const Match *m, const char *msg) {
    notify_team(gs, m->team_a_id, msg);
    notify_team(gs, m->team_b_id, msg);
}

static Fighter *find_fighter(Match *m, int uid) {
    for (int i = 0; i < 2 * m->size; ++i)
        if (m->fighters[i].uid == uid) return &m->fighters[i];
    return NULL;
}

/* Con song va dang truc tuyen: co the duoc trao luot. Tau cua nguoi mat mang van la muc tieu hop le. */
static int can_act(const GameServer *gs, int uid) {
    return gs->users[uid].ship.hp > 0 && user_is_online(gs, uid);
}

/* Con song, dang mat mang nhung con duoc giu cho */
static int may_return(const GameServer *gs, int uid) {
    const User *u = &gs->users[uid];
    if (u->ship.hp <= 0 || !u->token[0]) return 0;
    if (u->recover_until) return 1;
    /* Phien da bi danh dau ngat nhung drop_client() chua chay trong vong lap nay */
    for (int i = 0; i < gs->client_count; ++i)
        if (gs->clients[i].user_idx == uid && gs->clients[i].closing) return 1;
    return 0;
}

typedef enum { SIDE_GONE, SIDE_WAITING, SIDE_PLAYING } SideState;

static SideState side_state(const GameServer *gs, const Match *m, int side) {
    SideState state = SIDE_GONE;
    for (int i = 0; i < m->size; ++i) {
        int uid = m->fighters[side * m->size + i].uid;
        if (can_act(gs, uid)) return SIDE_PLAYING;
        if (may_return(gs, uid)) state = SIDE_WAITING;
    }
    return state;
}

/* Han giu cho muon nhat cua cac phi cong con song ben `side`; 0 neu chua ai co han */
static long long seats_until(const GameServer *gs, const Match *m, int side) {
    long long until = 0;
    for (int i = 0; i < m->size; ++i) {
        const User *u = &gs->users[m->fighters[side * m->size + i].uid];
        if (u->ship.hp > 0 && u->recover_until > until) until = u->recover_until;
    }
    return until;
}

/* Ket qua cua tran neu ket thuc ngay luc nay. winner: 0 = doi A, 1 = doi B, -1 = khong ai thang (bi huy) */
static MatchRecord match_result(GameServer *gs, const Match *m, MatchOutcome outcome, int winner) {
    MatchRecord r;
    memset(&r, 0, sizeof(r));
    r.id = m->id;
    r.ended_at = (long long)time(NULL);
    r.duration_ms = now_ms() - m->started_at;
    r.size = m->size;
    r.outcome = outcome;
    r.winner = winner;
    r.first_side = m->first_side;
    r.turns = m->turn_number;
    r.pilot_count = 2 * m->size;
    for (int side = 0; side < 2; ++side) memcpy(r.team[side], side_team(gs, m, side)->name, NAME_LEN);
    for (int i = 0; i < r.pilot_count; ++i) {
        const User *u = &gs->users[m->fighters[i].uid];
        r.pilots[i].side = i >= m->size;
        memcpy(r.pilots[i].user, u->username, NAME_LEN);
        r.pilots[i].damage = m->fighters[i].damage;
        r.pilots[i].hp = u->ship.hp;
    }
    return r;
}

/* Luu tai khoan kem ket qua tran trong CUNG mot lan thay file: thuong va lich su khong the lech nhau */
static int save_with_result(GameServer *gs, const MatchRecord *result) {
    gs->records.staged = result;
    int ok = auth_save_accounts(gs);
    gs->records.staged = NULL;
    return ok;
}

/*
 * Thuong cho doi thang: 1 coin cho moi diem giap + HP ma ca doi da lay di, chia deu, toi da REWARD_BATTLE_WIN.
 * Doi thua phai tra it nhat bay nhieu de sua tau, nen hai ben thong dong khong tao ra duoc coin. `before` nhan so
 * du cu cua tung nguoi, de hoan tac khi khong luu duoc file.
 */
static int pay_reward(GameServer *gs, const Match *m, int winner, int before[MAX_TEAM_MEMBERS]) {
    const Fighter *team = &m->fighters[winner * m->size];
    long long total = 0;
    for (int i = 0; i < m->size; ++i) total += team[i].damage;
    int reward = total / m->size < REWARD_BATTLE_WIN ? (int)(total / m->size) : REWARD_BATTLE_WIN;
    for (int i = 0; i < m->size; ++i) {
        User *u = &gs->users[team[i].uid];
        before[i] = u->coins;
        u->coins = u->coins > INT_MAX - reward ? INT_MAX : u->coins + reward;
    }
    return reward;
}

/* Loi ra DUY NHAT cua mot tran dau: luu ket qua dung mot lan, bao cho hai doi, giai phong vi tri. */
static void match_finish(GameServer *gs, int mid, const MatchRecord *r, const char *announce) {
    Match *m = &gs->matches[mid];
    if (!m->active) return;
    m->active = 0;
    if (gs->match_count > 0) gs->match_count--;

    /* Ket noi cua ai do co the vua chet ma server chua hay biet: ai cung coi nhu chua nhan duoc ket qua, cho toi
     * khi ho gui lenh ke tiep (xem dispatch_command va battle_resend_result) */
    for (int i = 0; i < 2 * m->size; ++i) gs->users[m->fighters[i].uid].missed_result = 1;
    for (int side = 0; side < 2; ++side) {
        Team *t = side_team(gs, m, side);
        t->match_id = -1;
        t->last_match = m->id;
        t->last_opponent = side_team(gs, m, 1 - side)->serial;
        /* Dau lai thi doi vua di sau duoc di truoc. Tran khong tinh thi giu nguyen thu tu: neu khong, doi di sau chi
         * can dau hang ngay la duoc di truoc trong tran that */
        t->rematch_second = (m->first_side == side) == record_counts(r);
    }
    records_add(&gs->records, r);
    battle_log_report(gs, m, r);

    char row[RECORD_LINE_LEN], note[RECORD_LINE_LEN + 32];
    record_format(r, row, sizeof(row));
    snprintf(note, sizeof(note), "210 BATTLE_RESULT %s\n", row);
    notify_match(gs, m, announce);
    notify_match(gs, m, note);
    battle_feed(gs, m, "RESULT %s", row);

    printf("[BATTLE] Tran #%lu ket thuc: %s\n", m->id, record_outcome_name(r->outcome));
    fflush(stdout);
}

/* Doi `winner` thang vi doi kia dau hang hoac bo cuoc; `reason` la phan cau noi ve doi thua */
static void finish_by_default(GameServer *gs, int mid, MatchOutcome outcome, int winner, const char *reason) {
    Match *m = &gs->matches[mid];
    MatchRecord r = match_result(gs, m, outcome, winner);
    int before[MAX_TEAM_MEMBERS], reward = pay_reward(gs, m, winner, before);
    if (reward) save_with_result(gs, &r);   /* Neu ghi loi: so du trong RAM duoc ghi lai moi giay (gs->unsaved) */
    char note[480], bonus[80] = "Khong co thuong coin vi doi thang chua gay sat thuong.";
    if (reward) snprintf(bonus, sizeof(bonus), "Moi thanh vien doi thang +%d coin theo sat thuong da gay ra.", reward);
    snprintf(note, sizeof(note), "210 BATTLE_END | Tran #%lu ket thuc: Doi '%s' %s. Doi '%s' CHIEN THANG! %s%s\n",
             m->id, r.team[1 - winner], reason, r.team[winner], bonus,
             record_counts(&r) ? "" : " Tran khong co sat thuong nao nen khong tinh vao thong ke.");
    match_finish(gs, mid, &r, note);
}

/* Luot troi qua ma khong co phat ban nao: ghi nhat ky va bao cho hai doi */
static void report_skipped_turn(GameServer *gs, Match *m, EventKind kind) {
    BattleEvent event = { .kind = kind, .actor = m->turn_user };
    battle_log_add(gs, m, event);

    char note[160];
    snprintf(note, sizeof(note), "210 %s %u %s\n",
             kind == EVENT_PASS ? "BATTLE_PASS" : kind == EVENT_TIMEOUT ? "BATTLE_TIMEOUT" : "BATTLE_SKIP",
             m->turn_number, gs->users[m->turn_user].username);
    notify_match(gs, m, note);
}

/* Phi cong con song ke tiep cua ben `side` theo vong xoay, ke ca nguoi dang mat mang: luot cua ai la cua nguoi do */
static int next_pilot(const GameServer *gs, const Match *m, int side) {
    int index = m->next_member[side];
    for (int i = 1; i < m->size && gs->users[m->fighters[side * m->size + index].uid].ship.hp <= 0; ++i)
        index = (index + 1) % m->size;
    return index;
}

/* Bat dau luot moi cho ben `side`; ben nay phai con phi cong song */
static void begin_turn(GameServer *gs, Match *m, int side) {
    int index = next_pilot(gs, m, side);
    Fighter *f = &m->fighters[side * m->size + index];
    m->next_member[side] = (index + 1) % m->size;
    m->turn_side = side;
    m->turn_user = f->uid;
    m->turn_number++;
    m->turn_deadline = now_ms() + gs->turn_ms;
    f->shield = 0;      /* Khien chi giu toi luot ke tiep cua chinh nguoi bat */

    const char *pilot = gs->users[f->uid].username;
    char note[160];
    snprintf(note, sizeof(note), "210 BATTLE_TURN %u %s %s %d\n",
             m->turn_number, side_team(gs, m, side)->name, pilot, gs->turn_ms);
    notify_match(gs, m, note);
    battle_feed(gs, m, "TURN %u %s %d", m->turn_number, pilot, gs->turn_ms);
}

/*
 * Buoc ke tiep cua tran dau; `side` la ben duoc di:
 *   - ca hai ben deu het nguoi                 -> huy tran;
 *   - mot ben het nguoi, ben kia dang choi     -> ben kia thang do doi phuong bo cuoc;
 *   - mot ben het nguoi, ben kia dang mat mang -> cho ho quay lai (thang) hoac het han giu cho (huy);
 *   - con lai                                  -> luot moi; luot cua nguoi da thoat han thi mat ngay.
 */
static void advance(GameServer *gs, int mid, int side) {
    Match *m = &gs->matches[mid];
    SideState state[2] = { side_state(gs, m, 0), side_state(gs, m, 1) };

    if (state[0] == SIDE_GONE && state[1] == SIDE_GONE) {
        MatchRecord r = match_result(gs, m, OUTCOME_CANCELLED, -1);
        char note[160];
        snprintf(note, sizeof(note),
                 "210 BATTLE_END | Tran #%lu bi huy: ca hai doi deu khong con phi cong nao truc tuyen.\n", m->id);
        match_finish(gs, mid, &r, note);
        return;
    }
    if (state[0] == SIDE_GONE || state[1] == SIDE_GONE) {
        int left = state[0] == SIDE_GONE;       /* Ben con lai */
        if (state[left] == SIDE_WAITING) {
            /* Khong con ai de tinh gio luot: dong ho dem han giu cho, va nguoi xem duoc bao dung mot lan */
            long long until = seats_until(gs, m, left);
            if (until && until != m->turn_deadline) {
                m->turn_deadline = until;
                battle_feed_state(gs, m, NULL);
            }
            return;
        }
        finish_by_default(gs, mid, OUTCOME_FORFEIT, left, "bo cuoc (khong con phi cong nao truc tuyen)");
        return;
    }
    /* Moi ben con it nhat mot nguoi choi duoc hoac dang duoc giu cho, nen vong nay som gap ho */
    for (int skipped = 0; skipped < 2 * m->size; ++skipped, side = 1 - side) {
        begin_turn(gs, m, side);
        if (can_act(gs, m->turn_user) || may_return(gs, m->turn_user)) return;
        report_skipped_turn(gs, m, EVENT_SKIP);
        find_fighter(m, m->turn_user)->defended = 0;
    }
}

/* Ket thuc luot hien tai. `defended`: hanh dong vua roi co phai DEFEND khong. */
static void end_turn(GameServer *gs, int mid, int defended) {
    Match *m = &gs->matches[mid];
    Fighter *f = find_fighter(m, m->turn_user);
    f->defended = defended;
    advance(gs, mid, 1 - m->turn_side);
}

/* Ap dung thoi gian va tinh trang ket noi hien tai len mot tran */
static void match_tick(GameServer *gs, int mid) {
    Match *m = &gs->matches[mid];
    if (!m->active) return;
    if (side_state(gs, m, 0) == SIDE_GONE || side_state(gs, m, 1) == SIDE_GONE) {
        advance(gs, mid, m->turn_side);
        return;
    }
    int late = now_ms() >= m->turn_deadline;
    if (late || (!can_act(gs, m->turn_user) && !may_return(gs, m->turn_user))) {
        report_skipped_turn(gs, m, late ? EVENT_TIMEOUT : EVENT_SKIP);
        end_turn(gs, mid, 0);
    }
}

void battle_tick(GameServer *gs) {
    for (int i = 0; i < MAX_MATCHES; ++i) match_tick(gs, i);
}

long long battle_next_deadline(const GameServer *gs) {
    long long next = -1;
    for (int i = 0; i < MAX_MATCHES; ++i) {
        const Match *m = &gs->matches[i];
        if (m->active && (next < 0 || m->turn_deadline < next)) next = m->turn_deadline;
    }
    return next;
}

/* So luot di kem lenh (tuy chon) chan bam trung va lenh den tre: chi nhan khi dung la luot hien tai */
static int check_turn(ClientSession *cli, const Match *m, const char *turn) {
    long number = 0;
    if (turn[0] && !parse_number(turn, 1, INT_MAX, &number)) {
        send_to_client(cli, "400 So luot khong hop le!\n");
        return 0;
    }
    if (m->turn_user != cli->user_idx) {
        send_to_client(cli, "409 Chua toi luot cua ban.\n");
        return 0;
    }
    if (turn[0] && (unsigned)number != m->turn_number) {
        char resp[96];
        snprintf(resp, sizeof(resp), "409 Luot da thay doi: dang la luot %u.\n", m->turn_number);
        send_to_client(cli, resp);
        return 0;
    }
    return 1;
}

/* Vi tri tran dau ma nguoi goi dang giu luot, hoac -1 (da gui phan hoi loi) */
static int require_turn(GameServer *gs, ClientSession *cli, const char *turn) {
    User *u = require_logged_in(gs, cli);
    if (!u) return -1;
    if (!team_in_match(gs, u->team_id)) {
        send_to_client(cli, "409 Doi ban hien khong trong tran dau nao!\n");
        return -1;
    }
    int mid = gs->teams[u->team_id].match_id;
    return check_turn(cli, &gs->matches[mid], turn) ? mid : -1;
}

void cmd_battle_pass(GameServer *gs, ClientSession *cli, const char *turn) {
    int mid = require_turn(gs, cli, turn);
    if (mid < 0) return;
    send_to_client(cli, "200 Da bo qua luot.\n");
    report_skipped_turn(gs, &gs->matches[mid], EVENT_PASS);
    end_turn(gs, mid, 0);
}

void cmd_defend(GameServer *gs, ClientSession *cli, const char *turn) {
    int mid = require_turn(gs, cli, turn);
    if (mid < 0) return;
    Match *m = &gs->matches[mid];
    Fighter *f = find_fighter(m, cli->user_idx);
    if (f->defended) {
        send_to_client(cli, "409 Khong the phong thu hai luot lien tiep! Hay tan cong hoac bo qua luot.\n");
        return;
    }
    f->shield = DEFEND_SHIELD;

    char note[160];
    snprintf(note, sizeof(note), "200 DEFEND | Khien %d diem da bat, co hieu luc toi luot ke tiep cua ban.\n",
             DEFEND_SHIELD);
    send_to_client(cli, note);
    BattleEvent event = { .kind = EVENT_DEFEND, .actor = cli->user_idx, .shield = DEFEND_SHIELD };
    battle_log_add(gs, m, event);
    snprintf(note, sizeof(note), "210 BATTLE_DEFEND %u %s %d\n",
             m->turn_number, gs->users[cli->user_idx].username, DEFEND_SHIELD);
    notify_match(gs, m, note);
    end_turn(gs, mid, 1);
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

static void report_connection(GameServer *gs, int user_idx, EventKind kind) {
    const User *u = &gs->users[user_idx];
    if (!team_in_match(gs, u->team_id)) return;
    int mid = gs->teams[u->team_id].match_id;
    Match *m = &gs->matches[mid];
    BattleEvent event = { .kind = kind, .actor = user_idx };
    battle_log_add(gs, m, event);

    char note[256];
    snprintf(note, sizeof(note), "210 BATTLE | Phi cong '%s' (Doi '%s') %s trong tran #%lu.\n",
             u->username, gs->teams[u->team_id].name,
             kind == EVENT_OFFLINE ? "da roi mang" : "da ket noi lai", m->id);
    notify_team_except(gs, m->team_a_id, u->username, NULL, note);
    notify_team_except(gs, m->team_b_id, u->username, NULL, note);
    match_tick(gs, mid);
}

void battle_on_player_offline(GameServer *gs, int user_idx) {
    report_connection(gs, user_idx, EVENT_OFFLINE);
}

void battle_on_player_online(GameServer *gs, int user_idx) {
    report_connection(gs, user_idx, EVENT_ONLINE);
}

void battle_resend_result(GameServer *gs, int user_idx) {
    const User *u = &gs->users[user_idx];
    const PilotStats *pilot = records_find(&gs->records, u->username);
    char row[RECORD_LINE_LEN], note[RECORD_LINE_LEN + 32];
    if (!u->missed_result || !pilot || !record_format(records_last(pilot, 0), row, sizeof(row))) return;
    snprintf(note, sizeof(note), "210 BATTLE_RESULT %s\n", row);
    notify_user(gs, u->username, note);
}

/* === ISSUE #9: THACH DAU & QUAN LY TRAN DAU === */

/* Liet ke phi cong cua doi `tid` con thieu dieu kien vao tran, vi du " linh (can sua tau), nam (chua san sang)" */
static void append_blockers(const GameServer *gs, int tid, char *buf, size_t size, size_t *pos) {
    const Team *t = &gs->teams[tid];
    for (int i = 0; i < t->member_count; ++i) {
        int uid = auth_find_user(gs, t->members[i]);
        const char *problem = gs->users[uid].ship.hp <= 0 ? "can sua tau"
                            : !user_is_online(gs, uid) ? "dang offline" : !t->ready[i] ? "chua san sang" : NULL;
        if (problem) append_fmt(buf, size, pos, "%s %s (%s)", *pos ? "," : "", t->members[i], problem);
    }
}

/* Phan cuoi cau tra loi: " Con cho: ..." hoac chuoi rong neu moi nguoi deu da san sang */
static const char *describe_blockers(const GameServer *gs, int team_a, int team_b, char *buf, size_t size) {
    char names[2 * MAX_TEAM_MEMBERS * (NAME_LEN + 16)] = "";
    size_t pos = 0;
    append_blockers(gs, team_a, names, sizeof(names), &pos);
    append_blockers(gs, team_b, names, sizeof(names), &pos);
    snprintf(buf, size, pos ? " Con cho:%s." : "%s", names);
    return buf;
}

/*
 * Duong di chung cua CHALLENGE_SEND va REMATCH. Sau khi bi ha guc, doi thua co 0 HP nen loi moi dau lai duoc
 * phep gui ngay; HP, truc tuyen va san sang deu duoc kiem tra khi doi kia dong y (cmd_challenge_accept).
 */
static void send_challenge(GameServer *gs, ClientSession *cli, const char *target_team, int rematch) {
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
    if (!rematch && team_alive_count(gs, my_tid) == 0) {
        send_to_client(cli, "409 Doi ban khong con phi thuyen nao con HP! Hay sua chua tau truoc.\n");
        return;
    }
    if (!rematch && team_alive_count(gs, opp_tid) == 0) {
        snprintf(resp, sizeof(resp), "409 Doi '%s' khong con phi thuyen nao con HP!\n", opp->name);
        send_to_client(cli, resp);
        return;
    }
    if (mine->member_count != opp->member_count) {
        send_to_client(cli, "409 Hai doi phai co so phi cong bang nhau (1v1, 2v2 hoac 3v3).\n");
        return;
    }

    if (battle_is_challenged(mine, opp_tid)) {
        snprintf(resp, sizeof(resp),
                 "409 Doi '%s' da thach dau doi ban! Dung lenh: CHALLENGE_ACCEPT %s\n",
                 opp->name, opp->name);
        send_to_client(cli, resp);
        return;
    }
    if (opp->challenge_until[my_tid]) {
        if (opp->challenge_refused[my_tid]) {
            snprintf(resp, sizeof(resp), "409 Doi '%s' vua tu choi doi ban. Thu lai sau %lld giay.\n", opp->name,
                     (opp->challenge_until[my_tid] - now_ms() + 999) / 1000);
        } else {
            snprintf(resp, sizeof(resp),
                     "409 Ban da gui loi moi thach dau toi doi '%s' truoc do!\n", opp->name);
        }
        send_to_client(cli, resp);
        return;
    }
    if (!may_contact(gs, cli)) return;

    opp->challenge_until[my_tid] = now_ms() + LOBBY_TTL_MS;
    opp->challenge_refused[my_tid] = 0;

    char note[320];
    snprintf(note, sizeof(note),
             "210 CHALLENGE | Doi '%s' (Doi truong: %s) %s doi '%s'! "
             "Doi truong dung lenh: CHALLENGE_ACCEPT %s hoac CHALLENGE_DECLINE %s\n",
             mine->name, mine->leader, rematch ? "thach dau lai" : "thach dau", opp->name, mine->name, mine->name);
    notify_team(gs, opp_tid, note);

    char reply[640], waiting[400];
    snprintf(reply, sizeof(reply), "200 Da gui loi moi thach dau toi doi '%s'. Cho Doi truong '%s' tra loi.%s\n",
             opp->name, opp->leader, describe_blockers(gs, my_tid, opp_tid, waiting, sizeof(waiting)));
    send_to_client(cli, reply);
}

void cmd_challenge_send(GameServer *gs, ClientSession *cli, const char *target_team) {
    send_challenge(gs, cli, target_team, 0);
}

/*
 * Dau lai voi doi thu cua tran vua roi. Day chi la cach viet tat cua CHALLENGE_SEND / CHALLENGE_ACCEPT:
 * doi kia van phai dong y va moi dieu kien (so nguoi bang nhau, san sang, con HP) van duoc kiem tra lai.
 */
void cmd_rematch(GameServer *gs, ClientSession *cli) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;
    int my_tid = require_idle_leader(gs, cli, u, "xin dau lai");
    if (my_tid < 0) return;
    Team *mine = &gs->teams[my_tid];
    if (!mine->last_opponent) {
        send_to_client(cli, "404 Doi ban chua dau tran nao de dau lai!\n");
        return;
    }
    for (int i = 0; i < MAX_TEAMS; ++i) {
        const Team *opp = &gs->teams[i];
        if (!opp->active || opp->serial != mine->last_opponent) continue;
        if (battle_is_challenged(mine, i)) cmd_challenge_accept(gs, cli, opp->name);
        else send_challenge(gs, cli, opp->name, 1);
        return;
    }
    send_to_client(cli, "404 Doi thu cua tran truoc da giai tan!\n");
}

/* Doi di truoc: 0 = doi gui thach dau, 1 = doi chap nhan */
static int pick_first_side(const GameServer *gs, const Team *from, const Team *mine) {
    if (gs->first_turn != FIRST_RANDOM) return gs->first_turn == FIRST_DEFENDER;
    if (from->last_opponent == mine->serial && mine->last_opponent == from->serial) return from->rematch_second;
    return random_bit();
}

/* Vi tri cua doi `name` dang cho doi `mine` tra loi thach dau, hoac -1 (da tra loi 404) */
static int find_challenger(GameServer *gs, ClientSession *cli, const Team *mine, const char *name) {
    int from = team_find_by_name(gs, name);
    if (from >= 0 && battle_is_challenged(mine, from)) return from;
    char resp[160];
    snprintf(resp, sizeof(resp), "404 Khong co loi moi thach dau nao tu doi '%s'!\n", name);
    send_to_client(cli, resp);
    return -1;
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
    int from_tid = find_challenger(gs, cli, mine, from_team);
    if (from_tid < 0) return;
    Team *from = &gs->teams[from_tid];
    /* Rosters may have changed since the challenge was sent. */
    if (mine->member_count != from->member_count) {
        send_to_client(cli, "409 Hai doi phai co so phi cong bang nhau (1v1, 2v2 hoac 3v3).\n");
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
    char refusal[640], waiting[400];
    if (team_alive_count(gs, my_tid) != mine->member_count ||
        team_alive_count(gs, from_tid) != from->member_count ||
        team_online_count(gs, my_tid) != mine->member_count ||
        team_online_count(gs, from_tid) != from->member_count) {
        snprintf(refusal, sizeof(refusal), "409 Moi phi cong cua hai doi phai truc tuyen va con HP.%s\n",
                 describe_blockers(gs, from_tid, my_tid, waiting, sizeof(waiting)));
        send_to_client(cli, refusal);
        return;
    }

    if (!team_all_ready(mine) || !team_all_ready(from)) {
        snprintf(refusal, sizeof(refusal), "409 Moi phi cong cua hai doi phai san sang.%s\n",
                 describe_blockers(gs, from_tid, my_tid, waiting, sizeof(waiting)));
        send_to_client(cli, refusal);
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
    m->id = ++gs->last_match_id;
    m->team_a_id = from_tid;
    m->team_b_id = my_tid;
    m->size = mine->member_count;
    for (int i = 0; i < m->size; ++i) {     /* Doi hinh bi khoa cho toi het tran */
        m->fighters[i].uid = auth_find_user(gs, from->members[i]);
        m->fighters[m->size + i].uid = auth_find_user(gs, mine->members[i]);
    }
    m->first_side = pick_first_side(gs, from, mine);
    m->started_at = now_ms();
    gs->match_count++;

    memset(from->ready, 0, sizeof(from->ready));
    memset(mine->ready, 0, sizeof(mine->ready));
    from->match_id = mid;
    mine->match_id = mid;
    mine->challenge_until[from_tid] = 0;    /* Loi nay da duoc nhan; cac loi khac cua hai doi thi khong con gia tri */
    battle_cancel_challenges(gs, from_tid, "da vao tran");
    battle_cancel_challenges(gs, my_tid, "da vao tran");

    printf("[BATTLE] Tran #%lu bat dau: %s vs %s\n", m->id, from->name, mine->name);
    fflush(stdout);

    snprintf(resp, sizeof(resp),
             "200 Da chap nhan thach dau! Tran #%lu: '%s' vs '%s' bat dau.\n",
             m->id, from->name, mine->name);
    send_to_client(cli, resp);

    char note[320];
    snprintf(note, sizeof(note),
             "210 BATTLE_START | Tran #%lu: Doi '%s' vs Doi '%s' bat dau! "
             "Dung BATTLE_STATUS de xem tran dau, ATTACK <username> <CANNON30|LASER|MISSILE> de tan cong.\n",
             m->id, from->name, mine->name);
    notify_team(gs, from_tid, note);
    notify_team_except(gs, my_tid, u->username, NULL, note);
    advance(gs, mid, m->first_side);
    battle_feed_state(gs, m, NULL);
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

    int from_tid = find_challenger(gs, cli, mine, from_team);
    if (from_tid < 0) return;
    mine->challenge_refused[from_tid] = 1;

    char note[256], resp[256];
    snprintf(note, sizeof(note), "210 CHALLENGE | Doi '%s' da tu choi loi moi thach dau cua doi '%s'.\n",
             mine->name, from_team);
    notify_team(gs, from_tid, note);
    notify_team_except(gs, u->team_id, u->username, NULL, note);
    snprintf(resp, sizeof(resp), "200 Da tu choi loi moi thach dau cua doi '%s'.\n", from_team);
    send_to_client(cli, resp);
}

static void append_team_ships(GameServer *gs, Match *m, int tid, char *buf, size_t size, size_t *pos) {
    const Team *t = &gs->teams[tid];
    append_fmt(buf, size, pos, " | Doi '%s' (con %d/%d tau): ",
               t->name, team_alive_count(gs, tid), t->member_count);
    for (int i = 0; i < t->member_count; ++i) {
        int uid = auth_find_user(gs, t->members[i]);
        if (uid < 0) continue;
        const Ship *s = &gs->users[uid].ship;
        const Fighter *f = find_fighter(m, uid);
        append_fmt(buf, size, pos, "%s%s[HP %d/%d, Armor %d", i > 0 ? ", " : "", t->members[i],
                   s->hp, SHIP_MAX_HP, s->armor);
        if (f && f->shield > 0) append_fmt(buf, size, pos, ", Khien %d", f->shield);
        append_fmt(buf, size, pos, "%s%s]", s->hp <= 0 ? ", DA BI HA" : "",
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

/* Cac truong cua BATTLE_STATUS UI; ban sao y het duoc gui cho nguoi xem trong "FEED <id> STATE" */
static void append_ui_state(GameServer *gs, const Match *m, char *buf, size_t size, size_t *pos) {
    append_ui_team(gs, m->team_a_id, buf, size, pos);
    append_ui_team(gs, m->team_b_id, buf, size, pos);
    long long remaining = m->turn_deadline - now_ms();
    append_fmt(buf, size, pos, " TURN %u %s %lld", m->turn_number, gs->users[m->turn_user].username,
               remaining > 0 ? remaining : 0);
    int shields = 0;
    for (int i = 0; i < 2 * m->size; ++i) shields += m->fighters[i].shield > 0;
    append_fmt(buf, size, pos, " MATCH %lu %d SHIELDS %d", m->id, gs->turn_ms, shields);
    for (int i = 0; i < 2 * m->size; ++i) {
        const Fighter *f = &m->fighters[i];
        if (f->shield > 0) append_fmt(buf, size, pos, " %s %d", gs->users[f->uid].username, f->shield);
    }
}

/* Toan canh tran `m` cho mot nguoi xem, hoac cho moi nguoi xem neu `cli` la NULL */
static void battle_feed_state(GameServer *gs, const Match *m, ClientSession *cli) {
    char state[BUFF_SIZE];
    size_t pos = 0;
    state[0] = '\0';
    append_ui_state(gs, m, state, sizeof(state) - 64, &pos);
    if (!cli) {
        battle_feed(gs, m, "STATE%s", state);
        return;
    }
    char line[BUFF_SIZE];
    snprintf(line, sizeof(line), "210 FEED %lu STATE%s\n", m->id, state);
    send_to_client(cli, line);
}

/*
 * WATCH 1: nhan dien bien cua MOI tran dau. Ngay sau phan hoi la toan canh cac tran dang dien ra, nen
 * ben nhan co trang thai dung ma khong so bo sot su kien nao xay ra giua hai lenh.
 */
void cmd_watch(GameServer *gs, ClientSession *cli, const char *value) {
    if (cli->user_idx < 0 && !cli->local) {
        send_to_client(cli, "401 Vui long dang nhap truoc!\n");
        return;
    }
    if (strcmp(value, "0") && strcmp(value, "1")) {
        send_to_client(cli, "400 Cu phap: WATCH <0|1>\n");
        return;
    }
    cli->watching = value[0] == '1';
    char resp[48];
    snprintf(resp, sizeof(resp), "200 WATCH %s %d\n", value, gs->match_count);
    send_to_client(cli, resp);
    for (int i = 0; cli->watching && i < MAX_MATCHES; ++i)
        if (gs->matches[i].active) battle_feed_state(gs, &gs->matches[i], cli);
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

    Match *m = &gs->matches[gs->teams[u->team_id].match_id];

    char resp[BUFF_SIZE];
    size_t pos = 0;
    resp[0] = '\0';
    if (for_ui) {
        append_fmt(resp, sizeof(resp) - 1, &pos, "200 BATTLE_STATUS");
        append_ui_state(gs, m, resp, sizeof(resp) - 1, &pos);
        append_fmt(resp, sizeof(resp) - 1, &pos, " DEFEND %d", !find_fighter(m, cli->user_idx)->defended);
        resp[pos++] = '\n';
        resp[pos] = '\0';
        send_to_client(cli, resp);
        return;
    }
    append_fmt(resp, sizeof(resp) - 1, &pos, "200 BATTLE_STATUS | Tran #%lu", m->id);
    append_team_ships(gs, m, m->team_a_id, resp, sizeof(resp) - 1, &pos);
    append_team_ships(gs, m, m->team_b_id, resp, sizeof(resp) - 1, &pos);
    append_fmt(resp, sizeof(resp) - 1, &pos, " | TURN %u %s",
               m->turn_number, gs->users[m->turn_user].username);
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
            return DAM_LASER + (s->laser_cnt - 1) * DAM_LASER_EXTRA;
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

static int weapon_remaining(const Ship *s, WeaponType w) {
    switch (w) {
        case WEAPON_CANNON30: return s->ammo30;
        case WEAPON_LASER:    return s->laser_charges;
        case WEAPON_MISSILE:  return s->missiles;
        default:              return 0;
    }
}

/*
 * Ap dung hit->damage len phi thuyen: khien cua lenh DEFEND do truoc, roi toi giap (1 Armor = 1 Dam),
 * phan du tru vao HP (khong am). Phan chia sat thuong va tinh trang con lai duoc ghi vao `hit`.
 */
static void apply_damage(Ship *s, int *shield, BattleEvent *hit) {
    int rest = hit->damage;
    hit->shield = rest < *shield ? rest : *shield;
    *shield -= hit->shield;
    rest -= hit->shield;

    int armor = s->armor > 0 ? s->armor : 0;
    hit->armor_lost = rest < armor ? rest : armor;
    s->armor = armor - hit->armor_lost;
    if (s->armor == 0) s->armor_layers = 0;
    rest -= hit->armor_lost;

    int hp = s->hp > 0 ? s->hp : 0;
    hit->hp_lost = rest < hp ? rest : hp;
    s->hp = hp - hit->hp_lost;

    hit->hp = s->hp;
    hit->armor = s->armor;
}

void cmd_attack(GameServer *gs, ClientSession *cli, const char *target_user, const char *weapon, const char *turn) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (!target_user || !target_user[0] || !weapon || !weapon[0]) {
        send_to_client(cli, "400 Cu phap: ATTACK <target_username> <CANNON30|LASER|MISSILE> [so luot]\n");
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
    Match *match = &gs->matches[mid];
    if (!check_turn(cli, match, turn)) return;
    int opp_tid = match_opponent(gs, my_tid);
    if (!team_valid(gs, opp_tid) || !team_has_member(&gs->teams[opp_tid], target_user)) {
        snprintf(resp, sizeof(resp),
                 "404 Phi cong '%s' khong thuoc doi doi phuong trong tran #%lu!\n", target_user, match->id);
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

    /* Tinh toan tren ban sao, chi ghi nhan khi luu file thanh cong */
    Ship my_ship = u->ship;
    Ship tgt_ship = target->ship;
    char err[160];
    int dam = weapon_consume(&my_ship, w, err, sizeof(err));
    if (dam <= 0) {
        send_to_client(cli, err);
        return;
    }
    Fighter *victim = find_fighter(match, target_idx);
    int shield_left = victim->shield;
    BattleEvent hit = { .kind = EVENT_HIT, .actor = cli->user_idx, .target = target_idx, .weapon = w, .damage = dam };
    apply_damage(&tgt_ship, &shield_left, &hit);

    Ship my_prev = u->ship;
    Ship tgt_prev = target->ship;
    u->ship = my_ship;
    target->ship = tgt_ship;

    int destroyed = (tgt_ship.hp <= 0);
    int won = team_alive_count(gs, opp_tid) == 0;
    long long *dealt = &find_fighter(match, cli->user_idx)->damage;
    *dealt += hit.armor_lost + hit.hp_lost;     /* Khong tinh khien: no khong mat tien de hoi phuc */

    /* Phat ban ha con tau cuoi cung: tien thuong va ket qua tran duoc luu trong cung mot lan ghi file voi no */
    MatchRecord result;
    int reward = 0, before[MAX_TEAM_MEMBERS];
    if (won) {
        result = match_result(gs, match, OUTCOME_VICTORY, match->turn_side);
        reward = pay_reward(gs, match, match->turn_side, before);
    }
    if (!save_with_result(gs, won ? &result : NULL)) {
        const Fighter *side = &match->fighters[match->turn_side * match->size];
        for (int i = 0; won && i < match->size; ++i) gs->users[side[i].uid].coins = before[i];
        *dealt -= hit.armor_lost + hit.hp_lost;
        u->ship = my_prev;
        target->ship = tgt_prev;
        send_to_client(cli, "500 Khong the luu ket qua tran dau. Vui long thu lai.\n");
        return;
    }
    victim->shield = shield_left;
    battle_log_add(gs, match, hit);
    char blocked[40] = "";
    if (hit.shield > 0) snprintf(blocked, sizeof(blocked), " | Khien chan %d", hit.shield);

    /* Phan hoi cho nguoi ban */
    size_t pos = 0;
    resp[0] = '\0';
    append_fmt(resp, sizeof(resp) - 1, &pos,
               "200 ATTACK | Ban ban '%s' bang %s (Dam %d): giap hap thu %d, HP -%d -> "
               "HP %d/%d, Armor %d%s | %s con lai: %d",
               target->username, weapon_name(w), dam, hit.armor_lost, hit.hp_lost,
               hit.hp, SHIP_MAX_HP, hit.armor, blocked,
               weapon_name(w), weapon_remaining(&my_ship, w));
    if (destroyed) {
        append_fmt(resp, sizeof(resp) - 1, &pos, " | Phi thuyen '%s' DA BI HA!", target->username);
    }
    if (won) {
        append_fmt(resp, sizeof(resp) - 1, &pos,
                   " | TRAN DAU KET THUC: Doi ban CHIEN THANG! Thuong +%d coin (So du: %d)", reward, u->coins);
    }
    resp[pos++] = '\n';
    resp[pos] = '\0';
    send_to_client(cli, resp);

    /* Thong bao 210 cho tat ca thanh vien 2 doi (tru nguoi ban da nhan phan hoi 200) */
    char note[512];
    snprintf(note, sizeof(note),
             "210 BATTLE_HIT | Tran #%lu: '%s' (Doi '%s') ban '%s' (Doi '%s') bang %s: Dam %d, "
             "giap hap thu %d, HP -%d -> HP %d/%d, Armor %d%s%s\n",
             match->id, u->username, gs->teams[my_tid].name,
             target->username, gs->teams[opp_tid].name, weapon_name(w), dam,
             hit.armor_lost, hit.hp_lost, hit.hp, SHIP_MAX_HP, hit.armor, blocked,
             destroyed ? " | DA BI HA!" : "");
    notify_team_except(gs, my_tid, u->username, NULL, note);
    notify_team(gs, opp_tid, note);

    printf("[BATTLE] Tran #%lu: %s -> %s (%s) Dam %d, Khien -%d, Armor -%d, HP -%d => HP %d\n", match->id,
           u->username, target->username, weapon_name(w), dam, hit.shield, hit.armor_lost, hit.hp_lost, hit.hp);
    fflush(stdout);

    if (won) {
        char announce[320];
        snprintf(announce, sizeof(announce),
                 "210 BATTLE_END | Tran #%lu ket thuc: Doi '%s' CHIEN THANG! Toan bo phi thuyen doi '%s' da bi ha. "
                 "Moi thanh vien doi thang +%d coin theo sat thuong da gay ra.\n",
                 match->id, gs->teams[my_tid].name, gs->teams[opp_tid].name, reward);
        match_finish(gs, mid, &result, announce);
    } else {
        end_turn(gs, mid, 0);
    }
}

/*
 * FIRE <ma>: ban nhanh bang ma tin hieu gom chu cai (vu khi C/L/M) va chu so (vi tri tau doi phuong theo
 * thu tu trong BATTLE_STATUS), viet lien nhau theo thu tu bat ky. Vi du "M2" hoac "2m": ten lua vao tau thu 2.
 */
void cmd_fire(GameServer *gs, ClientSession *cli, const char *code, const char *turn) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;
    char digits[64], letters[64];
    const char *weapon = NULL;
    if (strlen(code) < sizeof(digits) && split_signal(code, digits, letters) &&
        strlen(digits) == 1 && strlen(letters) == 1) {
        switch (letters[0]) {
            case 'C': case 'c': weapon = "CANNON30"; break;
            case 'L': case 'l': weapon = "LASER"; break;
            case 'M': case 'm': weapon = "MISSILE"; break;
            default: break;
        }
    }
    if (!weapon) {
        send_to_client(cli, "400 Cu phap: FIRE <ma> [so luot], ma gom vu khi C|L|M va so thu tu tau, vi du FIRE M2\n");
        return;
    }
    if (!team_in_match(gs, u->team_id)) {
        send_to_client(cli, "409 Doi ban hien khong trong tran dau nao!\n");
        return;
    }
    const Match *m = &gs->matches[gs->teams[u->team_id].match_id];
    int position = digits[0] - '1';
    if (position < 0 || position >= m->size) {
        send_to_client(cli, "404 Khong co tau doi phuong o vi tri nay!\n");
        return;
    }
    int enemy_side = m->team_a_id == u->team_id;
    cmd_attack(gs, cli, gs->users[m->fighters[enemy_side * m->size + position].uid].username, weapon, turn);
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
    Match *m = &gs->matches[mid];
    int winner = m->team_a_id == my_tid;

    char resp[256];
    snprintf(resp, sizeof(resp), "200 Doi ban da dau hang. Tran #%lu ket thuc.\n", m->id);
    send_to_client(cli, resp);

    finish_by_default(gs, mid, OUTCOME_SURRENDER, winner, "dau hang");
}
