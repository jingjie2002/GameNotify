cmake_minimum_required(VERSION 3.21)
project(GameNotify VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
  add_compile_options(/utf-8)
endif()

find_package(Qt5 5.15 REQUIRED COMPONENTS Core Network Widgets)

set(MYSQL_ROOT "" CACHE PATH "MySQL installation root with include/mysql.h and lib/libmysql.lib")
set(_mysql_root_hint "${MYSQL_ROOT}")
if(NOT _mysql_root_hint)
  find_program(MYSQL_CLIENT_EXECUTABLE NAMES mysql)
  if(MYSQL_CLIENT_EXECUTABLE)
    get_filename_component(_mysql_bin_dir "${MYSQL_CLIENT_EXECUTABLE}" DIRECTORY)
    get_filename_component(_mysql_root_hint "${_mysql_bin_dir}" DIRECTORY)
  endif()
endif()

find_path(MYSQL_INCLUDE_DIR mysql.h HINTS "${_mysql_root_hint}/include")
find_library(MYSQL_LIBRARY NAMES libmysql HINTS "${_mysql_root_hint}/lib")
if(NOT MYSQL_INCLUDE_DIR OR NOT MYSQL_LIBRARY)
  message(FATAL_ERROR "MySQL C client headers/library not found; add mysql.exe to PATH or set MYSQL_ROOT to the installation directory")
endif()

add_library(gamenotify_protocol STATIC
  src/protocol/frame.cpp
  src/protocol/frame.h
)
target_include_directories(gamenotify_protocol PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gamenotify_protocol PUBLIC Qt5::Core)

add_library(gamenotify_business STATIC
  src/business/notice_input.cpp
  src/business/notice_input.h
)
target_include_directories(gamenotify_business PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gamenotify_business PUBLIC Qt5::Core)

add_library(gamenotify_db STATIC src/db/connection.cpp src/db/connection.h)
target_include_directories(gamenotify_db PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src" "${MYSQL_INCLUDE_DIR}")
target_link_libraries(gamenotify_db PUBLIC Qt5::Core "${MYSQL_LIBRARY}")

add_library(gamenotify_repository STATIC
  src/business/repository.cpp
  src/business/repository.h
)
target_include_directories(gamenotify_repository PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gamenotify_repository PUBLIC gamenotify_business gamenotify_db Qt5::Core)

add_executable(gamenotify_cli src/cli.cpp)
target_link_libraries(gamenotify_cli PRIVATE gamenotify_repository)

add_library(gamenotify_redis STATIC src/redis/client.cpp src/redis/client.h)
target_include_directories(gamenotify_redis PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gamenotify_redis PUBLIC Qt5::Network)

add_executable(gamenotify_server
  src/server/main.cpp
  src/server/notice_server.cpp
  src/server/notice_server.h
  src/server/request_handler.cpp
  src/server/request_handler.h
  src/server/scheduler.cpp
  src/server/scheduler.h
)
target_link_libraries(gamenotify_server PRIVATE gamenotify_repository gamenotify_protocol gamenotify_redis Qt5::Network)

add_executable(gamenotify_desktop WIN32
  src/desktop/main.cpp
  src/desktop/desktop_window.cpp
  src/desktop/desktop_window.h
)
target_link_libraries(gamenotify_desktop PRIVATE gamenotify_protocol Qt5::Network Qt5::Widgets)

add_executable(gamenotify_env_smoke src/env_smoke.cpp)
target_include_directories(gamenotify_env_smoke PRIVATE "${MYSQL_INCLUDE_DIR}")
target_link_libraries(gamenotify_env_smoke PRIVATE
  gamenotify_protocol Qt5::Core Qt5::Network Qt5::Widgets "${MYSQL_LIBRARY}"
)

enable_testing()
add_test(NAME protocol_frame COMMAND gamenotify_env_smoke --frame-check)

add_executable(gamenotify_notice_input_test tests/notice_input_test.cpp)
target_link_libraries(gamenotify_notice_input_test PRIVATE gamenotify_business)
add_test(NAME notice_input COMMAND gamenotify_notice_input_test)

add_executable(gamenotify_desktop_flow_test
  tests/desktop_flow_test.cpp
  src/desktop/desktop_window.cpp
  src/desktop/desktop_window.h
)
target_link_libraries(gamenotify_desktop_flow_test PRIVATE gamenotify_protocol Qt5::Network Qt5::Widgets)

add_executable(gamenotify_stage3_business_test tests/stage3-business-test.cpp)
target_link_libraries(gamenotify_stage3_business_test PRIVATE gamenotify_repository)

add_executable(gamenotify_redis_protocol_test tests/redis_protocol_test.cpp)
target_link_libraries(gamenotify_redis_protocol_test PRIVATE gamenotify_redis)
add_test(NAME redis_protocol COMMAND gamenotify_redis_protocol_test)
