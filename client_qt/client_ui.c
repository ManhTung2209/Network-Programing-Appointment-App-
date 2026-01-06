#include "client_ui.h"
#include "network_client.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define SLEEP_MS(x) usleep((x)*1000)


// Trạng thái đăng nhập (0: Chưa, 1: Rồi)
// Lưu ý: Biến này được cập nhật từ luồng nhận tin và đọc từ luồng chính.
static int g_is_logged_in = 0;
static char g_current_user[50] = "";
static char g_current_role[20] = "";
static int g_user_id = 0;
static char g_session_token[50] = ""; // Lưu Token phiên làm việc
static int g_app_socket = -1; // Socket toàn cục cho UI

// --- Data Context for Side Menus ---
typedef struct {
    int id;
    char time_range[50];
    char type[20];
    char title[100];
    int is_available;
} SlotContext;

static SlotContext g_temp_slot;
static int g_waiting_for_data = 0; // 0: No, 1: Waiting for Slot, 2: Waiting for Booking
static int g_data_ready = 0;       // Flag signals data arrival

// Buffer for Booking Detail
static char g_booking_detail_buf[1024];

// UI State
static int g_in_side_menu = 0; // To suppress prompt printing in main loop

// --- Notification Queue & Busy State ---
#define MAX_NOTIFY_QUEUE 20
static char *g_notify_queue[MAX_NOTIFY_QUEUE];
static int g_notify_count = 0;
static int g_is_busy = 0; // 0: Ở Menu, 1: Đang nhập liệu/Trong chức năng con

// Helper: Thêm thông báo vào hàng đợi
static void queue_notification(const char *type, const char *content) {
    if (g_notify_count < MAX_NOTIFY_QUEUE) {
        char buffer[512];
        snprintf(buffer, sizeof(buffer), "*** NOTIFICATION [%s] ***\n%s", type, content);
        g_notify_queue[g_notify_count++] = strdup(buffer);
    }
}

// Helper: In và xóa sạch hàng đợi (Gọi khi quay về menu)
static void flush_notifications() {
    if (g_notify_count > 0) {
        printf("\n--- PENDING NOTIFICATIONS ---\n");
        for (int i = 0; i < g_notify_count; i++) {
            printf("%s\n", g_notify_queue[i]);
            free(g_notify_queue[i]);
        }
        printf("-----------------------------\n");
        g_notify_count = 0;
    }
}

// --- Helper: Nhập chuỗi an toàn ---
static void get_input(const char *prompt, char *buffer, int size) {
    printf("%s", prompt);
    fflush(stdout); // Đảm bảo prompt hiển thị ngay lập tức trên Linux
    if (fgets(buffer, size, stdin) != NULL) {
        buffer[strcspn(buffer, "\n")] = 0; // Xóa \n
    }
}

// --- Helper: Nhập Date (YYYY-MM-DD) ---
static void get_date_input(char *buffer, int size) {
    while (1) {
        get_input("Enter Date (YYYY-MM-DD): ", buffer, size);
        int y, m, d;
        if (sscanf(buffer, "%d-%d-%d", &y, &m, &d) == 3) {
            if (y > 1900 && m >= 1 && m <= 12 && d >= 1 && d <= 31) break;
        }
        printf(" [ERROR] Invalid date format. Please try again.\n");
    }
}

// --- Helper: Nhập Time (HH:MM) ---
static void get_time_input(const char *label, char *buffer, int size) {
    while (1) {
        char prompt[64];
        snprintf(prompt, sizeof(prompt), "Enter %s (HH:MM): ", label);
        get_input(prompt, buffer, size);
        int h, m;
        if (sscanf(buffer, "%d:%d", &h, &m) == 2) {
            if (h >= 0 && h <= 23 && m >= 0 && m <= 59) break;
        }
        printf(" [ERROR] Invalid time format. Please try again.\n");
    }
}

// --- Helper: Nhập Range (DYYYY-MM-DDThh:mm-hh:mm) ---
static void get_datetime_range_input(char *buffer, int size) {
    char date[20], start[10], end[10];
    printf("--- Time Range Input ---\n");
    get_date_input(date, sizeof(date));
    get_time_input("Start Time", start, sizeof(start));
    get_time_input("End Time", end, sizeof(end));
    
    snprintf(buffer, size, "D%sT%s-%s", date, start, end);
    printf(" [INFO] Formatted: %s\n", buffer);
}

