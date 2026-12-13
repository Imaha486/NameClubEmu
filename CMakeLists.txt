cmake_minimum_required(VERSION 3.16)
project(PrintClubEmu2 CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
  add_compile_options(/W3 /utf-8 /permissive-)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
  add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

add_library(pc2core STATIC
  src/core/sh2.cpp
  src/core/m68k.cpp
  src/stv/scsp.cpp
  src/stv/vdp2.cpp
  src/stv/vdp2async.cpp
  src/stv/vdp1.cpp
  src/stv/stv.cpp
  src/stv/gamelist.cpp
  src/stv/romset.cpp
  src/util/fileio.cpp
  src/util/zip.cpp
  src/stv/eeprom93c46.cpp
  src/pc2/pc2board.cpp
  src/pc2/smartmedia.cpp
  src/pc2/sj1.cpp
  src/pc2/sheet.cpp
  src/pc2/camera_look.cpp
  src/nc/ncboard.cpp
  src/stv/comp5838.cpp
)
target_include_directories(pc2core PUBLIC src)
find_package(Threads REQUIRED)
target_link_libraries(pc2core PUBLIC Threads::Threads)

add_executable(pc2emu_cli src/cli/main.cpp)
target_link_libraries(pc2emu_cli pc2core)
if(WIN32)
  target_link_libraries(pc2emu_cli shell32)
endif()

# Windows front-end
if(WIN32)
  add_executable(PrintClubEmu2 WIN32 src/gui/main_win32.cpp src/gui/webcam.cpp src/gui/picture.cpp src/gui/printer_win32.cpp src/gui/dialogs_win32.cpp src/gui/PrintClubEmu2.rc)
  target_compile_definitions(PrintClubEmu2 PRIVATE UNICODE _UNICODE)
  target_link_libraries(PrintClubEmu2 pc2core comdlg32 gdi32 ole32 shell32 winmm winspool mfplat mfreadwrite mf mfuuid windowscodecs comctl32)
  if(MSVC)
    target_link_options(PrintClubEmu2 PRIVATE /MANIFEST:NO)
  else()
    target_link_options(PrintClubEmu2 PRIVATE -municode)
  endif()

  # NameClubEmu: the same front-end built for Name Club (pen on the mouse, card printer)
  add_executable(NameClubEmu WIN32 src/gui/main_win32.cpp src/gui/webcam.cpp src/gui/picture.cpp src/gui/printer_win32.cpp src/gui/dialogs_win32.cpp src/gui/NameClubEmu.rc)
  target_compile_definitions(NameClubEmu PRIVATE UNICODE _UNICODE NAMECLUB)
  target_link_libraries(NameClubEmu pc2core comdlg32 gdi32 ole32 shell32 winmm winspool mfplat mfreadwrite mf mfuuid windowscodecs comctl32)
  if(MSVC)
    target_link_options(NameClubEmu PRIVATE /MANIFEST:NO)
  else()
    target_link_options(NameClubEmu PRIVATE -municode)
  endif()
endif()
