#include "server_logic.h"
#include <string.h>
#include <time.h>
#include <limits.h> 
#include <stdlib.h>
#include <stdio.h>
#include <sys/socket.h>
#include <pthread.h>

#define MAX_ONLINE_USERS 100
#define NOTIFY_PREFIX "NOTIFY"

// --- Global Variables Definition ---
struct tree *g_users_tree = NULL;
struct tree *g_slots_tree = NULL;
struct tree *g_bookings_tree = NULL;

// --- Khai báo Mutex để bảo vệ dữ liệu khi chạy đa luồng ---
pthread_mutex_t data_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t session_mutex = PTHREAD_MUTEX_INITIALIZER;
#define MUTEX_LOCK(m) pthread_mutex_lock(m)
#define MUTEX_UNLOCK(m) pthread_mutex_unlock(m)

// --- Active Session Registry (Map UserID -> Socket) ---
typedef struct {
    int user_id;
    int socket_fd;
} ActiveSession;

ActiveSession g_active_sessions[MAX_ONLINE_USERS];

// Khởi tạo mảng session (gọi trong init_server_data)
void init_session_registry() {
    for(int i=0; i<MAX_ONLINE_USERS; i++) {
        g_active_sessions[i].user_id = 0;
        g_active_sessions[i].socket_fd = -1;
    }
}

// Đăng ký session khi Login
void register_session(int user_id, int socket_fd) {
    MUTEX_LOCK(&session_mutex);
    for(int i=0; i<MAX_ONLINE_USERS; i++) {
        if (g_active_sessions[i].user_id == 0) { // Tìm slot trống
            g_active_sessions[i].user_id = user_id;
            g_active_sessions[i].socket_fd = socket_fd;
            break;
        }
    }
    MUTEX_UNLOCK(&session_mutex);
}

// Hủy session khi Logout/Disconnect
void cleanup_session(int socket_fd) {
    MUTEX_LOCK(&session_mutex);
    for(int i=0; i<MAX_ONLINE_USERS; i++) {
        if (g_active_sessions[i].socket_fd == socket_fd) {
            g_active_sessions[i].user_id = 0;
            g_active_sessions[i].socket_fd = -1;
            break;
        }
    }
    MUTEX_UNLOCK(&session_mutex);
}

// Gửi thông báo đến User cụ thể (nếu đang online)
void send_notification(int target_user_id, const char *message) {
    MUTEX_LOCK(&session_mutex);
    for(int i=0; i<MAX_ONLINE_USERS; i++) {
        if (g_active_sessions[i].user_id == target_user_id) {
            int sock = g_active_sessions[i].socket_fd;
            send(sock, message, strlen(message), 0);
            send(sock, "\n", 1, 0);
            break; // Đã gửi xong
        }
    }
    MUTEX_UNLOCK(&session_mutex);
}

// --- Dynamic Buffer Utility ---
typedef struct {
    char *buffer;
    size_t length;
    size_t capacity;
} DynamicBuffer;

static void db_init(DynamicBuffer *db, size_t initial_capacity) {
    db->buffer = (char *)malloc(initial_capacity);
    if (db->buffer) {
        db->buffer[0] = '\0';
    }
    db->length = 0;
    db->capacity = initial_capacity;
}

static int db_append(DynamicBuffer *db, const char *str) {
    if (!db->buffer) return -1;
    size_t len = strlen(str);
    if (db->length + len + 1 > db->capacity) {
        size_t new_capacity = db->capacity * 2;
        if (new_capacity < db->length + len + 1) new_capacity = db->length + len + 1;
        
        char *new_buffer = (char *)realloc(db->buffer, new_capacity);

        if (!new_buffer) return -1;
        db->buffer = new_buffer;
        db->capacity = new_capacity;
    }
    strcpy(db->buffer + db->length, str);
    db->length += len;
    return 0;
}

static void db_free(DynamicBuffer *db) {
    if (db->buffer) free(db->buffer);
    db->buffer = NULL;
    db->length = 0;
    db->capacity = 0;
}

static char* db_get_and_detach(DynamicBuffer *db) {
    char *ret = db->buffer;
    db->buffer = NULL;
    db->length = 0;
    db->capacity = 0;
    return ret;
}

// Lấy thông báo chưa đọc và đánh dấu là đã đọc
char* handle_get_notifications(int user_id) {
    FILE *fp = fopen("notifications.txt", "r");
    if (!fp) return build_response_ok("GET_NOTIFICATIONS", "");

    FILE *tmp = fopen("notifications.tmp", "w");
    if (!tmp) {
        fclose(fp);
        return build_response_fail("GET_NOTIFICATIONS", "InternalError");
    }

    DynamicBuffer db;
    db_init(&db, LINE_MAX_LEN);

    char line[LINE_MAX_LEN];
    int count = 0;

    while (fgets(line, sizeof(line), fp)) {
        char original_line[LINE_MAX_LEN];
        strcpy(original_line, line);
        
        line[strcspn(line, "\r\n")] = 0;
        if (strlen(line) < 5) {
            fputs(original_line, tmp);
            continue;
        }

        // Parse: Timestamp,UserID,IsRead,Message
        long long ts;
        int uid, is_read;
        char *msg_ptr = NULL;

        char *p1 = strchr(line, ',');
        if (!p1) { fputs(original_line, tmp); continue; }
        *p1 = '\0'; ts = atoll(line);

        char *p2 = strchr(p1 + 1, ',');
        if (!p2) { fputs(original_line, tmp); continue; }
        *p2 = '\0'; uid = atoi(p1 + 1);

        char *p3 = strchr(p2 + 1, ',');
        if (!p3) { fputs(original_line, tmp); continue; }
        *p3 = '\0'; is_read = atoi(p2 + 1);

        msg_ptr = p3 + 1; // Phần còn lại là message

        if (uid == user_id && is_read == 0) {
            // Tìm thấy thông báo chưa đọc -> Thêm vào response (cách nhau bởi ;)
            if (count > 0) db_append(&db, ";");
            db_append(&db, msg_ptr);
            count++;
            // Ghi vào file tạm với trạng thái đã đọc (1)
            fprintf(tmp, "%lld,%d,1,%s\n", ts, uid, msg_ptr);
        } else {
            fputs(original_line, tmp);
        }
    }
    fclose(fp);
    fclose(tmp);
    remove("notifications.txt");
    rename("notifications.tmp", "notifications.txt");

    char *data = db_get_and_detach(&db);
    char *response = build_response_ok("GET_NOTIFICATIONS", data);
    free(data);
    return response;
}

