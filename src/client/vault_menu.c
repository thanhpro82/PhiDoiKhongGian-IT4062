#include "services.h"
#include "console.h"
#include "link.h"
#include "parse.h"
#include "vault.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { CONNECT_LIMIT_MS = 5000, SILENCE_LIMIT_MS = 30000, PATH_SIZE = 1024 };

/* === TRUYEN TEP === */

typedef enum { DONE, WAITING, UNREACHABLE, REFUSED, LOST, NOT_VAULT, UNSAVED, FILE_ERROR } Outcome;

static const char *const PROBLEMS[] = {
    [WAITING]     = "VAULT khong tra loi, da ngung cho.",
    [UNREACHABLE] = "Khong ket noi duoc toi dich vu VAULT.",
    [REFUSED]     = "VAULT tu choi: tep lon hon 16 MB, khoa sai hoac dich vu dang qua tai.",
    [LOST]        = "Mat ket noi voi VAULT truoc khi nhan du ket qua.",
    [NOT_VAULT]   = "Dau ben kia khong noi dung giao thuc cua VAULT.",
    [UNSAVED]     = "Khong ghi duoc tep ket qua (het dia hoac tep dich dang duoc mo).",
};

/* Ghi cac khung ket qua da nhan du. WAITING: chua gap khung ket thuc. */
static Outcome save_result(VaultInput *in, FILE *output, long long uploaded, long long *saved) {
    VaultFrame frame;
    while (vault_peek(in, &frame)) {
        if (frame.opcode == VAULT_ERROR) return REFUSED;
        /* Ket qua dai dung bang tep da gui, nen mot server hong khong the lam day dia cua client */
        if (frame.opcode != VAULT_DATA || *saved + (long long)frame.length > uploaded) return NOT_VAULT;
        if (!frame.payload) break;
        vault_drop(in, &frame);
        if (frame.length == 0) return *saved == uploaded ? DONE : NOT_VAULT;
        if (fwrite(frame.payload, 1, frame.length, output) != frame.length) return FILE_ERROR;
        *saved += (long long)frame.length;
    }
    return WAITING;
}

/*
 * Gui tep va nhan ket qua. Trong khi gui van luon san sang doc: server co the tu choi giua chung, va neu ca hai ben
 * cung chi gui thi ca hai se treo ngay khi cac bo dem day.
 */
static Outcome exchange(socket_t sock, FILE *input, FILE *output, int decrypt, long key) {
    VaultInput in;
    in.start = in.end = 0;
    unsigned char out[VAULT_HEADER + VAULT_CHUNK];
    size_t length = (size_t)snprintf((char *)out + VAULT_HEADER, VAULT_KEY_MAX, "%ld", key);
    size_t pending = VAULT_HEADER + length, sent = 0;
    vault_put_header(out, decrypt ? VAULT_DECRYPT : VAULT_ENCRYPT, length);

    long long uploaded = 0, saved = 0, deadline = now_ms() + SILENCE_LIMIT_MS;
    int sending = 1;
    while (now_ms() < deadline) {
        struct pollfd p;
        p.fd = sock;
        p.events = sending ? POLLIN | POLLOUT : POLLIN;
        p.revents = 0;
        poll(&p, 1, 200);
        console_wait(INVALID_SOCK, 0);      /* Tep lon mat nhieu giay: ket noi game van phai duoc phuc vu */

        if (p.revents & ~POLLOUT) {
            int got = vault_fill(&in, sock);
            if (got == 0 || (got < 0 && !is_wouldblock() && !is_interrupted())) return LOST;
            if (got > 0) {
                deadline = now_ms() + SILENCE_LIMIT_MS;
                Outcome outcome = save_result(&in, output, uploaded, &saved);
                if (outcome == DONE && sending) return NOT_VAULT;
                if (outcome != WAITING) return outcome;
            }
        }
        if (p.revents & POLLOUT) {
            int count = (int)send(sock, (const char *)out + sent, pending - sent, 0);
            if (count <= 0) continue;       /* Neu ket noi da hong, lan recv() ke tiep noi ro vi sao */
            deadline = now_ms() + SILENCE_LIMIT_MS;
            sent += (size_t)count;
            if (sent < pending) continue;
            if (pending == VAULT_HEADER) {
                sending = 0;                /* Khung ket thuc da di */
                continue;
            }
            length = fread(out + VAULT_HEADER, 1, VAULT_CHUNK, input);
            if (ferror(input)) return FILE_ERROR;
            vault_put_header(out, VAULT_DATA, length);
            uploaded += (long long)length;
            pending = VAULT_HEADER + length;
            sent = 0;
        }
    }
    return WAITING;
}

