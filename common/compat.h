#ifndef COMPAT_H
#define COMPAT_H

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
    typedef int socklen_t;
    typedef SOCKET socket_t;
    typedef unsigned long nfds_t;
    #define INVALID_SOCK INVALID_SOCKET
    #define IS_VALIDSOCKET(s) ((s) != INVALID_SOCKET)
    #define close_socket(s) closesocket(s)
    #define init_sockets() do { WSADATA wsa; WSAStartup(MAKEWORD(2, 2), &wsa); } while(0)
    #define cleanup_sockets() WSACleanup()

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
        return pWSAPoll(fds, (ULONG)nfds, timeout);
    }
    #define poll(fds, nfds, timeout) poll_compat((fds), (nfds), (timeout))

    static inline int set_nonblocking(socket_t sock) {
        u_long mode = 1;
        return ioctlsocket(sock, FIONBIO, &mode) == 0 ? 0 : -1;
    }

    static inline int is_wouldblock(void) {
        return (WSAGetLastError() == WSAEWOULDBLOCK);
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
    #include <errno.h>
    #include <signal.h>
    #include <strings.h>
    typedef int socket_t;
    #define INVALID_SOCK (-1)
    #define IS_VALIDSOCKET(s) ((s) >= 0)
    #define close_socket(s) close(s)
    #define init_sockets()
    #define cleanup_sockets()

    static inline int set_nonblocking(socket_t sock) {
        int flags = fcntl(sock, F_GETFL, 0);
        if (flags < 0) return -1;
        return fcntl(sock, F_SETFL, flags | O_NONBLOCK);
    }

    static inline int is_wouldblock(void) {
        return (errno == EAGAIN || errno == EWOULDBLOCK);
    }
#endif

#endif /* COMPAT_H */
