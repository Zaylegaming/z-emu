add_library(network STATIC EXCLUDE_FROM_ALL
    announce_multiplayer_session.cpp
    announce_multiplayer_session.h
    artic_base/artic_base_client.cpp
    artic_base/artic_base_client.h
    artic_base/artic_base_common.h
    network.cpp
    network.h
    online/certificates.cpp
    online/certificates.h
    online/online.cpp
    online/online.h
    online/socket.h
    online/tunnel.cpp
    online/tunnel.h
    online/web_socket.cpp
    online/web_socket.h
    packet.cpp
    packet.h
    precompiled_headers.h
    room.cpp
    room.h
    room_member.cpp
    room_member.h
    socket_manager.cpp
    socket_manager.h
    verify_user.cpp
    verify_user.h
)

create_target_directory_groups(network)

if (ENABLE_WEB_SERVICE)
    target_link_libraries(network PRIVATE web_service)
endif()

target_link_libraries(network PRIVATE citra_common enet Boost::serialization httplib json-headers
                      juice-static mozilla-ca)
target_compile_definitions(network PRIVATE ONLINE_SERVICE_URL="${ONLINE_SERVICE_URL}")
if (WIN32)
    target_link_libraries(network PRIVATE crypt32)
endif()

if (CITRA_USE_PRECOMPILED_HEADERS)
    target_precompile_headers(network PRIVATE precompiled_headers.h)
endif()
