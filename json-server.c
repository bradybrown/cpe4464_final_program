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
#include <string.h>
#include <signal.h>

#include "smartalloc.h"
#include "json-server.h"

#define MAX_CLIENTS 50U
#define MIN_READ_BUFFER_LEN 40096U

extern int errno;

volatile sig_atomic_t quit_flag = 0;

void handler(int signum) {
    quit_flag = 1;
}


int main (int argc, char *argv[]) {
    if (argc > 2) {
        fprintf(stderr, "usage: ./json-server-<OS>-<PROC> [IP_Addr]\r\n");
        return EXIT_FAILURE;
    }

    signal(SIGINT, handler);
    
    struct addrinfo hints = {0}, *addr;
    int fd, n, m;
    struct pollfd clients[MAX_CLIENTS + 1];

    // NOTE: Idx 0 is listening socket and won't be used
    Client_Data client_data[MAX_CLIENTS + 1];   
    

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
        hints.ai_family = AF_INET6;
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

    if (argc == 1) {
        int ipv6_only = 0;

        if (setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY,
                    &ipv6_only, sizeof(ipv6_only)) == -1) {
            perror("setsockopt IPV6_V6ONLY");
            freeaddrinfo(addr);
            close(fd);
            return EXIT_FAILURE;
        }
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
    while (!quit_flag) {
        if (poll(clients, m, -1) == -1) {
            if (errno == EINTR) {continue;}

            perror("poll");
            break;
        }

        /* NOTE: "poll" only tells us that at least one client is ready; it 
                 doesn't tell us which client is ready. */
        for (int i = 0; i < m; i++) {
            if (clients[i].revents & POLLIN) {
                if (i == 0) {
                    int new_fd = accept(clients[i].fd, NULL, NULL);
                    if (new_fd == -1) {
                        continue;
                    }

                    if (m == MAX_CLIENTS + 1) {
                        // TODO: Add realloc to increase size of array and handle more clients
                        
                        close(new_fd);
                        continue;
                    }

                    /* MALLOC some memory so we can track the state and contents
                     of the read and write buffers for this new client */
                    char *new_req = smartalloc(MIN_READ_BUFFER_LEN, "json-server", __LINE__, 0);
                    if (new_req == NULL) {
                        close(new_fd);
                        continue;
                    }

                    fcntl(new_fd, F_SETFL, O_NONBLOCK);
                    clients[m].fd = new_fd; 
                    clients[m].events = POLLIN;
                    clients[m].revents = 0;

                    // Fill out client data struct
                    client_data[m].request = new_req;
                    client_data[m].req_len = 0;
                    client_data[m].response = NULL;
                    client_data[m].resp_len = 0;
                    client_data[m].req_capacity = MIN_READ_BUFFER_LEN;
                    client_data[m].bytes_sent = 0;
                    client_data[m].quit_after = 0;

                    m++;
                }
                else {
                    /* Client Loop 

                        Server: Read -> Parse -> Create Response -> 
                                Write -> Close Connection
                    */

                    // Client is in the READ state
                    if (clients[i].revents & POLLIN) {
                        n = read(clients[i].fd, 
                            client_data[i].request + client_data[i].req_len, 
                            client_data[i].req_capacity - 1 - client_data[i].req_len);
                        
                        if (n == 0 || (n == -1 && errno != EAGAIN)) {
                            remove_client(clients, client_data, i, &m);
                            i--;
                            continue;
                        }

                        if (n == -1) {
                            continue;
                        }

                        client_data[i].req_len += n;
                        client_data[i].request[client_data[i].req_len] = '\0';

                        char *result = strstr(client_data[i].request, "\r\n\r\n");
                        if (result == NULL) {continue;}

                        // Parse Request & Create Response
                        Request_Type req_type = check_request(&client_data[i]);

                        // Allocate a buffer and put response in it
                        if (build_response(&client_data[i], req_type) == -1) {
                            remove_client(clients, client_data, i, &m);
                            i--;
                            continue;
                        }

                        clients[i].events = POLLOUT;
                    }

                }
            }
            else if (clients[i].revents & POLLOUT) {
                uint32_t b_sent = client_data[i].bytes_sent;
                ssize_t written = write(clients[i].fd, 
                    client_data[i].response + b_sent, 
                    client_data[i].resp_len - b_sent);
                
                if (written < 0) {
                    if (errno == EAGAIN) {continue;}

                    remove_client(clients, client_data, i, &m);
                    i--;
                    continue;
                }


                if (written + b_sent == client_data[i].resp_len) {
                    if (client_data[i].quit_after || quit_flag) {
                        quit_flag = 1;
                        break;
                    }
                    
                    remove_client(clients, client_data, i, &m);
                    i--;
                    continue;
                } 

                client_data[i].bytes_sent += written;
                continue;
            }
        }
    }


    server_shutdown(clients, client_data, m);
    freeaddrinfo(addr);
    return EXIT_SUCCESS;
}


