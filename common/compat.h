#ifndef COMPAT_H
#define COMPAT_H

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
    #ifndef _WIN32_WINNT
        #define _WIN32_WINNT 0x0600
    #endif
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #if defined(__MINGW32__) && !defined(__MINGW64_VERSION_MAJOR)
        struct tcp_keepalive { unsigned long onoff, keepalivetime, keepaliveinterval; };
        #define SIO_KEEPALIVE_VALS _WSAIOW(IOC_VENDOR,4)
        WINBASEAPI ULONGLONG WINAPI GetTickCount64(void);
    #else
        #include <mstcpip.h>
    #endif
    #include <windows.h>
    #include <direct.h>
    typedef int socklen_t;
    typedef SOCKET socket_t;
    typedef unsigned long nfds_t;
    #define INVALID_SOCK INVALID_SOCKET
    #define IS_VALIDSOCKET(s) ((s) != INVALID_SOCKET)
    #define close_socket(s) closesocket(s)
    #define init_sockets() do { WSADATA wsa; WSAStartup(MAKEWORD(2, 2), &wsa); } while(0)
    #define cleanup_sockets() WSACleanup()

    /* Khong dat SO_REUSEADDR tren Windows: o do no cho phep HAI server cung chiem mot cong. Mac dinh cua
     * Windows da cho mo lai cong ngay sau khi server cu tat. */
    static inline void allow_quick_restart(socket_t sock) { (void)sock; }

    #ifndef POLLIN
        #define POLLRDNORM  0x0100
        #define POLLRDBAND  0x0200
        #define POLLIN      (POLLRDNORM | POLLRDBAND)
        #define POLLPRI     0x0400
        #define POLLWRNORM  0x0010
        #define POLLOUT     (POLLWRNORM)
        #define POLLERR     0x0001
        #define POLLHUP     0x0002
        #define POLLNVAL    0x0004
        struct pollfd {
            SOCKET fd;
            SHORT  events;
            SHORT  revents;
        };
    #endif

    typedef int (WSAAPI *WSAPoll_fn)(struct pollfd *, ULONG, INT);
    static inline int poll_compat(struct pollfd *fds, nfds_t nfds, int timeout) {
        static WSAPoll_fn pWSAPoll = NULL;
        if (!pWSAPoll) {
            HMODULE hWs2 = GetModuleHandleA("ws2_32.dll");
            if (hWs2) {
                pWSAPoll = (WSAPoll_fn)(void *)GetProcAddress(hWs2, "WSAPoll");
            }
        }
        if (!pWSAPoll) return -1;
        int ready = pWSAPoll(fds, (ULONG)nfds, timeout);
        /* POSIX bo qua phan tu khong co socket, con WSAPoll lai danh dau no la hong (POLLNVAL) */
        for (nfds_t i = 0; i < nfds; ++i)
            if (fds[i].fd == INVALID_SOCKET) fds[i].revents = 0;
        return ready;
    }
    #define poll(fds, nfds, timeout) poll_compat((fds), (nfds), (timeout))

    static inline int set_nonblocking(socket_t sock) {
        u_long mode = 1;
        return ioctlsocket(sock, FIONBIO, &mode) == 0 ? 0 : -1;
    }

    static inline int is_wouldblock(void) {
        return (WSAGetLastError() == WSAEWOULDBLOCK);
    }

    static inline int is_interrupted(void) { return 0; }

    /* Doc phan tan / ghi gom (scatter - gather): Winsock co WSARecv / WSASend thay cho readv / writev */
    #define SOCK_IOV_MAX 8
    struct iovec { void *iov_base; size_t iov_len; };

    static inline int sock_readv(socket_t sock, const struct iovec *iov, int count) {
        WSABUF buf[SOCK_IOV_MAX];
        DWORD got = 0, flags = 0;
        if (count > SOCK_IOV_MAX) count = SOCK_IOV_MAX;
        for (int i = 0; i < count; ++i) {
            buf[i].buf = (char *)iov[i].iov_base;
            buf[i].len = (ULONG)iov[i].iov_len;
        }
        return WSARecv(sock, buf, (DWORD)count, &got, &flags, NULL, NULL) == 0 ? (int)got : -1;
    }

    static inline int sock_writev(socket_t sock, const struct iovec *iov, int count) {
        WSABUF buf[SOCK_IOV_MAX];
        DWORD sent = 0;
        if (count > SOCK_IOV_MAX) count = SOCK_IOV_MAX;
        for (int i = 0; i < count; ++i) {
            buf[i].buf = (char *)iov[i].iov_base;
            buf[i].len = (ULONG)iov[i].iov_len;
        }
        return WSASend(sock, buf, (DWORD)count, &sent, 0, NULL, NULL) == 0 ? (int)sent : -1;
    }

    static inline long long now_ms(void) { return (long long)GetTickCount64(); }
    static inline void sleep_ms(int ms) { Sleep((DWORD)ms); }

    /* Windows tu choi thay mot file dang duoc chuong trinh khac mo (trinh soan thao, phan mem diet virus): thu lai
     * trong 200 ms truoc khi bao loi */
    static inline int replace_file(const char *from, const char *to) {
        for (int attempt = 0; attempt < 20; ++attempt) {
            if (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING)) return 1;
            DWORD error = GetLastError();
            if (error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION) break;
            Sleep(10);
        }
        return 0;
    }
    /* Ep noi dung tep dang ghi xuong dia. NTFS co the ghi ten moi truoc noi dung: mat dien luc do la mat ca tep */
    #define RENAME_NEEDS_FLUSH 1
    static inline int flush_to_disk(FILE *f) { return fflush(f) == 0 && _commit(_fileno(f)) == 0; }
    static inline void make_directory(const char *path) { _mkdir(path); }

    /* Giu khoa doc quyen cho toi khi tien trinh ket thuc. Tra ve 0 neu tien trinh khac dang giu. */
    static inline int lock_file(const char *path) {
        return CreateFileA(path, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL)
               != INVALID_HANDLE_VALUE;
    }
