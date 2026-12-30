#include "services.h"
#include "parse.h"
#include "threads.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
    #include <sys/wait.h>
    #ifdef __linux__
        #include <sys/prctl.h>
    #endif
#endif

typedef struct {
    int type;
    int (*run)(const ServiceConfig *cfg);
    ServiceConfig cfg;      /* cfg.port = 0: khong chay */
#ifndef _WIN32
    pid_t pid;
#endif
} Service;

static Service g_services[] = {
    { .type = SOCK_STREAM, .run = portal_run,   .cfg = { .name = "PORTAL" } },
    { .type = SOCK_STREAM, .run = observer_run, .cfg = { .name = "OBSERVER" } },
    { .type = SOCK_STREAM, .run = vault_run,    .cfg = { .name = "VAULT", .engine = "threads" } },
    { .type = SOCK_DGRAM,  .run = beacon_run,   .cfg = { .name = "BEACON" } },
    { .type = SOCK_DGRAM,  .run = archive_run,  .cfg = { .name = "ARCHIVE" } },
};
#define SERVICE_COUNT ((int)(sizeof(g_services) / sizeof(g_services[0])))

socket_t open_server_socket(int type, int port, int local) {
    socket_t sock = socket(AF_INET, type, 0);
    if (!IS_VALIDSOCKET(sock)) return INVALID_SOCK;
    if (type == SOCK_STREAM) allow_quick_restart(sock);     /* Voi UDP, tuy chon nay cho hai server dung chung cong */

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(local ? INADDR_LOOPBACK : INADDR_ANY);
    addr.sin_port = htons((unsigned short)port);
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close_socket(sock);
        return INVALID_SOCK;
    }
    return sock;
}

static int bound_port(socket_t sock) {
    struct sockaddr_in addr;
    socklen_t len = sizeof(addr);
    return getsockname(sock, (struct sockaddr *)&addr, &len) == 0 ? ntohs(addr.sin_port) : 0;
}

/* Hai server TCP cung khoi dong co the cung bind() duoc, va chi listen() moi bao cong da co nguoi dung */
static socket_t open_and_listen(int type, int port, int local) {
    socket_t sock = open_server_socket(type, port, local);
    if (IS_VALIDSOCKET(sock) && type == SOCK_STREAM && listen(sock, 64) != 0) {
        close_socket(sock);
        return INVALID_SOCK;
    }
    return sock;
}

/* Uu tien cong duoc yeu cau; neu bang 0 hoac da co chuong trinh khac dung thi lay cong bat ky con trong */
static int open_service(Service *s, int port, int game_port, int local) {
    s->cfg.sock = port && port <= 65535 ? open_and_listen(s->type, port, local) : INVALID_SOCK;
    if (!IS_VALIDSOCKET(s->cfg.sock)) s->cfg.sock = open_and_listen(s->type, 0, local);
    if (!IS_VALIDSOCKET(s->cfg.sock)) return 0;
    s->cfg.port = bound_port(s->cfg.sock);
    s->cfg.game_port = game_port;
    return 1;
}

static void disable_service(Service *s) {
    fprintf(stderr, "[SERVICE] %s khong khoi dong duoc.\n", s->cfg.name);
    close_socket(s->cfg.sock);
    s->cfg.sock = INVALID_SOCK;
    s->cfg.port = 0;
}

#ifdef _WIN32

static void service_thread(void *arg) {
    const Service *s = arg;
    s->run(&s->cfg);
    fprintf(stderr, "[SERVICE] %s da dung.\n", s->cfg.name);
}

void services_start(int game_port, int first_port, socket_t game_sock, int local) {
    (void)game_sock;
    for (int i = 0; i < SERVICE_COUNT; ++i) {
        Service *s = &g_services[i];
        if (open_service(s, first_port ? first_port + i : 0, game_port, local) && !thread_start(service_thread, s))
            disable_service(s);
    }
}

void services_reap(void) {}
void services_stop(void) {}

#else

void follow_parent(pid_t parent) {
#ifdef __linux__
    prctl(PR_SET_PDEATHSIG, SIGKILL);
#endif
    if (getppid() != parent) _exit(0);      /* Cha da tat truoc khi prctl() kip co hieu luc */
}

static void service_child(const Service *s, pid_t parent, socket_t game_sock) {
    close_socket(game_sock);                /* Truoc tien: neu giu lai, server moi khong mo duoc cong game */
    follow_parent(parent);
#ifdef __linux__
    prctl(PR_SET_NAME, s->cfg.name);        /* Ten hien trong pstree va top */
#endif
    signal(SIGINT, SIG_IGN);                /* Ctrl+C: server game tu dung dich vu bang services_stop() */
    signal(SIGTERM, SIG_DFL);
    for (int i = 0; i < SERVICE_COUNT; ++i)
        if (&g_services[i] != s && IS_VALIDSOCKET(g_services[i].cfg.sock)) close_socket(g_services[i].cfg.sock);
    _exit(s->run(&s->cfg));
}

