#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>

#include "json-server.h"

#define MAX_CLIENTS 25U
#define MIN_CLIENT_STATE_CHUNK 4096U

extern int errno;

int main (int argc, char *argv[]) {
    if (argc > 2) {
        fprintf(stderr, "usage: ./json-server-<OS>-<PROC> [IP_Addr]\r\n");
        return EXIT_FAILURE;
    }
    
    struct addrinfo hints = {0}, *addr;
    int fd, n, m;
    char buf[81];
    struct pollfd clients[MAX_CLIENTS + 1];

     /* NOTE: This program, the "server" will passively wait for other processes
     *       on other computers to connect to it. The server need not know the
     *       clients' addresses or ports, but it does need to bind a socket to
     *       a specific port to which the clients can connect. */
    
    const char *ip;
    if (argc == 2) {
        ip = argv[1];
        hints.ai_family = isIPv6(ip) ? AF_INET6 : AF_INET;
        hints.ai_flags = AI_NUMERICHOST;

    }
    else {
        ip = NULL;
        hints.ai_family = AF_INET;      // Default to IPv4
        hints.ai_flags = AI_PASSIVE;    
    }
     
    hints.ai_socktype = SOCK_STREAM;
    int result = getaddrinfo(ip, "0", &hints, &addr);
    if (result != 0) {
        fprintf(stderr, "getaddrinfo: %s\r\n", gai_strerror(result));
        return EXIT_FAILURE;
    }

    fd = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
    if (fd == -1) {
        perror("socket");
        freeaddrinfo(addr);
        close(fd);
        return EXIT_FAILURE;
    }

    if (bind(fd, addr->ai_addr, addr->ai_addrlen) == -1) {
        perror("bind");
        freeaddrinfo(addr);
        close(fd);
        return EXIT_FAILURE;
    }
    

    if (getsockname(fd, addr->ai_addr, &(addr->ai_addrlen)) != 0) {
        perror("getsockname");
        freeaddrinfo(addr);
        close(fd);
        return EXIT_FAILURE;
    }

    // Find what port the OS assigned & print it
    int port;
    if (addr->ai_family == AF_INET6) {
        struct sockaddr_in6 *local_addr = (struct sockaddr_in6*)addr->ai_addr;
        port = ntohs(local_addr->sin6_port);
    }
    else if (addr->ai_family == AF_INET) {
        struct sockaddr_in *local_addr = (struct sockaddr_in*)addr->ai_addr;
        port = ntohs(local_addr->sin_port);
    }
    else {
        fprintf(stderr, "Unsupported address family\r\n");
        freeaddrinfo(addr);
        close(fd);
        return EXIT_FAILURE;
    }

    printf("HTTP server is using TCP port %d\r\n", port);
    printf("HTTPS server is using TCP port -1\r\n\r\n");
    fflush(stdout);
    



    // TODO: Work on the logic for event driven


    /* NOTE: Then, the server must listen for new connections. This requests
     *       that the OS create a queue of pending connections behind the
     *       scenes. For simplicity, we assume we never accept more than MAX_CLIENTS
     *       clients, which means we need to poll up to MAX_CLIENTS + 1 descriptors. */
    listen(fd, MAX_CLIENTS);
    fcntl(fd, F_SETFL, O_NONBLOCK);
    clients[0].fd = fd;
    clients[0].events = POLLIN;
    m = 1;


    /* Note: It is possible that the network is too busy
     *       to send the entire buffer at once, in which case it is our
     *       responsibility to try to send the rest later. */

     // Event Loop
    while (poll(clients, m, m > 1 ? -1 : 30000)) {
        int i;

        /* NOTE: Since "poll" doesn't know whether or not one client is more
         *       important than another, it only tells us that at least one
         *       client is ready; it doesn't tell us which client is ready. */
        for (i = 0; i < m; i++) {
            if (clients[i].revents & POLLIN) {
                if (i == 0) {
                    /* NOTE: If we cared to know information about the client,
                     *       such as its address, we could pass pointers to
                     *       structures to be populated with that data. */
                    clients[m].fd = accept(clients[i].fd, NULL, NULL);

                    /* MALLOC some memory so we can track the state and contents
                     of the read and write buffers for this new client */
                    // malloc(MIN_CLIENT_STATE_CHUNK);


                    /* NOTE: This creates a new socket connected to the client,
                     *       so that the existing socket remains bound and
                     *       listening for additional connections. */
                    clients[m].events = POLLIN;
                    fcntl(clients[m].fd, F_SETFL, O_NONBLOCK);
                    m++;
                }
                else {
                    // Reading request state. blocking.
                    while ((n = read(clients[i].fd, buf, 80)) > 0) {
                        buf[n] = '\0';
                        printf("%s\n", buf);
                    }

                    /* NOTE: With the client descriptors set to non-blocking,
                     *       there are two ways to break the above loop: either
                     *       the connection is closed or there is no data
                     *       available yet. */
                    if (n == 0 || errno != EAGAIN) {
                        close(clients[i].fd);
                        clients[i] = clients[m - 1];
                        m--;
                        
                    }
                }
            }
        }
    }



    close(fd);
    freeaddrinfo(addr);
    return EXIT_SUCCESS;
}



int isIPv6(const char *ip_str) {
    while (*ip_str != '\0') {
        if (*ip_str == ':') {
            return 1;
        }
        ip_str++;
    } 
    return 0;
}



