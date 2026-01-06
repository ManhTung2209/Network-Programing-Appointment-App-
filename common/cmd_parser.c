#include "cmd_parser.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define RESPONSE_BUFFER 2048 

// -----------------------------------------------------------
// A. Triển khai Hàm Parser Chính
// -----------------------------------------------------------
// ... (GIỮ NGUYÊN parse_client_command) ...
ParsedCommand parse_client_command(const char *raw_data) {
    ParsedCommand pc = {0};
    if (raw_data == NULL) return pc;

    // Tạo bản sao để sử dụng strtok 
    char *temp_data = strdup(raw_data);
    if (temp_data == NULL) return pc; 

    // Kiểm tra và loại bỏ ký tự xuống dòng 
    temp_data[strcspn(temp_data, "\r\n")] = '\0';
 
    char *token = temp_data;
    int index = 0;

    // Lặp qua các token được phân tách bởi '|'
    while ((token = strtok(token, "|")) != NULL && index < MAX_ARGS + 1) { // +1 cho CMD
        
        if (index == 0) {
            // Lệnh (CMD)
            strncpy(pc.command, token, MAX_CMD_LEN - 1);
            pc.command[MAX_CMD_LEN - 1] = '\0';
        } else {
            // Tham số (ARG)
            strncpy(pc.args[index - 1], token, MAX_ARG_LEN - 1);
            pc.args[index - 1][MAX_ARG_LEN - 1] = '\0';
            pc.arg_count++;
        }
        
        token = NULL; // Thiết lập lại token cho các lần gọi strtok tiếp theo
        index++;
    }

    free(temp_data);
    return pc;
}


// -----------------------------------------------------------
// B. Triển khai Hàm Builder Phản hồi (GIỮ NGUYÊN)
// -----------------------------------------------------------
// ... (GIỮ NGUYÊN build_response_ok và build_response_fail) ...

char* build_response_ok(const char *cmd, const char *data_list) {
    
    char cmd_resp[MAX_CMD_LEN + 5]; 
    snprintf(cmd_resp, sizeof(cmd_resp), "%s_RESP", cmd);

    // Cấp phát bộ đệm phản hồi
    char *response = (char*)malloc(RESPONSE_BUFFER);
    if (response == NULL) return NULL;

    // Gán giá trị và trả về
    if (data_list && data_list[0] != '\0') {
        snprintf(response, RESPONSE_BUFFER, "%s|OK|%s", cmd_resp, data_list);
    } else {
        snprintf(response, RESPONSE_BUFFER, "%s|OK", cmd_resp);
    }
    
    return response;
}

char* build_response_fail(const char *cmd, const char *error_code) {
    // Định dạng phản hồi: CMD_RESP|FAIL|ERROR_CODE

    char cmd_resp[MAX_CMD_LEN + 5];
    snprintf(cmd_resp, sizeof(cmd_resp), "%s_RESP", cmd);

    char *response = (char*)malloc(RESPONSE_BUFFER);
    if (response == NULL) return NULL;
    
    snprintf(response, RESPONSE_BUFFER, "%s|FAIL|%s", cmd_resp, error_code);
    
    return response;
}


// -----------------------------------------------------------
// C. Triển khai Hàm Xử lý Tham số Phức tạp (SEND_NOTE)
// -----------------------------------------------------------

int parse_send_note_arg(const char *arg_str, int *host_id, int *booker_id, char *title, char *content) {
    if (arg_str == NULL || host_id == NULL || booker_id == NULL || title == NULL || content == NULL) {
        return -1;
    }

    char temp_str[MAX_CONTENT_LEN]; 
    strncpy(temp_str, arg_str, MAX_CONTENT_LEN - 1);
    temp_str[MAX_CONTENT_LEN - 1] = '\0';
    
    char *token = temp_str;
    
    // 1. host_id
    char *comma1 = strchr(token, ',');
    if (comma1 == NULL) return -1;
    *comma1 = '\0';
    *host_id = atoi(token);
    token = comma1 + 1;
    
    // 2. student_id_placeholder (Vẫn cần đọc để giữ format cũ)
    char *comma2 = strchr(token, ',');
    if (comma2 == NULL) return -1;
    *comma2 = '\0';
    *booker_id = atoi(token); // Vẫn đọc nhưng không dùng trong server_logic
    token = comma2 + 1;

    // 3. Title
    char *comma3 = strchr(token, ',');
    if (comma3 == NULL) return -1;
    *comma3 = '\0';
    strncpy(title, token, MAX_TITLE_LEN - 1);
    title[MAX_TITLE_LEN - 1] = '\0';
    
    // 4. Content (Phần còn lại của chuỗi sau dấu phẩy thứ ba)
    token = comma3 + 1;
    strncpy(content, token, MAX_CONTENT_LEN - 1);
    content[MAX_CONTENT_LEN - 1] = '\0';

    return 0; // Thành công
}