int g_next_user_id = 1;
int g_next_slot_id = 1;
int g_next_booking_id = 1;

// --- Server Initialization ---
void init_server_data() {
    srand(time(NULL)); // Khởi tạo seed cho random token

    g_users_tree = tree();
    g_slots_tree = tree();
    g_bookings_tree = tree();

    load_users_data(g_users_tree, &g_next_user_id);
    load_slots_data(g_slots_tree, &g_next_slot_id);
    load_bookings_data(g_bookings_tree, &g_next_booking_id);
    init_session_registry(); // Khởi tạo registry

    // Đảm bảo file notifications.txt tồn tại ngay khi khởi động
    FILE *f = fopen("notifications.txt", "a");
    if (f) fclose(f);
}

// Giả định hàm tạo Token (UUID)
void generate_token(char *token, size_t max_len) {
    snprintf(token, max_len, "TOKEN_%d_%ld", (rand() % 9999), (long)time(NULL));
}

// --- Time Utility Functions ---

// CHUẨN HÓA: Chuyển đổi timestamp sang chuỗi "DYYYY-MM-DDThh:mm-hh:mm"
void format_datetime_range(time_t start, time_t end, char *out_buf, size_t buf_len) {
    struct tm t_start = {0}, t_end = {0};
    int err_start, err_end;

    // Linux/POSIX: localtime_r(&timer, &struct) trả về NULL nếu lỗi
    err_start = (localtime_r(&start, &t_start) != NULL) ? 0 : -1;
    err_end = (localtime_r(&end, &t_end) != NULL) ? 0 : -1;

    if (err_start != 0 || err_end != 0) {
        snprintf(out_buf, buf_len, "Invalid-Time");
        return;
    }
    
    char start_part[25];
    char end_part[10];
    
    // Tạo phần: DYYYY-MM-DDThh:mm
    strftime(start_part, sizeof(start_part), "D%Y-%m-%dT%H:%M", &t_start);
    // Tạo phần: hh:mm
    strftime(end_part, sizeof(end_part), "%H:%M", &t_end);
    
    snprintf(out_buf, buf_len, "%s-%s", start_part, end_part);
}

int datetime_range_to_timestamps(const char *range_str, time_t *start, time_t *end) {
    int year, month, day, start_hour, start_min, end_hour, end_min;
    
    // Format: D%d-%d-%dT%d:%d-%d:%d
    if (sscanf(range_str, "D%d-%d-%dT%d:%d-%d:%d", 
               &year, &month, &day, 
               &start_hour, &start_min, 
               &end_hour, &end_min) != 7) {
        return -1;
    }

    struct tm tm_start = {0};
    tm_start.tm_year = year - 1900;
    tm_start.tm_mon = month - 1;
    tm_start.tm_mday = day;
    tm_start.tm_hour = start_hour;
    tm_start.tm_min = start_min;
    tm_start.tm_isdst = -1;

    struct tm tm_end = tm_start; // Copy cùng ngày
    tm_end.tm_hour = end_hour;
    tm_end.tm_min = end_min;
    tm_end.tm_isdst = -1;

    *start = mktime(&tm_start);
    *end = mktime(&tm_end);

    return (*start == -1 || *end == -1) ? -1 : 0;
}

time_t datetime_to_timestamp(const char *date_str) {
    int year, month, day, hour = 0, min = 0;
    // Try parsing YYYY-MM-DDThh:mm or YYYY-MM-DD
    if (sscanf(date_str, "%d-%d-%dT%d:%d", &year, &month, &day, &hour, &min) < 3) {
         if (sscanf(date_str, "%d-%d-%d", &year, &month, &day) != 3) {
             return (time_t)-1;
         }
    }

    struct tm tm_val = {0};
    tm_val.tm_year = year - 1900;
    tm_val.tm_mon = month - 1;
    tm_val.tm_mday = day;
    tm_val.tm_hour = hour;
    tm_val.tm_min = min;
    tm_val.tm_isdst = -1;

    return mktime(&tm_val);
}

void timestamp_to_datetime(time_t ts, char *buffer, size_t len) {
    struct tm t = {0};
    int err;
    err = (localtime_r(&ts, &t) != NULL) ? 0 : -1;

    if (err == 0) {
        strftime(buffer, len, "%Y-%m-%dT%H:%M", &t);
    } else {
        buffer[0] = '\0';
    }
}

void timestamp_to_date(time_t ts, char *buffer, size_t len) {
    struct tm t = {0};
    int err;
    err = (localtime_r(&ts, &t) != NULL) ? 0 : -1;

    if (err == 0) {
        strftime(buffer, len, "%Y-%m-%d", &t);
    } else {
        buffer[0] = '\0';
    }
}

// Hàm chuyển ID sang Key chuỗi cho BST
static void id_to_key(int id, char *key_buffer, size_t buffer_size, const char type_prefix) {
    snprintf(key_buffer, buffer_size, "%c%d", type_prefix, id);
}

// Helper: Tìm node User theo Username (Duyệt cây vì Key bây giờ là ID)
static struct tnode* find_user_node_by_username(const char *username) {
    struct tnode *curr = left_most(g_users_tree->root);
    while (curr != NULL) {
        UserData *u = (UserData *)curr->value;
        if (strcmp(u->full_name, username) == 0) return curr;
        curr = next(curr);
    }
    return NULL;
}

