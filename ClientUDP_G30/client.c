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
#define INVALID_SOCKET_VALUE INVALID_SOCKET
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>
#include <errno.h>
typedef int socket_t;
#define INVALID_SOCKET_VALUE (-1)
#endif

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEFAULT_SERVER_HOST "localhost"
#define MAX_TEXT_SIZE 4096
#define HANDSHAKE "ciao server"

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

static int read_line(const char *prompt, char *buffer, size_t capacity)
{
    size_t length;
    int ch;

    fputs(prompt, stdout);
    fflush(stdout);
    if (fgets(buffer, (int)capacity, stdin) == NULL) return 0;
    length = strlen(buffer);
    if (length > 0 && buffer[length - 1] == '\n') {
        buffer[--length] = '\0';
    } else if (!feof(stdin)) {
        while ((ch = getchar()) != '\n' && ch != EOF) { }
        return -1;
    }
    if (length > 0 && buffer[length - 1] == '\r') buffer[--length] = '\0';
    return 1;
}

static int valid_port(const char *text)
{
    char *end;
    long value;
    if (text[0] == '\0') return 0;
    value = strtol(text, &end, 10);
    return *end == '\0' && value >= 1 && value <= 65535;
}

static int is_vowel(unsigned char ch)
{
    return ch == 'a' || ch == 'e' || ch == 'i' || ch == 'o' || ch == 'u' ||
           ch == 'A' || ch == 'E' || ch == 'I' || ch == 'O' || ch == 'U';
}

static int is_alphanumeric_string(const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    while (*p != '\0') {
        if (!isalnum(*p)) return 0;
        ++p;
    }
    return 1;
}

static socket_t connect_udp(const char *host, const char *port)
{
    struct addrinfo hints;
    struct addrinfo *addresses = NULL;
    struct addrinfo *current;
    socket_t result = INVALID_SOCKET_VALUE;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_protocol = IPPROTO_UDP;
    if (getaddrinfo(host, port, &hints, &addresses) != 0) return INVALID_SOCKET_VALUE;

    for (current = addresses; current != NULL; current = current->ai_next) {
        socket_t candidate = socket(current->ai_family, current->ai_socktype,
                                    current->ai_protocol);
        if (candidate == INVALID_SOCKET_VALUE) continue;
#ifdef _WIN32
        if (connect(candidate, current->ai_addr, (int)current->ai_addrlen) == 0) {
#else
        if (connect(candidate, current->ai_addr, current->ai_addrlen) == 0) {
#endif
            result = candidate;
            break;
        }
        close_socket(candidate);
    }
    freeaddrinfo(addresses);
    return result;
}

static int send_datagram(socket_t s, const char *data, size_t length)
{
#ifdef _WIN32
    return send(s, data, (int)length, 0) == (int)length;
#else
    return send(s, data, length, 0) == (ssize_t)length;
#endif
}

static int receive_datagram(socket_t s, char *buffer, size_t capacity)
{
#ifdef _WIN32
    int count = recv(s, buffer, (int)capacity, 0);
#else
    ssize_t count = recv(s, buffer, capacity, 0);
#endif
    if (count < 0 || (size_t)count > capacity) return -1;
    return (int)count;
}

int main(void)
{
    char host[256];
    char port[16];
    char input[MAX_TEXT_SIZE + 1];
    char response[MAX_TEXT_SIZE + 1];
    int status;
    socket_t server_socket;

    if (!network_init()) {
        fputs("Errore nell'inizializzazione delle socket.\n", stderr);
        return EXIT_FAILURE;
    }

    status = read_line("Hostname del server: ", host, sizeof(host));
    if (status != 1) {
        fputs("Hostname non valido.\n", stderr);
        network_cleanup();
        return EXIT_FAILURE;
    }
    if (host[0] == '\0') {
        strcpy(host, DEFAULT_SERVER_HOST);
    }
    if (read_line("Porta del server: ", port, sizeof(port)) != 1 || !valid_port(port)) {
        fputs("Porta non valida (usa un valore da 1 a 65535).\n", stderr);
        network_cleanup();
        return EXIT_FAILURE;
    }

    server_socket = connect_udp(host, port);
    if (server_socket == INVALID_SOCKET_VALUE) {
        fprintf(stderr, "Impossibile risolvere o contattare l'host %s.\n", host);
        network_cleanup();
        return EXIT_FAILURE;
    }

    if (!send_datagram(server_socket, HANDSHAKE, sizeof(HANDSHAKE) - 1)) {
        fputs("Errore nell'invio del messaggio iniziale.\n", stderr);
        close_socket(server_socket);
        network_cleanup();
        return EXIT_FAILURE;
    }

    status = receive_datagram(server_socket, response, sizeof(response) - 1);
    if (status != 2 || memcmp(response, "OK", 2) != 0) {
        fputs("Risposta iniziale del server non valida o assente.\n", stderr);
        close_socket(server_socket);
        network_cleanup();
        return EXIT_FAILURE;
    }
    puts("OK");

    for (;;) {
        size_t length;
        int count;
        int found_vowel = 0;
        size_t i;

        status = read_line("Stringa alfanumerica (vuota per terminare): ",
                           input, sizeof(input));
        if (status == 0) break;
        if (status < 0) {
            printf("Stringa troppo lunga (massimo %d caratteri).\n", MAX_TEXT_SIZE);
            continue;
        }
        if (input[0] == '\0') {
            (void)send_datagram(server_socket, input, 0);
            break;
        }
        if (!is_alphanumeric_string(input)) {
            puts("Inserisci solo caratteri alfanumerici.");
            continue;
        }

        length = strlen(input);
        if (!send_datagram(server_socket, input, length)) {
            fputs("Errore nell'invio della stringa.\n", stderr);
            break;
        }
        count = receive_datagram(server_socket, response, sizeof(response) - 1);
        if (count < 0 || (size_t)count != length) {
            fputs("Risposta UDP assente o di lunghezza non valida.\n", stderr);
            break;
        }
        response[count] = '\0';

        printf("Vocali maiuscole ricevute: ");
        for (i = 0; i < (size_t)count; ++i) {
            if (is_vowel((unsigned char)response[i])) {
                putchar(response[i]);
                found_vowel = 1;
            }
        }
        if (!found_vowel) printf("(nessuna)");
        putchar('\n');
    }

    close_socket(server_socket);
    network_cleanup();
    return EXIT_SUCCESS;
}
