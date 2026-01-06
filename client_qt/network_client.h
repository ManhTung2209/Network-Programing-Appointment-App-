#ifndef NETWORK_CLIENT_H
#define NETWORK_CLIENT_H


#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <stdio.h>

int connect_to_server(const char *host, int port);
int send_data(int sock, const char *data);
int receive_data(int sock, char *buffer, int size);
void close_connection(int sock);

#endif