// Hàm kiểm tra xung đột thời gian (TRÁNH BỊ TRÙNG LẶP VỚI SLOT ĐANG SỬA)
// Trả về 0 nếu KHÔNG xung đột, -1 nếu XUNG ĐỘT
static int check_slot_conflict_exclude(struct tree *slots_tree, int teacher_id, time_t new_start, time_t new_end, int exclude_slot_id) {
    struct tnode *n = slots_tree->root;
    struct tnode *current = left_most(n);
    while (current != NULL) {
        TimeSlot *existing_slot = (TimeSlot *)current->value;
        
        // 1. Loại trừ Slot đang được sửa
        if (existing_slot->slot_id == exclude_slot_id) {
            current = next(current);
            continue;
        }

        // 2. Chỉ kiểm tra các slot của cùng một giáo viên
        // 3. Loại bỏ các slot đã bị hủy (is_available == 2)
        if (existing_slot->teacher_id == teacher_id && existing_slot->is_available != 2) { 
            
            // Logic xung đột: (Start1 < End2) AND (End1 > Start2)
            if (new_start < existing_slot->end_time && new_end > existing_slot->start_time) {
                return -1; // XUNG ĐỘT
            }
        }
        current = next(current);
    }
    return 0; // KHÔNG XUNG ĐỘT
}

// --------------------------------------------------
// III. Chức năng Authentication & Session 
// --------------------------------------------------

char* handle_register(const char args[MAX_ARGS][MAX_ARG_LEN]) {
    const char *username = args[0];
    const char *password = args[1];
    const char *role = args[2];
    
    if (strcmp(role, "Teacher") != 0 && strcmp(role, "Student") != 0) {
        return build_response_fail("REGISTER", "InvalidRole");
    }
    
    if (find_user_node_by_username(username) != NULL) {
        return build_response_fail("REGISTER", "UserExists");
    }

    UserData *new_user = (UserData *)malloc(sizeof(UserData));
    if (new_user == NULL) {
        return build_response_fail("REGISTER", "InternalError");
    }
    memset(new_user, 0, sizeof(UserData));

    new_user->user_id = g_next_user_id++;
    strncpy(new_user->password, password, sizeof(new_user->password));
    strncpy(new_user->role, role, MAX_ROLE_LEN);
    strncpy(new_user->full_name, username, MAX_FULL_NAME_LEN); 

    char key[15];
    id_to_key(new_user->user_id, key, sizeof(key), 'U');
    if (tput(g_users_tree, key, (void *)new_user) == NULL) {
        free(new_user);
        return build_response_fail("REGISTER", "InternalError"); 
    }
    
    save_users_data(g_users_tree);
    return build_response_ok("REGISTER", NULL);
}

char* handle_login(const char args[MAX_ARGS][MAX_ARG_LEN], ClientSession *session) {
    const char *username = args[0];
    const char *password = args[1];
    
    struct tnode *node = find_user_node_by_username(username);
    if (node == NULL) {
        return build_response_fail("LOGIN", "UserNotExist"); 
    }

    UserData *user = (UserData *)node->value;
    if (strcmp(password, user->password) != 0) { 
        return build_response_fail("LOGIN", "WrongPassword");
    }
    
    char new_token[MAX_TOKEN_LEN];
    generate_token(new_token, sizeof(new_token));

    session->user_id = user->user_id;
    strncpy(session->role, user->role, MAX_ROLE_LEN);
    strncpy(session->session_token, new_token, MAX_TOKEN_LEN);
    session->user_node = node;
     
    // Create a data payload: TOKEN|ROLE|USER_ID
    char data_payload[MAX_TOKEN_LEN + MAX_ROLE_LEN + 20];
    snprintf(data_payload, sizeof(data_payload), "%s|%s|%d", new_token, user->role, user->user_id);

    // Đăng ký session để nhận thông báo
    register_session(user->user_id, session->client_socket);

    return build_response_ok("LOGIN", data_payload);
}

char* handle_logout(ClientSession *session) {
    cleanup_session(session->client_socket); // Xóa khỏi danh sách online

    session->user_id = 0;
    session->session_token[0] = '\0';
    session->role[0] = '\0';
    session->user_node = NULL;
    
    return build_response_ok("LOGOUT", NULL);
}


// --------------------------------------------------
// IV. Chức năng Quản lý Lịch (Teacher Functions)
// --------------------------------------------------

char* handle_init_slot(const char args[MAX_ARGS][MAX_ARG_LEN], int teacher_id) {
    const char *datetime_range = args[1];
    const char *slot_type = args[2];
    const char *title = args[3];
    time_t start_t, end_t;

    if (datetime_range_to_timestamps(datetime_range, &start_t, &end_t) != 0) {
        return build_response_fail("INIT_SLOT", "InvalidTimeFormat");
    }
    if (start_t >= end_t) {
        return build_response_fail("INIT_SLOT", "InvalidTimeRange");
    }
    if (start_t <= time(NULL)) {
        return build_response_fail("INIT_SLOT", "TimeInPast");
    }

    // CHỈ CHO PHÉP "individual" HOẶC "group"
    if (strcmp(slot_type, "individual") != 0 && strcmp(slot_type, "group") != 0) {
        return build_response_fail("INIT_SLOT", "InvalidSlotType");
    }
    
    // Kiểm tra Xung đột (exclude_slot_id = 0 vì là slot mới)
    if (check_slot_conflict_exclude(g_slots_tree, teacher_id, start_t, end_t, 0) != 0) {
        return build_response_fail("INIT_SLOT", "Conflict");
    }

    TimeSlot *new_slot = (TimeSlot *)malloc(sizeof(TimeSlot));
    if (new_slot == NULL) {
        return build_response_fail("INIT_SLOT", "InternalError");
    }
    memset(new_slot, 0, sizeof(TimeSlot));
    
    new_slot->slot_id = g_next_slot_id++;
    new_slot->teacher_id = teacher_id;
    new_slot->start_time = start_t;
    new_slot->end_time = end_t;
    strncpy(new_slot->slot_type, slot_type, MAX_SLOT_TYPE_LEN);
    strncpy(new_slot->title, title, MAX_TITLE_LEN);
    new_slot->is_available = 1; // 1: Available

    char key_str[10];
    id_to_key(new_slot->slot_id, key_str, sizeof(key_str), 'S');
    if (tput(g_slots_tree, key_str, (void *)new_slot) == NULL) {
        free(new_slot);
        return build_response_fail("INIT_SLOT", "InternalError");
    }

    save_slots_data(g_slots_tree);

    char slot_id_str[10];
    snprintf(slot_id_str, sizeof(slot_id_str), "%d", new_slot->slot_id);
    return build_response_ok("INIT_SLOT", slot_id_str);
}