/* Classifies the request line. 

    Should be called only after "\r\n\r\n" has been read.
    Modifies the request buffer by inserting '\0' characters.
*/
int check_request(Client_Data *client) {
    char *req = client->request;
    
    /* Turn the line into multiple strings for <METHOD> <PATH> <VERSION>*/

    // Find the end of the first line. We dont care about the rest of the lines in the request
    char *eol = strstr(req, "\r\n");
    if (eol == NULL) {
        return REQ_BAD;
    }    
    *eol = '\0';
    eol++;

    char *path = strchr(req, ' ');
    if (path == NULL) {
        return REQ_BAD;
    }
    *path = '\0';
    path++;

    char *version = strchr(path, ' ');
    if (version == NULL) {
        return REQ_BAD;
    }
    *version = '\0';
    version++;

    /* Check if the METHOD and VERSION are all valid for this request. */
    if (strcmp(req, "GET") != 0) {
        return REQ_BAD;
    }

    if (strcmp(version, "HTTP/1.1") != 0 && strcmp(version, "HTTP1.1") != 0) {
        return REQ_BAD;
    }
    
    /* Check the PATH for valid request*/
    if (strcmp(path, "/json/implemented.json") == 0) {
        return REQ_IMPLEMENTED;
    }

    if (strcmp(path, "/json/about") == 0) {
        return REQ_ABOUT;
    }

    if (strcmp(path, "/json/quit") == 0) {
        client->quit_after = 1;
        return REQ_QUIT;
    }
    
    return REQ_NOT_FOUND;
}

void remove_client(struct pollfd *clients, Client_Data *client_data, int i, int *m) {
    smartfree(client_data[i].request,"json-server", __LINE__);
    smartfree(client_data[i].response,"json-server", __LINE__);
    
    close(clients[i].fd);
    clients[i] = clients[*m - 1];

    client_data[i] = client_data[*m - 1];
    (*m)--;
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

int build_response(Client_Data *client, Request_Type type) {
    Client_Data *c = client;

    char *status = "200 OK";
    char *content_type = "application/json";
    char *body = "";

    // Create the response based on the request type
    switch (type) {
        case REQ_IMPLEMENTED:
            body = implemented_json;
            break;
        case REQ_ABOUT:
            body = about_json;
            break;
        case REQ_QUIT:
            body = quit_json;
            break;
        
        case REQ_BAD:
            status = "400 Bad Request";
            break;
        case REQ_NOT_ALLOWED:
            status = "405 Method Not Allowed";
            break;
        case REQ_NOT_FOUND:
            status = "404 Not Found";
            break;
    }

    char *format = 
        "HTTP/1.1 %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n"
        "\r\n"
        "%s";

    int len = snprintf(NULL, 0, format, status, content_type, strlen(body), body);
    if (len < 0) {
        return -1;
    }

    c->response = smartalloc(len + 1, "json-server", __LINE__, 0);   // Add 1 for '\0'
    if (c->response == NULL) {
        return -1;
    }

    snprintf(c->response, len + 1, format, status, content_type, strlen(body), body);
    c->resp_len = len;
    c->bytes_sent = 0;
    return 0;
}


void server_shutdown(struct pollfd *clients, Client_Data *client_data, int m) {
    close(clients[0].fd);

    for (int i = 1; i < m; i++) {
        smartfree(client_data[i].request,"json-server", __LINE__);
        smartfree(client_data[i].response,"json-server", __LINE__);
        
        close(clients[i].fd);
    }

    printf("Server exiting cleanly.\n");
}
