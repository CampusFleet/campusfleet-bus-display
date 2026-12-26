# Host tests for components/cf_core: cf_core + mbedtls (ESP-IDF's copy, default configuration) on a PC, with
# AddressSanitizer and UndefinedBehaviorSanitizer.
#
#   cmake -S test/host -B build-host -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
#   cmake --build build-host && ctest --test-dir build-host --output-on-failure
cmake_minimum_required(VERSION 3.16)
project(cf_core_host_tests C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

if(NOT DEFINED MBEDTLS_DIR)
    if(NOT DEFINED ENV{IDF_PATH})
        message(FATAL_ERROR "Set IDF_PATH (ESP-IDF v5.5) or pass -DMBEDTLS_DIR=<mbedtls 3.6 source>")
    endif()
    set(MBEDTLS_DIR "$ENV{IDF_PATH}/components/mbedtls/mbedtls")
endif()
if(NOT EXISTS "${MBEDTLS_DIR}/include/mbedtls/build_info.h")
    message(FATAL_ERROR "mbedtls not found in ${MBEDTLS_DIR} "
                        "(git -C $IDF_PATH submodule update --init components/mbedtls/mbedtls)")
endif()

option(CF_SANITIZE "Build with -fsanitize=address,undefined" ON)
if(CF_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# mbedtls, default configuration (include/mbedtls/mbedtls_config.h), library only.
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON CACHE BOOL "" FORCE)
add_subdirectory("${MBEDTLS_DIR}" mbedtls EXCLUDE_FROM_ALL)

set(REPO_DIR "${CMAKE_CURRENT_LIST_DIR}/../..")
set(CF_CORE_DIR "${REPO_DIR}/components/cf_core")
file(GLOB CF_CORE_SRCS CONFIGURE_DEPENDS "${CF_CORE_DIR}/src/*.c")
add_library(cf_core STATIC ${CF_CORE_SRCS})
target_include_directories(cf_core PUBLIC "${CF_CORE_DIR}/include")
target_link_libraries(cf_core PUBLIC mbedcrypto)
target_compile_options(cf_core PRIVATE -Wall -Wextra -Wshadow -Wstrict-prototypes -Werror)

# docs/test-vectors/provision-v1.json -> generated/vectors.h
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(VECTORS_JSON "${REPO_DIR}/docs/test-vectors/provision-v1.json")
set(VECTORS_H "${CMAKE_CURRENT_BINARY_DIR}/generated/vectors.h")
add_custom_command(OUTPUT "${VECTORS_H}"
                   COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
                   COMMAND Python3::Interpreter "${CMAKE_CURRENT_LIST_DIR}/gen_vectors.py" "${VECTORS_JSON}"
                           "${VECTORS_H}"
                   DEPENDS "${VECTORS_JSON}" "${CMAKE_CURRENT_LIST_DIR}/gen_vectors.py"
                   COMMENT "Generating vectors.h from provision-v1.json")

add_executable(cf_core_tests
               main.cpp
               test_rfc9180.cpp
               test_vectors.cpp
               test_units.cpp
               test_fuzz.cpp
               "${VECTORS_H}")
target_include_directories(cf_core_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(cf_core_tests PRIVATE cf_core mbedcrypto)
target_compile_options(cf_core_tests PRIVATE -Wall -Wextra -Werror)

enable_testing()
add_test(NAME cf_core_tests COMMAND cf_core_tests)