char* handle_get_slot(const char args[MAX_ARGS][MAX_ARG_LEN]) {
    int slot_id = atoi(args[1]); // args[0] is token
    char key[10];
    id_to_key(slot_id, key, sizeof(key), 'S');
    
    struct tnode *n = tsearch(g_slots_tree, key);
    if (!n) return build_response_fail("GET_SLOT", "NotFound");
    
    TimeSlot *s = (TimeSlot*)n->value;
    
    char range[40];
    format_datetime_range(s->start_time, s->end_time, range, sizeof(range));
    
    char data[512];
    // Format: ID|TeacherID|Range|Type|Title|Available
    snprintf(data, sizeof(data), "%d|%d|%s|%s|%s|%d", 
        s->slot_id, s->teacher_id, range, s->slot_type, s->title, s->is_available);
        
    return build_response_ok("GET_SLOT", data);
}

char* handle_mod_slot(const char args[MAX_ARGS][MAX_ARG_LEN], int teacher_id) {
    int slot_id = atoi(args[1]);
    const char *datetime_range = args[2];
    const char *slot_type = args[3];
    const char *title = args[4];
    time_t new_start_t, new_end_t;
    
    char slot_key[10];
    id_to_key(slot_id, slot_key, sizeof(slot_key), 'S');

    // 1. Kiểm tra Slot tồn tại và thuộc về GV
    struct tnode *slot_node = tsearch(g_slots_tree, slot_key);
    if (slot_node == NULL) {
        return build_response_fail("MOD_SLOT", "SlotNotFound");
    }
    TimeSlot *slot = (TimeSlot *)slot_node->value;

    if (slot->teacher_id != teacher_id) {
        return build_response_fail("MOD_SLOT", "PermissionDenied");
    }

    // 2. Không cho phép sửa slot đã bị hủy (2) hoặc đã được đặt (0) nếu là cá nhân
    if (slot->is_available == 2) {
         return build_response_fail("MOD_SLOT", "SlotCanceled");
    }
    // Nếu là Individual slot và đã được đặt (is_available == 0), KHÔNG CHO SỬA
    if (strcmp(slot->slot_type, "individual") == 0 && slot->is_available == 0) {
         return build_response_fail("MOD_SLOT", "SlotBooked");
    }
    
    // CHỈ CHO PHÉP "individual" HOẶC "group"
    if (strcmp(slot_type, "individual") != 0 && strcmp(slot_type, "group") != 0) {
        return build_response_fail("MOD_SLOT", "InvalidSlotType");
    }
    
    // 3. Kiểm tra và Chuyển đổi Thời gian mới
    if (datetime_range_to_timestamps(datetime_range, &new_start_t, &new_end_t) != 0) {
        return build_response_fail("MOD_SLOT", "InvalidTimeFormat");
    }
    if (new_start_t >= new_end_t) {
        return build_response_fail("MOD_SLOT", "InvalidTimeRange");
    }
    if (new_start_t <= time(NULL)) {
        return build_response_fail("MOD_SLOT", "TimeInPast");
    }

    // 4. Kiểm tra Xung đột (LOẠI TRỪ slot_id HIỆN TẠI)
    if (check_slot_conflict_exclude(g_slots_tree, teacher_id, new_start_t, new_end_t, slot_id) != 0) {
        return build_response_fail("MOD_SLOT", "Conflict");
    }
    
    // 5. Cập nhật dữ liệu
    slot->start_time = new_start_t;
    slot->end_time = new_end_t;
    strncpy(slot->slot_type, slot_type, MAX_SLOT_TYPE_LEN);
    strncpy(slot->title, title, MAX_TITLE_LEN);

    // 6. Lưu dữ liệu
    save_slots_data(g_slots_tree);

    char slot_id_str[10];
    snprintf(slot_id_str, sizeof(slot_id_str), "%d", slot_id);
    return build_response_ok("MOD_SLOT", slot_id_str);
}


char* handle_day_booked(const char args[MAX_ARGS][MAX_ARG_LEN], int teacher_id) {
    const char *date_str = args[1]; 
    
    // Tìm thời điểm bắt đầu ngày (00:00)
    time_t target_day_start = datetime_to_timestamp(date_str); 
    if (target_day_start == (time_t)-1) {
        return build_response_fail("DAY_BOOKED", "InvalidTimeFormat");
    }
    time_t target_day_end = target_day_start + 24 * 3600; 

    DynamicBuffer db;
    db_init(&db, LINE_MAX_LEN); // Initial capacity
    if (!db.buffer) {
        return build_response_fail("DAY_BOOKED", "InternalError");
    }

    int count = 0;
    
    struct tnode *current = left_most(g_bookings_tree->root);
    while (current != NULL) {
        Booking *b = (Booking *)current->value;
        
        // Lọc: 1. Đúng GV 2. Trạng thái Đang chờ (status == 0) hoặc Hoàn thành (status == 1)
        // 3. Trong ngày
        if (b->teacher_id == teacher_id && 
            b->status != 2 && // Loại trừ đã hủy
            b->start_time >= target_day_start && b->start_time < target_day_end) 
        {
            char datetime_range[40];
            format_datetime_range(b->start_time, b->end_time, datetime_range, sizeof(datetime_range));
            
            // Định dạng bản ghi: booking_id,yyyy-mm-ddThh:mm-hh:mm,Type,Title
            char record[LINE_MAX_LEN];
            snprintf(record, LINE_MAX_LEN, "%s%d,%s,%s,%s", 
                     (count > 0 ? ";" : ""), 
                     b->booking_id, // Dùng booking_id
                     datetime_range,
                     b->meeting_type,
                     b->title);
                     
            if (db_append(&db, record) != 0) {
                db_free(&db);
                return build_response_fail("DAY_BOOKED", "InternalError");
            }
            count++;
        }
        current = next(current);
    }
    
    char* data = db_get_and_detach(&db);
    char* response = build_response_ok("DAY_BOOKED", data);
    free(data);
    return response;
}


