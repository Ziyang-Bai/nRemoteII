# SPDX-License-Identifier: GPL-3.0-only
if(NOT NREMOTE_ENABLE_NAVNET)
    return()
endif()
if(NOT NREMOTE_TI_DIR OR NOT EXISTS "${NREMOTE_TI_DIR}/lib/navnet.jar")
    message(FATAL_ERROR "NREMOTE_TI_DIR must contain the installed TI lib/navnet.jar")
endif()

find_package(Java 22 REQUIRED COMPONENTS Development)
set(navnet_classes "${CMAKE_CURRENT_BINARY_DIR}/classes")
set(navnet_jar "${CMAKE_CURRENT_BINARY_DIR}/navnet-bridge.jar")
add_custom_command(
    OUTPUT "${navnet_jar}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${navnet_classes}"
    COMMAND "${Java_JAVAC_EXECUTABLE}" --release 17 -encoding UTF-8
        -classpath "${NREMOTE_TI_DIR}/lib/navnet.jar"
        -d "${navnet_classes}" "${CMAKE_CURRENT_SOURCE_DIR}/Bridge.java"
    COMMAND "${Java_JAR_EXECUTABLE}" --create --file "${navnet_jar}"
        --main-class nremote.navnet.Bridge -C "${navnet_classes}" .
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Bridge.java" "${NREMOTE_TI_DIR}/lib/navnet.jar"
    VERBATIM
)
add_custom_target(navnet_bridge ALL DEPENDS "${navnet_jar}")
install(FILES "${navnet_jar}" DESTINATION lib/nremoteii)
