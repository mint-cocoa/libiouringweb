cmake_minimum_required(VERSION 3.16)

add_executable(realtime_gateway_service
    src/main.cpp
    src/realtime_gateway_service.cpp
)

target_include_directories(realtime_gateway_service
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../shared/include
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(realtime_gateway_service PRIVATE
    libiouring_server::ServerWeb
    demo_shared
)

target_compile_features(realtime_gateway_service PRIVATE cxx_std_23)
target_compile_options(realtime_gateway_service PRIVATE -Wall -Wextra -Wpedantic)
