cmake_minimum_required(VERSION 3.15)
project(OsdpCore VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_BUILD_TYPE Release)

# Platform detection
if(UNIX AND NOT APPLE)
    set(LINUX TRUE)
endif()

# Find libosdp - try pkg-config first, fallback to manual search
find_package(PkgConfig QUIET)
if(PKG_CONFIG_FOUND)
    pkg_check_modules(LIBOSDP QUIET libosdp)
endif()

# Fallback if pkg-config didn't find it
if(NOT LIBOSDP_FOUND)
    find_path(OSDP_INCLUDE_DIR osdp.h PATHS /usr/local/include /usr/include NO_DEFAULT_PATH)
    find_library(OSDP_LIBRARY osdp PATHS /usr/local/lib /usr/lib NO_DEFAULT_PATH)
    if(OSDP_INCLUDE_DIR AND OSDP_LIBRARY)
        set(LIBOSDP_INCLUDE_DIRS ${OSDP_INCLUDE_DIR})
        set(LIBOSDP_LIBRARIES ${OSDP_LIBRARY})
        set(LIBOSDP_FOUND TRUE)
    endif()
else()
    set(OSDP_INCLUDE_DIR ${LIBOSDP_INCLUDE_DIRS})
    set(OSDP_LIBRARY ${LIBOSDP_LIBRARIES})
endif()

message(STATUS "libosdp found: ${LIBOSDP_FOUND}")
if(LIBOSDP_FOUND)
    message(STATUS "  include: ${LIBOSDP_INCLUDE_DIRS}")
    message(STATUS "  libraries: ${LIBOSDP_LIBRARIES}")
endif()

# Platform-specific sources
if(LINUX)
    set(SERIAL_SRC SerialChannel_linux.cpp)
    set(PCH_HEADER pch_linux.h)
    set(PCH_SRC pch_linux.cpp)
    set(FILELOGGER_SRC FileLogger_linux.cpp)
else()
    set(SERIAL_SRC SerialChannel.cpp)
    set(PCH_HEADER pch.h)
    set(PCH_SRC pch.cpp)
    set(FILELOGGER_SRC FileLogger.cpp)
endif()

add_library(osdpcore STATIC
    OsdpManager.cpp
    ${SERIAL_SRC}
    ${FILELOGGER_SRC}
    ${PCH_SRC}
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