int vault_transform(const char *host, int port, int decrypt, long key, const char *input, const char *output) {
    FILE *in = fopen(input, "rb");
    if (!in) {
        print_error("Khong mo duoc tep '%s': %s.", input, strerror(errno));
        return 0;
    }
    /* Ghi ra ten tam ngay canh tep dich: ban cu chi bi thay khi ket qua da day du. Ten rieng cho tung tien trinh de hai
     * client cung ghi mot tep dich khong tron du lieu vao nhau. */
    char partial[PATH_SIZE + 32];
    int fits = snprintf(partial, sizeof(partial), "%s.%d.part", output, (int)getpid()) < (int)sizeof(partial);
    FILE *out = fits ? fopen(partial, "wb") : NULL;
    if (!out) {
        print_error("Khong tao duoc tep '%s': %s.", partial, strerror(fits ? errno : ENAMETOOLONG));
        fclose(in);
        return 0;
    }

    Outcome outcome = UNREACHABLE;
    struct in_addr ip;
    Link link;
    if (resolve_host(host, &ip) && link_open(&link, ip, port, CONNECT_LIMIT_MS)) {
        outcome = exchange(link.sock, in, out, decrypt, key);
        link_close(&link);
    }
    int reason = errno;
    fclose(in);         /* Truoc khi doi ten: tep dich co the chinh la tep nay */
    if (fclose(out) != 0 && outcome == DONE) outcome = UNSAVED;
    if (outcome == DONE && !replace_file(partial, output)) outcome = UNSAVED;
    if (outcome == DONE) return 1;

    remove(partial);
    if (outcome == FILE_ERROR) print_error("Loi doc hoac ghi tep: %s.", strerror(reason));
    else print_error("%s", PROBLEMS[outcome]);
    return 0;
}

/* === MENU === */

/* a.txt -> a.txt.enc -> a.txt.dec */
static void suggest_name(const char *input, int decrypt, char *name, size_t size) {
    size_t length = strlen(input);
    if (decrypt && length > 4 && strcmp(input + length - 4, ".enc") == 0) length -= 4;
    snprintf(name, size, "%.*s%s", (int)length, input, decrypt ? ".dec" : ".enc");
}

/* Hoi khoa va ten tep roi thuc hien. Tra ve 0 khi het dau vao. */
static int handle_file(const ServiceContext *ctx, int decrypt) {
    char text[VAULT_KEY_MAX], input[PATH_SIZE], output[PATH_SIZE], suggestion[PATH_SIZE + 8], prompt[PATH_SIZE + 64];
    long key;
    int got = console_token("Khoa (so nguyen): ", text, sizeof(text));
    if (got <= 0) return got == 0;
    if (!parse_number(text, LONG_MIN, LONG_MAX, &key)) {
        print_error("Khoa phai la mot so nguyen, vi du 3 hoac -7.");
        return 1;
    }
    if (!console_read(decrypt ? "Tep can giai ma: " : "Tep can ma hoa: ", input, sizeof(input))) return 0;
    if (!input[0]) {
        print_error("Khong duoc de trong.");
        return 1;
    }
    suggest_name(input, decrypt, suggestion, sizeof(suggestion));
    snprintf(prompt, sizeof(prompt), "Ghi ket qua vao [%s]: ", suggestion);
    if (!console_read(prompt, output, sizeof(output))) return 0;

    const char *target = output[0] ? output : suggestion;
    if (!console_may_overwrite(target)) return 1;
    if (vault_transform(ctx->host, ctx->port, decrypt, key, input, target))
        printf("%s-> Da %s '%s', ket qua nam trong '%s'.%s\n", C_GREEN, decrypt ? "giai ma" : "ma hoa", input, target,
               C_RESET);
    return 1;
}

void vault_menu(const ServiceContext *ctx) {
    char choice[16];
    while (1) {
        printf("\n%s=== VAULT: MA HOA / GIAI MA TEP (Caesar) ===%s\n", C_BOLD, C_RESET);
        printf(" 1. Ma hoa tep    2. Giai ma tep    0. Quay lai\n");
        int got = console_token("Chon chuc nang [0-2]: ", choice, sizeof(choice));
        if (got == 0) continue;
        if (got < 0 || strcmp(choice, "0") == 0) return;
        int encrypt = strcmp(choice, "1") == 0, decrypt = strcmp(choice, "2") == 0;
        if (!encrypt && !decrypt) print_error("Vui long nhap 0, 1 hoac 2.");
        else if (!handle_file(ctx, decrypt)) return;
    }
}
