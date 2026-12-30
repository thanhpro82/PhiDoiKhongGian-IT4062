/*
 * BEACON (UDP): phan giai ten mien va dia chi IP (HW8.2), gioi thieu server game cho mang LAN (DISCOVER).
 *
 * Mot lan tra cuu DNS co the mat nhieu giay, con DISCOVER phai duoc tra loi ngay. Vi vay viec nhan datagram tach
 * khoi viec tra cuu:
 *   Linux:   vao / ra dieu khien boi tin hieu. Kernel bao SIGIO khi co datagram; ham xu ly tin hieu vet can socket
 *            va xep cau hoi vao hang doi. Vong lap chinh ngu trong sigsuspend(), day lam viec khi hang doi co cau hoi.
 *   Windows: khong co SIGIO. Mot luong cho trong recvfrom() lam thay viec cua ham xu ly tin hieu.
 *
 * Ben nhan chi duoc chen ngang o hai cho: khi vong lap chinh ngu va khi no dang tra cuu ten. Trong luc tra cuu,
 * ben nhan tu tra loi DISCOVER bang tam the da chuan bi san. O moi cho khac cac bien chung chi co mot nguoi dung.
 */
#include "beacon.h"
#include "link.h"
#include "services.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
    #include "threads.h"
#else
    #include <netdb.h>
#endif

enum {
    QUEUE_SIZE = 256,           /* Du cho mot loat 200 cau hoi den cung luc */
    MAX_PER_ADDRESS = 32,       /* Mot may hoi don dap thi chi minh no mat cau hoi, may khac khong phai cho lau */
    REQUEST_MAX = 1024,
    ASKER_PATIENCE_MS = 10000,  /* Client hoi lai trong chung ay thoi gian roi bo cuoc (WAIT_MS, beacon_menu.c) */
    CARD_LIFE_MS = 1000,
    GAME_TIMEOUT_MS = 500
};
#define TAG_SIZE    sizeof("#4294967295 ")

typedef struct {
    struct sockaddr_in from;
    long long asked_at;
    char tag[TAG_SIZE];     /* "" neu cau hoi khong danh so */
    char newline;           /* Hoi bang "nc -u" thi cau tra loi cung phai het dong */
    char text[BEACON_QUESTION_MAX + 1];
} Question;

typedef struct {
    Question item[QUEUE_SIZE];
    volatile sig_atomic_t head;         /* Cho trong ke tiep, chi ben nhan ghi */
    volatile sig_atomic_t tail;         /* Cau hoi cu nhat, chi vong lap chinh ghi */
} Queue;

static socket_t g_sock;
static Queue g_names;                   /* Ten mien, dia chi IP */
static Queue g_finders;                 /* DISCOVER, luon duoc tra loi truoc */
static char g_card[64];                 /* Cau tra loi DISCOVER */
static volatile sig_atomic_t g_card_asked;
static volatile sig_atomic_t g_resolving;

static Question *oldest(Queue *queue) {
    return queue->tail == queue->head ? NULL : &queue->item[queue->tail];
}

static void remove_oldest(Queue *queue) {
    queue->tail = (queue->tail + 1) % QUEUE_SIZE;
}

/* === BEN NHAN: chay trong ham xu ly tin hieu, nen chi goi ham an toan voi tin hieu (khong snprintf, malloc...) === */

static void send_answer(const Question *q, const char *text) {
    char data[BEACON_ANSWER_MAX];
    size_t tag = strlen(q->tag), length = strlen(text);
    memcpy(data, q->tag, tag);
    memcpy(data + tag, text, length);
    length += tag;
    if (q->newline) data[length++] = '\n';
    /* Khong gui duoc thi coi nhu datagram bi mat: nguoi hoi se hoi lai */
    sendto(g_sock, data, length, 0, (const struct sockaddr *)&q->from, sizeof(q->from));
}

/* Tra ve 0 neu datagram khong phai mot cau hoi. Nguoi gui ca bo dem 1024 byte: chi doc toi byte 0 dau tien. */
static int parse_question(char *data, Question *q) {
    size_t length = strlen(data), tag = 0;
    q->newline = length > 0 && data[length - 1] == '\n';
    while (length > 0 && strchr(" \t\r\n", data[length - 1])) data[--length] = '\0';
    if (data[0] == '#') {
        tag = 1 + strspn(data + 1, BEACON_DIGITS);
        if (tag == 1 || data[tag] != ' ') return 0;
        ++tag;
    }
    if (tag >= TAG_SIZE || !beacon_is_name(data + tag)) return 0;
    memcpy(q->tag, data, tag);
    q->tag[tag] = '\0';
    memcpy(q->text, data + tag, length - tag + 1);
    return 1;
}

static int is_retry(const Question *a, const Question *b) {
    return a->from.sin_addr.s_addr == b->from.sin_addr.s_addr && a->from.sin_port == b->from.sin_port &&
           strcmp(a->tag, b->tag) == 0 && strcmp(a->text, b->text) == 0;
}

