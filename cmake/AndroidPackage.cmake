# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

set(output "${PROJECT_SOURCE_DIR}/bin")
set(bundle "${output}/android/${PROJECT_NAME}")
set(stdlib "${PY}/lib/python3.14")
set(stage "${PROJECT_BINARY_DIR}/verspan-runtime-stage")
set(packages "${PROJECT_BINARY_DIR}/packages")
set(runtime_zip "${PROJECT_BINARY_DIR}/runtime.zip")

add_custom_command(OUTPUT "${packages}/.installed"
    COMMAND "${CMAKE_COMMAND}" -E remove_directory "${packages}"
    COMMAND "${Python3_EXECUTABLE}" -m pip install --disable-pip-version-check --no-compile
            --target "${packages}" --only-binary=:all: --platform any
            --python-version 3.14 --implementation py --abi none -r "${PROJECT_SOURCE_DIR}/requirements.txt"
    COMMAND "${CMAKE_COMMAND}" -E touch "${packages}/.installed"
    DEPENDS requirements.txt VERBATIM
)
file(GLOB_RECURSE host_sources CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/python/*.py")
add_custom_command(OUTPUT "${runtime_zip}"
    COMMAND "${CMAKE_COMMAND}" "-DSTDLIB=${stdlib}" "-DPACKAGES=${packages}"
            -P "${CMAKE_CURRENT_LIST_DIR}/Runtime.cmake"
    COMMAND "${Java_JAR_EXECUTABLE}" c0Mf "${runtime_zip}" -C "${stage}" .
    DEPENDS ${host_sources} "${packages}/.installed" "${CMAKE_CURRENT_LIST_DIR}/Runtime.cmake"
    VERBATIM
)

file(READ "${PROJECT_SOURCE_DIR}/manifest.json" mod_manifest)
string(JSON android_manifest REMOVE "${mod_manifest}" platform)
string(JSON android_manifest SET "${android_manifest}" type [["preload-native"]])
string(JSON android_manifest SET "${android_manifest}" minecraft_versions [=[["1.26.6*", "26.6*"]]=])
set(modName "${PROJECT_NAME}")
set(modFile "$<TARGET_FILE_NAME:verspan>")
set(modVersion "${PROJECT_VERSION}")
string(CONFIGURE "${android_manifest}" android_manifest)
file(GENERATE OUTPUT "${PROJECT_BINARY_DIR}/manifest.json" CONTENT "${android_manifest}\n")
install(TARGETS verspan LIBRARY DESTINATION .)
install(TARGETS embed _python LIBRARY DESTINATION native)
install(FILES "${PROJECT_BINARY_DIR}/manifest.json" "${runtime_zip}" DESTINATION .)
install(FILES "${downloads}/${wheel}" DESTINATION plugins)
install(FILES "${PY}/lib/libpython3.14.so" "${PY}/lib/libcrypto_python.so"
              "${PY}/lib/libssl_python.so" "${PY}/lib/libsqlite3_python.so" DESTINATION native)
install(DIRECTORY "${stdlib}/lib-dynload/" DESTINATION native FILES_MATCHING PATTERN "*.so")

set(manifest "${PROJECT_SOURCE_DIR}/licenses/manifest.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
file(STRINGS "${manifest}" notices REGEX "^(common|android)/")
list(TRANSFORM notices PREPEND "licenses/")
list(APPEND notices LICENSE NOTICE THIRD_PARTY_NOTICES.md)
foreach(item IN LISTS notices)
    file(SIZE "${PROJECT_SOURCE_DIR}/${item}" size)
    if(size EQUAL 0)
        message(FATAL_ERROR "Empty attribution file ${item}")
    endif()
    get_filename_component(dir "${item}" DIRECTORY)
    install(FILES "${PROJECT_SOURCE_DIR}/${item}" DESTINATION "./${dir}")
endforeach()

add_custom_target(android_package
    COMMAND "${CMAKE_COMMAND}" --install "${PROJECT_BINARY_DIR}" --prefix "${bundle}" --strip
    COMMAND "${CMAKE_COMMAND}" -E chdir "${bundle}" "${CMAKE_COMMAND}" -E tar cf
            "${output}/${PROJECT_NAME}-client-android-arm64.mcmod" --format=zip --
            manifest.json "$<TARGET_FILE_NAME:verspan>" runtime.zip native "plugins/${wheel}" ${notices}
    DEPENDS verspan embed _python "${runtime_zip}"
    VERBATIM
)
