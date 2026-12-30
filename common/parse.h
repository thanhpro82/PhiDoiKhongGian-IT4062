#ifndef PARSE_H
#define PARSE_H

#include <errno.h>
#include <stdlib.h>

/* Doc so nguyen thap phan trong [min, max]. Tra ve 0 neu `text` khong phai dung mot so nhu vay. */
static inline int parse_number(const char *text, long min, long max, long *out) {
    if ((*text < '0' || *text > '9') && *text != '-') return 0;
    char *end;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (*end != '\0' || errno == ERANGE || value < min || value > max) return 0;
    *out = value;
    return 1;
}

#endif /* PARSE_H */