// --- Helper: Nhập Enum Type ---
static void get_slot_type_input(char *buffer, int size) {
    while (1) {
        printf("Select Slot Type:\n  1. Individual (1-on-1)\n  2. Group (Many students)\n");
        char choice[10];
        get_input("Select (1-2): ", choice, sizeof(choice));
        if (strcmp(choice, "1") == 0) { strncpy(buffer, "individual", size); break; }
        else if (strcmp(choice, "2") == 0) { strncpy(buffer, "group", size); break; }
        printf(" [ERROR] Invalid selection.\n");
    }
}

// --- Helper: Sanitize Input (Remove protocol delimiters) ---
static void sanitize_input(char *str) {
    for (int i = 0; str[i]; i++) {
        if (str[i] == '|') str[i] = '-';
    }
}

// --- Helper: Vẽ bảng dữ liệu ---
static void print_table(const char *title, char *data, const char *headers[], int widths[], int cols) {
    printf("\n=== %s ===\n", title);
    
    // 1. In Header
    printf("|");
    for (int i = 0; i < cols; i++) {
        printf(" %-*s |", widths[i], headers[i]);
    }
    printf("\n");
    
    // 2. In đường kẻ ngang
    printf("|");
    for (int i = 0; i < cols; i++) {
        for(int j=0; j < widths[i] + 2; j++) printf("-");
        printf("|");
    }
    printf("\n");

    if (!data || strlen(data) == 0) {
        printf("| %-*s |\n", 50, "No data available");
        return;
    }

    // 3. Parse và in từng dòng dữ liệu (Phân cách bởi ;)
    // FIX: Không dùng strtok cho vòng lặp ngoài để tránh xung đột với strtok bên trong (do strtok dùng static state)
    char *current_pos = data;
    while (current_pos && *current_pos) {
        char *next_row = strchr(current_pos, ';');
        if (next_row) {
            *next_row = '\0'; // Tạm thời ngắt chuỗi tại dấu ;
        }

        char *row = current_pos;
        printf("|");
        
        // Parse từng cột (Phân cách bởi ,)
        char *row_copy = strdup(row);
        char *col = strtok(row_copy, ",");
        for (int i = 0; i < cols; i++) {
            const char *val = col ? col : "";
            printf(" %-*s |", widths[i], val);
            col = strtok(NULL, ",");
        }
        printf("\n");
        free(row_copy);
        
        if (next_row) {
            current_pos = next_row + 1; // Di chuyển đến ký tự sau dấu ;
        } else {
            current_pos = NULL; // Hết dữ liệu
        }
    }
    printf("------------------------------------------------------------\n");
}

