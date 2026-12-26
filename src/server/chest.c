#include "chest.h"
#include "auth.h"
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct {
    const char *name;
    int reward;
} chest_tiers[] = {
    [CHEST_BRONZE] = {"BRONZE", REWARD_CHEST_BRONZE},
    [CHEST_SILVER] = {"SILVER", REWARD_CHEST_SILVER},
    [CHEST_GOLD] = {"GOLD", REWARD_CHEST_GOLD}
};

static ChestTier parse_tier(const char *name) {
    for (ChestTier tier = CHEST_BRONZE; tier <= CHEST_GOLD; ++tier) {
        if (strcasecmp(name, chest_tiers[tier].name) == 0) return tier;
    }
    return CHEST_NONE;
}

static const char *skip_spaces(const char *text) {
    while (isspace((unsigned char)*text)) ++text;
    return text;
}

static size_t trimmed_length(const char *text) {
    size_t len = strlen(text);
    while (len > 0 && isspace((unsigned char)text[len - 1])) --len;
    return len;
}

int chest_load_questions(GameServer *gs) {
    gs->question_count = 0;
    FILE *file = fopen(QUESTIONS_FILE, "r");
    if (!file) {
        perror(QUESTIONS_FILE);
        return 0;
    }

    char line[512];
    while (gs->question_count < MAX_QUESTIONS && fgets(line, sizeof(line), file)) {
        if (!strchr(line, '\n') && !feof(file)) {
            int ch;
            while ((ch = fgetc(file)) != '\n' && ch != EOF) {}
            continue;
        }

        char *tier_name = line + strspn(line, " \t\r\n");
        if (*tier_name == '#' || !*tier_name) continue;

        char *question_start = strchr(line, '|');
        if (!question_start) continue;
        *question_start++ = '\0';
        char *answer_start = strchr(question_start, '|');
        if (!answer_start) continue;
        *answer_start++ = '\0';
        if (strchr(answer_start, '|')) continue;

        tier_name[trimmed_length(tier_name)] = '\0';
        ChestTier tier = parse_tier(tier_name);
        QuizQuestion *entry = &gs->questions[gs->question_count];
        const char *question = skip_spaces(question_start);
        const char *answer = skip_spaces(answer_start);
        size_t question_len = trimmed_length(question);
        size_t answer_len = trimmed_length(answer);
        if (tier == CHEST_NONE || question_len == 0 || answer_len == 0 ||
            question_len >= sizeof(entry->question) || answer_len >= sizeof(entry->answer)) {
            continue;
        }

        entry->tier = tier;
        memcpy(entry->question, question, question_len);
        entry->question[question_len] = '\0';
        memcpy(entry->answer, answer, answer_len);
        entry->answer[answer_len] = '\0';
        ++gs->question_count;
    }
    fclose(file);
    return gs->question_count;
}

void cmd_chest_open(GameServer *gs, ClientSession *cli, const char *tier_str) {
    if (cli->user_idx < 0) {
        send_to_client(cli, "401 Vui long dang nhap truoc!\n");
        return;
    }

    ChestTier tier = parse_tier(tier_str);
    if (tier == CHEST_NONE) {
        send_to_client(cli, "400 Cu phap: CHEST_OPEN <BRONZE|SILVER|GOLD>\n");
        return;
    }
    /* Khong cho "doi cau hoi": phai tra loi ruong dang mo truoc khi mo ruong moi */
    if (cli->active_question_idx >= 0 && cli->active_question_idx < gs->question_count) {
        send_to_client(cli, "409 Ban dang co 1 ruong chua tra loi! Hay dung CHEST_ANSWER truoc.\n");
        return;
    }

    int candidates[MAX_QUESTIONS];
    int count = 0;
    for (int i = 0; i < gs->question_count; ++i) {
        if (gs->questions[i].tier == tier) candidates[count++] = i;
    }
    if (count == 0) {
        send_to_client(cli, "404 Khong co cau hoi cho loai ruong nay.\n");
        return;
    }

    User *user = &gs->users[cli->user_idx];
    int available[MAX_QUESTIONS], n = 0;
    for (int i = 0; i < count; ++i)
        if (!user->quiz_seen[candidates[i]]) available[n++] = candidates[i];
    if (n == 0) {
        for (int i = 0; i < count; ++i) {
            user->quiz_seen[candidates[i]] = 0;
            if (count == 1 || candidates[i] + 1 != user->quiz_last[tier])
                available[n++] = candidates[i];
        }
    }
    cli->active_question_idx = available[rand() % n];
    user->quiz_seen[cli->active_question_idx] = 1;
    user->quiz_last[tier] = cli->active_question_idx + 1;
    const QuizQuestion *entry = &gs->questions[cli->active_question_idx];
    char response[384];
    snprintf(response, sizeof(response), "200 QUESTION|%s|%d|%s\n",
             chest_tiers[tier].name, chest_tiers[tier].reward, entry->question);
    send_to_client(cli, response);
}

void cmd_chest_answer(GameServer *gs, ClientSession *cli, const char *answer) {
    if (cli->user_idx < 0) {
        send_to_client(cli, "401 Vui long dang nhap truoc!\n");
        return;
    }
    int index = cli->active_question_idx;
    if (index < 0 || index >= gs->question_count) {
        send_to_client(cli, "409 Ban chua mo ruong.\n");
        return;
    }

    const QuizQuestion *entry = &gs->questions[index];
    answer = skip_spaces(answer);
    size_t len = trimmed_length(answer);
    if (len == 0) {
        send_to_client(cli, "400 Cu phap: CHEST_ANSWER <answer>\n");
        return;
    }

    if (len != strlen(entry->answer) || strncasecmp(answer, entry->answer, len) != 0) {
        cli->active_question_idx = -1;
        send_to_client(cli, "200 Tra loi sai. Ban khong nhan duoc coin.\n");
        return;
    }

    User *user = &gs->users[cli->user_idx];
    int reward = chest_tiers[entry->tier].reward;
    if (user->coins > INT_MAX - reward) {
        send_to_client(cli, "409 So du coin da dat gioi han.\n");
        return;
    }
    user->coins += reward;
    if (!auth_save_accounts(gs)) {
        user->coins -= reward;
        send_to_client(cli, "500 Khong the luu phan thuong. Vui long thu lai.\n");
        return;
    }

    cli->active_question_idx = -1;
    char response[128];
    snprintf(response, sizeof(response), "200 Tra loi dung! +%d coin (So du: %d).\n",
             reward, user->coins);
    send_to_client(cli, response);
}
