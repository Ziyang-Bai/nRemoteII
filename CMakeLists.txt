cmake_minimum_required(VERSION 3.24)

project(nRemoteII VERSION 0.4.6 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(NREMOTE_ENABLE_NAVNET "Build the optional bridge against an installed TI NavNet SDK" OFF)
set(NREMOTE_TI_DIR "" CACHE PATH "TI student software installation directory")

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Qml Quick QuickWidgets QuickControls2)
qt_standard_project_setup(REQUIRES 6.8)

add_library(nremote_nrp STATIC shared/nrp.h shared/nrp.c shared/screen.h shared/screen.c shared/remote_keys.h)
target_include_directories(nremote_nrp PUBLIC shared)

qt_add_library(nremote_comm STATIC
    src/core/agentsession.h
    src/core/agentsession.cpp
    src/core/filesession.h
    src/core/filesession.cpp
    src/core/connectionworker.h
    src/core/connectionworker.cpp
    src/transport/itransport.h
    src/transport/deviceinfo.h
    src/transport/deviceinfo.cpp
    src/transport/usbdiscovery.h
    src/transport/usbdiscovery.cpp
    src/transport/usbpacket.h
    src/transport/usbpacket.cpp
    src/transport/nativeusbtransport.h
    src/transport/nativeusbtransport.cpp
    src/transport/tinavnettransport.h
    src/transport/tinavnettransport.cpp
)
target_include_directories(nremote_comm PUBLIC src)
target_link_libraries(nremote_comm PUBLIC nremote_nrp Qt6::Core Qt6::Gui)
if(WIN32)
    target_link_libraries(nremote_comm PRIVATE setupapi cfgmgr32 winusb advapi32 ole32 uuid)
endif()

if(NREMOTE_ENABLE_NAVNET)
    add_subdirectory(bridges/navnet)
    add_custom_target(stage_navnet_bridge ALL
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/lib/nremoteii"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_BINARY_DIR}/bridges/navnet/navnet-bridge.jar"
            "${CMAKE_BINARY_DIR}/lib/nremoteii/navnet-bridge.jar"
        DEPENDS navnet_bridge
        VERBATIM
    )
endif()

qt_add_library(nremote_ui STATIC
    src/core/remote_key.h
    src/core/remote_key.cpp
    src/core/inputcontroller.h
    src/core/inputcontroller.cpp
    src/widgets/screenview.h
    src/widgets/screenview.cpp
    src/widgets/virtualkeypad.h
    src/widgets/virtualkeypad.cpp
)
target_include_directories(nremote_ui PUBLIC src PRIVATE src/core)
target_link_libraries(nremote_ui PUBLIC nremote_nrp Qt6::Widgets Qt6::QuickWidgets Qt6::QuickControls2)

set(keypad_qml
    qml/NRemote/UI/Keypad.qml
    qml/NRemote/UI/NButton.qml
    qml/NRemote/UI/NBigButton.qml
    qml/NRemote/UI/NNumButton.qml
    qml/NRemote/UI/NAlphaButton.qml
    qml/NRemote/UI/NDualButton.qml
    qml/NRemote/UI/Touchpad.qml
)
foreach(file IN LISTS keypad_qml)
    get_filename_component(name "${file}" NAME)
    set_source_files_properties("${file}" PROPERTIES QT_RESOURCE_ALIAS "${name}")
endforeach()

qt_add_qml_module(nremote_ui
    URI NRemote.UI
    VERSION 1.0
    CLASS_NAME NRemoteUiPlugin
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/NRemote/UI"
    QML_FILES ${keypad_qml}
)

qt_add_executable(nRemoteII WIN32
    src/main.cpp
    src/mainwindow.h
    src/mainwindow.cpp
    src/widgets/devicepanel.h
    src/widgets/devicepanel.cpp
    src/widgets/filemanager.h
    src/widgets/filemanager.cpp
)
target_link_libraries(nRemoteII PRIVATE nremote_ui nremote_uiplugin nremote_comm)
target_compile_definitions(nRemoteII PRIVATE NREMOTE_VERSION="${PROJECT_VERSION}")

