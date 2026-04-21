cmake_minimum_required(VERSION 3.16)

add_executable(edge_service
    src/main.cpp
)

target_link_libraries(edge_service PRIVATE
    libiouring_server::ServerWeb
    demo_shared
)

target_include_directories(edge_service PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/include
)

target_compile_features(edge_service PRIVATE cxx_std_23)
target_compile_options(edge_service PRIVATE -Wall -Wextra -Wpedantic)
