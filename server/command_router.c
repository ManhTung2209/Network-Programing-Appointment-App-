#include "command_router.h"
#include "server_logic.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define BUFFER_SIZE 4096

// Hàm chính điều phối lệnh
char* route_and_handle_command(const ParsedCommand *pc, ClientSession *session) {

    const char *cmd = pc->command;
    if (cmd[0] == '\0') {
        return build_response_fail("ERROR", "NoCommand");
    }
    
    // Kiểm tra xem lệnh có yêu cầu xác thực không
    int requires_auth = (strcmp(cmd, "REGISTER") != 0 && strcmp(cmd, "LOGIN") != 0);

    if (requires_auth && session->user_id == 0) 
    {
        // Token không hợp lệ hoặc phiên chưa đăng nhập
        return build_response_fail("ERROR", "InvalidToken");
    }

    // --------------------------------------------------
    // 3. Định tuyến (Router) và Kiểm tra Tham số/Quyền hạn
    // --------------------------------------------------

    // --- A. Authentication ---
    if (strcmp(cmd, "REGISTER") == 0) {
        if (pc->arg_count != 3) return build_response_fail(cmd, "InvalidArguments");
        return handle_register(pc->args);
    } 
    else if (strcmp(cmd, "LOGIN") == 0) {
        if (pc->arg_count != 2) return build_response_fail(cmd, "InvalidArguments");
        return handle_login(pc->args, session);
    } 
    else if (strcmp(cmd, "LOGOUT") == 0) {
        if (pc->arg_count != 1) return build_response_fail(cmd, "InvalidArguments");
        return handle_logout(session);
    } 
    else if (strcmp(cmd, "GET_NOTIFICATIONS") == 0) {
        if (pc->arg_count != 1) return build_response_fail(cmd, "InvalidArguments");
        return handle_get_notifications(session->user_id);
    }
     
    // --- B. Teacher Functions (Giáo viên) ---
    else if (strcmp(cmd, "INIT_SLOT") == 0) {
        if (strcmp(session->role, "Teacher") != 0) return build_response_fail(cmd, "PermissionDenied");
        if (pc->arg_count != 4) return build_response_fail(cmd, "InvalidArguments"); // Datetime_range, Type, Title
        return handle_init_slot(pc->args, session->user_id);
    }
    else if (strcmp(cmd, "GET_SLOT") == 0) {
        if (pc->arg_count != 2) return build_response_fail(cmd, "InvalidArguments"); // Token, SlotID
        return handle_get_slot(pc->args);
    }
    else if (strcmp(cmd, "MOD_SLOT") == 0) {
        if (strcmp(session->role, "Teacher") != 0) return build_response_fail(cmd, "PermissionDenied");
        if (pc->arg_count != 5) return build_response_fail(cmd, "InvalidArguments"); // slot_id, Datetime_range, Type, Title
        return handle_mod_slot(pc->args, session->user_id); // Cần triển khai
    }
    else if (strcmp(cmd, "DAY_BOOKED") == 0) {
        if (strcmp(session->role, "Teacher") != 0) return build_response_fail(cmd, "PermissionDenied");
        if (pc->arg_count != 2) return build_response_fail(cmd, "InvalidArguments"); // yyyy-mm-dd
        return handle_day_booked(pc->args, session->user_id); // Cần triển khai
    }
    else if (strcmp(cmd, "SEND_NOTE") == 0) {
        if (strcmp(session->role, "Teacher") != 0) {return build_response_fail(cmd, "PermissionDenied");}
        if (pc->arg_count != 3) {return build_response_fail(cmd, "InvalidArguments"); }
        return handle_send_note(pc->args, session->user_id); 
    }   
    else if (strcmp(cmd, "GET_HIS") == 0) {
         // Cả Teacher và Student đều có thể xem lịch sử
         if (pc->arg_count != 1) return build_response_fail(cmd, "InvalidArguments");
         return handle_get_history(session->user_id, session->role); // Cần triển khai
    }


    // --- C. Student Functions ---
    else if (strcmp(cmd, "GET_TEACHER") == 0) {
        // Lệnh này chỉ cần Token (đã được check tự động ở đầu hàm route)
        if (pc->arg_count != 1) return build_response_fail(cmd, "InvalidArguments");
        return handle_get_teacher();
    }
    else if (strcmp(cmd, "FREE_SCHEDULE") == 0) {
        if (strcmp(session->role, "Student") != 0) return build_response_fail(cmd, "PermissionDenied");
        if (pc->arg_count != 2) return build_response_fail(cmd, "InvalidArguments"); // teacher_id
        return handle_free_schedule(pc->args); // Cần triển khai
    }
    else if (strcmp(cmd, "BOOK_SLOT") == 0) {
        if (strcmp(session->role, "Student") != 0) return build_response_fail(cmd, "PermissionDenied");
        if (pc->arg_count != 3) return build_response_fail(cmd, "InvalidArguments"); // teacher_id, slot_id
        return handle_book_slot(pc->args, session->user_id);
    }
    else if (strcmp(cmd, "GET_BOOKING") == 0) {
        if (pc->arg_count != 2) return build_response_fail(cmd, "InvalidArguments");
        return handle_get_booking(pc->args);
    }
    else if (strcmp(cmd, "CANCEL_BOOK") == 0) {
        if (strcmp(session->role, "Student") != 0) return build_response_fail(cmd, "PermissionDenied");
        if (pc->arg_count != 2) return build_response_fail(cmd, "InvalidArguments"); // booking_id
        return handle_cancel_book(pc->args, session->user_id);
    }
    else if (strcmp(cmd, "WEEK") == 0) {
        if (pc->arg_count != 2) return build_response_fail(cmd, "InvalidArguments"); // Token, Date
        return handle_week_schedule(pc->args, session->user_id, session->role); 
    }

    else {
        return build_response_fail("ERROR", "UnknownCommand");
    }
}

/**
 * @brief Wrapper for route_command - fills response buffer
 */
void route_command(ParsedCommand *pc, char *response, ClientSession *session) {
    char *result = route_and_handle_command(pc, session);
    if (result) {
        strncpy(response, result, BUFFER_SIZE - 1);
        response[BUFFER_SIZE - 1] = '\0';
        free(result);
    } else {
        strcpy(response, "ERROR|InternalError");
    }
}