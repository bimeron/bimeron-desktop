cmake_minimum_required(VERSION 3.21)
set(BIMERON_MSI_HANDOFF_LAB_VERSION "" CACHE STRING "Version for an isolated MSI handoff fixture")
set(desktop_version 0.5.0)
if(BIMERON_MSI_HANDOFF_LAB_VERSION)
    if(NOT BIMERON_LOCAL_UPDATE_TESTING OR NOT BIMERON_MSI_HANDOFF_LAB_EXECUTION
       OR NOT BIMERON_MSI_HANDOFF_LAB_VERSION MATCHES "^0[.]4[.][01]$")
        message(FATAL_ERROR "The 0.4.0 and 0.4.1 overrides are only available to the Windows MSI handoff lab")
    endif()
    set(desktop_version "${BIMERON_MSI_HANDOFF_LAB_VERSION}")
endif()
project(BimeronDesktop VERSION "${desktop_version}" LANGUAGES C CXX)

set(BIMERON_PACKAGE_ARCH "unknown" CACHE STRING "Architecture name used in package files")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets Network)
include(cmake/core-update-keys.cmake)
bimeron_resolve_core_update_keys(BIMERON_CORE_UPDATE_PINNED_KEYS)
# Base64 never contains ',', so the C++ side receives one comma-separated string.
list(JOIN BIMERON_CORE_UPDATE_TRUSTED_KEYS "," BIMERON_CORE_UPDATE_KEYS_DEFINE)
list(JOIN BIMERON_CORE_UPDATE_TRUSTED_KEY_IDS "," BIMERON_CORE_UPDATE_KEY_IDS_DEFINE)
add_library(core-update STATIC
    src/CoreUpdate.cpp src/CoreUpdate.h
    third_party/monocypher/monocypher.c
    third_party/monocypher/monocypher-ed25519.c
    third_party/miniz/miniz.c
    third_party/miniz/miniz_zip.c
    third_party/miniz/miniz_tinfl.c
    third_party/miniz/miniz_tdef.c)
target_include_directories(core-update PRIVATE third_party/monocypher third_party/miniz)
target_link_libraries(core-update PUBLIC Qt6::Network)

set(BIMERON_DESKTOP_SOURCES
    src/MainWindow.cpp src/MainWindow.h
    src/DiagnosticDns.cpp src/DiagnosticDns.h src/VpnDiagnostics.h
    src/CoreClient.cpp src/CoreClient.h
    src/ControlServerIdentity.cpp src/ControlServerIdentity.h
    src/NativeIKEv2Transport.cpp src/NativeIKEv2Transport.h
    src/NativeIKEv2Session.cpp src/NativeIKEv2Session.h
    src/DevelopmentCore.cpp src/DevelopmentCore.h
    src/ElevationOwner.h
    src/CoreUpdater.cpp src/CoreUpdater.h
    src/TrustedCore.cpp src/TrustedCore.h
    src/RepairBootstrap.cpp src/RepairBootstrap.h
    src/ProfileStore.cpp src/ProfileStore.h
    src/ProfileEditorDialog.cpp src/ProfileEditorDialog.h
    src/GeoDataDialog.cpp src/GeoDataDialog.h
    src/GeoDataDownload.cpp src/GeoDataDownload.h
    src/GeoDataSelection.cpp src/GeoDataSelection.h
    src/GeoDataUpdater.cpp src/GeoDataUpdater.h
    src/WireGuardCore.cpp src/WireGuardCore.h
    src/WireGuardForm.cpp src/WireGuardForm.h
)
function(bimeron_diagnostic_resources target)
    qt_add_resources(${target} "diagnostic-catalogue"
        PREFIX "/diagnostics" BASE "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        FILES "${CMAKE_CURRENT_SOURCE_DIR}/assets/windows-vpn-dns-catalogue-v1.json")
    if(WIN32)
        target_link_libraries(${target} PRIVATE dnsapi wbemuuid oleaut32)
    endif()
endfunction()
qt_add_executable(bimeron-desktop WIN32 src/main.cpp ${BIMERON_DESKTOP_SOURCES})
if(WIN32)
    option(BIMERON_EXPERIMENTAL_RECOVERY_PROOF "Require installed service verification for conditional recovery" OFF)
    if(BIMERON_EXPERIMENTAL_RECOVERY_PROOF)
        target_compile_definitions(bimeron-desktop PRIVATE BIMERON_EXPERIMENTAL_RECOVERY_PROOF)
    endif()
    target_sources(bimeron-desktop PRIVATE src/WindowsLocalSocksAuthBackend.h)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBSECRET REQUIRED IMPORTED_TARGET libsecret-1)
    target_sources(bimeron-desktop PRIVATE src/LinuxLocalSocksAuthBackend.cpp)
    target_link_libraries(bimeron-desktop PRIVATE PkgConfig::LIBSECRET)
