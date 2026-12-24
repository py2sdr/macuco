# macuco -- the EP4 operator application (Qt6): waterfall, Monitor / QSO / Trace
# tabs, receive and VOX transmit. Links libep4 + ep4frame from ep4v2, and Hamlib.
cmake_minimum_required(VERSION 3.16)
project(macuco LANGUAGES CXX)
# Downloaded archives (Hamlib) keep their files' times: with extraction times,
# make would think Hamlib's configure.ac is newer than its generated files and
# try to run the autotools.
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 OLD)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Optimized unless a build type is given (ep4v2, added below, inherits it).
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(EP4V2_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../ep4v2" CACHE PATH
    "Path to the ep4v2 source tree (provides libep4 + ep4frame)")
if(NOT EXISTS "${EP4V2_DIR}/CMakeLists.txt")
  message(FATAL_ERROR "ep4v2 not found at ${EP4V2_DIR}; set -DEP4V2_DIR=/path/to/ep4v2")
endif()
# Code for this machine's CPU (option EP4_NATIVE), for Macuco and ep4v2 alike.
include(${EP4V2_DIR}/cmake/native.cmake)
add_subdirectory(${EP4V2_DIR} ep4v2 EXCLUDE_FROM_ALL)

# After add_subdirectory, so ep4v2's (Qt-free) targets do not get AUTOMOC: with
# it they each print a "No valid Qt version found" CMake warning.
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Multimedia Network SerialPort)
find_package(Threads REQUIRED)

# Hamlib, for rig control (frequency, PTT). By default a pinned release is
# downloaded on the first build, checked against its SHA-256, built as a static
# library and linked into macuco, so the program needs no Hamlib at run time.
# The build needs a C compiler and make, and network access once. With
# -DMACUCO_SYSTEM_HAMLIB=ON the system's Hamlib (pkg-config "hamlib") is used.
option(MACUCO_SYSTEM_HAMLIB "Link the system's Hamlib instead of building it" OFF)
if(MACUCO_SYSTEM_HAMLIB)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(HAMLIB REQUIRED IMPORTED_TARGET hamlib)
  set(HAMLIB_LIB PkgConfig::HAMLIB)
else()
  include(ExternalProject)
  include(ProcessorCount)
  ProcessorCount(NCPU)
  if(NCPU EQUAL 0)
    set(NCPU 1)
  endif()
  find_program(MAKE_EXE NAMES gmake make REQUIRED)
  set(HAMLIB_VERSION 4.7.2)
  set(HAMLIB_SHA256 ae1fcf2dbc80ea0786ea8f047b09399c3f7737d1930442f61a031708ed33e88f)
  set(HAMLIB_PREFIX ${CMAKE_BINARY_DIR}/hamlib)
  # Library only: no USB-native backends (USB-serial rigs work), no readline,
  # INDI or C++ binding; optimized, without debug information.
  ExternalProject_Add(hamlib_build
    URL https://github.com/Hamlib/Hamlib/releases/download/${HAMLIB_VERSION}/hamlib-${HAMLIB_VERSION}.tar.gz
    URL_HASH SHA256=${HAMLIB_SHA256}
    INSTALL_DIR ${HAMLIB_PREFIX}
    CONFIGURE_COMMAND <SOURCE_DIR>/configure --prefix=<INSTALL_DIR>
      --disable-shared --enable-static --with-pic --without-libusb
      --without-readline --without-indi --without-cxx-binding --disable-pytest
      CFLAGS=-O2
    BUILD_COMMAND ${MAKE_EXE} -j${NCPU}
    INSTALL_COMMAND ${MAKE_EXE} install
    BUILD_BYPRODUCTS ${HAMLIB_PREFIX}/lib/libhamlib.a)
  file(MAKE_DIRECTORY ${HAMLIB_PREFIX}/include) # must exist when CMake configures
  add_library(hamlib STATIC IMPORTED)
  set_target_properties(hamlib PROPERTIES
    IMPORTED_LOCATION ${HAMLIB_PREFIX}/lib/libhamlib.a
    INTERFACE_INCLUDE_DIRECTORIES ${HAMLIB_PREFIX}/include
    INTERFACE_LINK_LIBRARIES "m;${CMAKE_DL_LIBS};Threads::Threads")
  add_dependencies(hamlib hamlib_build)
  set(HAMLIB_LIB hamlib)