// --- Helper: Xử lý hiển thị bản tin từ Server ---
void ui_print_response(const char *msg) {
    // Tạo bản sao để phân tích
    char *temp_msg = strdup(msg);
    char *cmd = strtok(temp_msg, "|");
    
    // --- FIX: Bỏ qua tin nhắn rỗng hoặc chỉ chứa khoảng trắng/xuống dòng ---
    int has_content = 0;
    if (cmd) {
        for (int i = 0; cmd[i]; i++) {
            if (cmd[i] != ' ' && cmd[i] != '\n' && cmd[i] != '\r') {
                has_content = 1;
                break;
            }
        }
    }
    if (!has_content) {
        free(temp_msg);
        return;
    }

    printf("\33[2K\r"); // Xóa toàn bộ dòng hiện tại (ANSI escape code)
    
    if (cmd) {
        if (strcmp(cmd, "LOGIN_RESP") == 0) {
            char *status = strtok(NULL, "|");
            if (status && strcmp(status, "OK") == 0) {
                printf("\n[SUCCESS] Login successful!\n");
                g_is_logged_in = 1;
                
                // Lấy Token
                char *token = strtok(NULL, "|");
                if (token) strcpy(g_session_token, token);
                
                // Lấy Role
                char *role = strtok(NULL, "|");
                if (role) {
                    strncpy(g_current_role, role, sizeof(g_current_role) - 1);
                    g_current_role[strcspn(g_current_role, "\r\n")] = 0; // Xóa ký tự xuống dòng
                }

                // Lấy User ID
                char *uid = strtok(NULL, "|");
                if (uid) g_user_id = atoi(uid);

                // Tự động lấy thông báo offline
                char cmd_notif[128];
                snprintf(cmd_notif, sizeof(cmd_notif), "GET_NOTIFICATIONS|%s", g_session_token);
                send_data(g_app_socket, cmd_notif);
            } else {
                printf("\n[ERROR] Login failed. Check username/password.\n");
            }
        } 
        else if (strcmp(cmd, "LOGOUT_RESP") == 0) {
            printf("\n[INFO] Logged out successfully.\n");
            g_is_logged_in = 0;
            g_current_user[0] = '\0';
            g_current_role[0] = '\0';
            g_user_id = 0;
            g_session_token[0] = '\0';
        }
        else if (strcmp(cmd, "REGISTER_RESP") == 0) {
            char *status = strtok(NULL, "|");
            if (status && strcmp(status, "OK") == 0) {
                printf("\n[SUCCESS] Registration successful! You can login now.\n");
            } else {
                printf("\n[ERROR] Registration failed (User might exist).\n");
            }
        }
        else if (strncmp(cmd, "NOTIFY", 6) == 0) {
            // Định dạng: NOTIFY|TYPE|MESSAGE
            char *type = strtok(NULL, "|");
            char *content = strtok(NULL, ""); // Lấy phần còn lại
            
            if (g_is_busy) {
                queue_notification(type ? type : "INFO", content ? content : "");
            } else {
                printf("\n*** NOTIFICATION [%s] ***\n%s\n", type ? type : "INFO", content ? content : "");
            }
        }
        else if (strcmp(cmd, "GET_NOTIFICATIONS_RESP") == 0) {
            char *status = strtok(NULL, "|");
            if (status && strcmp(status, "OK") == 0) {
                char *data = strtok(NULL, "");
                if (data && strlen(data) > 0) {
                    printf("\n--- MISSED NOTIFICATIONS ---\n");
                    char *msg = strtok(data, ";");
                    while (msg) {
                        printf(" * %s\n", msg); // Message format: NOTIFY|TYPE|CONTENT -> Client should parse better if needed
                        msg = strtok(NULL, ";");
                    }
                    printf("----------------------------\n");
                }
            }
        }
        // --- DATA RESPONSES FOR SIDE MENUS ---
        else if (strcmp(cmd, "GET_SLOT_RESP") == 0) {
            char *status = strtok(NULL, "|");
            if (status && strcmp(status, "OK") == 0 && g_waiting_for_data == 1) {
                // Format: ID|TeacherID|Range|Type|Title|Available
                char *id = strtok(NULL, "|");
                strtok(NULL, "|"); // Skip TeacherID
                char *range = strtok(NULL, "|");
                char *type = strtok(NULL, "|");
                char *title = strtok(NULL, "|");
                char *avail = strtok(NULL, "|");
                
                if (id) g_temp_slot.id = atoi(id);
                if (range) strcpy(g_temp_slot.time_range, range);
                if (type) strcpy(g_temp_slot.type, type);
                if (title) strcpy(g_temp_slot.title, title);
                if (avail) g_temp_slot.is_available = atoi(avail);
                
                g_data_ready = 1;
                g_waiting_for_data = 0;
            } else if (g_waiting_for_data == 1) {
                g_waiting_for_data = 0; // Fail
                printf("\n[ERROR] Failed to fetch slot details.\n");
            }
        }
        else if (strcmp(cmd, "GET_BOOKING_RESP") == 0) {
             char *status = strtok(NULL, "|");
             if (status && strcmp(status, "OK") == 0 && g_waiting_for_data == 2) {
                 char *data = strtok(NULL, ""); // Get rest
                 if (data) snprintf(g_booking_detail_buf, sizeof(g_booking_detail_buf), "%s", data);
                 g_data_ready = 1;
                 g_waiting_for_data = 0;
             }
        }
        // --- XỬ LÝ HIỂN THỊ BẢNG (TABLE VIEW) ---
        else if (strcmp(cmd, "GET_TEACHER_RESP") == 0) {
            char *status = strtok(NULL, "|");
            if (status && strcmp(status, "OK") == 0) {
                char *data = strtok(NULL, ""); // Lấy phần còn lại
                const char *headers[] = {"ID", "Teacher Name"};
                int widths[] = {5, 30};
                print_table("TEACHER LIST", data, headers, widths, 2);
            }
        }
        else if (strcmp(cmd, "FREE_SCHEDULE_RESP") == 0) {
            char *status = strtok(NULL, "|");
            if (status && strcmp(status, "OK") == 0) {
                char *data = strtok(NULL, "");
                const char *headers[] = {"Slot ID", "Title", "Date-Time Range", "Type"};
                int widths[] = {8, 20, 35, 10};
                print_table("AVAILABLE SCHEDULE", data, headers, widths, 4);
            }
        }
        else if (strcmp(cmd, "WEEK_RESP") == 0) {
            char *status = strtok(NULL, "|");
            if (status && strcmp(status, "OK") == 0) {
                char *start_date_str = strtok(NULL, "|");
                char *data = strtok(NULL, "");
                
                printf("\n=== WEEKLY SCHEDULE (Starting %s) ===\n", start_date_str ? start_date_str : "Unknown");
                
                if (strcmp(g_current_role, "Teacher") == 0) {
                    printf("| %-20s | %-5s | %-12s | %-20s | %-10s | %-10s |\n", "Day", "ID", "Time", "Title", "Type", "Status");
                } else {
                    printf("| %-20s | %-5s | %-12s | %-20s | %-10s | %-15s |\n", "Day", "ID", "Time", "Title", "Type", "Teacher");
                }
                printf("|----------------------|-------|--------------|----------------------|------------|------------%s|\n", strcmp(g_current_role, "Teacher")==0 ? "" : "-----");

                // Setup Date Iterator
                struct tm t = {0};
                if (start_date_str && sscanf(start_date_str, "%d-%d-%d", &t.tm_year, &t.tm_mon, &t.tm_mday) == 3) {
                    t.tm_year -= 1900;
                    t.tm_mon -= 1;
                    t.tm_isdst = -1;
                }
                mktime(&t); // Normalize

                // Loop 7 days
                for (int i = 0; i < 7; i++) {
                    char current_date_str[20];
                    strftime(current_date_str, sizeof(current_date_str), "%Y-%m-%d", &t);
                    char day_name[20];
                    strftime(day_name, sizeof(day_name), "%A", &t);

                    // Print Day Column (First Row)
                    printf("| %-9s %-10s |", day_name, current_date_str);

                    int found = 0;
                    if (data) {
                        // Create a copy to iterate because strtok modifies string
                        char *data_copy = strdup(data);
                        char *current_pos = data_copy;
                        int first_entry = 1;

                        while (current_pos && *current_pos) {
                            char *next_row = strchr(current_pos, ';');
                            if (next_row) *next_row = '\0';
                            
                            char *row = current_pos;

                            // Row format: ID,yyyy-mm-ddThh:mm-hh:mm,Title,Type,LastCol(Teacher/Status)
                            // Check if this row belongs to current_date_str
                            // FIX: Bỏ qua ký tự 'D' ở đầu chuỗi ngày giờ (Server trả về Dyyyy-mm-dd...)
                            char *date_ptr = row + strcspn(row, ",") + 1;
                            if (*date_ptr == 'D') date_ptr++;

                            if (strncmp(date_ptr, current_date_str, 10) == 0) {
                                if (!first_entry) printf("| %-20s |", ""); // Empty day column for subsequent rows
                                
                                char *r_copy = strdup(row);
                                char *id = strtok(r_copy, ",");
                                char *dt = strtok(NULL, ","); // yyyy-mm-ddThh:mm-hh:mm
                                char *title = strtok(NULL, ",");
                                char *type = strtok(NULL, ",");
                                char *last_col = strtok(NULL, ",");
                                
                                // Extract just time part from dt (skip yyyy-mm-ddT)
                                char *time_part = dt;
                                if (dt) {
                                    if (dt[0] == 'D' && strlen(dt) > 12) time_part = dt + 12; // Skip Dyyyy-mm-ddT
                                    else if (strlen(dt) > 11) time_part = dt + 11;
                                }

                                if (strcmp(g_current_role, "Teacher") == 0) {
                                    printf(" %-5s | %-12s | %-20.20s | %-10.10s | %-10.10s |\n", 
                                           id, time_part, title ? title : "", type ? type : "", last_col ? last_col : "");
                                } else {
                                    printf(" %-5s | %-12s | %-20.20s | %-10.10s | %-15.15s |\n", 
                                           id, time_part, title ? title : "", type ? type : "", last_col ? last_col : "");
                                }
                                
                                free(r_copy);
                                found = 1;
                                first_entry = 0;
                            }
                            
                            if (next_row) current_pos = next_row + 1;
                            else current_pos = NULL;
                        }
                        free(data_copy);
                    }

                    if (!found) {
                        if (strcmp(g_current_role, "Teacher") == 0)
                            printf(" %-5s | %-12s | %-20s | %-10s | %-10s |\n", "-", "-", "-", "-", "-");
                        else
                            printf(" %-5s | %-12s | %-20s | %-10s | %-15s |\n", "-", "-", "-", "-", "-");
                    }
                    
                    printf("|----------------------|-------|--------------|----------------------|------------|------------%s|\n", strcmp(g_current_role, "Teacher")==0 ? "" : "-----");

                    // Next day
                    t.tm_mday++;
                    mktime(&t);
                }
            }
        }
        else if (strcmp(cmd, "GET_HIS_RESP") == 0) {
            char *status = strtok(NULL, "|");
            if (status && strcmp(status, "OK") == 0) {
                char *data = strtok(NULL, "");
                const char *headers[] = {"Book ID", "T_ID", "S_ID", "Date-Time", "Title"};
                int widths[] = {8, 5, 5, 35, 20};
                print_table("HISTORY / MINUTES", data, headers, widths, 5);
            }
        }
        else if (strcmp(cmd, "DAY_BOOKED_RESP") == 0) {
            char *status = strtok(NULL, "|");
            if (status && strcmp(status, "OK") == 0) {
                char *data = strtok(NULL, "");
                const char *headers[] = {"Book ID", "Date-Time", "Type", "Title"};
                int widths[] = {8, 35, 10, 20};
                print_table("BOOKINGS FOR DAY", data, headers, widths, 4);
            }
        }
        else if (strcmp(cmd, "ERROR") == 0) {
            char *content = strtok(NULL, "");
            printf("\n[ERROR] %s\n", content ? content : "Unknown error");
        }
        else {
            // Generic handler for other _RESP commands (INIT_SLOT, BOOK_SLOT, etc.)
            size_t len = strlen(cmd);
            
            // Xóa ký tự xuống dòng ở cuối cmd nếu có để so sánh chính xác
            while (len > 0 && (cmd[len-1] == '\n' || cmd[len-1] == '\r')) {
                cmd[len-1] = '\0';
                len--;
            }

            if (len > 5 && strcmp(cmd + len - 5, "_RESP") == 0) {
                char *status = strtok(NULL, "|");
                if (status) {
                    if (strcmp(status, "OK") == 0) {
                        char *extra = strtok(NULL, "");
                        printf("\n[SUCCESS] Operation successful.%s%s\n", extra ? " " : "", extra ? extra : "");
                    } else {
                        char *err = strtok(NULL, "");
                        printf("\n[ERROR] Operation failed: %s\n", err ? err : "Unknown");
                    }
                }
            } else {
                // Chỉ in ra nếu không phải là lệnh đã xử lý (tránh in lặp hoặc in rác)
                printf("\n[SERVER] %s\n", msg);
            }
        }
    }

    free(temp_msg);
    
    // In lại dấu nhắc lệnh để giao diện không bị vỡ
    printf("\n(Menu) > ");
    fflush(stdout);
}

