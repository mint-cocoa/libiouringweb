# --- ServerCore tests ---

add_executable(test_mpsc_queue core/test_mpsc_queue.cpp)
target_link_libraries(test_mpsc_queue PRIVATE ServerCore GTest::gtest_main)
add_test(NAME test_mpsc_queue COMMAND test_mpsc_queue)

add_executable(test_session_lifecycle io/test_session_lifecycle.cpp)
target_link_libraries(test_session_lifecycle PRIVATE ServerCore GTest::gtest_main)
add_test(NAME test_session_lifecycle COMMAND test_session_lifecycle)

add_executable(test_session_partial_send io/test_session_partial_send.cpp)
target_link_libraries(test_session_partial_send PRIVATE ServerCore GTest::gtest_main)
add_test(NAME test_session_partial_send COMMAND test_session_partial_send)

add_executable(test_session_inactivity io/test_session_inactivity.cpp)
target_link_libraries(test_session_inactivity PRIVATE ServerCore GTest::gtest_main)
add_test(NAME test_session_inactivity COMMAND test_session_inactivity)

add_executable(test_session_remote_addr io/test_session_remote_addr.cpp)
target_link_libraries(test_session_remote_addr PRIVATE ServerCore GTest::gtest_main)
add_test(NAME test_session_remote_addr COMMAND test_session_remote_addr)

add_executable(test_listener_accept_flags io/test_listener_accept_flags.cpp)
target_link_libraries(test_listener_accept_flags PRIVATE ServerCore GTest::gtest_main)
add_test(NAME test_listener_accept_flags COMMAND test_listener_accept_flags)

add_executable(test_cross_thread_flow io/test_cross_thread_flow.cpp)
target_link_libraries(test_cross_thread_flow PRIVATE ServerCore GTest::gtest_main)
add_test(NAME test_cross_thread_flow COMMAND test_cross_thread_flow)

add_executable(test_job_queue job/test_job_queue.cpp)
target_link_libraries(test_job_queue PRIVATE ServerCore GTest::gtest_main)
add_test(NAME test_job_queue COMMAND test_job_queue)

add_executable(test_poll_add ring/test_poll_add.cpp)
target_link_libraries(test_poll_add PRIVATE ServerCore GTest::gtest_main)
add_test(NAME test_poll_add COMMAND test_poll_add)

add_executable(test_timeout ring/test_timeout.cpp)
target_link_libraries(test_timeout PRIVATE ServerCore GTest::gtest_main)
add_test(NAME test_timeout COMMAND test_timeout)

# --- ServerWeb tests ---

add_executable(test_upstream_session web/UpstreamSessionTest.cpp)
target_link_libraries(test_upstream_session PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_upstream_session COMMAND test_upstream_session)

add_executable(test_upstream_pool web/UpstreamPoolTest.cpp)
target_link_libraries(test_upstream_pool PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_upstream_pool COMMAND test_upstream_pool)

add_executable(test_reverse_proxy web/ReverseProxyTest.cpp)
target_link_libraries(test_reverse_proxy PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_reverse_proxy COMMAND test_reverse_proxy)

add_executable(test_reverse_proxy_headers web/test_reverse_proxy_headers.cpp)
target_link_libraries(test_reverse_proxy_headers PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_reverse_proxy_headers COMMAND test_reverse_proxy_headers)

add_executable(test_reverse_proxy_integration web/ReverseProxyIntegrationTest.cpp)
target_link_libraries(test_reverse_proxy_integration PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_reverse_proxy_integration COMMAND test_reverse_proxy_integration)

add_executable(test_cookie_auth web/test_cookie_auth.cpp)
target_link_libraries(test_cookie_auth PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_cookie_auth COMMAND test_cookie_auth)

add_executable(test_framework_api_sample web/test_framework_api_sample.cpp)
target_link_libraries(test_framework_api_sample PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_framework_api_sample COMMAND test_framework_api_sample)

add_executable(test_http_request web/test_http_request.cpp)
target_link_libraries(test_http_request PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_http_request COMMAND test_http_request)

add_executable(test_middleware web/test_middleware.cpp)
target_link_libraries(test_middleware PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_middleware COMMAND test_middleware)

add_executable(test_router web/test_router.cpp)
target_link_libraries(test_router PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_router COMMAND test_router)

add_executable(test_radix_tree web/test_radix_tree.cpp)
target_link_libraries(test_radix_tree PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_radix_tree COMMAND test_radix_tree)

add_executable(test_process_executor web/test_process_executor.cpp)
target_link_libraries(test_process_executor PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_process_executor COMMAND test_process_executor)

add_executable(test_ws_frame_builder web/test_ws_frame_builder.cpp)
target_link_libraries(test_ws_frame_builder PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_ws_frame_builder COMMAND test_ws_frame_builder)

add_executable(test_upstream_session_streaming web/test_upstream_session_streaming.cpp)
target_link_libraries(test_upstream_session_streaming PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_upstream_session_streaming COMMAND test_upstream_session_streaming)

add_executable(test_ws_proxy_bidirectional web/test_ws_proxy_bidirectional.cpp)
target_link_libraries(test_ws_proxy_bidirectional PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_ws_proxy_bidirectional COMMAND test_ws_proxy_bidirectional)

add_executable(test_sse_response web/test_sse_response.cpp)
target_link_libraries(test_sse_response PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_sse_response COMMAND test_sse_response)

add_executable(test_static_files web/test_static_files.cpp)
target_link_libraries(test_static_files PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_static_files COMMAND test_static_files)

add_executable(test_http_parser web/test_http_parser.cpp)
target_link_libraries(test_http_parser PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_http_parser COMMAND test_http_parser)

add_executable(test_http_parser_limits web/test_http_parser_limits.cpp)
target_link_libraries(test_http_parser_limits PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_http_parser_limits COMMAND test_http_parser_limits)

add_executable(test_http_response_framing web/test_http_response_framing.cpp)
target_link_libraries(test_http_response_framing PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_http_response_framing COMMAND test_http_response_framing)

add_executable(test_http_server_timeouts web/test_http_server_timeouts.cpp)
target_link_libraries(test_http_server_timeouts PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_http_server_timeouts COMMAND test_http_server_timeouts)

add_executable(test_web_server_signal web/test_web_server_signal.cpp)
target_link_libraries(test_web_server_signal PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_web_server_signal COMMAND test_web_server_signal)

add_executable(test_ws_frame_parser_limits web/test_ws_frame_parser_limits.cpp)
target_link_libraries(test_ws_frame_parser_limits PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_ws_frame_parser_limits COMMAND test_ws_frame_parser_limits)

add_executable(test_ws_frame_parser web/test_ws_frame_parser.cpp)
target_link_libraries(test_ws_frame_parser PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_ws_frame_parser COMMAND test_ws_frame_parser)

add_executable(test_ws_handshake web/test_ws_handshake.cpp)
target_link_libraries(test_ws_handshake PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_ws_handshake COMMAND test_ws_handshake)

add_executable(test_ws_integration web/test_ws_integration.cpp)
target_link_libraries(test_ws_integration PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_ws_integration COMMAND test_ws_integration)

add_executable(test_http_session_request_id web/test_http_session_request_id.cpp)
target_link_libraries(test_http_session_request_id PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_http_session_request_id COMMAND test_http_session_request_id)

add_executable(test_jwt_codec web/test_jwt_codec.cpp)
target_link_libraries(test_jwt_codec PRIVATE ServerWeb GTest::gtest_main)
add_test(NAME test_jwt_codec COMMAND test_jwt_codec)
