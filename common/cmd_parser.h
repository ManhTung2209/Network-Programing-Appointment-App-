#ifndef CMD_PARSER_H
#define CMD_PARSER_H

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "data_structures.h" 

#ifdef __cplusplus
extern "C" {
#endif

#define MAX_ARGS 10 
#define MAX_CMD_LEN 50
#define MAX_ARG_LEN 1024 // Dùng kích thước lớn nhất cho tham số


typedef struct {
    char command[MAX_CMD_LEN];
    char args[MAX_ARGS][MAX_ARG_LEN];
    int arg_count;
} ParsedCommand;


ParsedCommand parse_client_command(const char *raw_data);

char* build_response_ok(const char *cmd, const char *data_list);

char* build_response_fail(const char *cmd, const char *error_code);

int parse_send_note_arg(const char *arg_str, int *teacher_id, int *student_id, 
                        char *title, char *content);

#ifdef __cplusplus
}
#endif
 
#endif 