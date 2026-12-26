# CampusFleet bus door display firmware (ESP-IDF v5.5, ESP32).
cmake_minimum_required(VERSION 3.16)

# The firmware version comes from version.txt only (INFO.firmwareVersion and the release tag must match it).
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/version.txt" PROJECT_VER LIMIT_COUNT 1)
string(STRIP "${PROJECT_VER}" PROJECT_VER)
if(NOT PROJECT_VER MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "version.txt must hold a version like 1.0.0 (found '${PROJECT_VER}')")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(campusfleet-bus-display)