static void add(Queue *queue, const Question *q) {
    int next = (queue->head + 1) % QUEUE_SIZE, same = 0;
    for (int i = queue->tail; i != queue->head; i = (i + 1) % QUEUE_SIZE) {
        /* DNS cham lam client hoi lai: cau hoi cung so dang cho (hoac dang tra cuu) thi khong tra cuu them lan nua */
        if (q->tag[0] && is_retry(&queue->item[i], q)) return;
        same += queue->item[i].from.sin_addr.s_addr == q->from.sin_addr.s_addr;
    }
    if (next == queue->tail || same >= MAX_PER_ADDRESS) return;     /* Het cho: bo di nhu mot datagram bi mat */
    queue->item[queue->head] = *q;
    queue->head = next;
}

static void take_datagram(char *data, const struct sockaddr_in *from) {
    Question q;
    if (!parse_question(data, &q)) return;
    q.from = *from;
    q.asked_at = now_ms();
    if (strcmp(q.text, BEACON_DISCOVER) != 0) {
        add(&g_names, &q);
        return;
    }
    g_card_asked = 1;
    if (g_resolving) send_answer(&q, g_card);
    else add(&g_finders, &q);
}

#ifdef _WIN32

static Mutex g_lock;            /* Vong lap chinh giu khoa nay, tru khi ngu hoac dang tra cuu ten */
static Semaphore g_arrived;     /* Danh thuc vong lap chinh */

static int idle(void) {
    return !oldest(&g_names) && !oldest(&g_finders);
}

static void receive_forever(void *unused) {
    (void)unused;
    char data[REQUEST_MAX + 1];
    while (1) {
        struct sockaddr_in from;
        int size = sizeof(from);
        int got = recvfrom(g_sock, data, REQUEST_MAX, 0, (struct sockaddr *)&from, &size);
        if (got < 0) {
            /* CONNRESET: mot nguoi hoi truoc do da dong cong cua ho. MSGSIZE: datagram qua dai. Socket van dung tot. */
            int error = WSAGetLastError();
            if (error != WSAECONNRESET && error != WSAEMSGSIZE) sleep_ms(100);
            continue;
        }
        data[got] = '\0';
        mutex_lock(&g_lock);
        int asleep = idle();
        take_datagram(data, &from);
        int wake = asleep && !idle();
        mutex_unlock(&g_lock);
        if (wake) semaphore_post(&g_arrived);
    }
}

static int start_receiving(void) {
    if (!mutex_init(&g_lock) || !semaphore_init(&g_arrived, 0)) return 0;
    mutex_lock(&g_lock);
    return thread_start(receive_forever, NULL);
}

static void allow_receiving(void) { mutex_unlock(&g_lock); }
static void hold_receiving(void)  { mutex_lock(&g_lock); }

static void wait_for_datagram(void) {
    mutex_unlock(&g_lock);
    semaphore_wait(&g_arrived);
    mutex_lock(&g_lock);
}

#else

static sigset_t g_sigio, g_open;    /* Mat na chi gom SIGIO; mat na de SIGIO lot qua */

/*
 * Tin hieu thuong khong xep hang: nhieu datagram den gan nhau co the chi sinh mot SIGIO, nen phai doc toi khi socket
 * can (EAGAIN). Gioi han de mot tran lut khong giu mai trong nay; phan con lai do vong lap chinh doc truoc khi ngu.
 */
static int receive_all(void) {
    char data[REQUEST_MAX + 1];
    int count = 0;
    while (count < 4 * QUEUE_SIZE) {
        struct sockaddr_in from;
        socklen_t size = sizeof(from);
        ssize_t got = recvfrom(g_sock, data, REQUEST_MAX, 0, (struct sockaddr *)&from, &size);
        if (got < 0) break;
        data[got] = '\0';
        take_datagram(data, &from);
        ++count;
    }
    return count;
}

static void on_sigio(int sig) {
    (void)sig;
    int saved = errno;      /* Doan ma bi ngat ngang co the sap doc errno cua chinh no */
    receive_all();
    errno = saved;
}

/* Dung thu tu: co ham xu ly roi moi bat O_ASYNC (mac dinh SIGIO giet tien trinh), va co chu truoc khi co tin hieu */
static int start_receiving(void) {
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = on_sigio;
    action.sa_flags = SA_RESTART;
    sigemptyset(&action.sa_mask);
    sigemptyset(&g_sigio);
    sigaddset(&g_sigio, SIGIO);
    if (sigaction(SIGIO, &action, NULL) != 0 || sigprocmask(SIG_BLOCK, &g_sigio, &g_open) != 0) return 0;
    sigdelset(&g_open, SIGIO);
    int flags = fcntl(g_sock, F_GETFL, 0);
    return flags >= 0 && fcntl(g_sock, F_SETOWN, getpid()) == 0 &&
           fcntl(g_sock, F_SETFL, flags | O_ASYNC | O_NONBLOCK) == 0;
}

static void allow_receiving(void) { sigprocmask(SIG_SETMASK, &g_open, NULL); }
static void hold_receiving(void)  { sigprocmask(SIG_BLOCK, &g_sigio, NULL); }

