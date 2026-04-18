cmake_minimum_required(VERSION 3.22)

add_executable(sse
    src/main.cpp
)

target_link_libraries(sse PRIVATE
    libiouring_server::ServerWeb
)

target_compile_features(sse PRIVATE cxx_std_23)
target_compile_options(sse PRIVATE -Wall -Wextra -Wpedantic)
