/* Challenge and battle handlers. All state changes run on the poll thread. */
#include "battle.h"
#include "auth.h"
#include "team.h"

#include <stdio.h>
#include <string.h>

static Team *my_team(GameServer *gs, ClientSession *cli, int leader_only) {
    if (cli->user_idx < 0) {
        send_to_client(cli, "401 Vui long dang nhap truoc!\n");
        return NULL;
    }
    User *u = &gs->users[cli->user_idx];
    if (u->team_id < 0 || !gs->teams[u->team_id].active) {
        send_to_client(cli, "404 Join a squad first.\n");
        return NULL;
    }
    Team *team = &gs->teams[u->team_id];
    if (leader_only && !team_is_leader(team, u->username)) {
        send_to_client(cli, "403 Only the squad leader can manage challenges.\n");
        return NULL;
    }
    return team;
}

static User *member(GameServer *gs, Team *team, int i) {
    return &gs->users[auth_find_user(gs, team->members[i])];
}

static int alive(GameServer *gs, Team *team) {
    for (int i = 0; i < team->member_count; i++)
        if (member(gs, team, i)->ship.hp > 0) return 1;
    return 0;
}

static Team *challenge_pair(GameServer *gs, ClientSession *cli, Team *mine,
                            const char *name, int incoming) {
    int id = team_find_by_name(gs, name);
    if (!name[0] || strcmp(mine->name, name) == 0) {
        send_to_client(cli, "400 Choose another squad.\n");
    } else if (id < 0) {
        send_to_client(cli, "404 Squad no longer exists.\n");
    } else if (mine->match_id >= 0 || gs->teams[id].match_id >= 0) {
        send_to_client(cli, "409 One squad is already in battle.\n");
    } else if (incoming && strcmp(mine->pending_challenger, name) != 0) {
        send_to_client(cli, "404 No matching challenge.\n");
    } else {
        return &gs->teams[id];
    }
    return NULL;
}

void cmd_challenge_send(GameServer *gs, ClientSession *cli, const char *name) {
    Team *mine = my_team(gs, cli, 1);
    if (!mine) return;
    Team *other = challenge_pair(gs, cli, mine, name, 0);
    if (!other) return;
    if (other->pending_challenger[0]) {
        send_to_client(cli, "409 That squad already has a pending challenge.\n");
        return;
    }
    if (!alive(gs, mine)) {
        send_to_client(cli, "409 Repair a ship in your squad first.\n");
        return;
    }
    strcpy(other->pending_challenger, mine->name);
    char line[160];
    snprintf(line, sizeof(line), "210 CHALLENGE %s challenges your squad!\n", mine->name);
    notify_user(gs, other->leader, line);
    send_to_client(cli, "200 Challenge sent.\n");
}

void cmd_challenge_decline(GameServer *gs, ClientSession *cli, const char *name) {
    Team *mine = my_team(gs, cli, 1);
    if (!mine) return;
    Team *other = challenge_pair(gs, cli, mine, name, 1);
    if (!other) return;
    mine->pending_challenger[0] = '\0';
    char line[160];
    snprintf(line, sizeof(line), "210 %s declined your challenge.\n", mine->name);
    notify_user(gs, other->leader, line);
    send_to_client(cli, "200 Challenge declined.\n");
}

static void broadcast(GameServer *gs, Match *m, const char *msg) {
    notify_team(gs, m->team_a_id, msg);
    notify_team(gs, m->team_b_id, msg);
}

void cmd_challenge_accept(GameServer *gs, ClientSession *cli, const char *name) {
    Team *mine = my_team(gs, cli, 1);
    if (!mine) return;
    Team *other = challenge_pair(gs, cli, mine, name, 1);
    if (!other) return;
    if (!alive(gs, mine) || !alive(gs, other)) {
        send_to_client(cli, "409 Each squad needs at least one working ship. Repair first.\n");
        return;
    }
    int id = 0;
    while (id < MAX_MATCHES && gs->matches[id].active) id++;
    if (id == MAX_MATCHES) {
        send_to_client(cli, "409 No free matches.\n");
        return;
    }
    Match *match = &gs->matches[id];
    match->team_a_id = gs->users[cli->user_idx].team_id;
    match->team_b_id = team_find_by_name(gs, name);
    match->active = 1;
    gs->match_count++;
    mine->match_id = other->match_id = id;

    /* Neither team can have other outstanding challenges during a match. */
    for (int i = 0; i < MAX_TEAMS; i++) {
        Team *t = &gs->teams[i];
        if (t == mine || t == other || !strcmp(t->pending_challenger, mine->name)
            || !strcmp(t->pending_challenger, other->name))
            t->pending_challenger[0] = '\0';
    }
    char line[160];
    snprintf(line, sizeof(line), "210 BATTLE_START %s vs %s\n", other->name, mine->name);
    broadcast(gs, match, line);
    send_to_client(cli, "200 Challenge accepted.\n");
}

