# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.28)
project(VerSpan VERSION 26.70.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS manifest.json upstream.json)
file(READ "${CMAKE_SOURCE_DIR}/upstream.json" pins)
include(cmake/AndroidDependencies.cmake)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
file(GLOB VERSPAN_LANG CONFIGURE_DEPENDS src/i18n/lang/*.json)
set(VERSPAN_CATALOG "${CMAKE_CURRENT_BINARY_DIR}/i18n/VerSpanCatalog.inc")
add_custom_command(OUTPUT "${VERSPAN_CATALOG}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/src/i18n/generate.py" "${VERSPAN_CATALOG}"
    DEPENDS src/i18n/generate.py ${VERSPAN_LANG} VERBATIM)

add_library(verspan SHARED
    "${VERSPAN_CATALOG}"
    src/entry.cpp
    src/i18n/Translator.cpp
    src/resolve/Client.cpp
    src/resolve/Module.cpp
    src/bridge/WorldTick.cpp
    src/bridge/Network.cpp
    src/bridge/PacketSession.cpp
    src/bridge/ProbeProtocol.cpp
    src/bridge/ServerProbe.cpp
    src/android/net/ProbeTransport.cpp
    src/android/ui/AndroidUiBridge.cpp
)
include(cmake/AndroidUi.cmake)
target_include_directories(verspan PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/i18n" deps . src)
target_link_libraries(verspan PRIVATE log dl)

add_library(_python SHARED src/binding.c)
set_target_properties(_python PROPERTIES PREFIX "")
target_link_libraries(_python PRIVATE python log)

add_library(embed SHARED src/embed.cpp)
target_link_libraries(embed PRIVATE python log)

include(cmake/AndroidPackage.cmake)