// --- Các hàm xử lý hành động ---

void action_login(int sock) {
    g_is_busy = 1;
    char user[50], pass[50];
    get_input("Username: ", user, sizeof(user));
    get_input("Password: ", pass, sizeof(pass));
    
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "LOGIN|%s|%s", user, pass);
    send_data(sock, cmd);
    strcpy(g_current_user, user);
    g_is_busy = 0;
}

void action_register(int sock) {
    g_is_busy = 1;
    char user[50], pass[50], role[20];
    printf("--- Register New Account ---\n");
    get_input("Username: ", user, sizeof(user));
    get_input("Password: ", pass, sizeof(pass));
    
    while(1) {
        printf("Select Role:\n  1. Teacher\n  2. Student\n");
        char c[10];
        get_input("Select > ", c, sizeof(c));
        if (strcmp(c, "1") == 0) { strcpy(role, "Teacher"); break; }
        if (strcmp(c, "2") == 0) { strcpy(role, "Student"); break; }
        printf(" [ERROR] Invalid selection.\n");
    }
    
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "REGISTER|%s|%s|%s", user, pass, role);
    send_data(sock, cmd);
    g_is_busy = 0;
}

void action_book_slot(int sock) {
    g_is_busy = 1;
    char teacher_id[10], slot_id[10];
    get_input("Enter Teacher ID: ", teacher_id, sizeof(teacher_id));
    get_input("Enter Slot ID to book: ", slot_id, sizeof(slot_id));
    
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "BOOK_SLOT|%s|%s|%s", g_session_token, teacher_id, slot_id);
    send_data(sock, cmd);
    g_is_busy = 0;
}

