cmake_minimum_required(VERSION 3.10)
project(otsl-gateway C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_compile_options(-Wall -Wextra -Werror -g -O2)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SQLITE3 REQUIRED sqlite3)
pkg_check_modules(LIBUUID REQUIRED uuid)

set(CJSON_DIR ${CMAKE_SOURCE_DIR}/third_party/cjson)

set(COMMON_INCLUDES
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/include/otsl
    ${CMAKE_SOURCE_DIR}/include/local_device_manager
    ${CMAKE_SOURCE_DIR}/include/home_device_manager
    ${CMAKE_SOURCE_DIR}/include/device_query_service
    ${CMAKE_SOURCE_DIR}/include/orchestration
    ${CMAKE_SOURCE_DIR}/include/business
    ${CMAKE_SOURCE_DIR}/include/cloud_mqtt
    ${CMAKE_SOURCE_DIR}/include/adapters
    ${CJSON_DIR}
)

add_library(otsl_cjson STATIC
    ${CJSON_DIR}/cJSON.c
)
target_include_directories(otsl_cjson PUBLIC ${CJSON_DIR})
target_compile_options(otsl_cjson PRIVATE -w)

set(OTSL_ENGINE_SOURCES
    src/otsl/cap_id_map.c
    src/otsl/mapping_pool.c
    src/otsl/expression_executor.c
    src/otsl/expr_parser.c
    src/otsl/config_validator.c
    src/otsl/zigbee_builder.c
    src/otsl/uart_builder.c
    src/otsl/uplink_parser.c
    src/otsl/otsl_engine.c
)

set(LOCAL_DEVICE_SOURCES
    src/local_device_manager/local_device_db.c
    src/local_device_manager/local_device_manager.c
)

set(HOME_DEVICE_SOURCES
    src/home_device_manager/home_device_db.c
    src/home_device_manager/home_device_manager.c
)

set(ORCHESTRATION_SOURCES
    src/orchestration/property_handler.c
    src/orchestration/event_dispatcher.c
    src/orchestration/cloud_sync_manager.c
)

set(BUSINESS_SOURCES
    src/business/scene_manager.c
    src/business/security_center.c
    src/business/cross_gateway_controller.c
)

set(ADAPTER_SOURCES
    src/adapters/zigbee_adapter.c
    src/adapters/uart_adapter.c
)

set(MQTT_SOURCES
    src/cloud_mqtt/mqtt_client.c
)

set(SIM_SOURCES
    src/sim/zigbee_sim.c
)

set(COMMON_SOURCES
    src/device_query_service/device_query_service.c
    src/log.c
    src/db_core.c
    src/db_schema.c
)

add_executable(otsl-gateway
    src/main.c
    ${COMMON_SOURCES}
    ${OTSL_ENGINE_SOURCES}
    ${LOCAL_DEVICE_SOURCES}
    ${HOME_DEVICE_SOURCES}
    ${ORCHESTRATION_SOURCES}
    ${BUSINESS_SOURCES}
    ${ADAPTER_SOURCES}
    ${MQTT_SOURCES}
)

target_include_directories(otsl-gateway PRIVATE ${COMMON_INCLUDES})
target_link_libraries(otsl-gateway PRIVATE
    otsl_cjson
    ${SQLITE3_LIBRARIES}
    ${LIBUUID_LIBRARIES}
    pthread
    m
)

add_executable(otsl-zigbee-sim
    ${SIM_SOURCES}
    ${COMMON_SOURCES}
    ${OTSL_ENGINE_SOURCES}
    ${LOCAL_DEVICE_SOURCES}
    ${HOME_DEVICE_SOURCES}
    ${ORCHESTRATION_SOURCES}
    ${ADAPTER_SOURCES}
)

target_include_directories(otsl-zigbee-sim PRIVATE ${COMMON_INCLUDES})
target_link_libraries(otsl-zigbee-sim PRIVATE
    otsl_cjson
    ${SQLITE3_LIBRARIES}
    ${LIBUUID_LIBRARIES}
    pthread
    m
)

add_executable(otsl-cli
    src/cli.c
    ${COMMON_SOURCES}
    ${OTSL_ENGINE_SOURCES}
    ${LOCAL_DEVICE_SOURCES}
    ${HOME_DEVICE_SOURCES}
    ${ORCHESTRATION_SOURCES}
    ${MQTT_SOURCES}
)

target_include_directories(otsl-cli PRIVATE ${COMMON_INCLUDES})
target_link_libraries(otsl-cli PRIVATE
    otsl_cjson
    ${SQLITE3_LIBRARIES}
    ${LIBUUID_LIBRARIES}
    pthread
    m
)

option(ENABLE_TESTS "Build unit tests" OFF)

if(ENABLE_TESTS)
    enable_testing()

    function(add_otsl_test test_name test_source)
        add_executable(${test_name}
            ${test_source}
            ${COMMON_SOURCES}
            ${OTSL_ENGINE_SOURCES}
            ${LOCAL_DEVICE_SOURCES}
            ${HOME_DEVICE_SOURCES}
            ${ORCHESTRATION_SOURCES}
            ${ADAPTER_SOURCES}
        )
        target_include_directories(${test_name} PRIVATE ${COMMON_INCLUDES})
        target_link_libraries(${test_name} PRIVATE
            otsl_cjson
            ${SQLITE3_LIBRARIES}
            ${LIBUUID_LIBRARIES}
            pthread
            m
        )
        add_test(NAME ${test_name} COMMAND ${test_name}
                 WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    endfunction()

    add_otsl_test(test_cap_id_map tests/test_cap_id_map.c)
    add_otsl_test(test_expr tests/test_expr.c)
    add_otsl_test(test_mapping tests/test_mapping.c)
    add_otsl_test(test_frame tests/test_frame.c)
    add_otsl_test(test_db tests/test_db.c)
    add_otsl_test(test_local_device_manager tests/test_local_device_manager.c)
    add_otsl_test(test_home_device_manager tests/test_home_device_manager.c)
    add_otsl_test(test_orchestration tests/test_orchestration.c)
    add_otsl_test(test_integration tests/test_integration.c)
endif()
