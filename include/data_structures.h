#ifndef DATA_STRUCTURES_H
#define DATA_STRUCTURES_H

#include <time.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MAX_USERNAME_LEN 256
#define MAX_PASS_LEN 65
#define MAX_FULL_NAME_LEN 100
#define MAX_ROLE_LEN 10
#define MAX_SLOT_TYPE_LEN 20
#define MAX_STATUS_LEN 20
#define MAX_TITLE_LEN 100
#define MAX_CONTENT_LEN 1024
#define DATE_TIME_LEN 20
#define MAX_TOKEN_LEN 20
// --- Cấu trúc Dữ liệu Chính ---

// 1. Dữ liệu Người dùng (User)
typedef struct {
    int user_id;
    char password[MAX_PASS_LEN];
    char full_name[MAX_FULL_NAME_LEN];
    char role[MAX_ROLE_LEN]; // "Teacher" hoặc "Student"
} UserData;

// 2. Dữ liệu Khe thời gian rảnh (Slot)
typedef struct {
    int slot_id;
    int teacher_id;
    time_t start_time; 
    time_t end_time;
    char slot_type[MAX_SLOT_TYPE_LEN]; 
    char title[MAX_TITLE_LEN];
    int is_available;   // 1: Available, 0: Unavailable (for Individual slot), 2: Canceled/Deleted
} TimeSlot;

// 3. Dữ liệu các suất đăng ký (Booking) - ĐÃ THÊM TRƯỜNG NOTE
typedef struct {
    int booking_id;
    int slot_id;
    int booker_id; // Student ID
    int teacher_id;
    char title[MAX_TITLE_LEN]; 
    time_t start_time; 
    time_t end_time;
    char meeting_type[MAX_SLOT_TYPE_LEN]; // "individual" hoặc "group"
    int status; // 0: Pending, 1: Completed (Has Note), 2: Canceled
    
    // TRƯỜNG NOTE/BIÊN BẢN 
    char note_content[MAX_CONTENT_LEN];

     
} Booking;

#ifdef __cplusplus
}
#endif

#endif