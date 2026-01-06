cmake_minimum_required(VERSION 3.10)
project(AppointmentClient C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Tìm thư viện Thread (pthread) cho Client
find_package(Threads REQUIRED)

set(SOURCES
    client_main.c
    client_ui.c
    network_client.c
    ../common/cmd_parser.c
)

add_executable(AppointmentClient ${SOURCES})

target_link_libraries(AppointmentClient PRIVATE Threads::Threads)

target_include_directories(AppointmentClient PRIVATE . ../common ../include)