# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

find_package(Java REQUIRED COMPONENTS Development)
set(android_jar "${VERSPAN_ANDROID_SDK}/platforms/android-${ANDROID_PLATFORM_LEVEL}/android.jar")
set(d8_jar "${VERSPAN_ANDROID_SDK}/build-tools/${VERSPAN_BUILD_TOOLS}/lib/d8.jar")
foreach(jar IN ITEMS "${android_jar}" "${d8_jar}")
    if(NOT EXISTS "${jar}")
        message(FATAL_ERROR "Missing Android SDK component: ${jar}")
    endif()
endforeach()

file(GLOB_RECURSE java_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/android/java/*.java")
set(dex_dir "${CMAKE_CURRENT_BINARY_DIR}/dex")
set(classes "${dex_dir}/classes")
set(dex_source "${dex_dir}/ui_shell_dex.c")
add_custom_command(OUTPUT "${dex_source}"
    COMMAND "${CMAKE_COMMAND}" -E remove_directory "${classes}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${classes}"
    COMMAND "${Java_JAVAC_EXECUTABLE}" -encoding UTF-8 --release 8
            -classpath "${android_jar}" -d "${classes}" ${java_sources}
    COMMAND "${Java_JAR_EXECUTABLE}" cf "${dex_dir}/ui.jar" -C "${classes}" .
    COMMAND "${Java_JAVA_EXECUTABLE}" -cp "${d8_jar}" com.android.tools.r8.D8
            --release --lib "${android_jar}" --min-api "${ANDROID_PLATFORM_LEVEL}"
            --output "${dex_dir}" "${dex_dir}/ui.jar"
    COMMAND "${CMAKE_COMMAND}" "-DINPUT=${dex_dir}/classes.dex" "-DOUTPUT=${dex_source}"
            -P "${CMAKE_CURRENT_LIST_DIR}/embed_dex.cmake"
    DEPENDS ${java_sources} "${android_jar}" "${d8_jar}"
            "${CMAKE_CURRENT_LIST_DIR}/embed_dex.cmake"
    COMMENT "Building Android UI DEX"
    VERBATIM
)
target_sources(verspan PRIVATE "${dex_source}")
