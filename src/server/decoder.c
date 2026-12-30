#include "decoder.h"
#include "net.h"

#include <stdio.h>
#include <string.h>

int split_signal(const char *text, char *digits, char *letters) {
    if (!*text) return 0;
    for (; *text; ++text) {
        char c = *text;
        if (c >= '0' && c <= '9') *digits++ = c;
        else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) *letters++ = c;
        else return 0;
    }
    *digits = *letters = '\0';
    return 1;
}

/* 200 DECODE <so chu so> <so chu cai> <chu so><chu cai> */
void cmd_decode(ClientSession *cli, const char *text) {
    char digits[BUFF_SIZE], letters[BUFF_SIZE], header[48];
    if (!split_signal(text, digits, letters)) {
        send_to_client(cli, "400 Error\n");
        return;
    }
    struct iovec part[4];
    part[1].iov_base = digits;
    part[1].iov_len = strlen(digits);
    part[2].iov_base = letters;
    part[2].iov_len = strlen(letters);
    part[0].iov_base = header;
    part[0].iov_len = (size_t)snprintf(header, sizeof(header), "200 DECODE %u %u ",
                                       (unsigned)part[1].iov_len, (unsigned)part[2].iov_len);
    part[3].iov_base = "\n";
    part[3].iov_len = 1;
    send_iov(cli, part, 4);
}
