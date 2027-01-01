# ArtemisWSPR live-RX engine target.
#
# This CMakeLists is meant to be add_subdirectory()'d INTO an ArtemisSDR-NXT
# top-level configure (see ../../docs/BUILDING.md), at which point the
# `aethercore` static library target already exists. It is never the top-level
# project itself.

if(NOT TARGET aethercore)
    message(FATAL_ERROR
        "src/engine expects the Artemis 'aethercore' target to exist. It must "
        "be injected into an Artemis top-level configure, not built directly.")
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Network)

# The version, everywhere it appears. See RELEASE-NOTES.md.
set(AWSPR_VERSION_MAJOR 0)
set(AWSPR_VERSION_MINOR 9)
set(AWSPR_VERSION "${AWSPR_VERSION_MAJOR}.${AWSPR_VERSION_MINOR}")
configure_file(version.rc.in "${CMAKE_CURRENT_BINARY_DIR}/version.rc" @ONLY)
set_source_files_properties(main.cpp gui/main_gui.cpp WsprnetUploader.cpp WsprnetQuery.cpp
    PROPERTIES COMPILE_DEFINITIONS "ARTEMISWSPR_VERSION=\"${AWSPR_VERSION}\"")

get_filename_component(ARTEMISWSPR_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

# The vendored WSPR encoder (get_wspr_channel_symbols), compiled from the same
# C TUs build-wsprgen.cmd uses. Used by the TX chain (Milestone 4). GPLv3.
add_library(wspr-encode STATIC
    WsprEncoder.cpp
    WsprToneGen.cpp
    EncoderGlobals.c
    ${ARTEMISWSPR_ROOT}/third_party/wsprd/wsprsim_utils.c
    ${ARTEMISWSPR_ROOT}/third_party/wsprd/wsprd_utils.c
    ${ARTEMISWSPR_ROOT}/third_party/wsprd/fano.c
    ${ARTEMISWSPR_ROOT}/third_party/wsprd/nhash.c
    ${ARTEMISWSPR_ROOT}/third_party/wsprd/tab.c)
target_include_directories(wspr-encode PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${ARTEMISWSPR_ROOT}/third_party/wsprd
    ${ARTEMISWSPR_ROOT}/src/compat)
target_compile_features(wspr-encode PUBLIC cxx_std_20)
target_compile_definitions(wspr-encode PRIVATE _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
target_link_libraries(wspr-encode PUBLIC Qt6::Core)

# FFTW (double precision) backs both the console engine's live spectrum and the
# GUI waterfall. Header + import lib live in the Artemis tree we are injected into.
set(_awspr_fftw_inc "${CMAKE_SOURCE_DIR}/third_party/fftw3/include")
set(_awspr_fftw_lib "${CMAKE_SOURCE_DIR}/third_party/fftw3/lib/fftw3.lib")

add_executable(artemis-wspr
    main.cpp
    WsprRxEngine.cpp
    WsprDecodeJob.cpp
    WsprSlotBuffer.cpp
    WsprnetUploader.cpp
    WsprTxSession.cpp
    WsprTxEngine.cpp
    WsprTxScheduler.cpp
    # PortAudio ASIO is built OFF for the engine (see Artemis-NXT/CMakeLists.txt),
    # but aethercore's PortAudioAsioPath.cpp still references the PaAsio_* helpers.
    # These no-op stubs satisfy the linker; ASIO is never used at runtime.
    ${CMAKE_CURRENT_SOURCE_DIR}/../../compat-stubs/pa_asio_stub.c)
set_target_properties(artemis-wspr PROPERTIES AUTOMOC ON)
target_compile_features(artemis-wspr PRIVATE cxx_std_20)
# Define before any <cmath> so M_PI is available under MSVC.
target_compile_definitions(artemis-wspr PRIVATE _USE_MATH_DEFINES)
target_include_directories(artemis-wspr PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${_awspr_fftw_inc})
target_link_libraries(artemis-wspr PRIVATE wspr-encode aethercore Qt6::Core Qt6::Network "${_awspr_fftw_lib}")
# The in-process WSPR encoder wants a roomy stack (same reason wsprgen is linked
# with /STACK:16777216); MSVC's 1 MB default is tight for its scratch tables.
if(MSVC)
    target_link_options(artemis-wspr PRIVATE /STACK:16777216)
endif()
# aethercore's IcmpPinger uses the Win32 ICMP echo API (Icmp*), which lives in
# iphlpapi.lib. The Artemis GUI target links it transitively; our slim engine
# target must name it explicitly.
if(WIN32)
    target_link_libraries(artemis-wspr PRIVATE iphlpapi)
endif()

# Offline pipeline self-test: drives the real WsprSlotBuffer + WsprDecodeJob
# with a wsprgen WAV, no radio. Links only Qt Core (no aethercore/backend).
add_executable(wspr-pipe-selftest
    PipeSelfTest.cpp
    WsprDecodeJob.cpp
    WsprSlotBuffer.cpp)
set_target_properties(wspr-pipe-selftest PROPERTIES AUTOMOC ON)
target_compile_features(wspr-pipe-selftest PRIVATE cxx_std_20)
target_compile_definitions(wspr-pipe-selftest PRIVATE _USE_MATH_DEFINES)
target_include_directories(wspr-pipe-selftest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(wspr-pipe-selftest PRIVATE Qt6::Core)

# Offline TX closed-loop self-test: WsprEncoder + WsprToneGen -> wsprd. No radio.
add_executable(wspr-tx-selftest
    TxSelfTest.cpp
    WsprTxEngine.cpp
    WsprDecodeJob.cpp)
set_target_properties(wspr-tx-selftest PROPERTIES AUTOMOC ON)
target_compile_features(wspr-tx-selftest PRIVATE cxx_std_20)
target_include_directories(wspr-tx-selftest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(wspr-tx-selftest PRIVATE wspr-encode Qt6::Core)
if(MSVC)
    target_link_options(wspr-tx-selftest PRIVATE /STACK:16777216)
endif()

# Keying / pacing / unkeying against a simulated clock and radio queue. No radio.
add_executable(wspr-txsession-selftest
    TxSessionSelfTest.cpp
    WsprTxEngine.cpp
    WsprTxSession.cpp
    WsprDecodeJob.cpp)
set_target_properties(wspr-txsession-selftest PROPERTIES AUTOMOC ON)
target_compile_features(wspr-txsession-selftest PRIVATE cxx_std_20)
target_include_directories(wspr-txsession-selftest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(wspr-txsession-selftest PRIVATE wspr-encode Qt6::Core)
if(MSVC)
    target_link_options(wspr-txsession-selftest PRIVATE /STACK:16777216)
endif()

# TX scheduler self-test: pure logic, no Qt event loop, no radio.
add_executable(wspr-sched-selftest
    SchedSelfTest.cpp
    WsprTxScheduler.cpp)
target_compile_features(wspr-sched-selftest PRIVATE cxx_std_20)
target_include_directories(wspr-sched-selftest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(wspr-sched-selftest PRIVATE Qt6::Core)

# The real engine and HL2 backend against a simulated radio on 127.0.0.1.
add_executable(wspr-hl2-selftest
    Hl2SelfTest.cpp
    WsprRxEngine.cpp
    WsprDecodeJob.cpp
    WsprSlotBuffer.cpp
    WsprnetUploader.cpp
    WsprTxSession.cpp
    WsprTxEngine.cpp
    WsprTxScheduler.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../compat-stubs/pa_asio_stub.c)
set_target_properties(wspr-hl2-selftest PROPERTIES AUTOMOC ON)
target_compile_features(wspr-hl2-selftest PRIVATE cxx_std_20)
target_compile_definitions(wspr-hl2-selftest PRIVATE _USE_MATH_DEFINES)
target_include_directories(wspr-hl2-selftest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${_awspr_fftw_inc})
target_link_libraries(wspr-hl2-selftest PRIVATE wspr-encode aethercore Qt6::Core Qt6::Network "${_awspr_fftw_lib}")
if(MSVC)
    target_link_options(wspr-hl2-selftest PRIVATE /STACK:16777216)
endif()
if(WIN32)
    target_link_libraries(wspr-hl2-selftest PRIVATE iphlpapi)
endif()

# The real engine and ANAN backend (G2, 7000DLE, 8000DLE) against a simulated radio on 127.0.0.1.
add_executable(wspr-anan-selftest
    AnanSelfTest.cpp
    WsprRxEngine.cpp
    WsprDecodeJob.cpp
    WsprSlotBuffer.cpp
    WsprnetUploader.cpp
    WsprTxSession.cpp
    WsprTxEngine.cpp
    WsprTxScheduler.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../compat-stubs/pa_asio_stub.c)
set_target_properties(wspr-anan-selftest PROPERTIES AUTOMOC ON)
target_compile_features(wspr-anan-selftest PRIVATE cxx_std_20)
target_compile_definitions(wspr-anan-selftest PRIVATE _USE_MATH_DEFINES)
target_include_directories(wspr-anan-selftest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${_awspr_fftw_inc})
target_link_libraries(wspr-anan-selftest PRIVATE wspr-encode aethercore Qt6::Core Qt6::Network "${_awspr_fftw_lib}")
if(MSVC)
    target_link_options(wspr-anan-selftest PRIVATE /STACK:16777216)
endif()
if(WIN32)
    target_link_libraries(wspr-anan-selftest PRIVATE iphlpapi)
endif()

# wsprnet reports, checked against a server the test runs on this computer.
add_executable(wspr-upload-selftest
    UploadSelfTest.cpp
    WsprnetUploader.cpp
    WsprDecodeJob.cpp)
set_target_properties(wspr-upload-selftest PROPERTIES AUTOMOC ON)
target_compile_features(wspr-upload-selftest PRIVATE cxx_std_20)
target_include_directories(wspr-upload-selftest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(wspr-upload-selftest PRIVATE Qt6::Core Qt6::Network)

# WSPRnet spot search, checked against a server the test runs on this computer.
add_executable(wspr-query-selftest QuerySelfTest.cpp WsprnetQuery.cpp)
set_target_properties(wspr-query-selftest PROPERTIES AUTOMOC ON)
target_compile_features(wspr-query-selftest PRIVATE cxx_std_20)
target_include_directories(wspr-query-selftest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(wspr-query-selftest PRIVATE Qt6::Core Qt6::Network)

# Transmit level through the real SunSDR transmit processing. No radio.
add_executable(wspr-level-selftest LevelSelfTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../compat-stubs/pa_asio_stub.c)
target_compile_features(wspr-level-selftest PRIVATE cxx_std_20)
target_compile_definitions(wspr-level-selftest PRIVATE _USE_MATH_DEFINES)
target_include_directories(wspr-level-selftest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(wspr-level-selftest PRIVATE aethercore Qt6::Core)
if(WIN32)
    target_link_libraries(wspr-level-selftest PRIVATE iphlpapi)
endif()

# The SunSDR backend needs the FFTW runtime DLL beside the executable (the
# Artemis GUI copies it the same way). We are add_subdirectory'd into the
# Artemis top-level configure, so CMAKE_SOURCE_DIR is the Artemis tree.
set(_awspr_fftw_dll "${CMAKE_SOURCE_DIR}/third_party/fftw3/bin/libfftw3-3.dll")
if(WIN32 AND EXISTS "${_awspr_fftw_dll}")
    add_custom_command(TARGET artemis-wspr POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_awspr_fftw_dll}" "$<TARGET_FILE_DIR:artemis-wspr>"
        COMMENT "Copying FFTW runtime beside artemis-wspr")
endif()

# PortAudio is built as a shared library in the Artemis tree; aethercore imports
# it, so portaudio.dll must sit beside the executable. CMake knows the target.
if(WIN32 AND TARGET portaudio)
    add_custom_command(TARGET artemis-wspr POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:portaudio>" "$<TARGET_FILE_DIR:artemis-wspr>"
        COMMENT "Copying portaudio runtime beside artemis-wspr")
endif()

# Bring the wsprd decoder along if the caller pointed us at a prebuilt copy, so
# it lands next to artemis-wspr (the engine's default --wsprd path).
if(DEFINED ARTEMISWSPR_WSPRD_EXE AND EXISTS "${ARTEMISWSPR_WSPRD_EXE}")
    add_custom_command(TARGET artemis-wspr POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${ARTEMISWSPR_WSPRD_EXE}" "$<TARGET_FILE_DIR:artemis-wspr>"
        COMMENT "Copying wsprd beside artemis-wspr")
endif()

# ---------------------------------------------------------------------------
# GUI front-end (Qt Widgets). Same engine sources as the console target, plus
# the gui/ widgets and a QApplication entry point. Links Qt6::Widgets.
# ---------------------------------------------------------------------------
find_package(Qt6 REQUIRED COMPONENTS Widgets Gui)

add_executable(artemis-wspr-gui WIN32
    gui/main_gui.cpp
    gui/MainWindow.cpp
    gui/WaterfallWidget.cpp
    gui/CycleIndicator.cpp
    gui/SettingsDialog.cpp
    gui/SpotDbPanel.cpp
    gui/AboutDialog.cpp
    gui/BugReport.cpp
    gui/Companion.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
    WsprnetQuery.cpp
    WsprRxEngine.cpp
    WsprDecodeJob.cpp
    WsprSlotBuffer.cpp
    WsprnetUploader.cpp
    WsprTxSession.cpp
    WsprTxEngine.cpp
    WsprTxScheduler.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../compat-stubs/pa_asio_stub.c)
set_target_properties(artemis-wspr-gui PROPERTIES AUTOMOC ON)
qt_add_resources(artemis-wspr-gui "about" PREFIX "/" BASE gui FILES gui/about.jpg)
qt_add_resources(artemis-wspr-gui "guide" PREFIX "/" BASE "${ARTEMISWSPR_ROOT}/docs" FILES "${ARTEMISWSPR_ROOT}/docs/QUICKSTART.md")
target_compile_features(artemis-wspr-gui PRIVATE cxx_std_20)
target_compile_definitions(artemis-wspr-gui PRIVATE _USE_MATH_DEFINES)
target_include_directories(artemis-wspr-gui PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/gui
    ${_awspr_fftw_inc})
target_link_libraries(artemis-wspr-gui PRIVATE
    wspr-encode aethercore Qt6::Core Qt6::Network Qt6::Gui Qt6::Widgets "${_awspr_fftw_lib}")
if(MSVC)
    target_link_options(artemis-wspr-gui PRIVATE /STACK:16777216)
endif()
if(WIN32)
    target_link_libraries(artemis-wspr-gui PRIVATE iphlpapi ole32)
endif()

# The same window, driven against a simulated radio on 127.0.0.1.
add_executable(wspr-band-selftest
    gui/BandSelfTest.cpp
    gui/MainWindow.cpp
    gui/WaterfallWidget.cpp
    gui/CycleIndicator.cpp
    gui/SettingsDialog.cpp
    gui/SpotDbPanel.cpp
    gui/AboutDialog.cpp
    gui/BugReport.cpp
    gui/Companion.cpp
    WsprnetQuery.cpp
    WsprRxEngine.cpp
    WsprDecodeJob.cpp
    WsprSlotBuffer.cpp
    WsprnetUploader.cpp
    WsprTxSession.cpp
    WsprTxEngine.cpp
    WsprTxScheduler.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../compat-stubs/pa_asio_stub.c)
set_target_properties(wspr-band-selftest PROPERTIES AUTOMOC ON)
qt_add_resources(wspr-band-selftest "about_test" PREFIX "/" BASE gui FILES gui/about.jpg)
qt_add_resources(wspr-band-selftest "guide_test" PREFIX "/" BASE "${ARTEMISWSPR_ROOT}/docs" FILES "${ARTEMISWSPR_ROOT}/docs/QUICKSTART.md")
target_compile_features(wspr-band-selftest PRIVATE cxx_std_20)
target_compile_definitions(wspr-band-selftest PRIVATE _USE_MATH_DEFINES)
target_include_directories(wspr-band-selftest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/gui
    ${_awspr_fftw_inc})
target_link_libraries(wspr-band-selftest PRIVATE
    wspr-encode aethercore Qt6::Core Qt6::Network Qt6::Gui Qt6::Widgets "${_awspr_fftw_lib}")
if(MSVC)
    target_link_options(wspr-band-selftest PRIVATE /STACK:16777216)
endif()
if(WIN32)
    target_link_libraries(wspr-band-selftest PRIVATE iphlpapi ole32)
endif()

# Runtime DLLs beside the GUI exe (FFTW + portaudio), same as the console target.
if(WIN32 AND EXISTS "${_awspr_fftw_dll}")
    add_custom_command(TARGET artemis-wspr-gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_awspr_fftw_dll}" "$<TARGET_FILE_DIR:artemis-wspr-gui>"
        COMMENT "Copying FFTW runtime beside artemis-wspr-gui")
endif()
if(WIN32 AND TARGET portaudio)
    add_custom_command(TARGET artemis-wspr-gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:portaudio>" "$<TARGET_FILE_DIR:artemis-wspr-gui>"
        COMMENT "Copying portaudio runtime beside artemis-wspr-gui")
endif()
if(DEFINED ARTEMISWSPR_WSPRD_EXE AND EXISTS "${ARTEMISWSPR_WSPRD_EXE}")
    add_custom_command(TARGET artemis-wspr-gui POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${ARTEMISWSPR_WSPRD_EXE}" "$<TARGET_FILE_DIR:artemis-wspr-gui>"
        COMMENT "Copying wsprd beside artemis-wspr-gui")
endif()

# Deploy the Qt runtime beside the GUI exe (windeployqt). Qt6::qmake knows the
# toolchain's bin dir; windeployqt sits next to it.
if(WIN32 AND TARGET Qt6::windeployqt)
    add_custom_command(TARGET artemis-wspr-gui POST_BUILD
        COMMAND Qt6::windeployqt --no-translations --no-compiler-runtime
            "$<TARGET_FILE:artemis-wspr-gui>"
        COMMENT "Running windeployqt for artemis-wspr-gui")
endif()
