cmake_minimum_required(VERSION 3.16)
project(liburingweb VERSION 4.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(FetchContent)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

set(LIBIOURING_SERVER_PACKAGE_NAME libiouring_server)
set(LIBIOURING_SERVER_GENERATED_INCLUDE_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/generated/include")
file(MAKE_DIRECTORY "${LIBIOURING_SERVER_GENERATED_INCLUDE_DIR}/libiouring_server")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.h.in"
    "${LIBIOURING_SERVER_GENERATED_INCLUDE_DIR}/libiouring_server/version.h"
    @ONLY
)

FetchContent_Declare(
    spdlog
    GIT_REPOSITORY https://github.com/gabime/spdlog.git
    GIT_TAG        v1.15.1
)
FetchContent_MakeAvailable(spdlog)

find_package(PkgConfig REQUIRED)
pkg_check_modules(URING REQUIRED IMPORTED_TARGET liburing)
find_package(Threads REQUIRED)
find_package(OpenSSL REQUIRED)

FetchContent_Declare(
    llhttp
    GIT_REPOSITORY https://github.com/nodejs/llhttp.git
    GIT_TAG        release/v9.3.1
    GIT_SHALLOW    TRUE
)
set(LLHTTP_BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
set(LLHTTP_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF)
FetchContent_MakeAvailable(llhttp)

FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.11.3
    GIT_SHALLOW    TRUE
)
set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(nlohmann_json)

option(LIBURINGWEB_TRACY "Enable Tracy Profiler" OFF)
if(LIBURINGWEB_TRACY)
    FetchContent_Declare(
        tracy
        GIT_REPOSITORY https://github.com/wolfpld/tracy.git
        GIT_TAG        v0.13.1
        GIT_SHALLOW    TRUE
    )
    set(TRACY_ENABLE ON CACHE BOOL "" FORCE)
    set(TRACY_ON_DEMAND ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(tracy)
endif()

set(LIBURINGWEB_SANITIZER "off" CACHE STRING
    "Sanitizer to enable (tsan|asan|ubsan|asan+ubsan|off)")
if(LIBURINGWEB_TRACY AND NOT LIBURINGWEB_SANITIZER STREQUAL "off")
    message(WARNING "Tracy and sanitizers are enabled together; use with care.")
endif()

if(NOT LIBURINGWEB_SANITIZER STREQUAL "off")
    set(SAN_COMMON_FLAGS -fno-omit-frame-pointer -g)

    if(LIBURINGWEB_SANITIZER STREQUAL "tsan")
        list(APPEND SAN_COMMON_FLAGS -fsanitize=thread)
    elseif(LIBURINGWEB_SANITIZER STREQUAL "asan")
        list(APPEND SAN_COMMON_FLAGS -fsanitize=address)
    elseif(LIBURINGWEB_SANITIZER STREQUAL "ubsan")
        list(APPEND SAN_COMMON_FLAGS -fsanitize=undefined)
    elseif(LIBURINGWEB_SANITIZER STREQUAL "asan+ubsan")
        list(APPEND SAN_COMMON_FLAGS -fsanitize=address,undefined)
    else()
        message(FATAL_ERROR "Unknown sanitizer: ${LIBURINGWEB_SANITIZER}")
    endif()

    add_compile_options(${SAN_COMMON_FLAGS})
    add_link_options(${SAN_COMMON_FLAGS})
    message(STATUS "Sanitizer enabled: ${LIBURINGWEB_SANITIZER}")
endif()

add_library(ServerCore STATIC
    src/ring/RingBuffer.cpp
    src/ring/IoRing.cpp
    src/io/Session.cpp
    src/io/Listener.cpp
    src/job/GlobalQueue.cpp
    src/job/JobQueue.cpp
    src/job/JobTimer.cpp
)

add_library(${LIBIOURING_SERVER_PACKAGE_NAME}::ServerCore ALIAS ServerCore)

target_include_directories(ServerCore
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${LIBIOURING_SERVER_GENERATED_INCLUDE_DIR}>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(ServerCore
    PUBLIC
        PkgConfig::URING
        Threads::Threads
    PRIVATE
        spdlog::spdlog
)

if(LIBURINGWEB_TRACY)
    target_link_libraries(ServerCore PUBLIC Tracy::TracyClient)
endif()

target_compile_options(ServerCore PRIVATE -Wall -Wextra -Wpedantic)

add_library(ServerWeb STATIC
    src/web/HttpParser.cpp
    src/web/HttpResponse.cpp
    src/web/HttpSession.cpp
    src/web/Middleware.cpp
    src/web/RadixTree.cpp
    src/web/RouteGroup.cpp
    src/web/Router.cpp
    src/web/WebServer.cpp
    src/web/UpstreamSession.cpp
    src/web/UpstreamPool.cpp
    src/web/ReverseProxy.cpp
    src/web/ProcessExecutor.cpp
    src/web/middleware/Cors.cpp
    src/web/middleware/StaticFiles.cpp
    src/web/middleware/CookieAuth.cpp
    src/web/auth/JwtCodec.cpp
    src/web/ws/WsFrameParser.cpp
    src/web/ws/WsHandshake.cpp
    src/web/ws/WsFrameBuilder.cpp
)

add_library(${LIBIOURING_SERVER_PACKAGE_NAME}::ServerWeb ALIAS ServerWeb)

target_include_directories(ServerWeb
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${LIBIOURING_SERVER_GENERATED_INCLUDE_DIR}>
        $<BUILD_INTERFACE:${nlohmann_json_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(ServerWeb
    PUBLIC
        ServerCore
    PRIVATE
        llhttp_static
        OpenSSL::Crypto
        spdlog::spdlog
)

target_compile_options(ServerWeb PRIVATE -Wall -Wextra -Wpedantic)

option(BUILD_EXAMPLES "Build package-facing examples" ON)
set(_EXAMPLE_DIRS
    examples/hello_http
    examples/rest_json
    examples/static_files
    examples/sse
    examples/websocket_echo
)
if(BUILD_EXAMPLES)
    foreach(_dir IN LISTS _EXAMPLE_DIRS)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_dir}/CMakeLists.txt")
            add_subdirectory(${_dir})
        endif()
    endforeach()
endif()

option(LIBURINGWEB_BUILD_TESTS "Build tests" ON)
option(BUILD_DEMO_APPS "Build demo applications" OFF)
if(LIBURINGWEB_BUILD_TESTS)
    enable_testing()

    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.15.0
    )
    FetchContent_MakeAvailable(googletest)

    add_subdirectory(tests)
endif()

if(BUILD_DEMO_APPS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/apps/CMakeLists.txt")
    add_subdirectory(apps)
endif()

install(
    TARGETS ServerCore ServerWeb llhttp_static spdlog
    EXPORT ${LIBIOURING_SERVER_PACKAGE_NAME}Targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/llhttp
)

install(
    DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)

install(
    DIRECTORY "${nlohmann_json_SOURCE_DIR}/include/nlohmann"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)

install(
    FILES "${LIBIOURING_SERVER_GENERATED_INCLUDE_DIR}/libiouring_server/version.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/libiouring_server"
)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/libiouring_serverConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/libiouring_serverConfig.cmake"
    INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${LIBIOURING_SERVER_PACKAGE_NAME}"
)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/libiouring_serverConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY SameMajorVersion
)

install(
    EXPORT ${LIBIOURING_SERVER_PACKAGE_NAME}Targets
    FILE "${LIBIOURING_SERVER_PACKAGE_NAME}Targets.cmake"
    NAMESPACE ${LIBIOURING_SERVER_PACKAGE_NAME}::
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${LIBIOURING_SERVER_PACKAGE_NAME}"
)

install(
    FILES
        "${CMAKE_CURRENT_BINARY_DIR}/libiouring_serverConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/libiouring_serverConfigVersion.cmake"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${LIBIOURING_SERVER_PACKAGE_NAME}"
)
