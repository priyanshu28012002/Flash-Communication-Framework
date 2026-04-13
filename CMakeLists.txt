cmake_minimum_required(VERSION 3.16)
project(commframe VERSION 1.0.0 LANGUAGES CXX)

# ─────────────────────────────────────────────
#  Global settings
# ─────────────────────────────────────────────
set(CMAKE_CXX_STANDARD          17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS        OFF)

# Build type default
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(COMMFRAME_BUILD_EXAMPLES "Build example programs" ON)
option(COMMFRAME_BUILD_TESTS    "Build unit tests"       OFF)

# ─────────────────────────────────────────────
#  Library sources
# ─────────────────────────────────────────────
set(COMMFRAME_SOURCES
    src/mmap_transport.cpp
    src/tcp_transport.cpp
    src/udp_transport.cpp
    src/serial_transport.cpp
    src/broker.cpp
    src/node.cpp
)

add_library(commframe STATIC ${COMMFRAME_SOURCES})

target_include_directories(commframe
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_compile_options(commframe PRIVATE
    -Wall -Wextra -Wpedantic
    $<$<CONFIG:Release>:-O2>
    $<$<CONFIG:Debug>:-g -O0 -fsanitize=address,undefined>
)

# pthreads
find_package(Threads REQUIRED)
target_link_libraries(commframe PUBLIC Threads::Threads rt)

# ─────────────────────────────────────────────
#  Examples
# ─────────────────────────────────────────────
if(COMMFRAME_BUILD_EXAMPLES)
    
    # UDP broadcast
    add_executable(example_udp_bcast    examples/src/udp/udp_broadcast.cpp)

    # Serial loopback (requires /dev/ttyUSB0 or socat virtual pair)
    add_executable(example_serial       examples/src/dev/serial_demo.cpp)

    # ipc
    add_executable(example_mmap_writer  examples/src/ipc/mmap_writer.cpp)
    add_executable(example_mmap_reader  examples/src/ipc/mmap_reader.cpp)
    add_executable(publisher_main       examples/src/ipc/publisher_main.cpp)
    add_executable(subscriber_main       examples/src/ipc/subscriber_main.cpp)
    add_executable(lidar       examples/src/octoRobot/lidar.cpp)
    add_executable(mcu       examples/src/octoRobot/mcu.cpp)

    add_executable(publisher_shared_type       examples/src/ipc/publisher_shared_type.cpp)
    add_executable(subscriber_shared_type       examples/src/ipc/subscriber_shared_type.cpp)

    # udp
    add_executable(udp_receiver       examples/src/udp/udp_receiver.cpp)
    add_executable(udp_sender       examples/src/udp/udp_sender.cpp)
    
    #tcp
    add_executable(example_tcp_server   examples/src/tcp/tcp_server.cpp)
    add_executable(example_tcp_client   examples/src/tcp/tcp_client.cpp)
    add_executable(tcp_receiver   examples/src/tcp/tcp_receiver.cpp)
    add_executable(tcp_sender   examples/src/tcp/tcp_sender.cpp)
     add_executable(tcp_sender_ip   examples/src/tcp/tcp_sender_ip.cpp)
    add_executable(tcp_receiver_ip   examples/src/tcp/tcp_receiver_ip.cpp)
  
 


    foreach(tgt
        example_mmap_writer 
        example_mmap_reader
        example_tcp_server
        example_tcp_client
        example_udp_bcast
        example_serial
        lidar
        mcu
        publisher_main
        subscriber_main
        publisher_shared_type
        subscriber_shared_type
        udp_receiver
        udp_sender
        tcp_receiver
        tcp_sender
        tcp_sender_ip
        tcp_receiver_ip
    )
        target_link_libraries(${tgt} PRIVATE commframe)
    endforeach()
endif()

# ─────────────────────────────────────────────
#  Install
# ─────────────────────────────────────────────
include(GNUInstallDirs)

install(TARGETS commframe
    EXPORT  commframeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT commframeTargets
    FILE      commframeTargets.cmake
    NAMESPACE commframe::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/commframe
)