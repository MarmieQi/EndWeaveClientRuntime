# SPDX-FileCopyrightText: 2026 MarmieQi
# SPDX-License-Identifier: Apache-2.0

set(STAGE "${CMAKE_CURRENT_BINARY_DIR}/verspan-runtime-stage")
file(REMOVE_RECURSE "${STAGE}")
file(COPY "${STDLIB}/" DESTINATION "${STAGE}" FILES_MATCHING
    PATTERN "*.py" PATTERN "*.txt" PATTERN "*.pem"
    PATTERN "lib-dynload" EXCLUDE PATTERN "__pycache__" EXCLUDE)
file(COPY "${PACKAGES}/" "${CMAKE_CURRENT_LIST_DIR}/../python/" DESTINATION "${STAGE}"
    PATTERN "bin" EXCLUDE PATTERN ".installed" EXCLUDE PATTERN "__pycache__" EXCLUDE)
