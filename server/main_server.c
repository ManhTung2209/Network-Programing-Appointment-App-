#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <pthread.h>

#include "server_logic.h"
#include "cmd_parser.h"
#include "command_router.h"

#define THREAD_RET void*
#define THREAD_ARG void*

#define PORT 5000
#define BUFFER_SIZE 4096

/**
 * Hàm xử lý riêng cho từng Client (Thread function)
 */
THREAD_RET client_handler(THREAD_ARG socket_desc) {
    int sock = *(int*)socket_desc;
    free(socket_desc);
    
    char buffer[BUFFER_SIZE];
    char *response;
    
    // Khởi tạo session riêng cho mỗi kết nối (mỗi thread có stack riêng)
    ClientSession session;
    memset(&session, 0, sizeof(ClientSession));
    session.user_id = 0; // Trạng thái chưa đăng nhập
    session.client_socket = sock; // Lưu socket vào session

    printf("[Server] New client connected. Socket FD: %d\n", sock);

    while (1) {
        memset(buffer, 0, BUFFER_SIZE);
        int read_size = recv(sock, buffer, BUFFER_SIZE, 0);

        // Kiểm tra nếu client ngắt kết nối hoặc có lỗi
        if (read_size <= 0) {
            printf("[Server] Client disconnected. Socket FD: %d\n", sock);
            break;
        }

        // --- LOG REQUEST ---
        // Loại bỏ ký tự xuống dòng nếu có để in log đẹp hơn
        buffer[strcspn(buffer, "\r\n")] = 0;
        
        // FIX: Nếu buffer rỗng (do nhận được ký tự xuống dòng riêng lẻ), bỏ qua để tránh lỗi NoCommand
        if (strlen(buffer) == 0) {
            continue;
        }

        printf("\n[DEBUG] Request from Socket %d: %s\n", sock, buffer);

        // 1. Phân tích lệnh thô thành cấu trúc ParsedCommand
        ParsedCommand pc = parse_client_command(buffer);

        // 2. Định tuyến tới logic xử lý và nhận chuỗi phản hồi (heap-allocated)
        response = route_and_handle_command(&pc, &session);

        // 3. LOG RESPONSE & SEND
        if (response != NULL) {
            // In nội dung phản hồi ra console để Debug
            printf("[DEBUG] Response to Socket %d: %s\n", sock, response);

            // Gửi dữ liệu chính
            send(sock, response, strlen(response), 0);
            // Gửi ký tự kết thúc dòng để Client dễ xử lý (trimmed)
            send(sock, "\n", 1, 0); 
             
            // Giải phóng bộ nhớ chuỗi response đã được malloc trong builder
            free(response); 
        } else {
            printf("[ERROR] Handler returned NULL for command: %s\n", pc.command);
            char *fail_msg = "ERROR|InternalHandlerError\n";
            send(sock, fail_msg, strlen(fail_msg), 0);
        }
        printf("--------------------------------------------------\n");
    }

    // Dọn dẹp session khỏi danh sách online khi ngắt kết nối
    cleanup_session(sock);

    // Đóng socket sau khi kết thúc vòng lặp
    close(sock);
    return 0;
}

int main() {
    int server_fd, client_sock, *new_sock;
    struct sockaddr_in server, client;
    socklen_t c = sizeof(struct sockaddr_in);

    // 2. Nạp toàn bộ dữ liệu từ file vào các cây BST toàn cục 
    printf("[Server] Initializing system data...\n");
    init_server_data(); 

    // 3. Tạo Socket TCP
    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd == -1) {
        perror("[Error] Could not create socket");
        return 1;
    }

    // 4. Cấu hình địa chỉ Server (Listen trên mọi Interface, Port 5000)
    server.sin_family = AF_INET;
    server.sin_addr.s_addr = INADDR_ANY;
    server.sin_port = htons(PORT);

    // 5. Ràng buộc địa chỉ (Bind)
    if (bind(server_fd, (struct sockaddr *)&server, sizeof(server)) < 0) {
        perror("[Error] Bind failed");
        return 1;
    }

    // 6. Lắng nghe kết nối (Tối đa 10 client trong hàng đợi chờ accept)
    listen(server_fd, 10);
    printf("[Server] System ready! Listening on port %d...\n", PORT);

    // Vòng lặp chấp nhận kết nối
    while ((client_sock = accept(server_fd, (struct sockaddr *)&client, &c))) {
        new_sock = malloc(sizeof(int));
        if (new_sock == NULL) {
            perror("[Error] Memory allocation failed for new socket");
            continue;
        }
        *new_sock = client_sock;

        // Tạo luồng (thread) mới để phục vụ Client này độc lập
        pthread_t sniffer_thread;
        if (pthread_create(&sniffer_thread, NULL, client_handler, (void*)new_sock) < 0) {
            perror("[Error] Could not create thread");
            free(new_sock);
        }
        pthread_detach(sniffer_thread);
    }

    return 0;
}