endif()
bimeron_diagnostic_resources(bimeron-desktop)
file(GLOB_RECURSE BIMERON_ICON_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/*.ico"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/*.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/*.xpm")
qt_add_resources(bimeron-desktop "icons"
    PREFIX "/icons"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons"
    FILES ${BIMERON_ICON_FILES})
qt_add_resources(bimeron-desktop "translations"
    PREFIX "/translations"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/assets/translations"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/assets/translations/ru.json")
if(WIN32)
    configure_file(app.rc.in "${CMAKE_CURRENT_BINARY_DIR}/app.rc" @ONLY)
    target_sources(bimeron-desktop PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
    add_custom_command(TARGET bimeron-desktop POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/monocypher/LICENSE"
            "$<TARGET_FILE_DIR:bimeron-desktop>/MONOCYPHER-LICENSE.txt"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniz/LICENSE"
            "$<TARGET_FILE_DIR:bimeron-desktop>/MINIZ-LICENSE.txt"
        VERBATIM)
    add_custom_command(TARGET bimeron-desktop PRE_LINK
        COMMAND powershell.exe -NoProfile -ExecutionPolicy Bypass -File
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/stop-build-app.ps1"
            -Executable "$<TARGET_FILE:bimeron-desktop>"
        VERBATIM)
    option(BIMERON_DEPLOY_QT "Deploy Qt beside the Windows executable" ON)
    if(BIMERON_DEPLOY_QT)
        get_target_property(QT_QMAKE_EXECUTABLE Qt6::qmake IMPORTED_LOCATION)
        get_filename_component(QT_BIN_DIR "${QT_QMAKE_EXECUTABLE}" DIRECTORY)
        find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${QT_BIN_DIR}" REQUIRED)
        get_target_property(QT_TARGET_CORE Qt6::Core IMPORTED_LOCATION_RELEASE)
        get_filename_component(QT_TARGET_BIN_DIR "${QT_TARGET_CORE}" DIRECTORY)
        find_program(QT_TARGET_PATHS NAMES qtpaths.exe qtpaths.bat
            PATHS "${QT_TARGET_BIN_DIR}" NO_DEFAULT_PATH NO_CACHE REQUIRED)
        add_custom_command(TARGET bimeron-desktop POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}" --qtpaths "${QT_TARGET_PATHS}"
                --no-compiler-runtime --translations ru
                --no-system-d3d-compiler --no-opengl-sw "$<TARGET_FILE:bimeron-desktop>"
            VERBATIM)
    endif()
endif()
target_link_libraries(bimeron-desktop PRIVATE Qt6::Widgets Qt6::Network core-update)
if(WIN32)
    add_executable(bimeron-msi-coordinator packaging/windows/msi-coordinator.cpp src/ControlServerIdentity.cpp)
    target_include_directories(bimeron-msi-coordinator PRIVATE src)
    target_link_libraries(bimeron-msi-coordinator PRIVATE Qt6::Core Qt6::Network advapi32 bcrypt msi shell32)
    if(MSVC)
        target_link_options(bimeron-msi-coordinator PRIVATE /DEPENDENTLOADFLAG:0xA00)
    endif()
    target_link_libraries(bimeron-desktop PRIVATE shell32 advapi32 ole32 bcrypt uuid)
endif()
target_compile_definitions(bimeron-desktop PRIVATE
    BIMERON_GUI_VERSION="${PROJECT_VERSION}"
    BIMERON_CORE_UPDATE_PUBLIC_KEYS="${BIMERON_CORE_UPDATE_KEYS_DEFINE}")
option(BIMERON_LOCAL_UPDATE_TESTING "Use an isolated local Core release feed (test builds only)" OFF)
if(BIMERON_LOCAL_UPDATE_TESTING)
    target_compile_definitions(bimeron-desktop PRIVATE BIMERON_LOCAL_UPDATE_TESTING)
    message(WARNING "Local Core update feed enabled; this build is for isolated testing only")
endif()

include(CTest)
option(BIMERON_MSI_HANDOFF_LAB_EXECUTION "Enable MSI handoff execution in an isolated Windows test build" OFF)
if(BIMERON_MSI_HANDOFF_LAB_EXECUTION)
    if(NOT WIN32 OR NOT BIMERON_LOCAL_UPDATE_TESTING)
        message(FATAL_ERROR "MSI handoff execution requires a Windows local update test build")
    endif()
    target_compile_definitions(bimeron-desktop PRIVATE BIMERON_MSI_HANDOFF_LAB_EXECUTION)
endif()
set(BIMERON_MSI_HANDOFF_LAB_DIRECTIVE "" CACHE FILEPATH "Protected external GUI handoff directive for the Windows lab")
set(BIMERON_MSI_HANDOFF_LAB_DIRECTIVE_KEY "" CACHE STRING "Ephemeral Desktop handoff lab public key")
if(BIMERON_MSI_HANDOFF_LAB_DIRECTIVE)
    if(NOT BIMERON_MSI_HANDOFF_LAB_EXECUTION OR NOT IS_ABSOLUTE "${BIMERON_MSI_HANDOFF_LAB_DIRECTIVE}")
        message(FATAL_ERROR "GUI handoff directive requires an absolute lab path and execution opt-in")
    endif()
    bimeron_core_update_parse_keys(handoff_directive_key handoff_directive_ids BIMERON_MSI_HANDOFF_LAB_DIRECTIVE_KEY)
    if(handoff_directive_key STREQUAL "")
        message(FATAL_ERROR "Set a separate ephemeral GUI handoff lab public key")
    endif()
    file(TO_CMAKE_PATH "${BIMERON_MSI_HANDOFF_LAB_DIRECTIVE}" handoff_directive_path)
    target_sources(bimeron-desktop PRIVATE src/DesktopHandoffLab.cpp)
    target_compile_definitions(bimeron-desktop PRIVATE
        BIMERON_MSI_HANDOFF_LAB_DIRECTIVE="${handoff_directive_path}"
        BIMERON_MSI_HANDOFF_LAB_DIRECTIVE_KEY="${handoff_directive_key}")
    target_link_libraries(bimeron-desktop PRIVATE bcrypt)
endif()
set(BIMERON_MSI_HANDOFF_TEST_RECEIPT "" CACHE FILEPATH "Fixed local MSI handoff lab receipt")
if(BIMERON_MSI_HANDOFF_TEST_RECEIPT)
    if(NOT WIN32 OR NOT BUILD_TESTING OR NOT BIMERON_LOCAL_UPDATE_TESTING
        OR NOT IS_ABSOLUTE "${BIMERON_MSI_HANDOFF_TEST_RECEIPT}" OR NOT EXISTS "${BIMERON_MSI_HANDOFF_TEST_RECEIPT}")
        message(FATAL_ERROR "MSI handoff receipt requires an existing absolute file in a Windows local test build")
    endif()
    add_executable(bimeron-msi-handoff-lab EXCLUDE_FROM_ALL packaging/windows/msi-handoff-lab.cpp)
    target_include_directories(bimeron-msi-handoff-lab PRIVATE src)
    target_link_libraries(bimeron-msi-handoff-lab PRIVATE core-update bcrypt msi)
    if(BIMERON_MSI_HANDOFF_LAB_EXECUTION)
        target_compile_definitions(bimeron-msi-handoff-lab PRIVATE BIMERON_MSI_HANDOFF_LAB_EXECUTION)
        target_sources(bimeron-msi-handoff-lab PRIVATE src/TrustedCore.cpp src/RepairBootstrap.cpp)
        target_link_libraries(bimeron-msi-handoff-lab PRIVATE advapi32 shell32 user32)
    endif()
    set_target_properties(bimeron-msi-handoff-lab PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/handoff-lab-only")
    configure_file("${BIMERON_MSI_HANDOFF_TEST_RECEIPT}" "${CMAKE_CURRENT_BINARY_DIR}/msi-handoff-lab-receipt.json" COPYONLY)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/msi-handoff-lab-receipt.json"
        PROPERTIES QT_RESOURCE_ALIAS receipt.json)
    foreach(input manifest signature public-key)
        if(NOT EXISTS "${BIMERON_MSI_HANDOFF_TEST_RECEIPT}.${input}")
            message(FATAL_ERROR "Missing signed Desktop handoff lab input: ${input}")
        endif()
        set(destination "${CMAKE_CURRENT_BINARY_DIR}/msi-handoff-lab-${input}")
        configure_file("${BIMERON_MSI_HANDOFF_TEST_RECEIPT}.${input}" "${destination}" COPYONLY)
        set_source_files_properties("${destination}" PROPERTIES QT_RESOURCE_ALIAS "${input}")
        list(APPEND handoff_inputs "${destination}")
    endforeach()
    qt_add_resources(bimeron-msi-handoff-lab handoff PREFIX "/handoff"
        FILES "${CMAKE_CURRENT_BINARY_DIR}/msi-handoff-lab-receipt.json" ${handoff_inputs})
endif()
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(local-socks-auth-form-test tests/LocalSocksAuthFormTest.cpp)
    target_link_libraries(local-socks-auth-form-test PRIVATE Qt6::Widgets Qt6::Test)
    add_test(NAME local-socks-auth-form-test COMMAND local-socks-auth-form-test)
    set_tests_properties(local-socks-auth-form-test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    if(WIN32)
        add_executable(local-socks-auth-backend-test tests/WindowsLocalSocksAuthBackendTest.cpp)
        target_link_libraries(local-socks-auth-backend-test PRIVATE advapi32)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(local-socks-auth-backend-test tests/LinuxLocalSocksAuthBackendTest.cpp)
    endif()
    if(TARGET local-socks-auth-backend-test)
        target_link_libraries(local-socks-auth-backend-test PRIVATE Qt6::Test)
        add_test(NAME local-socks-auth-backend-test COMMAND local-socks-auth-backend-test)
        add_executable(local-socks-store-smoke tests/LocalSocksStoreSmoke.cpp)
        target_link_libraries(local-socks-store-smoke PRIVATE Qt6::Core)
        if(WIN32)
            target_link_libraries(local-socks-store-smoke PRIVATE advapi32)
        else()
            target_sources(local-socks-store-smoke PRIVATE src/LinuxLocalSocksAuthBackend.cpp)
            target_link_libraries(local-socks-store-smoke PRIVATE PkgConfig::LIBSECRET)
        endif()
    endif()
    if(WIN32)
        set(display_metadata_arch amd64)
        if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "ARM64")
            set(display_metadata_arch arm64)
        endif()
        add_test(NAME application-display-metadata-test
            COMMAND powershell.exe -NoProfile -ExecutionPolicy Bypass -File
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/ApplicationDisplayMetadataTest.ps1"
                -Executable "$<TARGET_FILE:bimeron-desktop>"
                -Version "${PROJECT_VERSION}" -Architecture "${display_metadata_arch}")
    endif()
    add_executable(developer-mode-test tests/DeveloperModeTest.cpp ${BIMERON_DESKTOP_SOURCES})
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(developer-mode-test PRIVATE src/LinuxLocalSocksAuthBackend.cpp)
        target_link_libraries(developer-mode-test PRIVATE PkgConfig::LIBSECRET)
    endif()
    bimeron_diagnostic_resources(developer-mode-test)
    qt_add_resources(developer-mode-test "test-icons"
        PREFIX "/icons" BASE "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons" FILES ${BIMERON_ICON_FILES})
    target_include_directories(developer-mode-test PRIVATE src)
    target_link_libraries(developer-mode-test PRIVATE Qt6::Widgets Qt6::Network core-update)
    if(MSVC)
        target_compile_options(developer-mode-test PRIVATE /bigobj)
    endif()
    target_compile_definitions(developer-mode-test PRIVATE
        NATIVE_IKEV2_TRANSPORT_TESTING
        BIMERON_CONTROL_FIXTURE_ENDPOINTS
        BIMERON_GUI_VERSION="${PROJECT_VERSION}"
        BIMERON_CORE_UPDATE_PUBLIC_KEYS="")
    if(WIN32)
        add_test(NAME pending-restore-startup-test COMMAND developer-mode-test --pending-restore-startup)
        # Guarded request routing is exercised with inert fixture identities.
        target_compile_definitions(developer-mode-test PRIVATE
            BIMERON_RESTORE_TARGET_SHA256="fixture-target"
            BIMERON_RESTORE_TARGET_VERSION="0.0.0-test"
            BIMERON_GUARDED_BROKER_SHA256="fixture-broker")
        target_link_libraries(developer-mode-test PRIVATE advapi32 shell32 ole32 bcrypt uuid)
    endif()
    add_test(NAME internet-reachability-test COMMAND developer-mode-test --visual-check --internet-reachability-test)
    set_tests_properties(internet-reachability-test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    add_test(NAME ssconf-consent-test COMMAND developer-mode-test --visual-check --ssconf-consent-test)
    set_tests_properties(ssconf-consent-test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    add_test(NAME developer-mode-test COMMAND developer-mode-test --visual-check)
    if(WIN32)
        set_tests_properties(developer-mode-test PROPERTIES TIMEOUT 120)
        add_test(NAME conditional-repair-test COMMAND developer-mode-test --visual-check --conditional-repair-test)
        set_tests_properties(conditional-repair-test PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        add_test(NAME dns-recovery-hint-test COMMAND developer-mode-test --visual-check --dns-recovery-hint-test)
        set_tests_properties(dns-recovery-hint-test PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        target_compile_definitions(developer-mode-test PRIVATE BIMERON_MSI_CONSENT_TEST)
        target_sources(developer-mode-test PRIVATE tests/MsiGuiConsentTest.cpp)
        add_test(NAME managed-update-review-test COMMAND developer-mode-test --visual-check --managed-update-menu
            --msi-core-operation aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa)
        set_tests_properties(managed-update-review-test PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        add_test(NAME managed-update-menu-test COMMAND developer-mode-test --managed-update-menu)
    endif()
    if(NOT WIN32)
        set_tests_properties(developer-mode-test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
    add_executable(core-update-test tests/CoreUpdateTest.cpp src/CoreUpdater.cpp src/CoreUpdater.h
        src/TrustedCore.cpp src/TrustedCore.h
    src/RepairBootstrap.cpp src/RepairBootstrap.h)
    target_include_directories(core-update-test PRIVATE src third_party/monocypher third_party/miniz)
    target_link_libraries(core-update-test PRIVATE core-update)
    if(WIN32)
        target_link_libraries(core-update-test PRIVATE Qt6::Widgets advapi32 shell32 user32)
    endif()
    target_compile_definitions(core-update-test PRIVATE
        BIMERON_CORE_UPDATE_PUBLIC_KEYS="${BIMERON_CORE_UPDATE_KEYS_DEFINE}"
        BIMERON_CORE_UPDATE_KEY_IDS="${BIMERON_CORE_UPDATE_KEY_IDS_DEFINE}")
    add_test(NAME core-update-test COMMAND core-update-test)
    # Postponed update staging with an in-memory feed and an ephemeral runtime key.
    add_executable(core-updater-staging-test tests/CoreUpdaterStagingTest.cpp src/CoreUpdater.cpp src/CoreUpdater.h)
    target_include_directories(core-updater-staging-test PRIVATE src third_party/monocypher third_party/miniz)
    target_link_libraries(core-updater-staging-test PRIVATE core-update)
    target_compile_definitions(core-updater-staging-test PRIVATE
        BIMERON_CORE_UPDATER_TESTING
        BIMERON_CORE_UPDATE_PUBLIC_KEYS="")
    add_test(NAME core-updater-staging-test COMMAND core-updater-staging-test)
    add_test(NAME core-update-keys-test
        COMMAND "${CMAKE_COMMAND}"
            "-DBIMERON_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
            "-DFIXTURE_ROOT=${CMAKE_CURRENT_BINARY_DIR}/core-update-keys-test"
            "-DFIXTURE_GENERATOR=${CMAKE_GENERATOR}"
            "-DFIXTURE_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/CoreUpdateKeysTest.cmake")
    # Up to a dozen fixture configurations; Visual Studio generators need longer than the CI default.
    set_tests_properties(core-update-keys-test PROPERTIES TIMEOUT 600)
    if(BIMERON_LOCAL_UPDATE_TESTING)
        set(BIMERON_LOCAL_UPDATE_TEST_PUBLIC_KEY "" CACHE STRING "Ephemeral local-feed test public key")
        if(BIMERON_LOCAL_UPDATE_TEST_PUBLIC_KEY STREQUAL "")
            message(FATAL_ERROR "Set an ephemeral BIMERON_LOCAL_UPDATE_TEST_PUBLIC_KEY for local-feed fixture tests")
        endif()
        bimeron_core_update_parse_keys(local_test_keys local_test_key_ids BIMERON_LOCAL_UPDATE_TEST_PUBLIC_KEY)
        add_executable(core-updater-feed-test tests/CoreUpdaterFeedTest.cpp src/CoreUpdater.cpp src/CoreUpdater.h)
        target_include_directories(core-updater-feed-test PRIVATE src third_party/monocypher)
        target_link_libraries(core-updater-feed-test PRIVATE core-update)
        target_compile_definitions(core-updater-feed-test PRIVATE
            BIMERON_LOCAL_UPDATE_TESTING
            BIMERON_CORE_UPDATE_PUBLIC_KEYS="${local_test_keys}")
    endif()
    add_executable(geodata-download-test tests/GeoDataDownloadTest.cpp src/GeoDataDownload.cpp src/GeoDataDownload.h)
    target_include_directories(geodata-download-test PRIVATE src)
    target_link_libraries(geodata-download-test PRIVATE Qt6::Network)
    add_test(NAME geodata-download-test COMMAND geodata-download-test)
    add_executable(geodata-selection-test tests/GeoDataSelectionTest.cpp
        src/GeoDataSelection.cpp src/GeoDataSelection.h src/ProfileStore.cpp src/ProfileStore.h)
    target_include_directories(geodata-selection-test PRIVATE src)
    target_link_libraries(geodata-selection-test PRIVATE Qt6::Network)
    if(WIN32)
        target_link_libraries(geodata-selection-test PRIVATE advapi32)
    endif()
    add_test(NAME geodata-selection-test COMMAND geodata-selection-test)
    add_executable(profile-vless-test tests/ProfileVlessTest.cpp
        src/ProfileStore.cpp src/ProfileStore.h
        src/ProfileEditorDialog.cpp src/ProfileEditorDialog.h
        src/GeoDataDialog.cpp src/GeoDataDialog.h
        src/GeoDataDownload.cpp src/GeoDataDownload.h
        src/GeoDataSelection.cpp src/GeoDataSelection.h
        src/GeoDataUpdater.cpp src/GeoDataUpdater.h
        src/WireGuardCore.cpp src/WireGuardCore.h
        src/WireGuardForm.cpp src/WireGuardForm.h)
    foreach(translation_test IN ITEMS profile-vless-test developer-mode-test)
        qt_add_resources(${translation_test} "test-translations"
            PREFIX "/translations" BASE "${CMAKE_CURRENT_SOURCE_DIR}/assets/translations"
            FILES "${CMAKE_CURRENT_SOURCE_DIR}/assets/translations/ru.json")
    endforeach()
    target_include_directories(profile-vless-test PRIVATE src)
    target_link_libraries(profile-vless-test PRIVATE Qt6::Widgets Qt6::Network)
    if(WIN32)
        target_link_libraries(profile-vless-test PRIVATE advapi32)
    endif()
    add_test(NAME profile-vless-test COMMAND profile-vless-test)
    add_test(NAME external-probe-test COMMAND profile-vless-test --external-probe-test)
    set_tests_properties(external-probe-test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    if(NOT WIN32)
        set_tests_properties(profile-vless-test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
    # Disconnected parser for the frozen offline IKEv2 failure draft; Qt Core only.
    add_executable(offline-ikev2-failure-test tests/OfflineIKEv2FailureTest.cpp
        src/OfflineIKEv2Failure.h src/OfflineIKEv2FailureRaw.h)
    target_link_libraries(offline-ikev2-failure-test PRIVATE Qt6::Core)
    add_test(NAME offline-ikev2-failure-test COMMAND offline-ikev2-failure-test
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/ikev2-error-draft-v1.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/ikev2-error-raw-addendum-v1.json")
    # Standard-library checks for the optional offline MSI inventory utility.
    # Python is not a build or packaging dependency, so a missing interpreter only skips this test
    # unless BIMERON_REQUIRE_PYTHON_TESTS is ON (CI sets it so the test cannot silently disappear).
    option(BIMERON_REQUIRE_PYTHON_TESTS "Fail configuration when Python tests cannot be registered" OFF)
    if(BIMERON_REQUIRE_PYTHON_TESTS)
        find_package(Python3 COMPONENTS Interpreter REQUIRED)
    else()
        find_package(Python3 COMPONENTS Interpreter QUIET)
    endif()
    if(Python3_Interpreter_FOUND)
        find_program(BIMERON_TEST_OPENSSL openssl)
        if(BIMERON_TEST_OPENSSL)
            add_test(NAME xray-redirect-test COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/xray_redirect_fixture.py"
                "$<TARGET_FILE:developer-mode-test>" --openssl "${BIMERON_TEST_OPENSSL}")
            set_tests_properties(xray-redirect-test PROPERTIES TIMEOUT 270)
        endif()
        add_test(NAME repair-payload-test COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/RepairPayloadNegativeTest.py")
        add_test(NAME msi-inventory-test
            COMMAND "${Python3_EXECUTABLE}" -B -m unittest discover -s tests -p test_msi_inventory.py
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    else()
        message(STATUS "Python 3 interpreter not found; msi-inventory-test is not registered")
    endif()
endif()

include(cmake/core-release.cmake)
include(cmake/geodata-release.cmake)
string(LENGTH "${BIMERON_CORE_REVISION}" core_revision_length)
if(NOT BIMERON_CORE_REVISION MATCHES "^[0-9a-f]+$" OR NOT core_revision_length EQUAL 40)
    message(FATAL_ERROR "BIMERON_CORE_REVISION must be the full lowercase commit of ${BIMERON_CORE_VERSION}")
endif()
set(BIMERON_PINNED_CORE_DEFINITIONS
    BIMERON_PINNED_CORE_VERSION="${BIMERON_CORE_VERSION}"
    BIMERON_PINNED_CORE_REVISION="${BIMERON_CORE_REVISION}")
if(WIN32)
    if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "ARM64")
        set(core_update_helper_arch arm64)
    else()
        set(core_update_helper_arch amd64)
    endif()
    list(APPEND BIMERON_PINNED_CORE_DEFINITIONS
        BIMERON_PINNED_CORE_UPDATE_HELPER_SHA256="${BIMERON_CORE_EXECUTABLE_SHA256_windows_${core_update_helper_arch}}")
endif()
target_compile_definitions(bimeron-desktop PRIVATE ${BIMERON_PINNED_CORE_DEFINITIONS})
if(BUILD_TESTING)
    target_compile_definitions(developer-mode-test PRIVATE ${BIMERON_PINNED_CORE_DEFINITIONS})
    add_executable(core-identity-test tests/CoreIdentityTest.cpp src/CoreIdentity.h)
    target_include_directories(core-identity-test PRIVATE src)
    target_link_libraries(core-identity-test PRIVATE Qt6::Core)
    target_compile_definitions(core-identity-test PRIVATE ${BIMERON_PINNED_CORE_DEFINITIONS})
    add_test(NAME core-identity-test COMMAND core-identity-test)
    add_executable(authenticated-start-test tests/AuthenticatedStartTest.cpp
        src/CoreClient.cpp src/ControlServerIdentity.cpp)
    target_include_directories(authenticated-start-test PRIVATE src)
    target_compile_definitions(authenticated-start-test PRIVATE BIMERON_CONTROL_FIXTURE_ENDPOINTS)
    target_link_libraries(authenticated-start-test PRIVATE Qt6::Network Qt6::Test)
    if(WIN32)
        target_link_libraries(authenticated-start-test PRIVATE advapi32)
    endif()
    add_test(NAME authenticated-start-test COMMAND authenticated-start-test)
    add_executable(control-identity-test tests/ControlServerIdentityTest.cpp
        src/ControlServerIdentity.cpp src/ControlServerIdentity.h)
    target_include_directories(control-identity-test PRIVATE src)
    target_link_libraries(control-identity-test PRIVATE Qt6::Core)
    if(WIN32)
        target_compile_definitions(control-identity-test PRIVATE BIMERON_TEST_SCM_OPEN_FAILURE)
        target_link_libraries(control-identity-test PRIVATE advapi32)
    endif()
    add_test(NAME control-identity-test COMMAND control-identity-test)
endif()
set(BIMERON_CORE_ROOT "${BIMERON_CORE_ROOT_DEFAULT}" CACHE PATH "Downloaded Bimeron Core payload")
string(TOLOWER "${CMAKE_SYSTEM_NAME}" BIMERON_CORE_PLATFORM)
set(BIMERON_CORE_DIR "${BIMERON_CORE_ROOT}/${BIMERON_CORE_PLATFORM}-${BIMERON_PACKAGE_ARCH}")
set(BIMERON_CORE_EXECUTABLE "${BIMERON_CORE_DIR}/${BIMERON_CORE_EXECUTABLE_${BIMERON_CORE_PLATFORM}}")
set(BIMERON_CORE_LICENSE "${BIMERON_CORE_DIR}/${BIMERON_CORE_LICENSE_FILE}")
set(BIMERON_THIRD_PARTY_NOTICES "${BIMERON_CORE_DIR}/${BIMERON_CORE_NOTICES_FILE}")
set(flag_license "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/flag-icons.LICENSE")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${flag_license}")
file(READ "${flag_license}" flag_notice)
set(third_party_notices "")
if(EXISTS "${BIMERON_THIRD_PARTY_NOTICES}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${BIMERON_THIRD_PARTY_NOTICES}")
    file(READ "${BIMERON_THIRD_PARTY_NOTICES}" third_party_notices)
    string(APPEND third_party_notices "\n\n")
endif()
string(APPEND third_party_notices "flag-icons v7.3.2 (Desktop country flags)\n\n${flag_notice}")
set(desktop_notices "${CMAKE_CURRENT_BINARY_DIR}/notices/${BIMERON_CORE_NOTICES_FILE}")
file(CONFIGURE OUTPUT "${desktop_notices}" CONTENT "@third_party_notices@" @ONLY NEWLINE_STYLE UNIX)
add_custom_target(bundle-desktop-notices ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${desktop_notices}" "$<TARGET_FILE_DIR:bimeron-desktop>/${BIMERON_CORE_NOTICES_FILE}"
    DEPENDS bimeron-desktop "${desktop_notices}"
    VERBATIM)
set(BIMERON_XRAY_WORKER_NAME "bimeron-xray-worker${CMAKE_EXECUTABLE_SUFFIX}")
set(BIMERON_XRAY_WORKER "${BIMERON_CORE_DIR}/${BIMERON_XRAY_WORKER_NAME}")
set(BIMERON_XRAY_LICENSE "${BIMERON_CORE_DIR}/XRAY-LICENSE.txt")
if(EXISTS "${BIMERON_XRAY_WORKER}" AND NOT EXISTS "${BIMERON_XRAY_LICENSE}")
    message(FATAL_ERROR "The external Xray worker requires XRAY-LICENSE.txt")
endif()
if(EXISTS "${BIMERON_XRAY_LICENSE}" AND NOT EXISTS "${BIMERON_CORE_EXECUTABLE}")
    message(FATAL_ERROR "The Xray payload requires the Core executable")
endif()
if(WIN32)
    set(BIMERON_WINTUN_DLL "${BIMERON_CORE_DIR}/${BIMERON_WINTUN_DLL_FILE}")
    set(BIMERON_WINTUN_LICENSE "${BIMERON_CORE_DIR}/${BIMERON_WINTUN_LICENSE_FILE}")
endif()
option(BIMERON_REQUIRE_CORE "Require complete core payload for packaging" OFF)
# Pinned Loyalsoldier databases shipped as the default selection (see scripts/fetch-geodata.cmake).
set(BIMERON_GEODATA_ROOT "${BIMERON_GEODATA_ROOT_DEFAULT}" CACHE PATH "Downloaded default country and site databases")
set(BIMERON_GEODATA_DIR "${BIMERON_GEODATA_ROOT}/${BIMERON_GEODATA_TAG}")
set(BIMERON_GEODATA_FILES "${BIMERON_GEODATA_DIR}/geoip.dat" "${BIMERON_GEODATA_DIR}/geosite.dat"
    "${BIMERON_GEODATA_DIR}/release.json" "${BIMERON_GEODATA_DIR}/SOURCE.txt")
option(BIMERON_REQUIRE_GEODATA "Require the pinned default databases for packaging" OFF)
set(BIMERON_GEODATA_AVAILABLE TRUE)
foreach(file IN LISTS BIMERON_GEODATA_FILES)
    if(NOT EXISTS "${file}")
        set(BIMERON_GEODATA_AVAILABLE FALSE)
    endif()
endforeach()
if(BIMERON_REQUIRE_GEODATA)
    foreach(file IN LISTS BIMERON_GEODATA_FILES)
        if(NOT EXISTS "${file}")
            message(FATAL_ERROR "Missing ${file}; run cmake -P scripts/fetch-geodata.cmake")
        endif()
    endforeach()
    foreach(kind IN LISTS BIMERON_GEODATA_KINDS)
        file(SHA256 "${BIMERON_GEODATA_DIR}/${kind}.dat" actual)
        if(NOT actual STREQUAL BIMERON_GEODATA_SHA256_${kind})
            message(FATAL_ERROR "${BIMERON_GEODATA_DIR}/${kind}.dat does not match the pinned SHA-256")
        endif()
    endforeach()
endif()
if(WIN32)
    set(BIMERON_GEODATA_DESTINATION geodata)
else()
    set(BIMERON_GEODATA_DESTINATION share/bimeron/geodata)
endif()
if(BUILD_TESTING)
    add_executable(guarded-restore-test tests/GuardedRestoreTest.cpp)
    target_link_libraries(guarded-restore-test PRIVATE Qt6::Core)
    add_test(NAME guarded-restore-test COMMAND guarded-restore-test)
endif()

set(BIMERON_RESTORE_TARGET "" CACHE FILEPATH "Approved Windows amd64 guarded Restore service image")
set(BIMERON_RESTORE_TARGET_SHA256 "" CACHE STRING "Approved guarded Restore service digest")
set(BIMERON_RESTORE_TARGET_VERSION "" CACHE STRING "Approved guarded Restore service version")
if(BIMERON_RESTORE_TARGET OR BIMERON_RESTORE_TARGET_SHA256 OR BIMERON_RESTORE_TARGET_VERSION)
    if(NOT WIN32 OR NOT BIMERON_PACKAGE_ARCH STREQUAL "amd64" OR NOT BIMERON_LOCAL_UPDATE_TESTING
        OR NOT BIMERON_REQUIRE_CORE OR NOT BIMERON_REPAIR_BROKER OR NOT EXISTS "${BIMERON_RESTORE_TARGET}")
        message(FATAL_ERROR "Guarded Restore requires a pinned target, broker and Windows amd64 lab packaging")
    endif()
    file(SHA256 "${BIMERON_RESTORE_TARGET}" restore_digest)
    if(NOT restore_digest STREQUAL BIMERON_RESTORE_TARGET_SHA256 OR
        NOT BIMERON_RESTORE_TARGET_VERSION MATCHES "^[0-9]+[.][0-9]+[.][0-9]+([-][0-9A-Za-z.-]+)?$")
        message(FATAL_ERROR "Invalid guarded Restore target pin")
    endif()
    file(READ "${BIMERON_RESTORE_TARGET}" restore_magic LIMIT 2 HEX)
    file(READ "${BIMERON_RESTORE_TARGET}" restore_offset OFFSET 60 LIMIT 4 HEX)
    if(NOT restore_magic STREQUAL "4d5a" OR NOT restore_offset MATCHES "^(..)(..)(..)(..)$")
        message(FATAL_ERROR "Invalid guarded Restore target PE")
    endif()
    math(EXPR restore_offset "0x${CMAKE_MATCH_4}${CMAKE_MATCH_3}${CMAKE_MATCH_2}${CMAKE_MATCH_1}")
    file(READ "${BIMERON_RESTORE_TARGET}" restore_machine OFFSET ${restore_offset} LIMIT 6 HEX)
    if(NOT restore_machine STREQUAL "504500006486")
        message(FATAL_ERROR "Guarded Restore target must be amd64")
    endif()
    install(PROGRAMS "${BIMERON_RESTORE_TARGET}" DESTINATION repair/target RENAME bimeron.exe)
    target_compile_definitions(bimeron-desktop PRIVATE
        BIMERON_RESTORE_TARGET_SHA256="${restore_digest}"
        BIMERON_RESTORE_TARGET_VERSION="${BIMERON_RESTORE_TARGET_VERSION}")
endif()
set(BIMERON_REPAIR_BROKER "" CACHE FILEPATH "Reviewed target-architecture repair broker payload")
set(BIMERON_REPAIR_BROKER_SHA256 "" CACHE STRING "Reviewed repair broker SHA-256")
if(BIMERON_REQUIRE_CORE AND NOT BIMERON_REPAIR_BROKER)
    message(FATAL_ERROR "Package build requires a repair broker")
endif()
if(BIMERON_REPAIR_BROKER)
    if(NOT EXISTS "${BIMERON_REPAIR_BROKER}" OR NOT BIMERON_REPAIR_BROKER_SHA256 MATCHES "^[0-9a-fA-F]+$")
        message(FATAL_ERROR "Repair broker requires an existing payload and reviewed SHA-256")
    endif()
    file(SHA256 "${BIMERON_REPAIR_BROKER}" repair_broker_digest)
    string(TOLOWER "${BIMERON_REPAIR_BROKER_SHA256}" repair_broker_expected)
    if(NOT repair_broker_digest STREQUAL repair_broker_expected)
        message(FATAL_ERROR "Repair broker SHA-256 mismatch")
    endif()
    if(BIMERON_REQUIRE_CORE AND NOT BIMERON_RESTORE_TARGET AND NOT repair_broker_digest STREQUAL BIMERON_CORE_EXECUTABLE_SHA256_${BIMERON_CORE_PLATFORM}_${BIMERON_PACKAGE_ARCH})
        message(FATAL_ERROR "Repair broker does not match target executable pin")
    endif()
    file(READ "${BIMERON_REPAIR_BROKER}" repair_magic LIMIT 4 HEX)
    if(WIN32)
        if(NOT repair_magic MATCHES "^4d5a")
            message(FATAL_ERROR "Repair broker is not a PE executable")
        endif()
        file(READ "${BIMERON_REPAIR_BROKER}" repair_pe_offset OFFSET 60 LIMIT 4 HEX)
        string(LENGTH "${repair_pe_offset}" repair_offset_length)
        if(NOT repair_offset_length EQUAL 8)
            message(FATAL_ERROR "Truncated repair broker PE header")
        endif()
        string(SUBSTRING "${repair_pe_offset}" 0 2 repair_b0)
        string(SUBSTRING "${repair_pe_offset}" 2 2 repair_b1)
        string(SUBSTRING "${repair_pe_offset}" 4 2 repair_b2)
        string(SUBSTRING "${repair_pe_offset}" 6 2 repair_b3)
        math(EXPR repair_header_offset "0x${repair_b3}${repair_b2}${repair_b1}${repair_b0}")
        file(READ "${BIMERON_REPAIR_BROKER}" repair_header OFFSET ${repair_header_offset} LIMIT 6 HEX)
        if(BIMERON_PACKAGE_ARCH STREQUAL "amd64")
            set(repair_expected_header "504500006486")
        elseif(BIMERON_PACKAGE_ARCH STREQUAL "arm64")
            set(repair_expected_header "5045000064aa")
        endif()
    else()
        file(READ "${BIMERON_REPAIR_BROKER}" repair_elf_ident LIMIT 6 HEX)
        if(NOT repair_elf_ident STREQUAL "7f454c460201")
            message(FATAL_ERROR "Repair broker is not a little-endian ELF64 executable")
        endif()
        file(READ "${BIMERON_REPAIR_BROKER}" repair_header OFFSET 18 LIMIT 2 HEX)
        if(BIMERON_PACKAGE_ARCH STREQUAL "amd64")
            set(repair_expected_header "3e00")
        elseif(BIMERON_PACKAGE_ARCH STREQUAL "arm64")
            set(repair_expected_header "b700")
        endif()
    endif()
    if(NOT DEFINED repair_expected_header OR NOT repair_header STREQUAL repair_expected_header)
        message(FATAL_ERROR "Repair broker architecture mismatch for ${BIMERON_PACKAGE_ARCH}")
    endif()
    if(BUILD_TESTING)
        add_executable(repair-resource-test tests/RepairResourceTest.cpp)
        target_link_libraries(repair-resource-test PRIVATE Qt6::Core)
        add_test(NAME repair-resource-test COMMAND repair-resource-test "${repair_broker_digest}")
    endif()
    if(WIN32)
        target_compile_definitions(bimeron-desktop PRIVATE BIMERON_GUARDED_BROKER_SHA256="${repair_broker_expected}")
    endif()
    # Core release archives use a fixed file time, so a replaced payload can keep
    # the old mtime and rcc would not rebuild. Embed configure-time copies whose
    # paths contain the content digest, so any byte change regenerates resources.
    function(bimeron_repair_resource_copy source out_var)
        file(SHA256 "${source}" digest)
        get_filename_component(name "${source}" NAME)
        set(copy "${CMAKE_CURRENT_BINARY_DIR}/repair-bootstrap/${digest}/${name}")
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/repair-bootstrap/${digest}")
        file(COPY_FILE "${source}" "${copy}" ONLY_IF_DIFFERENT)
        set(${out_var} "${copy}" PARENT_SCOPE)
    endfunction()
    bimeron_repair_resource_copy("${BIMERON_REPAIR_BROKER}" repair_broker_resource)
    set_source_files_properties("${repair_broker_resource}" PROPERTIES QT_RESOURCE_ALIAS broker)
    qt_add_resources(bimeron-desktop repair-bootstrap PREFIX "/repair-bootstrap" FILES "${repair_broker_resource}")
    if(BUILD_TESTING)
        qt_add_resources(repair-resource-test repair-bootstrap-test PREFIX "/repair-bootstrap" FILES "${repair_broker_resource}")
    endif()
    if(WIN32)
        bimeron_repair_resource_copy("${BIMERON_WINTUN_DLL}" repair_wintun_resource)
        bimeron_repair_resource_copy("${BIMERON_WINTUN_LICENSE}" repair_wintun_license_resource)
        set_source_files_properties("${repair_wintun_resource}" PROPERTIES QT_RESOURCE_ALIAS wintun.dll)
        set_source_files_properties("${repair_wintun_license_resource}" PROPERTIES QT_RESOURCE_ALIAS WINTUN-LICENSE.txt)
        qt_add_resources(bimeron-desktop repair-bootstrap-runtime PREFIX "/repair-bootstrap"
            FILES "${repair_wintun_resource}" "${repair_wintun_license_resource}")
        install(PROGRAMS "${BIMERON_REPAIR_BROKER}" DESTINATION repair RENAME bimeron-repair.exe)
        foreach(repair_runtime BIMERON_WINTUN_DLL BIMERON_WINTUN_LICENSE)
            if(NOT EXISTS "${${repair_runtime}}")
                message(FATAL_ERROR "Repair broker requires ${repair_runtime}")
            endif()
            install(FILES "${${repair_runtime}}" DESTINATION repair)
        endforeach()
    else()
        install(PROGRAMS "${BIMERON_REPAIR_BROKER}" DESTINATION libexec/bimeron/repair RENAME bimeron-repair
            PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    endif()
endif()
if(BIMERON_REQUIRE_CORE)
    if(BIMERON_CORE_UPDATE_TRUSTED_KEYS STREQUAL "")
        message(FATAL_ERROR "Package build requires the pinned Core update public keys; remove the empty override with -U BIMERON_CORE_UPDATE_PUBLIC_KEYS")
    endif()
    if(NOT BIMERON_CORE_UPDATE_KEYS_PINNED AND NOT BIMERON_LOCAL_UPDATE_TESTING)
        message(FATAL_ERROR "Package build requires exactly the pinned Core update public keys; remove the BIMERON_CORE_UPDATE_PUBLIC_KEYS override with -U BIMERON_CORE_UPDATE_PUBLIC_KEYS")
    endif()
    if(BIMERON_CORE_ROOT STREQUAL BIMERON_CORE_ROOT_DEFAULT AND NOT BIMERON_CORE_RELEASE_SUPPORTS_SOURCE_UPDATE)
        message(FATAL_ERROR "Pinned core ${BIMERON_CORE_VERSION} lacks the trusted -source updater; pin an official release with final SHA-256 values before packaging")
    endif()
    foreach(required_file BIMERON_CORE_EXECUTABLE BIMERON_CORE_LICENSE BIMERON_THIRD_PARTY_NOTICES)
        if(NOT EXISTS "${${required_file}}")
            message(FATAL_ERROR "Missing ${required_file}: ${${required_file}}")
        endif()
    endforeach()
    if(WIN32)
        foreach(required_file BIMERON_WINTUN_DLL BIMERON_WINTUN_LICENSE)
            if(NOT EXISTS "${${required_file}}")
                message(FATAL_ERROR "Missing ${required_file}: ${${required_file}}")
            endif()
        endforeach()
    endif()
    # A pinned payload that runs on this host must report the pinned commit; payloads
    # for another architecture cannot run here and are covered by their archive hashes.
    if(BIMERON_CORE_ROOT STREQUAL BIMERON_CORE_ROOT_DEFAULT)
        execute_process(COMMAND "${BIMERON_CORE_EXECUTABLE}" version
            RESULT_VARIABLE core_version_result OUTPUT_VARIABLE core_version_output
            ERROR_QUIET TIMEOUT 10)
        if(core_version_result EQUAL 0)
            string(JSON core_reported_revision ERROR_VARIABLE core_version_json_error
                GET "${core_version_output}" revision)
            if(NOT core_reported_revision STREQUAL BIMERON_CORE_REVISION)
                message(FATAL_ERROR "Pinned core ${BIMERON_CORE_VERSION} reports revision '${core_reported_revision}', expected BIMERON_CORE_REVISION ${BIMERON_CORE_REVISION}; update cmake/core-release.cmake")
            endif()
        else()
            message(STATUS "Pinned core revision check skipped: payload does not run on this host")
        endif()
    endif()
endif()
if(EXISTS "${BIMERON_CORE_EXECUTABLE}")
    if(WIN32)
        set(BIMERON_CORE_OUTPUT_NAME "bimeron-core.exe")
    else()
        set(BIMERON_CORE_OUTPUT_NAME "bimeron-core")
    endif()
    add_custom_target(bundle-bimeron-core ALL
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${BIMERON_CORE_EXECUTABLE}"
            "$<TARGET_FILE_DIR:bimeron-desktop>/${BIMERON_CORE_OUTPUT_NAME}"
        DEPENDS bimeron-desktop "${BIMERON_CORE_EXECUTABLE}"
        VERBATIM)
    if(EXISTS "${BIMERON_XRAY_WORKER}")
        add_custom_command(TARGET bundle-bimeron-core POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${BIMERON_XRAY_WORKER}" "$<TARGET_FILE_DIR:bimeron-desktop>/${BIMERON_XRAY_WORKER_NAME}"
            VERBATIM)
    endif()
    if(WIN32 AND EXISTS "${BIMERON_WINTUN_DLL}")
        add_custom_command(TARGET bundle-bimeron-core POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${BIMERON_WINTUN_DLL}" "$<TARGET_FILE_DIR:bimeron-desktop>/wintun.dll"
            VERBATIM)
    endif()
    if(WIN32 AND EXISTS "${BIMERON_CORE_LICENSE}")
        add_custom_command(TARGET bundle-bimeron-core POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${BIMERON_CORE_LICENSE}" "$<TARGET_FILE_DIR:bimeron-desktop>/CORE-LICENSE.txt"
            VERBATIM)
    endif()
    if(WIN32 AND EXISTS "${BIMERON_WINTUN_LICENSE}")
        add_custom_command(TARGET bundle-bimeron-core POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${BIMERON_WINTUN_LICENSE}"
                "$<TARGET_FILE_DIR:bimeron-desktop>/${BIMERON_WINTUN_LICENSE_FILE}"
            VERBATIM)
    endif()

endif()

if(WIN32)
    # Test targets share the GUI output directory. Every test executable must be
    # named *-test so this rule keeps it and its linker byproducts out of the MSI.
    install(DIRECTORY "$<TARGET_FILE_DIR:bimeron-desktop>/"
        DESTINATION .
        USE_SOURCE_PERMISSIONS
        PATTERN "bimeron-msi-coordinator.exe" EXCLUDE
        PATTERN "local-socks-store-smoke.exe" EXCLUDE
        PATTERN "retained-image-*" EXCLUDE
        PATTERN "bimeron-installer-preflight.exp" EXCLUDE
        PATTERN "bimeron-installer-preflight.lib" EXCLUDE
        PATTERN "bimeron-xray-worker.exe" EXCLUDE
        PATTERN "XRAY-LICENSE.txt" EXCLUDE
        PATTERN "core-update*" EXCLUDE
        PATTERN "*.exp" EXCLUDE
        PATTERN "*.lib" EXCLUDE
        PATTERN "*-test*" EXCLUDE)
    # windeployqt ships Qt DLLs under LGPL-3.0; ship its notice and license texts.
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qt/QT-NOTICE.txt" DESTINATION .)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qt/LGPL-3.0.txt"
        DESTINATION . RENAME QT-LGPL-3.0.txt)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qt/GPL-3.0.txt"
        DESTINATION . RENAME QT-GPL-3.0.txt)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ".")
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
    include(InstallRequiredSystemLibraries)
    if(BIMERON_PACKAGE_ARCH STREQUAL "arm64")
        # Microsoft's ARM64 redist also contains this unused x64 compatibility DLL.
        list(FILTER CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS EXCLUDE REGEX "/vcruntime140_1\\.dll$")
    elseif(NOT CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS MATCHES "vcruntime140_1\\.dll")
        message(FATAL_ERROR "MSVC redistributable runtime was not found for ${BIMERON_PACKAGE_ARCH}")
    endif()
    if(NOT CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS MATCHES "/vcruntime140\\.dll")
        message(FATAL_ERROR "MSVC runtime was not found for ${BIMERON_PACKAGE_ARCH}")
    endif()
    install(PROGRAMS ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} DESTINATION .)
else()
    install(TARGETS bimeron-desktop
        RUNTIME DESTINATION bin
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    install(FILES third_party/monocypher/LICENSE
        DESTINATION share/doc/bimeron-desktop RENAME MONOCYPHER-LICENSE.txt)
    install(FILES "${BIMERON_GEODATA_LICENSE}"
        DESTINATION share/doc/bimeron-desktop RENAME LOYALSOLDIER-GEODATA-LICENSE.txt
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    install(FILES third_party/miniz/LICENSE
        DESTINATION share/doc/bimeron-desktop RENAME MINIZ-LICENSE.txt)
    if(EXISTS "${BIMERON_CORE_EXECUTABLE}")
        install(PROGRAMS "${BIMERON_CORE_EXECUTABLE}"
            DESTINATION bin
            RENAME bimeron-core
            PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    endif()
    install(FILES packaging/linux/bimeron.desktop
        DESTINATION share/applications
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    install(FILES assets/icons/tray/png/light-disconnected-64.png
        DESTINATION share/icons/hicolor/64x64/apps
        RENAME bimeron.png
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    install(FILES "${desktop_notices}"
        DESTINATION share/doc/bimeron-desktop
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    if(EXISTS "${BIMERON_CORE_LICENSE}")
        install(FILES "${BIMERON_CORE_LICENSE}"
            DESTINATION share/doc/bimeron-desktop
            RENAME CORE-LICENSE.txt
            PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    endif()
endif()
if(EXISTS "${BIMERON_XRAY_LICENSE}")
    if(WIN32)
        set(xray_bin_destination .)
        set(xray_license_destination .)
    else()
        set(xray_bin_destination bin)
        set(xray_license_destination share/doc/bimeron-desktop)
    endif()
    if(EXISTS "${BIMERON_XRAY_WORKER}")
        install(PROGRAMS "${BIMERON_XRAY_WORKER}" DESTINATION "${xray_bin_destination}")
    endif()
    install(FILES "${BIMERON_XRAY_LICENSE}" DESTINATION "${xray_license_destination}")
endif()
# Default databases: <install>\geodata on Windows, /usr/share/bimeron/geodata in the DEB.
# Installed explicitly so they never enter the shared build output directory.
if(BIMERON_GEODATA_AVAILABLE)
    install(FILES ${BIMERON_GEODATA_FILES}
        DESTINATION "${BIMERON_GEODATA_DESTINATION}"
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    install(FILES "${BIMERON_GEODATA_LICENSE}"
        DESTINATION "${BIMERON_GEODATA_DESTINATION}" RENAME LICENSE.txt
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
endif()

if(WIN32)
    set(CPACK_PACKAGE_NAME "Bimeron")
else()
    set(CPACK_PACKAGE_NAME "bimeron-desktop")
endif()
set(CPACK_PACKAGE_VENDOR "Bimeron Network")
set(CPACK_PACKAGE_CONTACT "Bimeron Network")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Bimeron desktop VPN client")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
string(TOLOWER "${CMAKE_SYSTEM_NAME}" BIMERON_PACKAGE_PLATFORM)
set(CPACK_PACKAGE_FILE_NAME
    "bimeron-desktop-${PROJECT_VERSION}-${BIMERON_PACKAGE_PLATFORM}-${BIMERON_PACKAGE_ARCH}")
if(BIMERON_LOCAL_UPDATE_TESTING)
    string(APPEND CPACK_PACKAGE_FILE_NAME "-local-update-test")
endif()
if(WIN32)
    set(CPACK_PACKAGE_DIRECTORY "${CMAKE_SOURCE_DIR}/dist")
else()
    # WSL mounts report every file as 0777. Stage DEB payloads on the Linux
    # filesystem so CPack can preserve the requested Unix permissions.
    set(CPACK_PACKAGE_DIRECTORY "/tmp/bimeron-desktop-packages")
endif()
set(CPACK_PACKAGE_INSTALL_DIRECTORY "Bimeron")
set(CPACK_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
if(EXISTS "${BIMERON_THIRD_PARTY_NOTICES}")
    set(CPACK_RESOURCE_FILE_LICENSE "${BIMERON_THIRD_PARTY_NOTICES}")
endif()

if(WIN32)
    set(CPACK_GENERATOR "WIX")
    set(CPACK_WIX_UPGRADE_GUID "E93DE42D-1F4F-4227-8056-1086581CCE51")
    if(BIMERON_MSI_HANDOFF_LAB_EXECUTION)
        set(CPACK_WIX_INSTALL_SCOPE perMachine)
    endif()
    if(BIMERON_PACKAGE_ARCH STREQUAL "amd64")
        set(CPACK_WIX_ARCHITECTURE "x64")
    else()
        set(CPACK_WIX_ARCHITECTURE "${BIMERON_PACKAGE_ARCH}")
    endif()
    set(CPACK_WIX_PRODUCT_ICON "${CMAKE_SOURCE_DIR}/assets/icons/bimeron.ico")
    set(CPACK_WIX_PROGRAM_MENU_FOLDER "Bimeron")
    set(CPACK_WIX_UI_REF "BimeronUI")
    set(CPACK_WIX_EXTENSIONS "WixUtilExtension")
    add_library(bimeron-installer-preflight SHARED packaging/windows/installer-preflight.cpp)
    target_link_libraries(bimeron-installer-preflight PRIVATE advapi32 bcrypt msi ole32 shell32 uuid)
    set(BIMERON_MSI_HANDOFF_LAB_RETAINED_CORE_SHA256 "" CACHE STRING "Reviewed existing Core image for a lab-only same-Core MSI")
    set(expected_core_preflight_digest "${BIMERON_CORE_EXECUTABLE_SHA256_windows_${core_update_helper_arch}}")
    if(BIMERON_MSI_HANDOFF_LAB_RETAINED_CORE_SHA256)
        string(LENGTH "${BIMERON_MSI_HANDOFF_LAB_RETAINED_CORE_SHA256}" retained_core_digest_length)
        if(NOT BIMERON_MSI_HANDOFF_LAB_EXECUTION OR NOT retained_core_digest_length EQUAL 64
           OR NOT BIMERON_MSI_HANDOFF_LAB_RETAINED_CORE_SHA256 MATCHES "^[0-9a-f]+$")
            message(FATAL_ERROR "The retained Core pin is available only to the MSI handoff lab and requires a lowercase SHA-256")
        endif()
        set(expected_core_preflight_digest "${BIMERON_MSI_HANDOFF_LAB_RETAINED_CORE_SHA256}")
    endif()
    set(core_preflight_digest "")
    if(EXISTS "${BIMERON_CORE_EXECUTABLE}" AND BIMERON_PACKAGE_ARCH STREQUAL core_update_helper_arch)
        file(SHA256 "${BIMERON_CORE_EXECUTABLE}" core_payload_digest)
        if(core_payload_digest STREQUAL expected_core_preflight_digest)
            set(core_preflight_digest "${core_payload_digest}")
        endif()
    endif()
    if(BIMERON_MSI_HANDOFF_LAB_RETAINED_CORE_SHA256 AND NOT core_preflight_digest)
        message(FATAL_ERROR "The existing Core lab payload does not match the explicit retained image pin")
    endif()
    if(core_preflight_digest)
        configure_file(cmake/verify-msi-core.cmake.in verify-msi-core.cmake @ONLY)
        list(APPEND CPACK_PRE_BUILD_SCRIPTS "${CMAKE_CURRENT_BINARY_DIR}/verify-msi-core.cmake")
    endif()
    target_compile_definitions(bimeron-installer-preflight PRIVATE
        BIMERON_INSTALLER_CORE_SHA256="${core_preflight_digest}")
    set(BIMERON_RETAINED_CORE_ARCHIVE "" CACHE FILEPATH "Reviewed retained Core ZIP beside its signed update manifest")
    if(BIMERON_RETAINED_CORE_ARCHIVE)
        if(NOT core_preflight_digest OR NOT BIMERON_CORE_UPDATE_TRUSTED_KEYS
           OR (NOT BIMERON_CORE_UPDATE_KEYS_PINNED AND NOT BIMERON_LOCAL_UPDATE_TESTING))
            message(FATAL_ERROR "Retained Core inventory requires a verified bundle and trusted Core release keys")
        endif()
        add_executable(retained-core-inventory packaging/windows/retained-core-inventory.cpp)
        set_target_properties(retained-core-inventory PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/installer-tools")
        target_include_directories(retained-core-inventory PRIVATE src)
        target_link_libraries(retained-core-inventory PRIVATE core-update)
        target_compile_definitions(retained-core-inventory PRIVATE
            BIMERON_GUI_VERSION="${PROJECT_VERSION}" BIMERON_INVENTORY_ARCH="${BIMERON_PACKAGE_ARCH}"
            BIMERON_CORE_UPDATE_PUBLIC_KEYS="${BIMERON_CORE_UPDATE_KEYS_DEFINE}"
            BIMERON_INVENTORY_ALLOW_BETA=$<BOOL:${BIMERON_LOCAL_UPDATE_TESTING}>)
        set(inventory_dir "${CMAKE_CURRENT_BINARY_DIR}/installer-inventory/$<CONFIG>")
        add_custom_target(verify-retained-core
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${inventory_dir}"
            COMMAND "${CMAKE_COMMAND}" -E env "PATH=$<TARGET_FILE_DIR:Qt6::Core>"
                "$<TARGET_FILE:retained-core-inventory>" "${BIMERON_RETAINED_CORE_ARCHIVE}"
                "${inventory_dir}/retained-core-pin.h"
            DEPENDS retained-core-inventory VERBATIM)
        add_dependencies(bimeron-installer-preflight verify-retained-core)
        target_include_directories(bimeron-installer-preflight PRIVATE "${inventory_dir}")
        target_compile_definitions(bimeron-installer-preflight PRIVATE BIMERON_HAS_RETAINED_CORE_INVENTORY)
    endif()
    set_target_properties(bimeron-installer-preflight PROPERTIES
        MSVC_RUNTIME_LIBRARY "MultiThreaded"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/installer-ca")
    add_dependencies(bimeron-desktop bimeron-installer-preflight)
    set(BIMERON_INSTALLER_PREFLIGHT_DLL "${CMAKE_CURRENT_BINARY_DIR}/installer-ca/Release/bimeron-installer-preflight.dll")
    option(BIMERON_MSI_HANDOFF_LAB_ROLLBACK "Inject a deferred MSI failure in the isolated handoff lab" OFF)
    if(BIMERON_MSI_HANDOFF_LAB_ROLLBACK)
        if(NOT BIMERON_MSI_HANDOFF_LAB_EXECUTION OR NOT BIMERON_MSI_HANDOFF_LAB_VERSION)
            message(FATAL_ERROR "The rollback fixture requires an isolated target MSI build")
        endif()
        target_compile_definitions(bimeron-installer-preflight PRIVATE BIMERON_MSI_HANDOFF_LAB_ROLLBACK)
        set(BIMERON_LAB_ROLLBACK_ACTION [=[
    <CustomAction Id="LabRollback" BinaryKey="BimeronInstallerPreflight" DllEntry="BimeronLabRollback"
                  Execute="deferred" Return="check" />]=])
        set(BIMERON_LAB_ROLLBACK_SEQUENCE [=[
      <Custom Action="LabRollback" After="InstallFiles">NOT Installed</Custom>]=])
    endif()
    find_package(Python3 3.11 COMPONENTS Interpreter REQUIRED)
    set(BIMERON_GUI_INVENTORY "${CMAKE_CURRENT_BINARY_DIR}/target-gui-inventory.json")
    configure_file(cmake/msi-gui-inventory.cmake.in msi-gui-inventory.cmake @ONLY)
    configure_file(cmake/check-msi-gui-inventory.cmake.in check-msi-gui-inventory.cmake @ONLY)
    list(APPEND CPACK_PRE_BUILD_SCRIPTS "${CMAKE_CURRENT_BINARY_DIR}/msi-gui-inventory.cmake")
    list(APPEND CPACK_POST_BUILD_SCRIPTS "${CMAKE_CURRENT_BINARY_DIR}/check-msi-gui-inventory.cmake")
    configure_file(packaging/windows/options.wxs "${CMAKE_CURRENT_BINARY_DIR}/bimeron-options.wxs" @ONLY)
    set(CPACK_WIX_EXTRA_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/bimeron-options.wxs")
else()
    set(CPACK_GENERATOR "DEB")
    set(CPACK_DEBIAN_PACKAGE_NAME "bimeron-desktop")
    set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "${BIMERON_PACKAGE_ARCH}")
    set(CPACK_DEBIAN_PACKAGE_DEPENDS
        "libqt6widgets6 (>= 6.2), libqt6network6 (>= 6.2), qt6-qpa-plugins, qt6-translations-l10n, iproute2, nftables, pkexec, systemd")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_PACKAGE_SECTION "net")
    set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA "${CMAKE_SOURCE_DIR}/packaging/linux/postinst")
    set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION TRUE)
endif()

if(BUILD_TESTING)
    if(WIN32)
        add_executable(msi-owner-association-test tests/MsiOwnerAssociationTest.cpp)
        target_include_directories(msi-owner-association-test PRIVATE src)
        target_link_libraries(msi-owner-association-test PRIVATE Qt6::Core Qt6::Network)
        add_test(NAME msi-owner-association-test COMMAND msi-owner-association-test)
    endif()
    add_executable(installer-core-test tests/InstallerCoreTest.cpp)
    target_include_directories(installer-core-test PRIVATE src)
    target_link_libraries(installer-core-test PRIVATE Qt6::Core)
    if(WIN32)
        target_link_libraries(installer-core-test PRIVATE bcrypt)
    endif()
    add_test(NAME installer-core-test COMMAND installer-core-test)
endif()
include(CPack)
