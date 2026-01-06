#include "network_client.h"
#include <stdlib.h>
#include <string.h>


int connect_to_server(const char *host, int port) {
    int sock = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (sock == -1) return -1;

    struct sockaddr_in serv_addr;
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(port);
    
    // Chuyển đổi địa chỉ IP từ chuỗi sang dạng network binary.
    // inet_pton an toàn và hiện đại hơn inet_addr.
    if (inet_pton(AF_INET, host, &serv_addr.sin_addr) <= 0) {
        perror("Invalid address/ Address not supported");
        return -1;
    }

    if (connect(sock, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("Connection Failed");
        return -1;
    }
    return sock;
}

int send_data(int sock, const char *data) {
    size_t len = strlen(data);
    char *packet = (char*)malloc(len + 2); // +1 cho \n, +1 cho \0
    if (!packet) return -1;
    
    strcpy(packet, data);
    strcat(packet, "\n");
    
    int res = send(sock, packet, len + 1, 0);
    free(packet);
    
    if (res < 0) return -1;
    return 0;
}

int receive_data(int sock, char *buffer, int size) {
    return recv(sock, buffer, size, 0);
}

void close_connection(int sock) {
    close(sock);
}