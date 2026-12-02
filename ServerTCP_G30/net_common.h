#ifndef NET_COMMON_H
#define NET_COMMON_H

#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET socket_t;
typedef int net_socklen_t;
#define INVALID_SOCKET_VALUE INVALID_SOCKET
#define SOCKET_ERROR_VALUE SOCKET_ERROR
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <errno.h>
typedef int socket_t;
typedef socklen_t net_socklen_t;
#define INVALID_SOCKET_VALUE (-1)
#define SOCKET_ERROR_VALUE (-1)
#endif

#include <stddef.h>

int net_init(void);
void net_cleanup(void);
void close_socket(socket_t socket_fd);
int send_all(socket_t socket_fd, const char *data, size_t length);
int recv_line(socket_t socket_fd, char *buffer, size_t capacity);

#endif
