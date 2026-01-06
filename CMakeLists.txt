cmake_minimum_required(VERSION 3.10)
project(TeacherStudentSystem C)

# Cấu hình chuẩn C
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Thêm đường dẫn header
include_directories(common server include)

# Tìm thư viện Thread (pthread)
find_package(Threads REQUIRED)

# Liệt kê các file nguồn
set(SOURCES
    server/main_server.c
    server/server_logic.c
    server/command_router.c
    server/file_handler.c
    common/bst_generic.c
    common/cmd_parser.c
)

# Tạo file thực thi
add_executable(server_app ${SOURCES})

# Liên kết các thư viện dựa trên hệ điều hành
target_link_libraries(server_app PRIVATE Threads::Threads)
 
# Chỉ định output thư mục (tùy chọn)
set_target_properties(server_app PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})