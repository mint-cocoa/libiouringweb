cmake_minimum_required(VERSION 3.16)

add_executable(state_store_service
    src/main.cpp
)

target_link_libraries(state_store_service PRIVATE
    libiouring_server::ServerWeb
    demo_shared
)

target_include_directories(state_store_service PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/include
)

target_compile_features(state_store_service PRIVATE cxx_std_23)
target_compile_options(state_store_service PRIVATE -Wall -Wextra -Wpedantic)
