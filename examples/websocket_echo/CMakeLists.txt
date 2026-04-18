cmake_minimum_required(VERSION 3.22)

add_executable(websocket_echo
    src/main.cpp
)

target_link_libraries(websocket_echo PRIVATE
    libiouring_server::ServerWeb
)

target_compile_features(websocket_echo PRIVATE cxx_std_23)
target_compile_options(websocket_echo PRIVATE -Wall -Wextra -Wpedantic)
