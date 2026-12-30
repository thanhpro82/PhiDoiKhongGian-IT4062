/*
 * Opens the ARCHIVE menu with a connection to the game, as the main menu of ./client does. Built and used by
 * test_archive.py, which has to choose the port of the service itself (a proxy that loses packets) and must not depend
 * on the numbers of the main menu.
 *
 * Usage: archive_driver Host Game_Port ARCHIVE_Port User Password
 */
#include "console.h"
#include "link.h"
#include "services.h"

#include <signal.h>
#include <stdlib.h>

static Link g_game;

static int ask(const char *command, char *reply, size_t size) {
    return link_ask(&g_game, command, reply, size, 20000);
}

int main(int argc, char *argv[]) {
    char line[MAX_RESPONSE_LEN], login[128];
    struct in_addr ip;
    if (argc != 6) return 2;
    init_sockets();
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);
#endif
    console_start();
    snprintf(login, sizeof(login), "LOGIN %s %s", argv[4], argv[5]);
    if (!resolve_host(argv[1], &ip) || !link_open(&g_game, ip, atoi(argv[2]), 5000) ||
        link_recv(&g_game, line, sizeof(line), 5000) != 1 || !ask(login, line, sizeof(line))) return 1;
    print_reply(line);

    const ServiceContext ctx = { .host = argv[1], .port = atoi(argv[3]), .user = argv[4], .game = ask };
    archive_menu(&ctx);
    printf("menu closed\n");
    return 0;
}