char* handle_send_note(const char args[MAX_ARGS][MAX_ARG_LEN], int teacher_id) {
    int booking_id = atoi(args[1]); // FIX: Nhận Booking ID thay vì Slot ID
    const char *new_content = args[2];

    // 1. Tìm Booking
    char booking_key[10];
    id_to_key(booking_id, booking_key, sizeof(booking_key), 'B');
    struct tnode *bn = tsearch(g_bookings_tree, booking_key);
    if (!bn) return build_response_fail("SEND_NOTE", "BookingNotFound");
    
    Booking *b = (Booking*)bn->value;
    
    // 2. Kiểm tra quyền sở hữu
    if (b->teacher_id != teacher_id) return build_response_fail("SEND_NOTE", "PermissionDenied");

    MUTEX_LOCK(&data_mutex); // KHÓA DỮ LIỆU
    
    // --- LOGIC CONTENT CLUSTER (APPEND) ---
    time_t now = time(NULL);
    struct tm t_storage;
    struct tm *t;
    t = localtime_r(&now, &t_storage);
    if (!t) return build_response_fail("SEND_NOTE", "InternalError_Time");

    char time_str[20];
    strftime(time_str, sizeof(time_str), "%H:%M", t);
    
    // Định dạng dòng note mới
    char formatted_note[512];
    snprintf(formatted_note, sizeof(formatted_note), " ## [%s] %s", time_str, new_content);
    
    if (strlen(b->note_content) + strlen(formatted_note) < MAX_CONTENT_LEN - 1) {
        strcat(b->note_content, formatted_note);
    }
    
    // b->status = 1; // Không cập nhật trạng thái khi gửi note
    
    // --- GỬI VÀ LƯU THÔNG BÁO ---
    char notify_msg[512];
    snprintf(notify_msg, sizeof(notify_msg), "%s|NOTE_UPDATE|New note for booking %d: %s", NOTIFY_PREFIX, booking_id, new_content);
    
    send_notification(b->booker_id, notify_msg);
    save_notification(b->booker_id, notify_msg);
    printf("[INFO] Notification sent to User %d: %s\n", b->booker_id, notify_msg);

    MUTEX_UNLOCK(&data_mutex); // MỞ KHÓA
    
    // 3. Lưu dữ liệu
    save_bookings_data(g_bookings_tree);

    return build_response_ok("SEND_NOTE", "NotesUpdated"); 
}

char* handle_get_history(int user_id, const char *role) {
    // Cập nhật trạng thái các booking đã kết thúc (realtime > end_time) thành 1 (Completed)
    MUTEX_LOCK(&data_mutex);
    int changed = 0;
    time_t now = time(NULL);
    struct tnode *iter = left_most(g_bookings_tree->root);
    while (iter != NULL) {
        Booking *b = (Booking *)iter->value;
        if (b->status == 0 && b->end_time <= now) {
            b->status = 1;
            changed = 1;
        }
        iter = next(iter);
    }
    if (changed) save_bookings_data(g_bookings_tree);
    MUTEX_UNLOCK(&data_mutex);

    // FIX: Sử dụng DynamicBuffer thay vì buffer tĩnh để tránh tràn stack khi dữ liệu lớn
    DynamicBuffer db;
    db_init(&db, LINE_MAX_LEN); 
    if (!db.buffer) {
        return build_response_fail("GET_HIS", "InternalError");
    }

    int count = 0;
    
    // 1. Duyệt toàn bộ Bookings BST
    struct tnode *current = left_most(g_bookings_tree->root);
    while (current != NULL) {
        Booking *b = (Booking *)current->value;
        
        int is_owner = 0;
        if (strcmp(role, "Teacher") == 0 && b->teacher_id == user_id) is_owner = 1;
        else if (strcmp(role, "Student") == 0 && b->booker_id == user_id) is_owner = 1;

        // Chỉ hiển thị nếu là chủ sở hữu và đã hoàn thành (status == 1)
        if (is_owner && b->status == 1) {            
            char datetime_str[40];
            format_datetime_range(b->start_time, b->end_time, datetime_str, sizeof(datetime_str));

            // Định dạng bản ghi: booking_id,teacher_id,student_id,DateTime,Title
            char record[LINE_MAX_LEN];
            snprintf(record, LINE_MAX_LEN, "%s%d,%d,%d,%s,%s", 
                     (count > 0 ? ";" : ""), 
                     b->booking_id,
                     b->teacher_id,
                     b->booker_id, // Booker ID là ID Student
                     datetime_str, // Thêm thời gian
                     b->title);    // Thêm tiêu đề
                     
            if (db_append(&db, record) != 0) {
                db_free(&db);
                return build_response_fail("GET_HIS", "InternalError");
            }
            count++;
        }
        current = next(current);
    }
    
    char* data = db_get_and_detach(&db);
    char* response = build_response_ok("GET_HIS", data);
    free(data);
    return response;
}


// --------------------------------------------------
// V. Chức năng Sinh viên (Student Functions)
// --------------------------------------------------

