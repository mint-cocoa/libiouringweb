cmake_minimum_required(VERSION 3.16)

add_library(demo_shared
    shared/src/HttpClient.cpp
    shared/src/TraceEvent.cpp
)

target_include_directories(demo_shared
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/shared/include
)

target_link_libraries(demo_shared
    PRIVATE
        nlohmann_json::nlohmann_json
        libiouring_server::ServerWeb
)

target_compile_features(demo_shared PUBLIC cxx_std_23)
target_compile_options(demo_shared PRIVATE -Wall -Wextra -Wpedantic)

add_subdirectory(identity)
add_subdirectory(app_api)
add_subdirectory(state_store)
add_subdirectory(event_bus)
add_subdirectory(realtime_gateway)
add_subdirectory(edge)