#else
    #include <sys/types.h>
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <netinet/tcp.h>
    #include <arpa/inet.h>
    #include <unistd.h>
    #include <fcntl.h>
    #include <poll.h>
    #include <sys/file.h>
    #include <errno.h>
    #include <signal.h>
    #include <strings.h>
    #include <sys/stat.h>
    #include <sys/uio.h>
    #include <time.h>
    typedef int socket_t;
    #define INVALID_SOCK (-1)
    #define IS_VALIDSOCKET(s) ((s) >= 0)
    #define close_socket(s) close(s)
    #define init_sockets()
    #define cleanup_sockets()

    /* Cho phep mo lai cong ngay sau khi server cu vua tat (cac ket noi cu con o TIME_WAIT) */
    static inline void allow_quick_restart(socket_t sock) {
        int on = 1;
        setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    }

    static inline int set_nonblocking(socket_t sock) {
        int flags = fcntl(sock, F_GETFL, 0);
        if (flags < 0) return -1;
        return fcntl(sock, F_SETFL, flags | O_NONBLOCK);
    }

    static inline int is_wouldblock(void) {
        return (errno == EAGAIN || errno == EWOULDBLOCK);
    }

    static inline int is_interrupted(void) { return errno == EINTR; }

    #define SOCK_IOV_MAX 8

    static inline int sock_readv(socket_t sock, const struct iovec *iov, int count) {
        return (int)readv(sock, iov, count > SOCK_IOV_MAX ? SOCK_IOV_MAX : count);
    }

    static inline int sock_writev(socket_t sock, const struct iovec *iov, int count) {
        return (int)writev(sock, iov, count > SOCK_IOV_MAX ? SOCK_IOV_MAX : count);
    }

    /* Dong ho don dieu: khong bi anh huong khi nguoi dung chinh gio he thong */
    static inline long long now_ms(void) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    }

    static inline void sleep_ms(int ms) {
        struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
        nanosleep(&ts, NULL);
    }

    /* Thay file cu bang file moi trong mot buoc: nguoi doc chi thay ban cu hoac ban moi day du */
    static inline int replace_file(const char *from, const char *to) { return rename(from, to) == 0; }
    #define RENAME_NEEDS_FLUSH 0    /* ext4 tu ghi noi dung truoc khi doi ten: con tron ban cu hoac tron ban moi */
    static inline int flush_to_disk(FILE *f) { return fflush(f) == 0 && fsync(fileno(f)) == 0; }
    static inline void make_directory(const char *path) { mkdir(path, 0755); }

    /* Giu khoa doc quyen cho toi khi tien trinh ket thuc. Tra ve 0 neu tien trinh khac dang giu. */
    static inline int lock_file(const char *path) {
        int fd = open(path, O_CREAT | O_RDWR | O_CLOEXEC, 0644);
        return fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) == 0;
    }
#endif

/*
 * Cap socket noi san voi nhau, dung de luong khac / ham xu ly tin hieu "danh thuc" vong poll().
 * Ca hai dau deu non-blocking. Dung UDP loopback vi WSAPoll chi theo doi duoc socket.
 * Tra ve 1 neu thanh cong.
 */
static inline int make_wake_pair(socket_t sv[2]) {
    struct sockaddr_in addr[2];
    sv[0] = sv[1] = INVALID_SOCK;
    for (int i = 0; i < 2; ++i) {
        socklen_t len = sizeof(addr[i]);
        sv[i] = socket(AF_INET, SOCK_DGRAM, 0);
        if (!IS_VALIDSOCKET(sv[i])) goto fail;
        memset(&addr[i], 0, sizeof(addr[i]));
        addr[i].sin_family = AF_INET;
        addr[i].sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (bind(sv[i], (struct sockaddr *)&addr[i], sizeof(addr[i])) != 0 ||
            getsockname(sv[i], (struct sockaddr *)&addr[i], &len) != 0) goto fail;
    }
    for (int i = 0; i < 2; ++i) {
        if (connect(sv[i], (struct sockaddr *)&addr[1 - i], sizeof(addr[0])) != 0 ||
            set_nonblocking(sv[i]) != 0) goto fail;
    }
    return 1;
fail:
    for (int i = 0; i < 2; ++i) if (IS_VALIDSOCKET(sv[i])) close_socket(sv[i]);
    return 0;
}

#endif /* COMPAT_H */