char* handle_free_schedule(const char args[MAX_ARGS][MAX_ARG_LEN]) {
    // ARG[0] chứa teacher_id (sau khi bỏ Token)
    int teacher_id = atoi(args[1]); 
    
    DynamicBuffer db;
    db_init(&db, LINE_MAX_LEN);
    if (!db.buffer) {
        return build_response_fail("FREE_SCHEDULE", "InternalError");
    }
    int count = 0;
    
    // 1. Duyệt toàn bộ Slots BST
    struct tnode *current = left_most(g_slots_tree->root);
    while (current != NULL) {
        TimeSlot *s = (TimeSlot *)current->value;
        
        // Lọc: 1. Đúng GV 2. Còn khả dụng (is_available == 1)
        // Lưu ý: Group slot luôn có is_available = 1 trừ khi bị GV hủy
        if (s->teacher_id == teacher_id && s->is_available == 1) 
        {
            char datetime_range[40];
            format_datetime_range(s->start_time, s->end_time, datetime_range, sizeof(datetime_range));

            // Định dạng: slot_id,Title,DateTime_Range,Type
            char record[LINE_MAX_LEN];
            snprintf(record, LINE_MAX_LEN, "%s%d,%s,%s,%s", 
                     (count > 0 ? ";" : ""), 
                     s->slot_id, 
                     s->title,              
                     datetime_range,
                     s->slot_type); // Thêm Type để client biết đó là group hay individual
                     
            // Nối record vào buffer
            if (db_append(&db, record) != 0) {
                db_free(&db);
                return build_response_fail("FREE_SCHEDULE", "InternalError");
            }
            count++;
        }
        current = next(current);
    }

    // Trả lời OK với danh sách (có thể trống)
    char* data = db_get_and_detach(&db);
    char* response = build_response_ok("FREE_SCHEDULE", data);
    free(data);
    return response;
}

char* handle_get_teacher() {
    DynamicBuffer db;
    db_init(&db, LINE_MAX_LEN);
    if (!db.buffer) {
        return build_response_fail("GET_TEACHER", "InternalError");
    }

    int count = 0;
    // Duyệt toàn bộ cây người dùng
    struct tnode *current = left_most(g_users_tree->root);
    while (current != NULL) {
        UserData *u = (UserData *)current->value;
        
        // Kiểm tra nếu role là Teacher
        if (strcmp(u->role, "Teacher") == 0) {
            char record[256];
            // Định dạng: id,full_name (phân cách các giáo viên bằng dấu ;)
            snprintf(record, sizeof(record), "%s%d,%s", 
                     (count > 0 ? ";" : ""), 
                     u->user_id, 
                     u->full_name);
                     
            if (db_append(&db, record) != 0) {
                db_free(&db);
                return build_response_fail("GET_TEACHER", "InternalError");
            }
            count++;
        }
        current = next(current);
    }

    char* data = db_get_and_detach(&db);
    char* response = build_response_ok("GET_TEACHER", data);
    free(data);
    return response;
}


char* handle_book_slot(const char args[MAX_ARGS][MAX_ARG_LEN], int student_id) {
    const char *teacher_id_str = args[1];
    const char *slot_id_str = args[2];
    int teacher_id = atoi(teacher_id_str);
    int slot_id = atoi(slot_id_str);
    
    char slot_key[10];
    id_to_key(slot_id, slot_key, sizeof(slot_key), 'S');

    struct tnode *slot_node = tsearch(g_slots_tree, slot_key);
    if (slot_node == NULL) {
        return build_response_fail("BOOK_SLOT", "SlotNotFound");
    }
    
    TimeSlot *slot = (TimeSlot *)slot_node->value;

    if (slot->teacher_id != teacher_id) {
        return build_response_fail("BOOK_SLOT", "TeacherNotFound"); 
    }

    if (slot->is_available != 1) {
        return build_response_fail("BOOK_SLOT", "SlotTaken (Canceled)"); // Slot bị hủy
    }
    if (slot->start_time <= time(NULL)) {
        return build_response_fail("BOOK_SLOT", "SlotExpired"); // Slot đã qua
    }


    // 1. Logic đặt Slot cá nhân (Individual)
    if (strcmp(slot->slot_type, "individual") == 0) {
        // Kiểm tra xem đã có ai đặt chưa
        // Vì is_available = 1 (Available) nên không cần kiểm tra lại, chỉ cần chuyển sang 0
        
        // Kiểm tra xung đột: Sinh viên này có bị trùng giờ với booking nào đang Pending (0) không
        struct tnode *b_current = left_most(g_bookings_tree->root);
        while(b_current != NULL) {
            Booking *b = (Booking*)b_current->value;
            // Chỉ kiểm tra booking của chính student_id này và đang Pending (status = 0)
            if (b->booker_id == student_id && b->status == 0) {
                 // Logic xung đột: (Start1 < End2) AND (End1 > Start2)
                if (slot->start_time < b->end_time && slot->end_time > b->start_time) {
                    return build_response_fail("BOOK_SLOT", "ConflictWithPendingBooking");
                }
            }
            b_current = next(b_current);
        }
        
        MUTEX_LOCK(&data_mutex); // BẮT ĐẦU KHÓA DỮ LIỆU

        // Đặt và chuyển trạng thái slot thành 0 (Unavailable)
        slot->is_available = 0; 
    } else if (strcmp(slot->slot_type, "group") == 0) {
        // 2. Logic đặt Slot nhóm (Group)

        // Không thay đổi trạng thái is_available của slot (luôn là 1), 
        // chỉ cần tạo Booking mới.
        
        // Kiểm tra xung đột: Sinh viên này có bị trùng giờ với booking nào đang Pending (0) không
        struct tnode *b_current = left_most(g_bookings_tree->root);
        while(b_current != NULL) {
            Booking *b = (Booking*)b_current->value;
            // Chỉ kiểm tra booking của chính student_id này và đang Pending (status = 0)
            if (b->booker_id == student_id && b->status == 0) {
                 // Logic xung đột: (Start1 < End2) AND (End1 > Start2)
                if (slot->start_time < b->end_time && slot->end_time > b->start_time) {
                    return build_response_fail("BOOK_SLOT", "ConflictWithPendingBooking");
                }
            }

            b_current = next(b_current);
        }
        
        // KHÔNG CẦN thay đổi slot->is_available
    } else {
        // Should not happen if INIT_SLOT logic is correct
        return build_response_fail("BOOK_SLOT", "InvalidSlotTypeStored"); 
    }

    // Tạo Booking
    Booking *new_booking = (Booking *)malloc(sizeof(Booking));
    if (new_booking == NULL) {
        // Hoàn tác nếu là Individual slot
        if (strcmp(slot->slot_type, "individual") == 0) slot->is_available = 1;
        return build_response_fail("BOOK_SLOT", "InternalError");
    }
    memset(new_booking, 0, sizeof(Booking));
    
    new_booking->booking_id = g_next_booking_id++;
    new_booking->slot_id = slot_id;
    new_booking->booker_id = student_id;
    new_booking->teacher_id = teacher_id;
    new_booking->start_time = slot->start_time;
    new_booking->end_time = slot->end_time;
    strncpy(new_booking->title, slot->title, MAX_TITLE_LEN);
    strncpy(new_booking->meeting_type, slot->slot_type, MAX_SLOT_TYPE_LEN); 
    new_booking->status = 0; // 0: Pending

    // Khởi tạo các trường Note
    new_booking->note_content[0] = '\0';

    char booking_key[10];
    id_to_key(new_booking->booking_id, booking_key, sizeof(booking_key), 'B');
    if (tput(g_bookings_tree, booking_key, (void *)new_booking) == NULL) {
        // Hoàn tác nếu là Individual slot
        if (strcmp(slot->slot_type, "individual") == 0) slot->is_available = 1;
        free(new_booking);
        return build_response_fail("BOOK_SLOT", "InternalError");
    }
    
    MUTEX_UNLOCK(&data_mutex); // MỞ KHÓA KHI XONG

    save_slots_data(g_slots_tree);
    save_bookings_data(g_bookings_tree);
    
    // --- NOTIFY TEACHER ---
    char notify_msg[256];
    snprintf(notify_msg, sizeof(notify_msg), "%s|NEW_BOOKING|Student booked slot %d (%s)", NOTIFY_PREFIX, slot_id, slot->title);
    send_notification(teacher_id, notify_msg);
    save_notification(teacher_id, notify_msg);

    char booking_id_str[10];
    snprintf(booking_id_str, sizeof(booking_id_str), "%d", new_booking->booking_id);
    return build_response_ok("BOOK_SLOT", booking_id_str);
}

