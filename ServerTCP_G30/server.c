#include "net_common.h"
#include <limits.h>


int net_init(void)
{
#ifdef _WIN32
    WSADATA data;
    return WSAStartup(MAKEWORD(2, 2), &data) == 0;
#else
    return 1;
#endif
}

void net_cleanup(void)
{
#ifdef _WIN32
    WSACleanup();
#endif
}

void close_socket(socket_t socket_fd)
{
#ifdef _WIN32
    closesocket(socket_fd);
#else
    close(socket_fd);
#endif
}

int send_all(socket_t socket_fd, const char *data, size_t length)
{
    size_t sent = 0;
    while (sent < length) {
        size_t remaining = length - sent;
#ifdef _WIN32
        int chunk = remaining >  INT_MAX ? INT_MAX : (int)remaining;
        int count = send(socket_fd, data + sent, chunk, 0);
#else
        ssize_t count = send(socket_fd, data + sent, remaining, 0);
#endif
        if (count <= 0) return 0;
        sent += (size_t)count;
    }
    return 1;
}

int recv_line(socket_t socket_fd, char *buffer, size_t capacity)
{
    size_t used = 0;
    int overflow = 0;
    if (capacity < 2) return -1;

    for (;;) {
        char ch;
#ifdef _WIN32
        int count = recv(socket_fd, &ch, 1, 0);
#else
        ssize_t count = recv(socket_fd, &ch, 1, 0);
#endif
        if (count == 0) return used == 0 && !overflow ? 0 : -1;
        if (count < 0) return -1;
        if (ch == '\n') break;
        if (used + 1 < capacity) buffer[used++] = ch;
        else overflow = 1;
    }

    if (overflow) return -1;
    if (used > 0 && buffer[used - 1] == '\r') --used;
    buffer[used] = '\0';
    return 1;
}


#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINE_CAPACITY 256
#define HOST_CAPACITY 1025

static int valid_port(const char *text)
{
    char *end;
    long value;
    errno = 0;
    value = strtol(text, &end, 10);
    return text[0] != '\0' && *end == '\0' && errno != ERANGE && value >= 1 && value <= 65535;
}

static int parse_three_integers(const char *line, long long values[3])
{
    char *p = (char *)line;
    char *end;
    int i;
    for (i = 0; i < 3; ++i) {
        while (isspace((unsigned char)*p)) ++p;
        if (*p == '\0') return 0;
        errno = 0;
        values[i] = strtoll(p, &end, 10);
        if (end == p || errno == ERANGE) return 0;
        p = end;
    }
    while (isspace((unsigned char)*p)) ++p;
    return *p == '\0';
}

static socket_t create_listener(const char *port)
{
    struct addrinfo hints, *addresses = NULL, *current;
    socket_t listener = INVALID_SOCKET_VALUE;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags = AI_PASSIVE;
    if (getaddrinfo(NULL, port, &hints, &addresses) != 0) return INVALID_SOCKET_VALUE;
    for (current = addresses; current != NULL; current = current->ai_next) {
        int reuse = 1;
        socket_t candidate = socket(current->ai_family, current->ai_socktype,
                                    current->ai_protocol);
        if (candidate == INVALID_SOCKET_VALUE) continue;
#ifdef _WIN32
        setsockopt(candidate, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse));
#else
        setsockopt(candidate, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif
        if (bind(candidate, current->ai_addr, (int)current->ai_addrlen) == 0 &&
            listen(candidate, SOMAXCONN) == 0) {
            listener = candidate;
            break;
        }
        close_socket(candidate);
    }
    freeaddrinfo(addresses);
    return listener;
}

static void handle_client(socket_t client_socket, const struct sockaddr *peer,
                          net_socklen_t peer_length)
{
    char ip[HOST_CAPACITY];
    char line[LINE_CAPACITY];
    if (getnameinfo(peer, peer_length, ip, sizeof(ip), NULL, 0, NI_NUMERICHOST) == 0)
        printf("Connesso con il client il cui nome IP: %s\n", ip);
    else
        puts("Connesso un client.");
    fflush(stdout);

    if (!send_all(client_socket, "connessione avvenuta\n", 21)) return;
    for (;;) {
        long long n[3];
        long long result;
        int received = recv_line(client_socket, line, sizeof(line));
        if (received != 1) break;
        if (!parse_three_integers(line, n)) {
            (void)send_all(client_socket, "ERROR: attesi tre interi\n", 25);
            break;
        }

        if (n[0] > LLONG_MAX / 4 || n[0] < LLONG_MIN / 4 ||
            n[1] > LLONG_MAX / 4 || n[1] < LLONG_MIN / 4 ||
            n[2] > LLONG_MAX / 4 || n[2] < LLONG_MIN / 4) {
            (void)send_all(client_socket, "ERROR: interi troppo grandi\n", 28);
            break;
        }
        result = n[0] + n[1] - n[2];
        printf("la somma di %lld+%lld-%lld=%lld\n", n[0], n[1], n[2], result);
        fflush(stdout);
        if (result == 100) {
            (void)send_all(client_socket, "QUIT\n", 5);
            break;
        } else {
            int length = snprintf(line, sizeof(line), "%lld\n", result);
            if (length < 0 || (size_t)length >= sizeof(line) ||
                !send_all(client_socket, line, (size_t)length)) break;
        }
    }
}

int main(int argc, char *argv[])
{
    socket_t listener;
    if (argc != 2 || !valid_port(argv[1])) {
        fprintf(stderr, "Uso: %s <porta 1-65535>\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (!net_init()) { fputs("Errore inizializzazione socket.\n", stderr); return EXIT_FAILURE; }
#ifndef _WIN32
    (void)signal(SIGPIPE, SIG_IGN);
#endif
    listener = create_listener(argv[1]);
    if (listener == INVALID_SOCKET_VALUE) {
        fprintf(stderr, "Impossibile avviare il server sulla porta %s.\n", argv[1]);
        net_cleanup(); return EXIT_FAILURE;
    }
    printf("Server in ascolto sulla porta %s (Ctrl+C per terminare).\n", argv[1]);
    fflush(stdout);

    for (;;) {
        struct sockaddr_storage peer;
        net_socklen_t peer_length = (net_socklen_t)sizeof(peer);
        socket_t client_socket = accept(listener, (struct sockaddr *)&peer, &peer_length);
        if (client_socket == INVALID_SOCKET_VALUE) {
            fputs("Errore accept; il server continua in ascolto.\n", stderr);
            continue;
        }
        handle_client(client_socket, (struct sockaddr *)&peer, peer_length);
        close_socket(client_socket);
    }
}