qt_add_library(nremote_cli STATIC
    src/headless.h
    src/headless.cpp
    src/core/remote_key.h
    src/core/remote_key.cpp
)
target_link_libraries(nremote_cli PUBLIC nremote_comm PRIVATE Qt6::QmlIntegration)
qt_add_executable(nRemoteII-cli src/cli.cpp)
target_link_libraries(nRemoteII-cli PRIVATE nremote_cli)
target_compile_definitions(nRemoteII-cli PRIVATE NREMOTE_VERSION="${PROJECT_VERSION}")
if(NREMOTE_ENABLE_NAVNET)
    add_dependencies(nRemoteII stage_navnet_bridge)
    add_dependencies(nRemoteII-cli stage_navnet_bridge)
endif()

if(MSVC)
    target_compile_options(nremote_ui PRIVATE /W4 /permissive- /utf-8)
    target_compile_options(nremote_comm PRIVATE /W4 /permissive- /utf-8)
    target_compile_options(nremote_cli PRIVATE /W4 /permissive- /utf-8)
    target_compile_options(nRemoteII-cli PRIVATE /W4 /permissive- /utf-8)
    target_compile_options(nRemoteII PRIVATE /W4 /permissive- /utf-8)
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Test QuickTest)
    foreach(name IN ITEMS inputcontroller screenview virtualkeypad)
        qt_add_executable(tst_${name} tests/tst_${name}.cpp)
        target_link_libraries(tst_${name} PRIVATE nremote_ui nremote_uiplugin Qt6::Test)
        add_test(NAME ${name} COMMAND tst_${name})
    endforeach()

    foreach(name IN ITEMS nrp agentsession filesession usbpacket tinavnettransport nistatus guest)
        qt_add_executable(tst_${name} tests/tst_${name}.cpp)
        target_link_libraries(tst_${name} PRIVATE nremote_comm Qt6::Test)
        add_test(NAME ${name} COMMAND tst_${name})
        set_tests_properties(${name} PROPERTIES TIMEOUT 20)
    endforeach()

    target_link_libraries(tst_agentsession PRIVATE nremote_cli)

    if(WIN32)
        find_program(NREMOTE_POWERSHELL NAMES powershell REQUIRED)
        qt_add_executable(batch_cli_fixture tests/batch_cli_fixture.cpp)
        target_link_libraries(batch_cli_fixture PRIVATE Qt6::Core)
        add_test(NAME batchrunner
            COMMAND "${NREMOTE_POWERSHELL}" -NoProfile -ExecutionPolicy Bypass
                -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/tst_batchrunner.ps1"
                -Runner "${CMAKE_CURRENT_SOURCE_DIR}/scripts/Run-CxIITests.ps1"
                -CliPath "$<TARGET_FILE:batch_cli_fixture>"
                -PowerShell "${NREMOTE_POWERSHELL}"
        )
        set_tests_properties(batchrunner PROPERTIES TIMEOUT 120)
    endif()

    qt_add_executable(tst_keypad tests/quicktest.cpp)
    target_link_libraries(tst_keypad PRIVATE nremote_ui nremote_uiplugin Qt6::QuickTest)
    add_test(NAME keypad COMMAND tst_keypad -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/qml")
    set_tests_properties(inputcontroller screenview virtualkeypad keypad PROPERTIES
        ENVIRONMENT "QT_QUICK_CONTROLS_STYLE=Basic;QT_QUICK_BACKEND=software"
        TIMEOUT 20
    )
endif()

include(GNUInstallDirs)
install(TARGETS nRemoteII nRemoteII-cli RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
if(WIN32)
    install(FILES scripts/Run-CxIITests.ps1 scripts/Run-CxIITests.cmd scripts/Run-RemoteTest.cmd DESTINATION .)
endif()
if(MSVC)
    include(InstallRequiredSystemLibraries)
endif()
install(FILES LICENSE THIRD_PARTY_NOTICES.md DESTINATION licenses)
install(FILES third_party/Qt-LICENSES.txt DESTINATION licenses/Qt)
get_filename_component(qt_prefix "${Qt6_DIR}/../../.." ABSOLUTE)
install(FILES
    "${qt_prefix}/sbom/qtbase-${Qt6_VERSION}.spdx"
    "${qt_prefix}/sbom/qtdeclarative-${Qt6_VERSION}.spdx"
    DESTINATION licenses/Qt
)
qt_generate_deploy_qml_app_script(
    TARGET nRemoteII
    OUTPUT_SCRIPT deploy_script
    NO_TRANSLATIONS
    NO_COMPILER_RUNTIME
)
install(SCRIPT "${deploy_script}")