void services_start(int game_port, int first_port, socket_t game_sock, int local) {
    for (int i = 0; i < SERVICE_COUNT; ++i) g_services[i].cfg.sock = INVALID_SOCK;
    for (int i = 0; i < SERVICE_COUNT; ++i)
        open_service(&g_services[i], first_port ? first_port + i : 0, game_port, local);

    fflush(NULL);       /* Neu khong, noi dung con trong bo dem stdio se bi moi tien trinh con in lai */
    pid_t parent = getpid();
    for (int i = 0; i < SERVICE_COUNT; ++i) {
        Service *s = &g_services[i];
        if (!s->cfg.port) continue;
        s->pid = fork();
        if (s->pid == 0) service_child(s, parent, game_sock);
        if (s->pid < 0) disable_service(s);
    }
    for (int i = 0; i < SERVICE_COUNT; ++i) {
        Service *s = &g_services[i];
        if (s->cfg.port) close_socket(s->cfg.sock);     /* Chi tien trinh con dung socket nay */
        s->cfg.sock = INVALID_SOCK;
    }
}

void services_reap(void) {
    pid_t pid;
    while ((pid = waitpid(-1, NULL, WNOHANG)) > 0)
        for (int i = 0; i < SERVICE_COUNT; ++i)
            if (g_services[i].pid == pid) {
                fprintf(stderr, "[SERVICE] %s da dung.\n", g_services[i].cfg.name);
                g_services[i].cfg.port = 0;
            }
}

/* SIGKILL: dich vu khong co gi phai don truoc khi tat, con SIGTERM khong tat duoc mot dich vu dang bi kill -STOP */
void services_stop(void) {
    for (int i = 0; i < SERVICE_COUNT; ++i)
        if (g_services[i].cfg.port) kill(g_services[i].pid, SIGKILL);
    for (int i = 0; i < SERVICE_COUNT; ++i)
        if (g_services[i].cfg.port) waitpid(g_services[i].pid, NULL, 0);
}

#endif

void services_set_vault_engine(const char *engine) {
    for (int i = 0; i < SERVICE_COUNT; ++i)
        if (g_services[i].run == vault_run) g_services[i].cfg.engine = engine;
}

void services_describe(char *buf, size_t size) {
    size_t used = 0;
    buf[0] = '\0';
    for (int i = 0; i < SERVICE_COUNT; ++i) {
        const ServiceConfig *cfg = &g_services[i].cfg;
        if (cfg->port) used += (size_t)snprintf(buf + used, size - used, " %s %d", cfg->name, cfg->port);
    }
}

int service_main(int argc, char *argv[]) {
    Service *s = NULL;
    long port = 0, game_port = 5500;
    int local = 0, valid = argc >= 4;
    for (int i = 0; valid && i < SERVICE_COUNT; ++i)
        if (strcasecmp(argv[2], g_services[i].cfg.name) == 0) s = &g_services[i];
    if (!s || !parse_number(argv[3], 1, 65535, &port)) valid = 0;
    for (int i = 4; valid && i < argc; ++i) {
        const char *value = i + 1 < argc ? argv[i + 1] : "";
        if (strcmp(argv[i], "--local") == 0) {
            local = 1;
        } else if (strcmp(argv[i], "--game-port") == 0) {
            valid = parse_number(value, 1, 65535, &game_port);
            ++i;
        } else if (strcmp(argv[i], "--engine") == 0) {
            valid = strcmp(value, "threads") == 0 || strcmp(value, "poll") == 0;
            s->cfg.engine = value;
            ++i;
        } else valid = 0;
    }
    if (!valid) {
        fprintf(stderr, "Cu phap: %s --service PORTAL|OBSERVER|VAULT|BEACON|ARCHIVE Port_Number\n"
                        "         [--game-port cong_server_game] [--engine threads|poll] [--local]\n", argv[0]);
        return 1;
    }
    s->cfg.sock = open_and_listen(s->type, (int)port, local);
    if (!IS_VALIDSOCKET(s->cfg.sock)) {
        perror("Khong mo duoc cong cua dich vu");
        return 1;
    }
    s->cfg.port = (int)port;
    s->cfg.game_port = (int)game_port;
    printf("[SERVICE] %s dang chay o cong %ld\n", s->cfg.name, port);
    fflush(stdout);
    return s->run(&s->cfg);
}
