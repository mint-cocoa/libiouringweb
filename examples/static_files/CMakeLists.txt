cmake_minimum_required(VERSION 3.22)

add_executable(static_files
    src/main.cpp
)

target_link_libraries(static_files PRIVATE
    libiouring_server::ServerWeb
)

target_compile_features(static_files PRIVATE cxx_std_23)
target_compile_options(static_files PRIVATE -Wall -Wextra -Wpedantic)