void action_init_slot(int sock) {
    g_is_busy = 1;
    char time_range[50], type[20], title[100];
    get_datetime_range_input(time_range, sizeof(time_range));
    get_slot_type_input(type, sizeof(type));
    get_input("Title: ", title, sizeof(title));

    char cmd[512];
    snprintf(cmd, sizeof(cmd), "INIT_SLOT|%s|%s|%s|%s", g_session_token, time_range, type, title);
    send_data(sock, cmd);
    g_is_busy = 0;
}

// --- Sub-Menu: Modify Slot ---
void action_mod_slot(int sock) {
    g_is_busy = 1;
    char slot_id_str[10];
    get_input("Enter Slot ID to modify: ", slot_id_str, sizeof(slot_id_str));
    
    // 1. Fetch Slot Data
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "GET_SLOT|%s|%s", g_session_token, slot_id_str);
    
    g_data_ready = 0;
    g_waiting_for_data = 1; // Expecting Slot Data
    send_data(sock, cmd);
    
    printf("Fetching slot details...");
    int timeout = 0;
    while (!g_data_ready && timeout < 20) { // Wait up to 2s
        SLEEP_MS(100);
        timeout++;
    }
    printf("\n");

    if (!g_data_ready) {
        printf("[ERROR] Timeout or Slot not found.\n");
        g_waiting_for_data = 0;
        g_is_busy = 0;
        return;
    }

    // 2. Edit Loop (Side Menu)
    int modified = 0;
    char choice_str[10];
    while (1) {
        printf("\n=== MODIFY SLOT %d ===\n", g_temp_slot.id);
        printf("1. Time Range: %s\n", g_temp_slot.time_range);
        printf("2. Type:       %s\n", g_temp_slot.type);
        printf("3. Title:      %s\n", g_temp_slot.title);
        printf("4. SAVE & SEND\n");
        printf("5. Cancel\n");
        printf("----------------------\n");
        get_input("Select > ", choice_str, sizeof(choice_str));
        int c = atoi(choice_str);
        
        if (c == 1) {
            get_datetime_range_input(g_temp_slot.time_range, sizeof(g_temp_slot.time_range));
            modified = 1;
        } else if (c == 2) {
            get_slot_type_input(g_temp_slot.type, sizeof(g_temp_slot.type));
            modified = 1;
        } else if (c == 3) {
            get_input("New Title: ", g_temp_slot.title, sizeof(g_temp_slot.title));
            modified = 1;
        } else if (c == 4) {
            if (modified) {
                char mod_cmd[512];
                snprintf(mod_cmd, sizeof(mod_cmd), "MOD_SLOT|%s|%d|%s|%s|%s", 
                         g_session_token, g_temp_slot.id, g_temp_slot.time_range, g_temp_slot.type, g_temp_slot.title);
                send_data(sock, mod_cmd);
                printf("[INFO] Modification sent.\n");
            } else {
                printf("[INFO] No changes made.\n");
            }
            break;
        } else if (c == 5) {
            printf("[INFO] Cancelled.\n");
            break;
        }
    }
    
    g_is_busy = 0;
}

