cmake_minimum_required(VERSION 3.15)
project(OsdpCore VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_BUILD_TYPE Release)

# Platform detection
if(UNIX AND NOT APPLE)
    set(LINUX TRUE)
endif()

# Find libosdp
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBOSDP REQUIRED libosdp)

message(STATUS "libosdp: ${LIBOSDP_VERSION}")
message(STATUS "include dirs: ${LIBOSDP_INCLUDE_DIRS}")
message(STATUS "libraries: ${LIBOSDP_LIBRARIES}")

# Sources
if(LINUX)
    set(SERIAL_SRC SerialChannel_linux.cpp)
    set(PCH_HEADER pch_linux.h)
else()
    set(SERIAL_SRC SerialChannel.cpp)
    set(PCH_HEADER pch.h)
endif()

add_library(osdpcore STATIC
    OsdpManager.cpp
    ${SERIAL_SRC}
    FileLogger.cpp
    pch.cpp
)

target_include_directories(osdpcore PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${LIBOSDP_INCLUDE_DIRS}
)

target_link_libraries(osdpcore PRIVATE
    ${LIBOSDP_LIBRARIES}
    pthread
)

target_compile_definitions(osdpcore PRIVATE
    OSDP_STATIC_DEFINE
)

if(LINUX)
    target_compile_definitions(osdpcore PRIVATE LINUX=1)
endif()

# Precompiled header
if(MSVC)
    target_precompile_definitions(osdpcore PRIVATE _WIN32)
endif()

# Install
install(TARGETS osdpcore
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
)

install(FILES
    DeviceInfo.h
    OsdpManager.h
    FileLogger.h
    DESTINATION include/osdpcore
)

if(LINUX)
    install(FILES SerialChannel_linux.h DESTINATION include/osdpcore)
else()
    install(FILES SerialChannel.h DESTINATION include/osdpcore)
endif()