static Match *current_match(GameServer *gs, ClientSession *cli) {
    Team *team = my_team(gs, cli, 0);
    if (!team) return NULL;
    if (team->match_id < 0) {
        send_to_client(cli, "409 No battle in progress.\n");
        return NULL;
    }
    return &gs->matches[team->match_id];
}

void cmd_battle_status(GameServer *gs, ClientSession *cli) {
    Match *m = current_match(gs, cli);
    if (!m) return;
    char line[BUFF_SIZE] = "200 BATTLE_STATUS";
    size_t pos = strlen(line);
    for (int side = 0; side < 2; side++) {
        Team *t = &gs->teams[side ? m->team_b_id : m->team_a_id];
        pos += snprintf(line + pos, sizeof(line) - pos, " %s %d", t->name, t->member_count);
        for (int i = 0; i < t->member_count; i++) {
            User *u = member(gs, t, i);
            pos += snprintf(line + pos, sizeof(line) - pos, " %s %d %d",
                            u->username, u->ship.hp, u->ship.armor);
        }
    }
    strcat(line, "\n");
    send_to_client(cli, line);
}

void cmd_attack(GameServer *gs, ClientSession *cli, const char *name, const char *weapon) {
    Match *m = current_match(gs, cli);
    if (!m) return;
    User *pilot = &gs->users[cli->user_idx];
    int enemy = pilot->team_id == m->team_a_id ? m->team_b_id : m->team_a_id;
    int target = auth_find_user(gs, name);
    if (target < 0 || gs->users[target].team_id != enemy) {
        send_to_client(cli, "404 Select a rival pilot in this match.\n");
        return;
    }
    Ship *src = &pilot->ship, *dst = &gs->users[target].ship;
    if (src->hp <= 0 || dst->hp <= 0) {
        send_to_client(cli, "409 Ship already disabled.\n");
        return;
    }
    Ship before = *dst;
    int *stock, damage;
    if (!strcasecmp(weapon, "CANNON30")) {
        stock = &src->ammo30;
        damage = DAM_CANNON30;
        if (src->cannon30_cnt <= 0) stock = NULL;
    } else if (!strcasecmp(weapon, "LASER")) {
        stock = &src->laser_charges;
        damage = DAM_LASER;
        if (src->laser_cnt <= 0) stock = NULL;
    } else if (!strcasecmp(weapon, "MISSILE")) {
        stock = &src->missiles;
        damage = DAM_MISSILE;
    } else {
        send_to_client(cli, "400 Choose CANNON30, LASER or MISSILE.\n");
        return;
    }
    if (!stock || *stock <= 0) {
        send_to_client(cli, "403 Missing equipment or ammunition.\n");
        return;
    }
    --*stock;
    int blocked = dst->armor < damage ? dst->armor : damage;
    dst->armor -= blocked;
    if (dst->armor == 0) dst->armor_layers = 0;
    dst->hp -= damage - blocked;
    if (dst->hp < 0) dst->hp = 0;
    if (!auth_save_accounts(gs)) {
        ++*stock;
        *dst = before;
        send_to_client(cli, "500 Could not save battle. Please try again.\n");
        return;
    }
    char line[256];
    snprintf(line, sizeof(line), "210 HIT %s %s %s %d %d HP %d Armor %d\n",
             pilot->username, name, weapon, before.hp - dst->hp, blocked, dst->hp, dst->armor);
    broadcast(gs, m, line);
    if (!alive(gs, &gs->teams[enemy])) {
        snprintf(line, sizeof(line), "210 BATTLE_END %s defeated %s\n",
                 gs->teams[pilot->team_id].name, gs->teams[enemy].name);
        broadcast(gs, m, line);
        gs->teams[m->team_a_id].match_id = gs->teams[m->team_b_id].match_id = -1;
        m->active = 0;
        gs->match_count--;
    }
    send_to_client(cli, "200 Attack resolved.\n");
}