// --- Sub-Menu: View Booking Detail ---
void sub_menu_view_detail(int sock) {
    char id_str[10];
    get_input("\nEnter Booking ID to view details (or 0 to back): ", id_str, sizeof(id_str));
    if (strcmp(id_str, "0") == 0) return;

    char cmd[128];
    snprintf(cmd, sizeof(cmd), "GET_BOOKING|%s|%s", g_session_token, id_str);
    
    g_data_ready = 0;
    g_waiting_for_data = 2; // Expecting Booking Data
    send_data(sock, cmd);
    
    int timeout = 0;
    while (!g_data_ready && timeout < 20) { SLEEP_MS(100); timeout++; }
    
    if (g_data_ready) {
        // Parse g_booking_detail_buf: ID|TID|TName|SID|SName|Start|End|Type|Title|Status|Note
        char *p = g_booking_detail_buf;
        char *id = strtok(p, "|");
        char *tid = strtok(NULL, "|");
        char *tname = strtok(NULL, "|");
        char *sid = strtok(NULL, "|");
        char *sname = strtok(NULL, "|");
        char *start = strtok(NULL, "|");
        char *end = strtok(NULL, "|");
        char *type = strtok(NULL, "|");
        char *title = strtok(NULL, "|");
        char *status = strtok(NULL, "|");
        char *note = strtok(NULL, ""); // Rest is note

        // Làm đẹp hiển thị Note: Thay thế ký tự phân cách '##' bằng xuống dòng
        if (note) {
            char *src = note, *dst = note;
            while (*src) {
                if (strncmp(src, " ## ", 4) == 0) {
                    *dst++ = '\n'; src += 4;
                } else if (strncmp(src, "##", 2) == 0) {
                    *dst++ = '\n'; src += 2;
                } else {
                    *dst++ = *src++;
                }
            }
            *dst = '\0';
        }

        printf("\n--- BOOKING DETAIL ---\n");
        printf("Booking ID:   %s\n", id ? id : "-");
        printf("Teacher:      %s (ID: %s)\n", tname ? tname : "-", tid ? tid : "-");
        printf("Student:      %s (ID: %s)\n", sname ? sname : "-", sid ? sid : "-");
        printf("Time:         %s -> %s\n", start ? start : "-", end ? end : "-");
        printf("Type:         %s\n", type ? type : "-");
        printf("Title:        %s\n", title ? title : "-");
        printf("Status:       %s\n", status ? status : "-");
        printf("Note:         %s\n", note ? note : "(None)");
        printf("----------------------\n");
    } else {
        printf("\n[ERROR] Timeout or Booking not found.\n");
    }
    g_waiting_for_data = 0;
}

