#ifndef JSON_SERVER_H
#define JSON_SERVER_H

#include <stdint.h>


char *implemented_json =  
    "[\r\n"
    "{\"feature\": \"about\", \"URL\": \"/json/about\"},\r\n"
    "{\"feature\": \"quit\", \"URL\": \"/json/quit\"}\r\n"
    "]";

char *about_json = 
    "{\r\n"
    "\"author\": \"Brady Brown\",\r\n"
    "\"email\": \"bbrown65@calpoly.edu\",\r\n"
    "\"major\": \"CPE\"\r\n"
    "}";

char *quit_json = 
    "{\"result\": \"success\"\r\n}";


/* Struct containing state and buffer information for each client */
typedef struct Client_Data {
    char *request;
    char *response;

    uint32_t req_len;
    uint32_t resp_len;
    
    uint32_t req_capacity;
    uint32_t bytes_sent;

    uint32_t quit_after;

} Client_Data;

typedef enum {
    REQ_IMPLEMENTED,
    REQ_ABOUT,
    REQ_QUIT,
    REQ_BAD,            // 400
    REQ_NOT_ALLOWED,    // 405
    REQ_NOT_FOUND       // 404
} Request_Type;


int check_request(Client_Data *client);

void remove_client(struct pollfd *clients, Client_Data *client_data, int i, int *m);

int isIPv6(const char *ip_str);

int build_response(Client_Data *client, Request_Type type);

void server_shutdown(struct pollfd *clients, Client_Data *client_data, int m);
#endif
