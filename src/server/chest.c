/*
 * MODULE: RUONG KHO BAU & CAU HOI (CHEST / QUIZ)
 * Phu trach: Thanh vien 2
 * Tham khao dac ta lenh trong docs/PROTOCOL.md (Muc 2.3)
 */

#include "chest.h"
#include "auth.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int chest_load_questions(GameServer *gs) {
    /* TODO (TV2):
     * Doc file QUESTIONS_FILE ("data/questions.txt"), moi dong dang:
     *   TIER|QUESTION|ANSWER
     * Luu vao gs->questions[] va cap nhat gs->question_count.
     */
    gs->question_count = 0;
    return 0;
}

void cmd_chest_open(GameServer *gs, ClientSession *cli, const char *tier_str) {
    (void)gs; (void)tier_str;
    /* TODO (TV2):
     * 1. Kiem tra da dang nhap
     * 2. Phan tich tier_str: BRONZE (100c), SILVER (500c), GOLD (2000c)
     * 3. Chon ngau nhien 1 cau hoi cung cap do trong gs->questions[]
     * 4. Luu chi so cau hoi vao cli->active_question_idx
     * 5. Gui ve client theo dung dinh dang:
     *    "200 QUESTION|<TIER>|<REWARD>|<QUESTION_TEXT>\n"
     */
    send_to_client(cli, "501 [TODO - TV2] Chuc nang CHEST_OPEN chua duoc cai dat.\n");
}

void cmd_chest_answer(GameServer *gs, ClientSession *cli, const char *answer) {
    (void)gs; (void)answer;
    /* TODO (TV2):
     * 1. Kiem tra cli->active_question_idx hop le
     * 2. So sanh answer voi gs->questions[idx].answer (khong phan biet hoa thuong)
     * 3. Neu dung: cong coin (100 / 500 / 2000) cho user, goi auth_save_accounts(gs)
     * 4. Dat lai cli->active_question_idx = -1 va gui ket qua ve client
     */
    send_to_client(cli, "501 [TODO - TV2] Chuc nang CHEST_ANSWER chua duoc cai dat.\n");
}