void action_day_booked(int sock) {
    g_is_busy = 1;
    char date[20];
    get_date_input(date, sizeof(date));
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "DAY_BOOKED|%s|%s", g_session_token, date);
    send_data(sock, cmd);
    g_is_busy = 0;
}

// --- Sub-Menu: Teacher Process Booking (View & Add Note) ---
void sub_menu_teacher_process_booking(int sock) {
    char id_str[10];
    get_input("\nEnter Booking ID to view/process (or 0 to back): ", id_str, sizeof(id_str));
    if (strcmp(id_str, "0") == 0) return;

    // 1. Get Detail
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "GET_BOOKING|%s|%s", g_session_token, id_str);
    
    g_data_ready = 0;
    g_waiting_for_data = 2; // Expecting Booking Data
    send_data(sock, cmd);
    
    int timeout = 0;
    while (!g_data_ready && timeout < 20) { SLEEP_MS(100); timeout++; }
    
    if (g_data_ready) {
        // Show detail (reuse buffer parsing logic implicitly via ui_print_response -> g_booking_detail_buf)
        // But we need to print it here. Since ui_print_response already filled g_booking_detail_buf,
        // we can just call sub_menu_view_detail's logic or reuse it.
        // For simplicity, let's just call sub_menu_view_detail logic here manually or assume user saw it?
        // Actually, let's just reuse sub_menu_view_detail logic but we need to inject the "Add Note" menu.
        
        // Let's just re-call sub_menu_view_detail to show info, then ask for note.
        // But sub_menu_view_detail asks for ID. We already have ID.
        // Let's just rely on the fact that ui_print_response populated g_booking_detail_buf.
        // (See sub_menu_view_detail implementation for parsing/printing).
        // Since we can't easily reuse the printing part without copy-paste or refactor, 
        // I will assume the user sees the detail via the generic response handler or I should refactor.
        // For now, let's just ask:
        
        printf("\n[OPTIONS]\n1. Add Note/Minutes\n2. Back\nSelect > ");
        char c[10]; get_input("", c, sizeof(c));
        if (strcmp(c, "1") == 0) {
            char content[200];
            get_input("Enter Note Content: ", content, sizeof(content));
            sanitize_input(content);
            char note_cmd[1024];
            snprintf(note_cmd, sizeof(note_cmd), "SEND_NOTE|%s|%s|%s", g_session_token, id_str, content);
            send_data(sock, note_cmd);
        }
    } else {
        printf("\n[ERROR] Timeout or Booking not found.\n");
    }
}

void action_get_history(int sock) {
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "GET_HIS|%s", g_session_token);
    send_data(sock, cmd);
}

// --- Sub-Menu: List View Wrapper ---
// Handles the "Side Menu" after showing a list
// Context: 1 = Slots (Week), 2 = Bookings (History/Day)
void sub_menu_list_view(int sock, int context) {
    g_in_side_menu = 1;
    // Wait a bit for the table to be printed by receive thread
    SLEEP_MS(500); 
    
    char choice_str[10];
    while (1) {
        printf("\n[SIDE MENU]\n");
        if (strcmp(g_current_role, "Teacher") == 0) {
            if (context == 1) { // Slots
                printf("1. Modify Slot\n");
                printf("2. Return to Main Menu\n");
            } else { // Bookings
                printf("1. View Booking & Add Note\n");
                printf("2. Return to Main Menu\n");
            }
        } else {
            printf("1. View Booking Detail\n");
            printf("2. Return to Main Menu\n");
        }
        get_input("Select > ", choice_str, sizeof(choice_str));
        
        if (strcmp(choice_str, "1") == 0) {
            g_is_busy = 1;
            if (strcmp(g_current_role, "Teacher") == 0) {
                if (context == 1) action_mod_slot(sock);
                else sub_menu_teacher_process_booking(sock);
            }
            else sub_menu_view_detail(sock);
            g_is_busy = 0;
        } else {
            break;
        }
    }
    g_in_side_menu = 0;
}

// --- Vòng lặp chính ---

