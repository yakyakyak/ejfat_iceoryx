cmake_minimum_required(VERSION 3.16)
project(ejfat_iceoryx VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Options
option(BUILD_SIMPLE_TEST "Build simple E2SAR test without iceoryx" ON)
option(BUILD_WITH_ICEORYX "Build iceoryx integration components" ON)

# Find yaml-cpp from conda
set(YAML_CPP_INCLUDE_DIR "$ENV{CONDA_PREFIX}/include")
set(YAML_CPP_LIBRARIES "$ENV{CONDA_PREFIX}/lib/libyaml-cpp.dylib")

find_package(Threads REQUIRED)

# Use pkg-config to find grpc++ and protobuf
find_package(PkgConfig REQUIRED)
pkg_check_modules(GRPCPP REQUIRED grpc++)
pkg_check_modules(PROTOBUF REQUIRED protobuf)

# Manually set Boost from conda environment
set(BOOST_ROOT "$ENV{CONDA_PREFIX}")
set(Boost_INCLUDE_DIRS "${BOOST_ROOT}/include")
set(Boost_LIBRARY_DIRS "${BOOST_ROOT}/lib")

# Find individual Boost libraries (system is header-only in 1.89+)
find_library(Boost_THREAD_LIBRARY boost_thread PATHS ${Boost_LIBRARY_DIRS} NO_DEFAULT_PATH)
find_library(Boost_LOG_LIBRARY boost_log PATHS ${Boost_LIBRARY_DIRS} NO_DEFAULT_PATH)
find_library(Boost_LOG_SETUP_LIBRARY boost_log_setup PATHS ${Boost_LIBRARY_DIRS} NO_DEFAULT_PATH)
find_library(Boost_FILESYSTEM_LIBRARY boost_filesystem PATHS ${Boost_LIBRARY_DIRS} NO_DEFAULT_PATH)
find_library(Boost_PROGRAM_OPTIONS_LIBRARY boost_program_options PATHS ${Boost_LIBRARY_DIRS} NO_DEFAULT_PATH)
find_library(Boost_CHRONO_LIBRARY boost_chrono PATHS ${Boost_LIBRARY_DIRS} NO_DEFAULT_PATH)
find_library(Boost_URL_LIBRARY boost_url PATHS ${Boost_LIBRARY_DIRS} NO_DEFAULT_PATH)

set(Boost_LIBRARIES
    ${Boost_THREAD_LIBRARY}
    ${Boost_LOG_LIBRARY}
    ${Boost_LOG_SETUP_LIBRARY}
    ${Boost_FILESYSTEM_LIBRARY}
    ${Boost_PROGRAM_OPTIONS_LIBRARY}
    ${Boost_CHRONO_LIBRARY}
    ${Boost_URL_LIBRARY}
)

message(STATUS "Boost from conda: ${BOOST_ROOT}")
message(STATUS "Boost libraries: ${Boost_LIBRARIES}")

# E2SAR - use ~/Projects/E2SAR installation
set(E2SAR_ROOT "$ENV{HOME}/Projects/E2SAR")
set(E2SAR_INCLUDE_DIRS "${E2SAR_ROOT}/include" "${E2SAR_ROOT}/build/src")
set(E2SAR_LIBRARY_DIRS "${E2SAR_ROOT}/build/src")
set(E2SAR_LIBRARIES "${E2SAR_ROOT}/build/src/libe2sar.a")

message(STATUS "E2SAR Include: ${E2SAR_INCLUDE_DIRS}")
message(STATUS "E2SAR Library: ${E2SAR_LIBRARIES}")

# Build ejfat_iceoryx library
if(BUILD_WITH_ICEORYX)
    # Create the library with all source files
    add_library(ejfat_iceoryx STATIC
        src/metrics/GatewayMetrics.cpp
        src/config/GatewayConfig.cpp
        src/config/ServiceDescription.cpp
        src/gateway/E2sarToIceoryxGateway.cpp
        src/gateway/IceoryxToE2sarGateway.cpp
        src/gateway/BidirectionalGateway.cpp
    )

    target_include_directories(ejfat_iceoryx PUBLIC
        ${CMAKE_SOURCE_DIR}/include
        ${E2SAR_INCLUDE_DIRS}
        ${E2SAR_ROOT}/build/grpc  # Generated grpc headers
        ${Boost_INCLUDE_DIRS}
        ${GRPCPP_INCLUDE_DIRS}
        ${PROTOBUF_INCLUDE_DIRS}
        ${YAML_CPP_INCLUDE_DIR}
    )

    target_link_libraries(ejfat_iceoryx PUBLIC
        ${E2SAR_LIBRARIES}
        ${YAML_CPP_LIBRARIES}
        ${GRPCPP_LIBRARIES}
        ${PROTOBUF_LIBRARIES}
        ${Boost_LIBRARIES}
        Threads::Threads
    )

    target_link_directories(ejfat_iceoryx PUBLIC
        ${Boost_LIBRARY_DIRS}
        ${GRPCPP_LIBRARY_DIRS}
        ${PROTOBUF_LIBRARY_DIRS}
    )

    set_target_properties(ejfat_iceoryx PROPERTIES
        BUILD_RPATH "${E2SAR_LIBRARY_DIRS}"
        INSTALL_RPATH "${E2SAR_LIBRARY_DIRS}"
    )
endif()

# iceoryx - from Conan
if(BUILD_WITH_ICEORYX)
    find_package(iceoryx REQUIRED)

    # Link iceoryx to our library
    target_link_libraries(ejfat_iceoryx PUBLIC iceoryx::iceoryx)

    # GTest from conda (manual configuration)
    set(GTEST_INCLUDE_DIRS "$ENV{CONDA_PREFIX}/include")
    set(GTEST_LIBRARIES "$ENV{CONDA_PREFIX}/lib/libgtest.dylib")
    set(GTEST_MAIN_LIBRARIES "$ENV{CONDA_PREFIX}/lib/libgtest_main.dylib")

    message(STATUS "Found iceoryx from Conan")
    message(STATUS "GTest libraries: ${GTEST_LIBRARIES}")
endif()

# Simple test executable (no iceoryx required)
if(BUILD_SIMPLE_TEST)
    add_executable(simple_e2sar_test test/simple_e2sar_test.cpp)

    target_include_directories(simple_e2sar_test PRIVATE
        ${E2SAR_INCLUDE_DIRS}
        ${Boost_INCLUDE_DIRS}
        ${GRPCPP_INCLUDE_DIRS}
        ${PROTOBUF_INCLUDE_DIRS}
    )

    target_link_libraries(simple_e2sar_test PRIVATE
        ${E2SAR_LIBRARIES}
        ${GRPCPP_LIBRARIES}
        ${PROTOBUF_LIBRARIES}
        ${Boost_LIBRARIES}
        Threads::Threads
    )

    target_link_directories(simple_e2sar_test PRIVATE
        ${Boost_LIBRARY_DIRS}
        ${GRPCPP_LIBRARY_DIRS}
        ${PROTOBUF_LIBRARY_DIRS}
    )

    # Set rpath for finding E2SAR library
    set_target_properties(simple_e2sar_test PROPERTIES
        BUILD_RPATH "${E2SAR_LIBRARY_DIRS}"
        INSTALL_RPATH "${E2SAR_LIBRARY_DIRS}"
    )
endif()

# Integration test with iceoryx (requires iceoryx)
if(BUILD_WITH_ICEORYX)
    add_executable(test_loopback test/integration/test_loopback.cpp)

    target_include_directories(test_loopback PRIVATE
        ${CMAKE_SOURCE_DIR}/include
        ${E2SAR_INCLUDE_DIRS}
        ${Boost_INCLUDE_DIRS}
        ${GRPCPP_INCLUDE_DIRS}
        ${PROTOBUF_INCLUDE_DIRS}
        ${YAML_CPP_INCLUDE_DIR}
        ${GTEST_INCLUDE_DIRS}
    )

    target_link_libraries(test_loopback PRIVATE
        ejfat_iceoryx
        ${GTEST_LIBRARIES}
        ${GTEST_MAIN_LIBRARIES}
    )

    target_link_directories(test_loopback PRIVATE
        ${Boost_LIBRARY_DIRS}
        ${GRPCPP_LIBRARY_DIRS}
        ${PROTOBUF_LIBRARY_DIRS}
    )

    set_target_properties(test_loopback PROPERTIES
        BUILD_RPATH "${E2SAR_LIBRARY_DIRS}"
        INSTALL_RPATH "${E2SAR_LIBRARY_DIRS}"
    )

    # Baseline sender (separate process)
    add_executable(baseline_sender
        test/performance/baseline_sender.cpp
    )
    target_link_libraries(baseline_sender
        iceoryx_posh::iceoryx_posh
        Threads::Threads
    )

    # Baseline receiver (separate process)
    add_executable(baseline_receiver
        test/performance/baseline_receiver.cpp
    )
    target_link_libraries(baseline_receiver
        iceoryx_posh::iceoryx_posh
        Threads::Threads
    )

    # Performance test (main)
    add_executable(test_throughput
        test/performance/test_throughput.cpp
    )

    target_link_libraries(test_throughput
        ejfat_iceoryx
        iceoryx_posh::iceoryx_posh
        ${E2SAR_LIBRARIES}
        ${Boost_LIBRARIES}
        ${GRPCPP_LIBRARIES}
        ${PROTOBUF_LIBRARIES}
        Threads::Threads
    )

    target_include_directories(test_throughput PRIVATE
        ${Boost_INCLUDE_DIRS}
        ${GRPCPP_INCLUDE_DIRS}
        ${PROTOBUF_INCLUDE_DIRS}
    )

    target_link_directories(test_throughput PRIVATE
        ${Boost_LIBRARY_DIRS}
        ${GRPCPP_LIBRARY_DIRS}
        ${PROTOBUF_LIBRARY_DIRS}
    )

    set_target_properties(test_throughput PROPERTIES
        BUILD_RPATH "${E2SAR_LIBRARY_DIRS}"
        INSTALL_RPATH "${E2SAR_LIBRARY_DIRS}"
    )

    # E2E Integrity Tests
    # Common E2E utilities (static library)
    add_library(e2e_common STATIC
        test/integration/e2e/e2e_common.cpp
    )
    target_include_directories(e2e_common PUBLIC
        test/integration/e2e
    )

    # E2E Sender (separate process)
    add_executable(e2e_sender
        test/integration/e2e/e2e_sender.cpp
    )
    target_link_libraries(e2e_sender
        e2e_common
        iceoryx_posh::iceoryx_posh
        Threads::Threads
    )
    target_include_directories(e2e_sender PRIVATE
        test/integration/e2e
    )

    # E2E Receiver (separate process)
    add_executable(e2e_receiver
        test/integration/e2e/e2e_receiver.cpp
    )
    target_link_libraries(e2e_receiver
        e2e_common
        iceoryx_posh::iceoryx_posh
        Threads::Threads
    )
    target_include_directories(e2e_receiver PRIVATE
        test/integration/e2e
    )

    # E2E Integrity Test Driver (GoogleTest)
    add_executable(test_e2e_integrity
        test/integration/e2e/test_e2e_integrity.cpp
    )
    target_link_libraries(test_e2e_integrity
        e2e_common
        ejfat_iceoryx
        ${GTEST_LIBRARIES}
        ${GTEST_MAIN_LIBRARIES}
    )
    target_include_directories(test_e2e_integrity PRIVATE
        ${CMAKE_SOURCE_DIR}/include
        ${E2SAR_INCLUDE_DIRS}
        ${Boost_INCLUDE_DIRS}
        ${GRPCPP_INCLUDE_DIRS}
        ${PROTOBUF_INCLUDE_DIRS}
        ${YAML_CPP_INCLUDE_DIR}
        ${GTEST_INCLUDE_DIRS}
        test/integration/e2e
    )
    target_link_directories(test_e2e_integrity PRIVATE
        ${Boost_LIBRARY_DIRS}
        ${GRPCPP_LIBRARY_DIRS}
        ${PROTOBUF_LIBRARY_DIRS}
    )
    set_target_properties(test_e2e_integrity PROPERTIES
        BUILD_RPATH "${E2SAR_LIBRARY_DIRS}"
        INSTALL_RPATH "${E2SAR_LIBRARY_DIRS}"
    )
    # Pass build directory to test driver
    target_compile_definitions(test_e2e_integrity PRIVATE
        CMAKE_BINARY_DIR="${CMAKE_BINARY_DIR}"
    )

    # E2E Multi-Path Integrity Test Driver (GoogleTest)
    add_executable(test_e2e_multipath_integrity
        test/integration/e2e/test_e2e_multipath_integrity.cpp
    )
    target_link_libraries(test_e2e_multipath_integrity
        e2e_common
        ejfat_iceoryx
        ${GTEST_LIBRARIES}
        ${GTEST_MAIN_LIBRARIES}
    )
    target_include_directories(test_e2e_multipath_integrity PRIVATE
        ${CMAKE_SOURCE_DIR}/include
        ${E2SAR_INCLUDE_DIRS}
        ${Boost_INCLUDE_DIRS}
        ${GRPCPP_INCLUDE_DIRS}
        ${PROTOBUF_INCLUDE_DIRS}
        ${YAML_CPP_INCLUDE_DIR}
        ${GTEST_INCLUDE_DIRS}
        test/integration/e2e
    )
    target_link_directories(test_e2e_multipath_integrity PRIVATE
        ${Boost_LIBRARY_DIRS}
        ${GRPCPP_LIBRARY_DIRS}
        ${PROTOBUF_LIBRARY_DIRS}
    )
    set_target_properties(test_e2e_multipath_integrity PROPERTIES
        BUILD_RPATH "${E2SAR_LIBRARY_DIRS}"
        INSTALL_RPATH "${E2SAR_LIBRARY_DIRS}"
    )
    # Pass build directory to test driver
    target_compile_definitions(test_e2e_multipath_integrity PRIVATE
        CMAKE_BINARY_DIR="${CMAKE_BINARY_DIR}"
    )
endif()

# Print build summary
message(STATUS "===== Build Configuration =====")
message(STATUS "Simple E2SAR test: ${BUILD_SIMPLE_TEST}")
message(STATUS "iceoryx integration: ${BUILD_WITH_ICEORYX}")
message(STATUS "===============================")
