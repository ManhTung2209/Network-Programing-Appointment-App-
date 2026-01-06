#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "network_client.h"
#include "cmd_parser.h"
#include "client_ui.h" // Thêm header UI
#include <pthread.h>

#define THREAD_RET void*
#define THREAD_ARG void*


#define SERVER_IP "127.0.0.1"
#define SERVER_PORT 5000
#define BUF_SIZE 4096

int g_sock = -1;
int g_running = 1;

// --- Luồng nhận tin (Receiver Thread) ---
// Nhiệm vụ: Luôn lắng nghe server và in ra màn hình bất cứ khi nào có tin
THREAD_RET receive_handler(THREAD_ARG arg) {
    char buffer[BUF_SIZE];
    while (g_running) {
        memset(buffer, 0, BUF_SIZE);
        int len = receive_data(g_sock, buffer, BUF_SIZE - 1);
        
        if (len <= 0) {
            printf("\n[System] Disconnected from server.\n");
            g_running = 0;
            break;
        }

        // Sử dụng hàm hiển thị của UI module
        ui_print_response(buffer);
    }
    return 0;
}

int main() {
    // 2. Kết nối Server
    printf("Connecting to %s:%d...\n", SERVER_IP, SERVER_PORT);
    g_sock = connect_to_server(SERVER_IP, SERVER_PORT);
    
    if (g_sock == -1) {
        printf("Connection failed!\n");
        return 1;
    }
    printf("Connected to server!\n");

    // 3. Tạo luồng nhận tin riêng biệt
    pthread_t recv_thread;
    if (pthread_create(&recv_thread, NULL, receive_handler, NULL) != 0) {
        printf("Failed to create receive thread.\n");
        return 1;
    }

    // 4. Chuyển quyền điều khiển cho UI Loop
    ui_input_loop(g_sock);

    // Dọn dẹp
    g_running = 0; // Dừng luồng nhận tin
    close_connection(g_sock);

    
    return 0;
}