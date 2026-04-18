cmake_minimum_required(VERSION 3.22)

add_executable(rest_json
    src/main.cpp
)

target_link_libraries(rest_json PRIVATE
    libiouring_server::ServerWeb
)

target_compile_features(rest_json PRIVATE cxx_std_23)
target_compile_options(rest_json PRIVATE -Wall -Wextra -Wpedantic)