char* handle_get_booking(const char args[MAX_ARGS][MAX_ARG_LEN]) {
    int b_id = atoi(args[1]); // args[0] là token, args[1] là booking_id

    char booking_key[10];
    id_to_key(b_id, booking_key, sizeof(booking_key), 'B');
    struct tnode *node = tsearch(g_bookings_tree, booking_key);
    if (!node) return build_response_fail("GET_BOOKING", "BookingNotFound");

    Booking *b = (Booking *)node->value;
    
    // Tìm tên giáo viên và tên sinh viên để trả về thông tin đầy đủ nhất
    char t_name[MAX_FULL_NAME_LEN] = "-";
    char s_name[MAX_FULL_NAME_LEN] = "-";
    
    char teacher_key[10];
    id_to_key(b->teacher_id, teacher_key, sizeof(teacher_key),'U');
    struct tnode *tn = tsearch(g_users_tree, teacher_key);
    if (tn) {
        UserData *t_data = (UserData *)tn->value;
        if (t_data) strcpy(t_name, t_data->full_name);
    }
    
    char booker_key[10];
    id_to_key(b->booker_id, booker_key, sizeof(booker_key),'U');
    struct tnode *bn = tsearch(g_users_tree, booker_key);
    if (bn) {
        UserData *s_data = (UserData *)bn->value;
        if (s_data) strcpy(s_name, s_data->full_name);
    }

    char start_str[DATE_TIME_LEN], end_str[DATE_TIME_LEN];
    struct tm tm_start, tm_end;
    localtime_r(&b->start_time, &tm_start);
    localtime_r(&b->end_time, &tm_end);
    strftime(start_str, DATE_TIME_LEN, "%Y-%m-%d %H:%M", &tm_start);
    strftime(end_str, DATE_TIME_LEN, "%Y-%m-%d %H:%M", &tm_end);

    // Chuỗi trả về đầy đủ các trường trong file lưu trữ + tên hiển thị
    // Định dạng: OK|ID|TeacherID|TeacherName|StudentID|StudentName|StartTime|EndTime|Type|Title|Status|Note
    char data[LINE_MAX_LEN];
    snprintf(data, sizeof(data), "%d|%d|%s|%d|%s|%s|%s|%s|%s|%d|%s",
             b->booking_id, b->teacher_id, t_name, b->booker_id, s_name, start_str, end_str, 
             b->meeting_type, b->title, b->status, b->note_content);

    return build_response_ok("GET_BOOKING", data);
}

