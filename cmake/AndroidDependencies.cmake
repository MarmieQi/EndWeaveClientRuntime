# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

set(deps "${PROJECT_SOURCE_DIR}/deps")
set(downloads "${PROJECT_SOURCE_DIR}/build/cache/android")
file(MAKE_DIRECTORY "${deps}/pl/c" "${downloads}")
function(fetch destination url sha)
    file(DOWNLOAD "${url}" "${destination}" EXPECTED_HASH "SHA256=${sha}" TLS_VERIFY ON)
endfunction()

string(JSON endweave_version GET "${pins}" endweave)
string(JSON wheel GET "${pins}" android_wheel)
string(JSON sha GET "${pins}" android_wheel_sha256)
fetch("${downloads}/${wheel}" "https://github.com/MarmieQi/endweave/releases/download/android-v${endweave_version}/${wheel}" "${sha}")

set(preloader "https://raw.githubusercontent.com/LiteLDev/preloader-android/175ef8251f4fe234ab46f7661dc1785bbf7e2ec9/src/pl/c")
fetch("${deps}/Mod.h" "${preloader}/Mod.h" 12a34783c65814f8f685e5a7d0ee0e37475267f93a1a38639e3546ab9caabf9b)
fetch("${deps}/pl/c/Hook.h" "${preloader}/Hook.h" 55680b0c580b6bf435e5e106726a056c0ce3541be25e60346eee0675df571687)
fetch("${deps}/pl/c/Macro.h" "${preloader}/Macro.h" c4ca5ef84650d89e671b330dfce85488947b74aed5762a1924238d10af21e4ff)

set(PY "${deps}/prefix")
if(NOT EXISTS "${PY}/lib/libpython3.14.so")
    fetch("${downloads}/python.tgz" "https://www.python.org/ftp/python/3.14.5/python-3.14.5-aarch64-linux-android.tar.gz"
          f008321abf837fcaec569df143283ece0e764b18d8c75763200160553f906af1)
    file(ARCHIVE_EXTRACT INPUT "${downloads}/python.tgz" DESTINATION "${deps}" PATTERNS "./prefix/*")
endif()
add_library(python SHARED IMPORTED)
set_target_properties(python PROPERTIES
    IMPORTED_LOCATION "${PY}/lib/libpython3.14.so"
    INTERFACE_INCLUDE_DIRECTORIES "${PY}/include/python3.14"
)
