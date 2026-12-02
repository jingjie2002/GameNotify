cmake_minimum_required(VERSION 3.21)
project(GameNotify VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC_PATH_PREFIX ON)
if(MSVC)
  add_compile_options(/utf-8)
  set(GAMENOTIFY_MSVC_INCLUDE_PREFIX "" CACHE STRING "Actual /showIncludes prefix; build helper detects the compiler locale")
  if(GAMENOTIFY_MSVC_INCLUDE_PREFIX)
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "${GAMENOTIFY_MSVC_INCLUDE_PREFIX}")
  endif()
endif()

find_package(Qt5 5.15 REQUIRED COMPONENTS Core Network Widgets)
option(GAMENOTIFY_BUILD_DESKTOP "Build the Ela desktop interface" ON)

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

add_library(gamenotify_client STATIC src/client/notice_client.cpp src/client/notice_client.h)
set_target_properties(gamenotify_client PROPERTIES AUTOMOC ON)
target_include_directories(gamenotify_client PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gamenotify_client PUBLIC gamenotify_protocol Qt5::Network)

add_library(gamenotify_business STATIC
  src/business/notice_input.cpp
  src/business/notice_input.h
  src/business/scheduled_time.cpp
  src/business/scheduled_time.h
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

add_library(gamenotify_auth_core STATIC src/auth/password.cpp src/auth/password.h src/auth/sessions.cpp src/auth/sessions.h)
target_include_directories(gamenotify_auth_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gamenotify_auth_core PUBLIC Qt5::Core bcrypt)
target_compile_definitions(gamenotify_auth_core PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
add_library(gamenotify_auth_repository STATIC src/auth/accounts.cpp src/auth/accounts.h)
target_link_libraries(gamenotify_auth_repository PUBLIC gamenotify_auth_core gamenotify_db)
qt5_add_resources(AUTH_SCHEMA_RESOURCE db/auth_schema.qrc)
add_executable(gamenotify_accounts src/accounts_cli.cpp ${AUTH_SCHEMA_RESOURCE})
target_link_libraries(gamenotify_accounts PRIVATE gamenotify_auth_repository)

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
  src/server/service_log.cpp
)
target_link_libraries(gamenotify_server PRIVATE gamenotify_repository gamenotify_protocol gamenotify_redis gamenotify_auth_repository Qt5::Network)

if(GAMENOTIFY_BUILD_DESKTOP)
  configure_file(src/app_version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/app_version.h" @ONLY)
  find_package(Qt5 5.15 REQUIRED COMPONENTS Svg Test)
  set(ELA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/out/dependencies/ElaWidgetTools-454cac2d57a47d3cc28577dc817793aec1881ca7/ElaWidgetTools" CACHE PATH "Pinned Ela headers")
  set(ELA_LIBRARY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/out/build/ela-release/ElaWidgetTools" CACHE PATH "Ela release DLL and import library")
  if(NOT EXISTS "${ELA_ROOT}/ElaWidget.h" OR NOT EXISTS "${ELA_LIBRARY_DIR}/ElaWidgetTools.lib" OR NOT EXISTS "${ELA_LIBRARY_DIR}/ElaWidgetTools.dll")
    message(FATAL_ERROR "Ela desktop dependency is missing; run scripts/verify-qt-environment.ps1 first, or configure GAMENOTIFY_BUILD_DESKTOP=OFF for server-only work")
  endif()
  add_library(ElaWidgetTools SHARED IMPORTED)
  set_target_properties(ElaWidgetTools PROPERTIES IMPORTED_IMPLIB "${ELA_LIBRARY_DIR}/ElaWidgetTools.lib" IMPORTED_LOCATION "${ELA_LIBRARY_DIR}/ElaWidgetTools.dll" INTERFACE_INCLUDE_DIRECTORIES "${ELA_ROOT}")
  qt5_add_resources(DESKTOP_RESOURCES src/desktop/desktop_assets.qrc)
  add_library(gamenotify_ui STATIC
    src/desktop/appearance.cpp src/desktop/appearance.h
    src/desktop/creation_journal.cpp src/desktop/creation_journal.h
    src/desktop/ui_widgets.cpp src/desktop/ui_widgets.h
    src/desktop/fluent_window.cpp src/desktop/fluent_window.h
    src/desktop/fluent_pages.cpp src/desktop/fluent_dialogs.cpp src/desktop/fluent_appearance.cpp src/desktop/fluent_accounts.cpp
    src/desktop/fluent_creation.cpp src/desktop/fluent_diagnostics.cpp
    ${DESKTOP_RESOURCES}
  )
  set_target_properties(gamenotify_ui PROPERTIES AUTOMOC ON)
  target_include_directories(gamenotify_ui PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated")
  target_compile_definitions(gamenotify_ui PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(gamenotify_ui PUBLIC gamenotify_client gamenotify_business Qt5::Widgets Qt5::Svg ElaWidgetTools user32 crypt32)
  add_library(gamenotify_runtime STATIC
    src/launcher/runtime_config.cpp src/launcher/runtime_config.h
    src/launcher/single_instance.cpp src/launcher/single_instance.h
    src/launcher/service_job.cpp src/launcher/service_job.h
    src/launcher/desktop_runtime.cpp src/launcher/desktop_runtime.h
    src/launcher/icon.cpp src/launcher/icon.h
  )
  set_target_properties(gamenotify_runtime PROPERTIES AUTOMOC ON)
  target_link_libraries(gamenotify_runtime PUBLIC gamenotify_ui)
  add_executable(GameNotify WIN32 src/launcher/main.cpp)
  target_link_libraries(GameNotify PRIVATE gamenotify_runtime)
  if(WIN32)
    enable_language(RC)
    add_executable(gamenotify_icon_builder tools/icon_builder.cpp src/launcher/icon.cpp)
    target_include_directories(gamenotify_icon_builder PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(gamenotify_icon_builder PRIVATE Qt5::Widgets)
    set(GAMENOTIFY_ICON_PATH "${CMAKE_CURRENT_BINARY_DIR}/GameNotify.ico")
    add_custom_command(OUTPUT "${GAMENOTIFY_ICON_PATH}" COMMAND gamenotify_icon_builder "${GAMENOTIFY_ICON_PATH}" DEPENDS gamenotify_icon_builder)
    configure_file(src/launcher/GameNotify.rc.in "${CMAKE_CURRENT_BINARY_DIR}/GameNotify.rc" @ONLY)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/GameNotify.rc" PROPERTIES OBJECT_DEPENDS "${GAMENOTIFY_ICON_PATH}")
    target_sources(GameNotify PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/GameNotify.rc" "${GAMENOTIFY_ICON_PATH}")
  endif()
  add_custom_command(TARGET GameNotify POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:ElaWidgetTools>" "$<TARGET_FILE_DIR:GameNotify>")
  add_executable(gamenotify_runtime_config_test tests/runtime_config_test.cpp src/launcher/runtime_config.cpp)
  target_include_directories(gamenotify_runtime_config_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_link_libraries(gamenotify_runtime_config_test PRIVATE Qt5::Core)
  add_test(NAME runtime_config COMMAND gamenotify_runtime_config_test)
  add_executable(gamenotify_lifecycle_test tests/launcher_lifecycle_test.cpp)
  target_link_libraries(gamenotify_lifecycle_test PRIVATE gamenotify_runtime)
  add_executable(gamenotify_connection_recovery_test tests/connection_recovery_test.cpp)
  target_link_libraries(gamenotify_connection_recovery_test PRIVATE gamenotify_runtime)
  add_test(NAME connection_recovery COMMAND gamenotify_connection_recovery_test)
  add_executable(gamenotify_single_instance_test tests/single_instance_test.cpp src/launcher/single_instance.cpp src/launcher/single_instance.h)
  set_target_properties(gamenotify_single_instance_test PROPERTIES AUTOMOC ON)
  target_include_directories(gamenotify_single_instance_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_link_libraries(gamenotify_single_instance_test PRIVATE Qt5::Core Qt5::Network user32)
  target_include_directories(gamenotify_single_instance_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
  add_test(NAME single_instance COMMAND gamenotify_single_instance_test)
  if(WIN32)
    add_executable(gamenotify_unresponsive_service_test WIN32 tests/unresponsive_service_test.cpp)
    add_executable(gamenotify_service_job_test tests/service_job_test.cpp src/launcher/service_job.cpp)
    target_include_directories(gamenotify_service_job_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(gamenotify_service_job_test PRIVATE Qt5::Core)
    add_dependencies(gamenotify_service_job_test gamenotify_unresponsive_service_test)
    add_test(NAME service_job COMMAND gamenotify_service_job_test)
  endif()
  add_executable(gamenotify_desktop WIN32 src/desktop/main.cpp)
  target_link_libraries(gamenotify_desktop PRIVATE gamenotify_ui)
  add_custom_command(TARGET gamenotify_desktop POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:ElaWidgetTools>" "$<TARGET_FILE_DIR:gamenotify_desktop>")
  add_executable(gamenotify_fluent_desktop_test tests/fluent_desktop_test.cpp)
  target_link_libraries(gamenotify_fluent_desktop_test PRIVATE gamenotify_ui Qt5::Test)
  add_executable(gamenotify_startup_window_test tests/startup_window_test.cpp)
  target_link_libraries(gamenotify_startup_window_test PRIVATE gamenotify_ui)
  add_executable(gamenotify_account_flows_desktop_test tests/account_flows_desktop_test.cpp)
  target_link_libraries(gamenotify_account_flows_desktop_test PRIVATE gamenotify_ui)
  add_custom_command(TARGET gamenotify_fluent_desktop_test POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:ElaWidgetTools>" "$<TARGET_FILE_DIR:gamenotify_fluent_desktop_test>")
endif()

add_executable(gamenotify_env_smoke src/env_smoke.cpp)
target_include_directories(gamenotify_env_smoke PRIVATE "${MYSQL_INCLUDE_DIR}")
target_link_libraries(gamenotify_env_smoke PRIVATE
  gamenotify_protocol Qt5::Core Qt5::Network Qt5::Widgets "${MYSQL_LIBRARY}"
)

enable_testing()
add_executable(gamenotify_auth_core_test tests/auth_core_test.cpp)
target_link_libraries(gamenotify_auth_core_test PRIVATE gamenotify_auth_core)
add_test(NAME auth_core COMMAND gamenotify_auth_core_test)
add_executable(gamenotify_auth_client_test tests/auth_client_test.cpp)
target_link_libraries(gamenotify_auth_client_test PRIVATE gamenotify_client)
add_test(NAME auth_client COMMAND gamenotify_auth_client_test)
add_test(NAME protocol_frame COMMAND gamenotify_env_smoke --frame-check)

add_executable(gamenotify_notice_input_test tests/notice_input_test.cpp)
target_link_libraries(gamenotify_notice_input_test PRIVATE gamenotify_business)
add_test(NAME notice_input COMMAND gamenotify_notice_input_test)

add_executable(gamenotify_stage3_business_test tests/stage3-business-test.cpp)
target_link_libraries(gamenotify_stage3_business_test PRIVATE gamenotify_repository)

add_executable(gamenotify_redis_protocol_test tests/redis_protocol_test.cpp)
target_link_libraries(gamenotify_redis_protocol_test PRIVATE gamenotify_redis)
add_test(NAME redis_protocol COMMAND gamenotify_redis_protocol_test)
