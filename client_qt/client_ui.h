#ifndef CLIENT_UI_H
#define CLIENT_UI_H

// Hàm chạy vòng lặp chính của UI (Menu, Nhập liệu)
void ui_input_loop(int sock);

// Hàm xử lý và hiển thị bản tin nhận được từ Server
void ui_print_response(const char *msg);

#endif
