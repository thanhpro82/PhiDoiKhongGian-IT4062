#include "vault.h"

void vault_put_header(unsigned char *frame, int opcode, size_t length) {
    frame[0] = (unsigned char)opcode;
    frame[1] = (unsigned char)(length >> 8);
    frame[2] = (unsigned char)(length & 0xff);
}

int vault_parse_key(const unsigned char *text, size_t length) {
    size_t i = length > 0 && (text[0] == '-' || text[0] == '+');
    if (i == length) return -1;
    int shift = 0;
    for (; i < length; ++i) {
        if (text[i] < '0' || text[i] > '9') return -1;
        shift = (shift * 10 + text[i] - '0') % 26;      /* Lay du ngay nen khoa dai may cung khong tran so */
    }
    return text[0] == '-' ? (26 - shift) % 26 : shift;
}

void vault_caesar(unsigned char *data, size_t size, int shift) {
    /* Tra bang thay vi so sanh tung byte: voi tep nhi phan, bo xu ly khong doan duoc re nhanh nen cham hon 10 lan */
    unsigned char table[256];
    for (int c = 0; c < 256; ++c) table[c] = (unsigned char)c;
    for (int i = 0; i < 26; ++i) {
        table['A' + i] = (unsigned char)('A' + (i + shift) % 26);
        table['a' + i] = (unsigned char)('a' + (i + shift) % 26);
    }
    for (size_t i = 0; i < size; ++i) data[i] = table[data[i]];
}

int vault_fill(VaultInput *in, socket_t sock) {
    if (in->start > 0) {
        memmove(in->data, in->data + in->start, in->end - in->start);
        in->end -= in->start;
        in->start = 0;
    }
    int got = (int)recv(sock, (char *)in->data + in->end, sizeof(in->data) - in->end, 0);
    if (got > 0) in->end += (size_t)got;
    return got;
}

int vault_peek(const VaultInput *in, VaultFrame *frame) {
    const unsigned char *head = in->data + in->start;
    size_t ready = in->end - in->start;
    if (ready < VAULT_HEADER) return 0;
    frame->opcode = head[0];
    frame->length = (size_t)head[1] << 8 | head[2];
    frame->payload = ready - VAULT_HEADER >= frame->length ? head + VAULT_HEADER : NULL;
    return 1;
}

void vault_drop(VaultInput *in, const VaultFrame *frame) {
    in->start += VAULT_HEADER + frame->length;
}
