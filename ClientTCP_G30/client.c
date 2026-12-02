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

static int read_line_stdin(const char *prompt, char *buffer, size_t capacity)
{
    size_t length;
    int ch;
    fputs(prompt, stdout);
    fflush(stdout);
    if (fgets(buffer, (int)capacity, stdin) == NULL) return 0;
    length = strlen(buffer);
    if (length > 0 && buffer[length - 1] == '\n') buffer[--length] = '\0';
    else if (!feof(stdin)) {
        while ((ch = getchar()) != '\n' && ch != EOF) { }
        return -1;
    }
    if (length > 0 && buffer[length - 1] == '\r') buffer[--length] = '\0';
    return 1;
}

static int parse_three_integers(const char *line, long long *n1,
                                long long *n2, long long *n3)
{
    char *p = (char *)line;
    char *end;
    long long values[3];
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
    if (*p != '\0') return 0;
    *n1 = values[0]; *n2 = values[1]; *n3 = values[2];
    return 1;
}

static socket_t connect_to_server(const char *host, const char *port)
{
    struct addrinfo hints, *addresses = NULL, *current;
    socket_t connected = INVALID_SOCKET_VALUE;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    if (getaddrinfo(host, port, &hints, &addresses) != 0) return INVALID_SOCKET_VALUE;
    for (current = addresses; current != NULL; current = current->ai_next) {
        socket_t candidate = socket(current->ai_family, current->ai_socktype,
                                    current->ai_protocol);
        if (candidate == INVALID_SOCKET_VALUE) continue;
        if (connect(candidate, current->ai_addr, (int)current->ai_addrlen) == 0) {
            connected = candidate;
            break;
        }
        close_socket(candidate);
    }
    freeaddrinfo(addresses);
    return connected;
}

int main(void)
{
    char host[LINE_CAPACITY], port[16], input[LINE_CAPACITY], message[LINE_CAPACITY];
    socket_t server_socket;
    struct sockaddr_storage peer;
    net_socklen_t peer_length = (net_socklen_t)sizeof(peer);
    char peer_ip[HOST_CAPACITY];

    if (!net_init()) { fputs("Errore inizializzazione socket.\n", stderr); return EXIT_FAILURE; }
#ifndef _WIN32
    (void)signal(SIGPIPE, SIG_IGN);
#endif

    if (read_line_stdin("IP del server: ", host, sizeof(host)) != 1 || host[0] == '\0' ||
        read_line_stdin("Porta del server: ", port, sizeof(port)) != 1 || port[0] == '\0') {
        fputs("IP o porta non validi.\n", stderr); net_cleanup(); return EXIT_FAILURE;
    }

    server_socket = connect_to_server(host, port);
    if (server_socket == INVALID_SOCKET_VALUE) {
        fprintf(stderr, "Impossibile connettersi a %s:%s.\n", host, port);
        net_cleanup(); return EXIT_FAILURE;
    }

    if (getpeername(server_socket, (struct sockaddr *)&peer, &peer_length) == 0 &&
        getnameinfo((struct sockaddr *)&peer, peer_length, peer_ip, sizeof(peer_ip),
                    NULL, 0, NI_NUMERICHOST) == 0)
        printf("Connesso con l'host il cui IP: %s\n", peer_ip);
    else
        puts("Connessione stabilita.");

    {
        int received = recv_line(server_socket, message, sizeof(message));
        if (received != 1) {
            fputs("Connessione chiusa prima del messaggio iniziale.\n", stderr);
            close_socket(server_socket); net_cleanup(); return EXIT_FAILURE;
        }
        puts(message);
    }

    for (;;) {
        long long n1, n2, n3;
        int input_status = read_line_stdin("Inserisci tre interi n1 n2 n3 (separati da spazi): ",
                                           input, sizeof(input));
        int received;
        if (input_status == 0) break;
        if (input_status != 1 || !parse_three_integers(input, &n1, &n2, &n3)) {
            puts("Input non valido: inserisci esattamente tre interi.");
            continue;
        }
        if (snprintf(message, sizeof(message), "%lld %lld %lld\n", n1, n2, n3) >=
            (int)sizeof(message) || !send_all(server_socket, message, strlen(message))) {
            fputs("Errore durante l'invio al server.\n", stderr); break;
        }
        received = recv_line(server_socket, message, sizeof(message));
        if (received != 1) {
            fputs("Connessione chiusa dal server o risposta non valida.\n", stderr); break;
        }
        puts(message);
        if (strcmp(message, "QUIT") == 0) break;
    }

    close_socket(server_socket);
    net_cleanup();
    return EXIT_SUCCESS;
}
