#include "file_handler.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

#define DATE_TIME_LEN 20 

static int load_data_generic(const char *filename, struct tree *data_tree, 
                             int (*parse_line)(const char *, struct tree *, int *), 
                             int *next_id_ptr);

static int save_data_generic(const char *filename, struct tree *data_tree, 
                             void (*write_node)(struct tnode *, FILE *));


// Logic chung cho Tải dữ liệu từ file vào BST (GIỮ NGUYÊN) 
static int load_data_generic(const char *filename, struct tree *data_tree, 
                             int (*parse_line)(const char *, struct tree *, int *), 
                             int *next_id_ptr) {
    FILE *fp = fopen(filename, "r");
    if (fp == NULL) { 
        if (next_id_ptr) *next_id_ptr = 1;  // ✅ Kiểm NULL trước
        return 0; 
    }
    char line[LINE_MAX_LEN];
    int max_id = 0;
    while (fgets(line, sizeof(line), fp)) {
        line[strcspn(line, "\n")] = 0; 
        int current_id = parse_line(line, data_tree, &max_id);
        if (current_id == -1) {
            fprintf(stderr, "WARNING: Skipping malformed line in %s: %s\n", filename, line);
        }
    }
    fclose(fp);
    if (next_id_ptr) *next_id_ptr = max_id + 1;  // ✅ Kiểm NULL trước
    return 0;
}

static int save_data_generic(const char *filename, struct tree *data_tree, 
                             void (*write_node)(struct tnode *, FILE *)) {
    char tmp_filename[512];
    snprintf(tmp_filename, sizeof(tmp_filename), "%s.tmp", filename);

    FILE *fp = fopen(tmp_filename, "w");
    if (fp == NULL) { 
        perror("Error opening temporary file for saving"); 
        return -1; 
    }

    if (data_tree != NULL && data_tree->root != NULL) { 
        write_node(data_tree->root, fp); 
    }

    if (fclose(fp) != 0) { 
        perror("Error closing temporary file"); 
        remove(tmp_filename);
        return -1; 
    }

    if (remove(filename) != 0) {
    }

    if (rename(tmp_filename, filename) != 0) { 
        perror("Error performing atomic rename");
        remove(tmp_filename); 
        return -1; 
    }

    return 0;
}


// -----------------------------------------------------------
// I. Triển khai Load Data (Parsing Cụ thể)
// -----------------------------------------------------------

// --- USER (UserData) ---
int load_users_data(struct tree *users_tree, int *next_id) {
    FILE *f = fopen(USER_FILE, "r");
    if (!f) {
        if (next_id) *next_id = 1;
        return 0;
    }

    char line[1024];
    int max_id = 0;
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '[' || strlen(line) < 5) continue;

        UserData *u = (UserData *)malloc(sizeof(UserData));
        // ID,Username,Password,Role
        if (sscanf(line, "%d,%99[^,],%64[^,],%9s", &u->user_id, u->full_name, u->password, u->role) == 4) {
            
            char key[15];
            snprintf(key, sizeof(key), "U%d", u->user_id);
            tput(users_tree, key, u);
            if (u->user_id > max_id) max_id = u->user_id;
        } else {
            free(u);
        }
    }
    if (next_id) *next_id = max_id + 1;
    fclose(f);
    return 0;
}

// --- SLOT (TimeSlot) (GIỮ NGUYÊN) ---
int load_slots_data(struct tree *slots_tree, int *next_id) {
    FILE *f = fopen(SLOT_FILE, "r");
    if (!f) {
        if (next_id) *next_id = 1;
        return 0;
    }

    char line[1024];
    int max_id = 0;
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '[' || strlen(line) < 5) continue; // Bỏ qua header/dòng trống

        TimeSlot *s = (TimeSlot *)malloc(sizeof(TimeSlot));
        long long t_start = 0, t_end = 0;
        // Đọc 7 trường dữ liệu từ file slots.txt
        if (sscanf(line, "%d,%d,%lld,%lld,%[^,],%[^,],%d", 
                   &s->slot_id, &s->teacher_id, &t_start, &t_end, 
                   s->slot_type, s->title, &s->is_available) == 7) {
            // BỎ QUA NẾU TIMESTAMP KHÔNG HỢP LỆ (Fix lỗi Invalid-Time do dữ liệu cũ)
            if (t_start <= 0 || t_end <= 0) {
                free(s);
                continue;
            }
            s->start_time = (time_t)t_start;
            s->end_time = (time_t)t_end;
            
            char key[15];
            snprintf(key, sizeof(key), "S%d", s->slot_id);
            tput(slots_tree, key, s);
            if (s->slot_id > max_id) max_id = s->slot_id;
        } else {
            free(s);
        }
    }
    if (next_id) *next_id = max_id + 1;
    fclose(f);
    return 0;
}

