cmake_minimum_required(VERSION 3.21)
project(GameNotify VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt5 5.15 REQUIRED COMPONENTS Core Network Widgets)

set(MYSQL_ROOT "" CACHE PATH "MySQL installation root with include/mysql.h and lib/libmysql.lib")
find_path(MYSQL_INCLUDE_DIR mysql.h HINTS "${MYSQL_ROOT}/include")
find_library(MYSQL_LIBRARY NAMES libmysql HINTS "${MYSQL_ROOT}/lib")
if(NOT MYSQL_INCLUDE_DIR OR NOT MYSQL_LIBRARY)
  message(FATAL_ERROR "MySQL C client headers/library not found; set MYSQL_ROOT")
endif()

add_library(gamenotify_protocol STATIC
  src/protocol/frame.cpp
  src/protocol/frame.h
)
target_include_directories(gamenotify_protocol PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gamenotify_protocol PUBLIC Qt5::Core)

add_executable(gamenotify_env_smoke src/env_smoke.cpp)
target_include_directories(gamenotify_env_smoke PRIVATE "${MYSQL_INCLUDE_DIR}")
target_link_libraries(gamenotify_env_smoke PRIVATE
  gamenotify_protocol Qt5::Core Qt5::Network Qt5::Widgets "${MYSQL_LIBRARY}"
)

enable_testing()
add_test(NAME protocol_frame COMMAND gamenotify_env_smoke --frame-check)
