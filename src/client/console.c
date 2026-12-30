#include "console.h"
#include "threads.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

#ifdef _WIN32
    #include <io.h>
    #define is_terminal(stream) _isatty(_fileno(stream))
#else
    #define is_terminal(stream) isatty(fileno(stream))
#endif

#define LINE_SIZE   2048
#define QUEUE_SIZE  32

int console_color;

/* Luong doc ban phim -> luong chinh */
static char g_lines[QUEUE_SIZE][LINE_SIZE];
static int g_head, g_count, g_eof;
static Mutex g_lock;            /* Bao ve cac bien tren */
static Semaphore g_space;       /* So cho trong trong hang doi */
static socket_t g_wake[2];

static socket_t (*g_serve)(void);
static const char *g_prompt;    /* Loi nhac dang hien, NULL neu khong co */
static int g_broken;            /* Loi nhac da bi mot thong bao cat ngang */

/* === LUONG DOC BAN PHIM === */

/*
 * Doc truc tiep tu he dieu hanh, khong qua stdio: fgets() giu khoa cua stdin trong khi cho, lam exit() tren Windows
 * bi treo.
 */
static int read_input(char *buf, int size) {
#ifdef _WIN32
    DWORD got = 0;
    return ReadFile(GetStdHandle(STD_INPUT_HANDLE), buf, (DWORD)size, &got, NULL) ? (int)got : 0;
#else
    ssize_t got;
    do got = read(STDIN_FILENO, buf, (size_t)size); while (got < 0 && errno == EINTR);
    return got > 0 ? (int)got : 0;
#endif
}

static void deliver(const char *line, int eof) {
    if (line) semaphore_wait(&g_space);
    mutex_lock(&g_lock);
    if (line) {
        snprintf(g_lines[(g_head + g_count) % QUEUE_SIZE], LINE_SIZE, "%s", line);
        g_count++;
    }
    if (eof) g_eof = 1;
    mutex_unlock(&g_lock);
    send(g_wake[1], "x", 1, 0);
}

static void read_keyboard(void *unused) {
    (void)unused;
    char chunk[512], line[LINE_SIZE];
    size_t used = 0;
    int got;
    while ((got = read_input(chunk, sizeof(chunk))) > 0) {
        for (int i = 0; i < got; ++i) {
            if (chunk[i] == '\n') {
                line[used] = '\0';
                deliver(line, 0);
                used = 0;
            } else if (chunk[i] != '\r' && used + 1 < sizeof(line)) line[used++] = chunk[i];
        }
    }
    line[used] = '\0';
    if (used) deliver(line, 0);
    deliver(NULL, 1);
}

static int line_ready(void) {
    mutex_lock(&g_lock);
    int ready = g_count > 0 || g_eof;
    mutex_unlock(&g_lock);
    return ready;
}

/* === CHO === */

static void enable_color(void) {
    if (getenv("NO_COLOR") || !is_terminal(stdout)) return;
#ifdef _WIN32
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (out == INVALID_HANDLE_VALUE || !GetConsoleMode(out, &mode)) return;
    if (!SetConsoleMode(out, mode | 0x0004 /* ENABLE_VIRTUAL_TERMINAL_PROCESSING */)) return;
#endif
    console_color = 1;
}

void console_start(void) {
    enable_color();
    if (!mutex_init(&g_lock) || !semaphore_init(&g_space, QUEUE_SIZE) || !make_wake_pair(g_wake) ||
        !thread_start(read_keyboard, NULL)) {
        fprintf(stderr, "Khong khoi tao duoc ban phim.\n");
        exit(1);
    }
}

void console_background(socket_t (*serve)(void)) {
    g_serve = serve;
}

void console_break(void) {
    if (!g_prompt || g_broken) return;
    g_broken = 1;
    printf("\n");
}

