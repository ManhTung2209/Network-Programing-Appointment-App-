#ifndef FILE_HANDLER_H
#define FILE_HANDLER_H

#include "bst_generic.h"
#include "data_structures.h"
#include <time.h>
#include <stddef.h> 
 
#ifdef __cplusplus
extern "C" {
#endif

#define LINE_MAX_LEN 2048
// --- Khai báo các Hằng số Tên File ---
#define USER_FILE        "users.txt"
#define SLOT_FILE        "slots.txt"
#define BOOKING_FILE     "bookings.txt"

// --- I. Hàm Tải Dữ liệu từ File vào BST (Load Data) ---
int load_users_data(struct tree *users_tree, int *next_id);
int load_slots_data(struct tree *slots_tree, int *next_id);
int load_bookings_data(struct tree *bookings_tree, int *next_id);

// Compatibility wrapper functions
static inline int load_users_from_file(struct tree *t) { return load_users_data(t, NULL); }
static inline int load_slots_from_file(struct tree *t) { return load_slots_data(t, NULL); }
static inline int load_bookings_from_file(struct tree *t) { return load_bookings_data(t, NULL); }


// --- II. Hàm Lưu Dữ liệu từ BST ra File (Save Data - Atomic Write) ---
int save_users_data(struct tree *users_tree);
int save_slots_data(struct tree *slots_tree);
int save_bookings_data(struct tree *bookings_tree);	

// --- NOTIFICATION ---
void save_notification(int user_id, const char *message);

// --- III. Hàm Tiện ích Chuyển đổi Thời gian ---

time_t datetime_to_timestamp(const char *date_str);
int datetime_range_to_timestamps(const char *datetime_range_str, time_t *start_time, time_t *end_time);
void timestamp_to_datetime(time_t ts, char *buffer, size_t buffer_size);
void timestamp_to_date(time_t timestamp, char *buffer, size_t buffer_size);

#ifdef __cplusplus
}
#endif

#endif // FILE_HANDLER_H