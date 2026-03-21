cmake_minimum_required(VERSION 3.16)
project(flash VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD          17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS        OFF)


# add_library(flash STATIC
#     src/mmap_channel.cpp
# )

install(DIRECTORY include/
    DESTINATION include
)


# target_include_directories(flash
#     PUBLIC
#         $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
#         $<INSTALL_INTERFACE:include>
# )


# add_executable(flash_publisher  src/publisher.cpp)
add_executable(demo src/publisher.cpp)
# target_link_libraries(demo  PRIVATE flash)
# target_link_libraries(flash_subscriber PRIVATE flash)