/* Hien lai loi nhac sau khi thong bao da in xong */
static void restore_prompt(void) {
    if (!g_broken) return;
    g_broken = 0;
    /* Terminal chua giao phan dang go do cho chuong trinh nen khong the in lai no, nhung no van con nguyen */
    if (is_terminal(stdin)) printf("(Phan ban dang go do van con: go tiep, hoac xoa bang Backspace.)\n");
    printf("%s", g_prompt);
    fflush(stdout);
}

int console_wait(socket_t sock, int timeout_ms) {
    long long deadline = now_ms() + timeout_ms;
    while (1) {
        socket_t background = g_serve ? g_serve() : INVALID_SOCK;
        restore_prompt();
        int events = line_ready() ? CONSOLE_LINE : 0;

        long long wait = events ? 0 : 500;
        if (timeout_ms >= 0 && deadline - now_ms() < wait) wait = deadline - now_ms();
        struct pollfd p[3];
        const socket_t watched[3] = { g_wake[0], sock, background };
        for (int i = 0; i < 3; ++i) {
            p[i].fd = watched[i];
            p[i].events = POLLIN;
            p[i].revents = 0;
        }
        fflush(stdout);
        poll(p, 3, wait > 0 ? (int)wait : 0);
        char drop[64];
        while (recv(g_wake[0], drop, sizeof(drop), 0) > 0) {}

        if (IS_VALIDSOCKET(sock) && p[1].revents) events |= CONSOLE_DATA;
        if (line_ready()) events |= CONSOLE_LINE;
        if (events || (timeout_ms >= 0 && now_ms() >= deadline)) return events;
    }
}

int console_read(const char *prompt, char *buf, size_t size) {
    if (prompt) printf("%s", prompt);
    fflush(stdout);
    g_prompt = prompt;
    g_broken = 0;
    while (!(console_wait(INVALID_SOCK, -1) & CONSOLE_LINE)) {}
    g_prompt = NULL;

    mutex_lock(&g_lock);
    int got = g_count > 0;
    snprintf(buf, size, "%s", got ? g_lines[g_head] : "");
    if (got) {
        g_head = (g_head + 1) % QUEUE_SIZE;
        g_count--;
    }
    mutex_unlock(&g_lock);
    if (got) semaphore_post(&g_space);
    return got;
}

int console_token(const char *prompt, char *buf, size_t size) {
    if (!console_read(prompt, buf, size)) return -1;
    char *start = buf;
    while (isspace((unsigned char)*start)) ++start;
    size_t len = strlen(start);
    while (len > 0 && isspace((unsigned char)start[len - 1])) start[--len] = '\0';
    memmove(buf, start, len + 1);

    if (len == 0) {
        print_error("Khong duoc de trong.");
        return 0;
    }
    for (size_t i = 0; i < len; ++i) {
        if (!isspace((unsigned char)buf[i])) continue;
        print_error("Gia tri khong duoc chua khoang trang.");
        return 0;
    }
    return 1;
}

int console_may_overwrite(const char *path) {
    char prompt[1200], answer[8];
    struct stat info;
    if (stat(path, &info) != 0) return 1;
    snprintf(prompt, sizeof(prompt), "Tep %s da co. Ghi de? (y/N): ", path);
    return console_read(prompt, answer, sizeof(answer)) && tolower((unsigned char)answer[0]) == 'y';
}

/* === IN === */

void print_segments(const char *prefix, const char *color, const char *line) {
    const char *sep = strstr(line, " | ");
    int length = sep ? (int)(sep - line) : (int)strlen(line);
    printf("%s%s%.*s%s\n", color, prefix, length, line, C_RESET);
    while (sep) {
        line = sep + 3;
        sep = strstr(line, " | ");
        length = sep ? (int)(sep - line) : (int)strlen(line);
        printf("      %.*s\n", length, line);
    }
}

void print_reply(const char *reply) {
    print_segments("-> ", reply[0] == '2' ? C_GREEN : reply[0] == '4' || reply[0] == '5' ? C_RED : "", reply);
}

void print_error(const char *format, ...) {
    va_list args;
    va_start(args, format);
    printf("%s[!] ", C_RED);
    vprintf(format, args);
    printf("%s\n", C_RESET);
    va_end(args);
}