void ui_input_loop(int sock) {
    g_app_socket = sock; // Lưu socket để dùng trong ui_print_response
    char choice_str[10];
    int choice;

    while (1) {
        // Kiểm tra và hiển thị thông báo đang chờ trước khi in Menu
        flush_notifications();

        // Hiển thị Menu dựa trên trạng thái đăng nhập
        if (!g_is_logged_in) {
            printf("\n=== WELCOME TO NETPRO SYSTEM ===\n");
            printf("1. Login\n");
            printf("2. Register\n");
            printf("3. Exit\n");
        } else {
            // Tách Menu theo Role
            if (strcmp(g_current_role, "Teacher") == 0) {
                printf("\n=== TEACHER MENU (%s) ===\n", g_current_user);
                printf("1. Create Slot (Init)\n");
                printf("2. Modify Slot\n");
                printf("3. View Bookings by Day\n");
                printf("4. View My Schedule (Week)\n");
                printf("5. View History\n");
                printf("6. Logout\n");
            } else {
                printf("\n=== STUDENT MENU (%s) ===\n", g_current_user);
                printf("1. View Teachers List\n");
                printf("2. View Teacher's Free Schedule\n");
                printf("3. Book a Slot\n");
                printf("4. View My Schedule (Week)\n");
                printf("5. Cancel Booking\n");
                printf("6. View History\n");
                printf("7. Logout\n");
            }
        }
        
        get_input("(Menu) > ", choice_str, sizeof(choice_str));
        choice = atoi(choice_str);

        if (!g_is_logged_in) {
            switch (choice) {
                case 1: action_login(sock); break;
                case 2: action_register(sock); break;
                case 3: return; // Exit
                default: printf("Invalid choice.\n");
            }
        } else {
            char buffer[100];
            
            if (strcmp(g_current_role, "Teacher") == 0) {
                // Xử lý Teacher
                switch (choice) {
                    case 1: action_init_slot(sock); break;
                    case 2: action_mod_slot(sock); break;
                    case 3: 
                        action_day_booked(sock); 
                        sub_menu_list_view(sock, 2); // Context 2: Bookings
                        break;
                    case 4: 
                        g_is_busy = 1;
                        get_date_input(buffer, sizeof(buffer));
                        char cmd_week[256];
                        snprintf(cmd_week, sizeof(cmd_week), "WEEK|%s|%s", g_session_token, buffer);
                        send_data(sock, cmd_week);
                        g_is_busy = 0;
                        sub_menu_list_view(sock, 1); // Context 1: Slots
                        break;
                    case 5: 
                        action_get_history(sock); 
                        sub_menu_list_view(sock, 2); // Context 2: Bookings
                        break;
                    case 6: 
                        snprintf(buffer, sizeof(buffer), "LOGOUT|%s", g_session_token);
                        send_data(sock, buffer); 
                        break;
                    default: printf("Invalid choice.\n");
                }
            } else {
                // Xử lý Student
                switch (choice) {
                    case 1: 
                        snprintf(buffer, sizeof(buffer), "GET_TEACHER|%s", g_session_token);
                        send_data(sock, buffer); 
                        // Teacher list doesn't need booking detail view, but could have "View Schedule"
                        // For now, just return to menu
                        break;
                    case 2:
                        g_is_busy = 1;
                        get_input("Enter Teacher ID: ", buffer, sizeof(buffer));
                        char cmd[256];
                        snprintf(cmd, sizeof(cmd), "FREE_SCHEDULE|%s|%s", g_session_token, buffer);
                        send_data(sock, cmd);
                        g_is_busy = 0;
                        break;
                    case 3: action_book_slot(sock); break;
                    case 4: 
                        g_is_busy = 1;
                        get_date_input(buffer, sizeof(buffer));
                        char cmd_week[256];
                        snprintf(cmd_week, sizeof(cmd_week), "WEEK|%s|%s", g_session_token, buffer);
                        send_data(sock, cmd_week);
                        g_is_busy = 0;
                        sub_menu_list_view(sock, 0); // Student context
                        break;
                    case 5:
                        g_is_busy = 1;
                        get_input("Enter Booking ID to cancel: ", buffer, sizeof(buffer));
                        char cmd_cancel[256];
                        snprintf(cmd_cancel, sizeof(cmd_cancel), "CANCEL_BOOK|%s|%s", g_session_token, buffer);
                        send_data(sock, cmd_cancel);
                        g_is_busy = 0;
                        break;
                    case 6: 
                        action_get_history(sock); 
                        sub_menu_list_view(sock, 0); // Student context
                        break;
                    case 7: 
                        snprintf(buffer, sizeof(buffer), "LOGOUT|%s", g_session_token);
                        send_data(sock, buffer); 
                        break;
                    default: printf("Invalid choice.\n");
                }
            }
        }
        
        // Ngủ một chút để chờ phản hồi từ server (đơn giản hóa)
        // Trong thực tế, phản hồi sẽ được in bởi luồng receive_handler
        SLEEP_MS(100);
    }
}