endif()

add_executable(macuco
  src/main.cpp
  src/mainwindow.cpp    src/mainwindow.h
  src/decoderengine.cpp src/decoderengine.h
  src/spectrumengine.cpp src/spectrumengine.h
  src/audiosource.h
  src/stdinsource.cpp   src/stdinsource.h
  src/devicesource.cpp  src/devicesource.h
  src/udpsource.cpp     src/udpsource.h
  src/resampler.cpp     src/resampler.h
  src/audiosetup.cpp    src/audiosetup.h
  src/configdialog.cpp  src/configdialog.h
  src/rig.cpp           src/rig.h
  src/freqdisplay.cpp   src/freqdisplay.h
  src/leveldisplay.cpp  src/leveldisplay.h
  src/pskreporter.cpp   src/pskreporter.h
  src/devicesink.cpp    src/devicesink.h
  src/filesink.cpp      src/filesink.h
  src/audiosink.h
  src/txengine.cpp      src/txengine.h
  src/waterfall.cpp     src/waterfall.h
  src/frameview.cpp     src/frameview.h
  src/tlmview.cpp       src/tlmview.h
  src/qsoview.cpp       src/qsoview.h
  src/rxstream.h
  src/qstview.cpp       src/qstview.h
  src/textedit.h
  src/traceview.cpp     src/traceview.h
  src/colormaps.h
  src/fitspinbox.h
  src/theme.cpp         src/theme.h
  src/icons.cpp         src/icons.h
  src/inhambutx.cpp     src/inhambutx.h
  src/aboutdialog.cpp   src/aboutdialog.h
  src/diaglog.cpp       src/diaglog.h
  src/profile.cpp       src/profile.h
  help/help.qrc
  fonts/fonts.qrc)

target_link_libraries(macuco PRIVATE
  Qt6::Widgets Qt6::Multimedia Qt6::Network Qt6::SerialPort ep4 ep4frame ${HAMLIB_LIB})
# Qt's moc step waits for the files of the libraries linked, so it must wait for
# the Hamlib build too: without this a parallel first build (-j) stops with "No
# rule to make target 'hamlib/lib/libhamlib.a'".
if(NOT MACUCO_SYSTEM_HAMLIB)
  set_property(TARGET macuco APPEND PROPERTY AUTOGEN_TARGET_DEPENDS hamlib_build)
endif()

# libep4/ep4frame headers cross-include by bare name; mirror ep4v2's internal dirs.
target_include_directories(macuco PRIVATE
  ${EP4V2_DIR}/include/ep4
  ${EP4V2_DIR}/frame
  ${EP4V2_DIR}/third_party)

# Regression test: --tx-test -> --stdin round trip, including UTF-8 characters on
# the 112-byte frame boundary. Run with `ctest --test-dir build`.
enable_testing()
add_test(NAME roundtrip COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/roundtrip.sh $<TARGET_FILE:macuco>)
# Ping test: SOUND burst -> automatic ACK -> verified ACK, and no answer (files only).
add_test(NAME ping COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/ping.sh $<TARGET_FILE:macuco>)
# Carrier detect and the channel gate, in real time (about 45 s; needs python3).
add_test(NAME dcd COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/dcd.sh $<TARGET_FILE:macuco>)
# Inhambu test: the serial transmitter, with a stand-in for its firmware on a
# pseudo-terminal (needs python3).
add_test(NAME inhambu COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/inhambu.sh $<TARGET_FILE:macuco>)
# ep4v2 registers its own unit test (ep4_test) in this build too; build it so
# ctest runs the modem's tests against the copy of libep4 macuco links.
add_dependencies(macuco ep4_test)
# Multi-frame messages and requests for missed frames, end to end: two or three
# Macucos linked in real time (tests/segments.py, 1-4 minutes per scenario;
# needs python3 with numpy). Not in the default run: ctest --test-dir build -C long.
# The link decodes each transmission with ep4v2's rx from this same build.
add_dependencies(macuco rx)
add_test(NAME segments CONFIGURATIONS long
  COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/segments.py --macuco $<TARGET_FILE:macuco> --rx $<TARGET_FILE:rx>)
