#ifndef SERVER_LOGIC_H
#define SERVER_LOGIC_H

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "data_structures.h" 
#include "bst_generic.h"     
#include "cmd_parser.h"      
#include "file_handler.h"    

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int client_socket;              // Socket liên kết với phiên này
    char session_token[MAX_TOKEN_LEN]; // Token xác thực (dạng: TOKEN_xxx)
    int user_id;                    // ID người dùng đang đăng nhập (0 nếu chưa đăng nhập)
    char role[MAX_ROLE_LEN];        // Vai trò của người dùng (Teacher/Student)
    struct tnode *user_node;        // Con trỏ nhanh đến UserData trong BST
} ClientSession;

// Cấu trúc thông báo (Mới)
typedef struct {
    int user_id;            // Người nhận
    char message[512];      // Nội dung
    time_t created_at;      // Thời gian tạo
    int is_read;            // Trạng thái đọc (0: chưa, 1: rồi)
} Notification;

// Khai báo các BST toàn cục (ĐÃ BỎ g_meetings_tree và g_groups_tree)
extern struct tree *g_users_tree;
extern struct tree *g_slots_tree;
extern struct tree *g_bookings_tree;

// Khai báo các ID tự tăng toàn cục (ĐÃ BỎ g_next_meeting_id và g_next_group_id)
extern int g_next_user_id;
extern int g_next_slot_id;
extern int g_next_booking_id;

void save_notification(int user_id, const char *message); // Lưu thông báo vào file
void init_server_data();

char* handle_get_notifications(int user_id); // Lấy thông báo chưa đọc
void generate_token(char *token, size_t max_len);

char* route_and_handle_command(const ParsedCommand *pc, ClientSession *session);
void format_datetime_range(time_t start, time_t end, char *out_buf, size_t buf_len);

// --- Authentication ---
char* handle_register(const char args[MAX_ARGS][MAX_ARG_LEN]);
char* handle_login(const char args[MAX_ARGS][MAX_ARG_LEN], ClientSession *session);
char* handle_logout(ClientSession *session);
void cleanup_session(int socket_fd); // Gọi khi ngắt kết nối

// --- Teacher Functions (Quản lý Lịch & Biên bản) ---
char* handle_init_slot(const char args[MAX_ARGS][MAX_ARG_LEN], int teacher_id);
char* handle_get_slot(const char args[MAX_ARGS][MAX_ARG_LEN]); // Lấy chi tiết Slot
char* handle_mod_slot(const char args[MAX_ARGS][MAX_ARG_LEN], int teacher_id);
char* handle_day_booked(const char args[MAX_ARGS][MAX_ARG_LEN], int teacher_id);
char* handle_send_note(const char args[MAX_ARGS][MAX_ARG_LEN], int teacher_id); // Ghi biên bản vào Booking
char* handle_get_history(int user_id, const char *role); // Lấy lịch sử từ Booking (status=1)
 
// --- Student Functions (Đặt lịch) ---
char* handle_get_teacher();
char* handle_free_schedule(const char args[MAX_ARGS][MAX_ARG_LEN]);
char* handle_book_slot(const char args[MAX_ARGS][MAX_ARG_LEN], int student_id);
char* handle_get_booking(const char args[MAX_ARGS][MAX_ARG_LEN]);
char* handle_cancel_book(const char args[MAX_ARGS][MAX_ARG_LEN], int user_id);
char* handle_week_schedule(const char args[MAX_ARGS][MAX_ARG_LEN], int user_id, const char *role);

#ifdef __cplusplus
}
#endif

#endif // SERVER_LOGIC_H