char* handle_cancel_book(const char args[MAX_ARGS][MAX_ARG_LEN], int user_id) {
    const char *booking_id_str = args[1];
    int booking_id = atoi(booking_id_str);
    
    char booking_key[10];
    id_to_key(booking_id, booking_key, sizeof(booking_key), 'B');

    struct tnode *booking_node = tsearch(g_bookings_tree, booking_key);
    if (booking_node == NULL) {
        return build_response_fail("CANCEL_BOOK", "NotFound");
    }
    
    Booking *booking = (Booking *)booking_node->value;

    if (booking->booker_id != user_id) {
        return build_response_fail("CANCEL_BOOK", "PermissionDenied"); 
    }
    if (booking->status != 0) { // Chỉ cho phép hủy booking đang Pending
        return build_response_fail("CANCEL_BOOK", "InvalidStatus (Not Pending)");
    }

    booking->status = 2; // 2: Canceled
    
    // Nếu đây là Individual slot, trả lại trạng thái cho slot.
    if (strcmp(booking->meeting_type, "individual") == 0) {
        char slot_key[10];
        id_to_key(booking->slot_id, slot_key, sizeof(slot_key), 'S');
        struct tnode *slot_node = tsearch(g_slots_tree, slot_key);

        if (slot_node != NULL) {
            TimeSlot *slot = (TimeSlot *)slot_node->value;
            slot->is_available = 1; // 1: Available lại
            save_slots_data(g_slots_tree);
        }
    }
    
    save_bookings_data(g_bookings_tree);

    // --- NOTIFY TEACHER ---
    char notify_msg[256];
    snprintf(notify_msg, sizeof(notify_msg), "%s|CANCEL_BOOKING|Student canceled booking %d", NOTIFY_PREFIX, booking_id);
    send_notification(booking->teacher_id, notify_msg);
    save_notification(booking->teacher_id, notify_msg);

    return build_response_ok("CANCEL_BOOK", NULL);
}


char* handle_week_schedule(const char args[MAX_ARGS][MAX_ARG_LEN], int user_id, const char *role) {
    const char *date_str = args[1]; 
    
    time_t week_start = datetime_to_timestamp(date_str); 
    if (week_start == (time_t)-1) {
        return build_response_fail("WEEK", "InvalidTimeFormat");
    }

    // Snap to Monday (Lùi về thứ 2)
    struct tm tm_storage;
    struct tm *tm_val;
    tm_val = localtime_r(&week_start, &tm_storage);
    if (!tm_val) return build_response_fail("WEEK", "InternalError_Time");

    // tm_wday: 0=Sun, 1=Mon, ..., 6=Sat. We want Mon=0 offset, Sun=6 offset.
    int days_to_mon = (tm_val->tm_wday + 6) % 7;
    week_start -= days_to_mon * 24 * 3600;
    
    // Điều chỉnh để tìm 00:00 của ngày bắt đầu tuần và 00:00 của ngày sau ngày kết thúc
    time_t week_end = week_start + 7 * 24 * 3600; 

    DynamicBuffer db;
    db_init(&db, LINE_MAX_LEN);
    if (!db.buffer) {
        return build_response_fail("WEEK", "InternalError");
    }

    // Prepend Start Date of the week (YYYY-MM-DD)
    char start_date_str[20];
    timestamp_to_date(week_start, start_date_str, sizeof(start_date_str));

    int count = 0;
    
    if (strcmp(role, "Teacher") == 0) {
        // --- LOGIC CHO GIÁO VIÊN: Xem danh sách Slot ---
        struct tnode *current = left_most(g_slots_tree->root);
        while (current != NULL) {
            TimeSlot *s = (TimeSlot *)current->value;
            
            if (s->teacher_id == user_id && 
                s->start_time >= week_start && s->start_time < week_end &&
                s->is_available != 2) // Không lấy slot đã hủy
            {
                char datetime_range[40];
                format_datetime_range(s->start_time, s->end_time, datetime_range, sizeof(datetime_range));
                
                // Xác định trạng thái Booked/Free
                int is_booked = 0;
                if (strcmp(s->slot_type, "individual") == 0) {
                    if (s->is_available == 0) is_booked = 1;
                } else {
                    // Group: Check nếu có booking nào active
                    struct tnode *bc = left_most(g_bookings_tree->root);
                    while(bc) {
                        Booking *b = (Booking*)bc->value;
                        if (b->slot_id == s->slot_id && b->status != 2) {
                            is_booked = 1;
                            break;
                        }
                        bc = next(bc);
                    }
                }

                // Format: SlotID,Range,Title,Type,Status
                char record[LINE_MAX_LEN];
                snprintf(record, LINE_MAX_LEN, "%s%d,%s,%s,%s,%s", 
                        (count > 0 ? ";" : ""), 
                        s->slot_id, datetime_range, s->title, s->slot_type, 
                        is_booked ? "Booked" : "Free");
                
                db_append(&db, record);
                count++;
            }
            current = next(current);
        }
    } else {
        // --- LOGIC CHO SINH VIÊN: Xem Booking ---
        struct tnode *current = left_most(g_bookings_tree->root);
        while (current != NULL) {
            Booking *b = (Booking *)current->value;
            
            if (b->booker_id == user_id && b->status == 0 && 
                b->start_time >= week_start && b->start_time < week_end) 
            {
                char teacher_name[MAX_FULL_NAME_LEN] = "Unknown";
                char teacher_key[10];
                id_to_key(b->teacher_id, teacher_key, sizeof(teacher_key),'U');
                struct tnode *tn = tsearch(g_users_tree, teacher_key);
                if (tn) {
                    UserData *t_data = (UserData *)tn->value; 
                    if (t_data) strncpy(teacher_name, t_data->full_name, sizeof(teacher_name));
                }

                char datetime_range[40];
                format_datetime_range(b->start_time, b->end_time, datetime_range, sizeof(datetime_range));
                
                // Format: booking_id,Range,Title,Type,TeacherName
                char record[LINE_MAX_LEN];
                snprintf(record, LINE_MAX_LEN, "%s%d,%s,%s,%s,%s", 
                        (count > 0 ? ";" : ""), 
                        b->booking_id, datetime_range, b->title, b->meeting_type, teacher_name);
                db_append(&db, record);
                count++;
            }
            current = next(current);
        }
    }

    char* data = db_get_and_detach(&db);
    
    DynamicBuffer resp_db;
    size_t est_size = (data ? strlen(data) : 0) + 128;
    db_init(&resp_db, est_size);

    if (resp_db.buffer) {
        char header[64];
        snprintf(header, sizeof(header), "WEEK_RESP|OK|%s|", start_date_str);
        db_append(&resp_db, header);
        if (data) db_append(&resp_db, data);
    }
    char* response = db_get_and_detach(&resp_db);
    free(data);
    return response;
}