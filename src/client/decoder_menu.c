#include "decoder_menu.h"
#include "console.h"
#include "link.h"
#include "screens.h"

#include <stdio.h>
#include <string.h>

enum { WAIT_MS = 3000 };

static int wait_readable(socket_t sock, long long deadline) {
    while (1) {
        long long left = deadline - now_ms();
        struct pollfd p;
        p.fd = sock;
        p.events = POLLIN;
        p.revents = 0;
        int ready = poll(&p, 1, left > 0 ? (int)left : 0);
        if (ready >= 0) return ready > 0;
        if (!is_interrupted()) return 0;
    }
}

/*
 * Nhan dong thoi vao moi bo dem. Server gui ca phan hoi bang mot lan writev() nen binh thuong mot lan readv() la du; neu
 * TCP giao lam nhieu phan thi goi lai cho phan con thieu. Tra ve 0 neu mat ket noi hoac qua `deadline`.
 */
static int read_all(socket_t sock, struct iovec *part, int count, long long deadline) {
    while (count > 0) {
        int got = sock_readv(sock, part, count);
        if (got == 0) return 0;
        if (got < 0) {
            if (is_interrupted()) continue;
            if (!is_wouldblock() || !wait_readable(sock, deadline)) return 0;
            continue;
        }
        for (int i = 0; i < count; ++i) {
            size_t done = (size_t)got < part[i].iov_len ? (size_t)got : part[i].iov_len;
            part[i].iov_base = (char *)part[i].iov_base + done;
            part[i].iov_len -= done;
            got -= (int)done;
        }
        while (count > 0 && part->iov_len == 0) {
            ++part;
            --count;
        }
    }
    return 1;
}

/*
 * Doc "200 DECODE <n> <m> " tung byte, vi hai xau nam ngay sau dau cach thu tu va phai de danh cho readv(). Phan hoi
 * khac (400 ...) thi doc het dong. Tra ve 0 neu mat ket noi hoac dau ben kia khong theo giao thuc.
 */
static int read_header(socket_t sock, char *header, size_t size, long long deadline) {
    int spaces = 0;
    for (size_t used = 0; used + 1 < size; ++used) {
        struct iovec one;
        one.iov_base = &header[used];
        one.iov_len = 1;
        if (!read_all(sock, &one, 1, deadline)) return 0;
        spaces += header[used] == ' ';
        if (header[used] != '\n' && !(spaces == 4 && strncmp(header, "200 ", 4) == 0)) continue;
        header[used] = '\0';
        make_printable(header);
        return 1;
    }
    return 0;
}

static int show_answer(socket_t sock) {
    char header[128], digits[BUFF_SIZE], letters[BUFF_SIZE], newline;
    unsigned digit_count, letter_count;
    long long deadline = now_ms() + WAIT_MS;
    if (!read_header(sock, header, sizeof(header), deadline)) return 0;
    if (strcmp(header, "400 Error") == 0) {
        print_error("Error: xau chi duoc gom chu so va chu cai.");
        return 1;
    }
    if (sscanf(header, "200 DECODE %u %u", &digit_count, &letter_count) != 2) {
        print_reply(header);
        return 1;
    }
    if (digit_count >= sizeof(digits) || letter_count >= sizeof(letters)) return 0;

    struct iovec part[3];
    part[0].iov_base = digits;
    part[0].iov_len = digit_count;
    part[1].iov_base = letters;
    part[1].iov_len = letter_count;
    part[2].iov_base = &newline;
    part[2].iov_len = 1;
    if (!read_all(sock, part, 3, deadline) || newline != '\n') return 0;
    digits[digit_count] = letters[letter_count] = '\0';
    make_printable(digits);
    make_printable(letters);
    if (digit_count) printf("  Chu so : %s\n", digits);
    if (letter_count) printf("  Chu cai: %s\n", letters);
    return 1;
}

void decoder_menu(struct in_addr ip, int port) {
    Link link;
    char text[BUFF_SIZE], command[BUFF_SIZE + 8];
    /* Truoc lenh dau tien server chi gui loi chao, nen bo dem cua `link` khong giu mat byte nao cua cac phan hoi sau */
    if (!link_open(&link, ip, port, WAIT_MS) || link_recv(&link, text, sizeof(text), WAIT_MS) != 1) {
        print_error("Khong noi duoc toi bo giai ma.");
        link_close(&link);
        return;
    }
    printf("[*] Server tach moi xau thanh phan chu so va phan chu cai. De trong de quay lai menu.\n");
    while (console_read("Xau can giai ma: ", text, sizeof(text)) && text[0]) {
        snprintf(command, sizeof(command), "DECODE %s", text);
        if (link_send(&link, command, WAIT_MS) && show_answer(link.sock)) continue;
        print_error("Mat ket noi voi bo giai ma. Hay chon lai 37.");
        break;
    }
    link_close(&link);
}
