cmake_minimum_required(VERSION 3.16)

add_executable(demo_server
    src/auth_service.cpp
    src/domain_store.cpp
    src/main.cpp
    src/realtime_hub.cpp
)

target_include_directories(demo_server
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(demo_server
    PRIVATE
        libiouring_server::ServerWeb
)

target_compile_features(demo_server PRIVATE cxx_std_23)
target_compile_options(demo_server PRIVATE -Wall -Wextra -Wpedantic)