// --- BOOKING (Booking) ---
int load_bookings_data(struct tree *bookings_tree, int *next_id) {
    FILE *f = fopen(BOOKING_FILE, "r");
    if (!f) {
        if (next_id) *next_id = 1;
        return 0;
    }

    char line[2048];
    int max_id = 0;
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '[' || strlen(line) < 5) continue;
 
        Booking *b = (Booking *)malloc(sizeof(Booking));
        long long t_start = 0, t_end = 0, t_recorded = 0;
        // Đọc dữ liệu booking (12 trường)
        // Note: note_title và note_content có thể chứa khoảng trắng, dùng %[^,]
        if (sscanf(line, "%d,%d,%d,%d,%[^,],%lld,%lld,%[^,],%d,%[^,]",
                   &b->booking_id, &b->slot_id, &b->booker_id, &b->teacher_id,
                   b->title, &t_start, &t_end, b->meeting_type,
                   &b->status, b->note_content) >= 9) {
            
            if (t_start <= 0 || t_end <= 0) {
                free(b);
                continue;
            }
            b->start_time = (time_t)t_start;
            b->end_time = (time_t)t_end;
            
            char key[15];
            snprintf(key, sizeof(key), "B%d", b->booking_id);
            tput(bookings_tree, key, b);
            if (b->booking_id > max_id) max_id = b->booking_id;
        } else {
            free(b);
        }
    }
    if (next_id) *next_id = max_id + 1;
    fclose(f);
    return 0;
}


// -----------------------------------------------------------
// II. Triển khai Save Data (Formatting Cụ thể)
// -----------------------------------------------------------

// --- USER (UserData)  ---
static void write_user_node(struct tnode *node, FILE *fp) {
    if (node == NULL) return;
    write_user_node(node->left, fp);
    UserData *u = (UserData *)node->value;
    fprintf(fp, "%d,%s,%s,%s\n", u->user_id, u->full_name, u->password, u->role);
    write_user_node(node->right, fp);
}
int save_users_data(struct tree *users_tree) { return save_data_generic(USER_FILE, users_tree, write_user_node); }

// --- SLOT (TimeSlot) ---
int save_slots_data(struct tree *slots_tree) {
    FILE *f = fopen(SLOT_FILE, "w");
    if (!f) return -1;

    struct tnode *curr = left_most(slots_tree->root);
    while (curr) {
        TimeSlot *s = (TimeSlot *)curr->value;
        fprintf(f, "%d,%d,%lld,%lld,%s,%s,%d\n", 
                s->slot_id, s->teacher_id, (long long)s->start_time, (long long)s->end_time, 
                s->slot_type, s->title, s->is_available);
        curr = next(curr);
    }
    fclose(f);
    return 0;
}

// --- BOOKING (Booking) ---
int save_bookings_data(struct tree *bookings_tree) {
    FILE *f = fopen(BOOKING_FILE, "w");
    if (!f) return -1;

    struct tnode *curr = left_most(bookings_tree->root);
    while (curr) {
        Booking *b = (Booking *)curr->value;
        fprintf(f, "%d,%d,%d,%d,%s,%lld,%lld,%s,%d,%s\n", 
                b->booking_id, b->slot_id, b->booker_id, b->teacher_id, b->title, 
                (long long)b->start_time, (long long)b->end_time, b->meeting_type, b->status,
                b->note_content);
        curr = next(curr);
    }
    fclose(f);
    return 0;
}

// --- NOTIFICATION ---
void save_notification(int user_id, const char *message) {
    FILE *f = fopen("notifications.txt", "a"); // Mở chế độ append
    if (!f) return;

    time_t now = time(NULL);
    // Format: Timestamp,UserID,IsRead,Message
    fprintf(f, "%lld,%d,0,%s\n", (long long)now, user_id, message);
    
    fclose(f);
}
