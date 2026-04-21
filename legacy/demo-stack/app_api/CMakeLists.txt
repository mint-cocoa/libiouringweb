cmake_minimum_required(VERSION 3.16)

add_executable(app_api_service
    src/main.cpp
)

target_include_directories(app_api_service PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/include
)

target_link_libraries(app_api_service PRIVATE
    libiouring_server::ServerWeb
    demo_shared
)

target_compile_features(app_api_service PRIVATE cxx_std_23)
target_compile_options(app_api_service PRIVATE -Wall -Wextra -Wpedantic)
