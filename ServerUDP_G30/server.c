#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200112L
#endif

#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET socket_t;
typedef int net_socklen_t;
#define INVALID_SOCKET_VALUE INVALID_SOCKET
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>
#include <errno.h>
typedef int socket_t;
typedef socklen_t net_socklen_t;
#define INVALID_SOCKET_VALUE (-1)
#endif

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TEXT_SIZE 4096
#define HANDSHAKE "ciao server"
#ifndef NI_MAXHOST
#define NI_MAXHOST 1025
#endif

static int network_init(void)
{
#ifdef _WIN32
    WSADATA data;
    return WSAStartup(MAKEWORD(2, 2), &data) == 0;
#else
    return 1;
#endif
}

static void network_cleanup(void)
{
#ifdef _WIN32
    WSACleanup();
#endif
}

static void close_socket(socket_t s)
{
#ifdef _WIN32
    closesocket(s);
#else
    close(s);
#endif
}

static int valid_port(const char *text)
{
    char *end;
    long value;
    if (text[0] == '\0') return 0;
    value = strtol(text, &end, 10);
    return *end == '\0' && value >= 1 && value <= 65535;
}

static int is_handshake(const char *data, size_t length)
{
    return length == sizeof(HANDSHAKE) - 1 &&
           memcmp(data, HANDSHAKE, sizeof(HANDSHAKE) - 1) == 0;
}

static socket_t create_udp_server(const char *port)
{
    struct addrinfo hints;
    struct addrinfo *addresses = NULL;
    struct addrinfo *current;
    socket_t result = INVALID_SOCKET_VALUE;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_protocol = IPPROTO_UDP;
    hints.ai_flags = AI_PASSIVE;
    if (getaddrinfo(NULL, port, &hints, &addresses) != 0) return INVALID_SOCKET_VALUE;

    for (current = addresses; current != NULL; current = current->ai_next) {
        socket_t candidate = socket(current->ai_family, current->ai_socktype,
                                    current->ai_protocol);
        if (candidate == INVALID_SOCKET_VALUE) continue;
#ifdef _WIN32
        if (bind(candidate, current->ai_addr, (int)current->ai_addrlen) == 0) {
#else
        if (bind(candidate, current->ai_addr, current->ai_addrlen) == 0) {
#endif
            result = candidate;
            break;
        }
        close_socket(candidate);
    }
    freeaddrinfo(addresses);
    return result;
}

static int send_datagram(socket_t s, const char *data, size_t length,
                         const struct sockaddr *peer, net_socklen_t peer_length)
{
#ifdef _WIN32
    return sendto(s, data, (int)length, 0, peer, peer_length) == (int)length;
#else
    return sendto(s, data, length, 0, peer, peer_length) == (ssize_t)length;
#endif
}

int main(int argc, char *argv[])
{
    socket_t server_socket;

    if (argc != 2 || !valid_port(argv[1])) {
        fprintf(stderr, "Uso: %s <porta da ascoltare, 1-65535>\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (!network_init()) {
        fputs("Errore nell'inizializzazione delle socket.\n", stderr);
        return EXIT_FAILURE;
    }

    server_socket = create_udp_server(argv[1]);
    if (server_socket == INVALID_SOCKET_VALUE) {
        fprintf(stderr, "Impossibile avviare il server UDP sulla porta %s.\n", argv[1]);
        network_cleanup();
        return EXIT_FAILURE;
    }
    printf("Server UDP in attesa sulla porta %s.\n", argv[1]);
    fflush(stdout);

    for (;;) {
        char buffer[MAX_TEXT_SIZE + 1];
        struct sockaddr_storage peer;
#ifdef _WIN32
        int peer_length = (int)sizeof(peer);
        int received = recvfrom(server_socket, buffer, MAX_TEXT_SIZE,
                                0, (struct sockaddr *)&peer, &peer_length);
#else
        socklen_t peer_length = (socklen_t)sizeof(peer);
        ssize_t received = recvfrom(server_socket, buffer, MAX_TEXT_SIZE,
                                    0, (struct sockaddr *)&peer, &peer_length);
#endif
        size_t length;
        size_t i;
        char numeric_host[NI_MAXHOST];
        char client_hostname[NI_MAXHOST];

        if (received < 0) {
            fputs("Errore nella ricezione UDP; il server resta in attesa.\n", stderr);
            continue;
        }
        length = (size_t)received;
        buffer[length] = '\0';

        if (length == 0) {
            continue;
        }

        if (getnameinfo((struct sockaddr *)&peer, peer_length,
                        numeric_host, sizeof(numeric_host), NULL, 0,
                        NI_NUMERICHOST) != 0) {
            strcpy(numeric_host, "IP non disponibile");
        }
        if (getnameinfo((struct sockaddr *)&peer, peer_length,
                        client_hostname, sizeof(client_hostname), NULL, 0,
                        NI_NAMEREQD) != 0) {
            strcpy(client_hostname, numeric_host);
        }

        if (is_handshake(buffer, length)) {
            printf("Messaggio ricevuto dal client con nomehost: %s (%s): %.*s\n",
                   client_hostname, numeric_host, (int)length, buffer);
            fflush(stdout);
            (void)send_datagram(server_socket, "OK", 2,
                                (struct sockaddr *)&peer, (net_socklen_t)peer_length);
            continue;
        }

        for (i = 0; i < length; ++i) {
            unsigned char ch = (unsigned char)buffer[i];
            if (ch == 'a' || ch == 'e' || ch == 'i' || ch == 'o' || ch == 'u')
                buffer[i] = (char)toupper(ch);
        }

        if (!send_datagram(server_socket, buffer, length,
                           (struct sockaddr *)&peer, (net_socklen_t)peer_length)) {
            fputs("Errore nell'invio della risposta UDP.\n", stderr);
        }
    }

    close_socket(server_socket);
    network_cleanup();
    return EXIT_SUCCESS;
}
