cmake_minimum_required(VERSION 3.16)

add_executable(event_bus_service
    src/main.cpp
)

target_link_libraries(event_bus_service PRIVATE
    libiouring_server::ServerWeb
    demo_shared
)

target_include_directories(event_bus_service PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../shared/include
)

target_compile_features(event_bus_service PRIVATE cxx_std_23)
target_compile_options(event_bus_service PRIVATE -Wall -Wextra -Wpedantic)