/*
 * Doc truoc roi moi ngu: datagram den truoc khi bat O_ASYNC khong sinh ra tin hieu nao. SIGIO den ngay sau lan doc
 * nay van dang bi chan; sigsuspend() mo chan va ngu trong mot buoc nen khong the bo lo no.
 */
static void wait_for_datagram(void) {
    if (receive_all() == 0) sigsuspend(&g_open);
}

#endif

/* === VONG LAP CHINH === */

/* Hoi game so nguoi choi va so tran dang dau, nhieu nhat moi giay mot lan */
static void refresh_card(int game_port) {
    static long long fresh_until;
    char reply[256];
    int players, matches;
    if (now_ms() < fresh_until) return;
    const char *counts = ask_game(game_port, "SERVICES", reply, sizeof(reply), GAME_TIMEOUT_MS)
                         ? strstr(reply, " PLAYERS ") : NULL;
    if (counts && sscanf(counts, " PLAYERS %d MATCHES %d", &players, &matches) == 2)
        snprintf(g_card, sizeof(g_card), BEACON_CARD " %d %d %d", game_port, players, matches);
    else
        snprintf(g_card, sizeof(g_card), BEACON_CARD " %d - -", game_port);
    fresh_until = now_ms() + CARD_LIFE_MS;
}

/* Bon nhom so thap phan 0-255, moi nhom toi da 3 chu so. `text` chi gom chu so va dau cham. */
static int parse_address(const char *text, struct in_addr *ip) {
    unsigned a, b, c, d;
    char extra;
    if (sscanf(text, "%3u.%3u.%3u.%3u%c", &a, &b, &c, &d, &extra) != 4 || a > 255 || b > 255 || c > 255 || d > 255)
        return 0;
    ip->s_addr = htonl(a << 24 | b << 16 | c << 8 | d);
    return 1;
}

/* Them mot dong; tra ve 0 khi het cho. Danh sach bi cat luon ket thuc bang "..." */
static int add_line(char *answer, size_t size, const char *line) {
    size_t used = strlen(answer);
    int fits = used + 1 + strlen(line) + sizeof("\n...") <= size;
    snprintf(answer + used, size - used, "\n%s", fits ? line : "...");
    return fits;
}

/*
 * Chuoi chi gom chu so va dau cham la dia chi IP, moi chuoi khac la ten mien. Chi vong lap chinh tra cuu, nen dung
 * duoc gethostbyname() / gethostbyaddr(): getnameinfo() khong cho biet ten phu.
 */
static void look_up(const char *text, char *answer, size_t size) {
    struct in_addr ip;
    int numeric = text[strspn(text, BEACON_DIGITS ".")] == '\0';
    if (numeric && !parse_address(text, &ip)) {
        snprintf(answer, size, "IP Address is invalid");
        return;
    }
    const struct hostent *host = numeric ? gethostbyaddr((const char *)&ip, sizeof(ip), AF_INET) : gethostbyname(text);
    snprintf(answer, size, "Not found information");
    if (!host || host->h_addrtype != AF_INET) return;

    if (numeric) {
        /* Ten do chu cua dia chi IP tu khai trong DNS: khong tin rang no la mot ten hop le */
        if (!beacon_is_name(host->h_name)) return;
        snprintf(answer, size, "Official name: %s\nAlias name:", host->h_name);
        for (char **alias = host->h_aliases; *alias; ++alias)
            if (beacon_is_name(*alias) && !add_line(answer, size, *alias)) break;
        return;
    }
    char **list = host->h_addr_list;
    for (int i = 0; list[i]; ++i) {
        int seen = 0;
        while (memcmp(list[seen], list[i], sizeof(ip)) != 0) ++seen;
        if (seen < i) continue;
        memcpy(&ip, list[i], sizeof(ip));
        if (i == 0) snprintf(answer, size, "Official IP: %s\nAlias IP:", inet_ntoa(ip));
        else if (!add_line(answer, size, inet_ntoa(ip))) break;
    }
}

int beacon_run(const ServiceConfig *cfg) {
    char answer[BEACON_ANSWER_MAX - TAG_SIZE];
    g_sock = cfg->sock;
    snprintf(g_card, sizeof(g_card), BEACON_CARD " %d - -", cfg->game_port);
#ifndef _WIN32
    /* Mac dinh la 5 giay x 2 lan cho moi may chu DNS: qua lau voi mot hang doi chi co mot nguoi phuc vu */
    setenv("RES_OPTIONS", "timeout:1 attempts:1", 1);
#endif
    if (!start_receiving()) return 1;
    while (1) {
        if (g_card_asked) {
            g_card_asked = 0;
            refresh_card(cfg->game_port);
        }
        for (const Question *finder; (finder = oldest(&g_finders)); remove_oldest(&g_finders))
            send_answer(finder, g_card);
        const Question *q = oldest(&g_names);
        if (!q) {
            wait_for_datagram();
            continue;
        }
        if (now_ms() - q->asked_at < ASKER_PATIENCE_MS) {
            g_resolving = 1;
            allow_receiving();
            look_up(q->text, answer, sizeof(answer));
            hold_receiving();
            g_resolving = 0;
            send_answer(q, answer);
        }
        remove_oldest(&g_names);
    }
}
