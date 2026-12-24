cmake_minimum_required(VERSION 3.22)
project(LondonLocal LANGUAGES C CXX)
if(WIN32)
  enable_language(RC)
  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/icon.rc" @ONLY)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
set(DEPS "${ROOT}/vendor")
set(IMGUI "${DEPS}/imgui")
set(LOCAL "${CMAKE_BINARY_DIR}/private" CACHE PATH "Private data created by the desktop build")
set(GEN "${LOCAL}/generated")
set(BIN "" CACHE FILEPATH "Clean Japanese SLPS-01787 BIN")
set(CHD "" CACHE FILEPATH "Japanese SLPS-01787 CD image (Linux, overrides BIN)")
set(PATCH "${ROOT}/english.xdelta" CACHE FILEPATH "Cabal 1.2.2")
set(OUT "${CMAKE_BINARY_DIR}/play")
option(LONDON_PORTABLE "Build portable launcher without a game image (Windows and Linux)" OFF)
if(LONDON_PORTABLE)
  if(WIN32)
    set(SDL3_DIR "${DEPS}/SDL3/cmake")
  endif()
  find_package(SDL3 3.2 REQUIRED CONFIG)
  # Native CHD reading: decode-only vendored libchdr (BSD-3) plus miniz (MIT),
  # LZMA LzmaDec (public domain) and dr_flac (0-clause BSD). See
  # vendor/chdr/src/README.md. The setup extracts the Japanese disc from a
  # .chd in-process, with no chdman and no sibling .bin.
  set(CHDR "${DEPS}/chdr")
  set(CHDR_SOURCES
    "${CHDR}/src/libchdr_bitstream.c"
    "${CHDR}/src/libchdr_chd.c"
    "${CHDR}/src/libchdr_huffman.c"
    "${CHDR}/src/libchdr_cdrom.c"
    "${CHDR}/src/libchdr_flac.c"
    "${CHDR}/src/libchdr_codec_zlib.c"
    "${CHDR}/src/libchdr_codec_lzma.c"
    "${CHDR}/src/libchdr_codec_huff.c"
    "${CHDR}/src/libchdr_codec_flac.c"
    "${CHDR}/src/libchdr_codec_cdzl.c"
    "${CHDR}/src/libchdr_codec_cdlz.c"
    "${CHDR}/src/libchdr_codec_cdfl.c"
    "${CHDR}/src/chdr_stub.c"
    "${CHDR}/deps/miniz-3.1.2/miniz.c"
    "${CHDR}/deps/lzma-26.02/src/LzmaDec.c")
  add_executable(LondonRecompiled host.cpp install.cpp src/launcher/launcher.cpp src/launcher/update_check.cpp ${CHDR_SOURCES}
    "${IMGUI}/imgui.cpp" "${IMGUI}/imgui_draw.cpp" "${IMGUI}/imgui_widgets.cpp" "${IMGUI}/imgui_tables.cpp"
    "${IMGUI}/backends/imgui_impl_sdl3.cpp" "${IMGUI}/backends/imgui_impl_sdlrenderer3.cpp")
  target_compile_definitions(LondonRecompiled PRIVATE LONDON_PORTABLE)
  target_include_directories(LondonRecompiled PRIVATE "${DEPS}" "${IMGUI}" "${IMGUI}/backends")
  if(WIN32)
    target_link_libraries(LondonRecompiled PRIVATE SDL3::SDL3 winhttp comdlg32)
    target_sources(LondonRecompiled PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/icon.rc")
    set_property(TARGET LondonRecompiled PROPERTY MSVC_RUNTIME_LIBRARY MultiThreaded)
    if(MSVC)
      target_compile_options(LondonRecompiled PRIVATE /utf-8 /EHsc)
    endif()
    add_custom_command(TARGET LondonRecompiled POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:SDL3::SDL3-shared>" "$<TARGET_FILE_DIR:LondonRecompiled>")
  else()
    target_link_libraries(LondonRecompiled PRIVATE SDL3::SDL3 ${CMAKE_DL_LIBS})
    if(MSVC)
      target_compile_options(LondonRecompiled PRIVATE /utf-8 /EHsc)
    endif()
    set_target_properties(LondonRecompiled PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/portable")
    # A portable package ships only the launcher, assets and runtime sources.
    # The disc, generated code, patched executable and compiled modules are
    # created locally from the player's BIN inside recompdata/runtime-v3.
    add_custom_command(TARGET LondonRecompiled POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory "${ROOT}/locales" "$<TARGET_FILE_DIR:LondonRecompiled>/locales"
      COMMAND ${CMAKE_COMMAND} -E copy_directory "${ROOT}/translations" "$<TARGET_FILE_DIR:LondonRecompiled>/translations"
      COMMAND ${CMAKE_COMMAND} -E copy_directory "${ROOT}/src/runtime" "$<TARGET_FILE_DIR:LondonRecompiled>/src/runtime"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ROOT}/CREDITS.md" "$<TARGET_FILE_DIR:LondonRecompiled>/CREDITS.md"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ROOT}/JSON-LICENSE.txt" "$<TARGET_FILE_DIR:LondonRecompiled>/JSON-LICENSE.txt"
      VERBATIM)
  endif()
  return()
endif()
if(ANDROID)
  if(NOT EXISTS "${GEN}/english/program.inc")
    message(FATAL_ERROR "Set LOCAL to the private folder of a completed desktop build")
  endif()
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC OFF CACHE BOOL "" FORCE)
  include(FetchContent)
  FetchContent_Declare(SDL3 URL https://codeload.github.com/libsdl-org/SDL/zip/refs/tags/release-3.2.28
    URL_HASH SHA256=A221B497324A2E6FE0543F55FDE00E241F3E3F500E4A75C01D441A117911B89D)
  FetchContent_MakeAvailable(SDL3)
else()
  if(NOT CHD AND BIN MATCHES "\\.[Cc][Hh][Dd]$")
    set(CHD "${BIN}")
  endif()
  if(CHD)
    if(NOT CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
      message(FATAL_ERROR "CHD extraction requires Linux. Provide -DBIN=path/to/clean.bin instead.")
    endif()
    if(NOT EXISTS "${CHD}" OR IS_DIRECTORY "${CHD}")
      message(FATAL_ERROR "Missing CHD: ${CHD}")
    endif()
    set(disc_dir "${CMAKE_BINARY_DIR}/chd")
    set(BIN "${disc_dir}/disc.bin")
    add_custom_command(OUTPUT "${BIN}" "${disc_dir}/disc.cue"
      COMMAND sh "${ROOT}/scripts/chd2bin.sh" "${CHD}" "${disc_dir}"
      DEPENDS "${CHD}" "${ROOT}/scripts/chd2bin.sh" VERBATIM)
  elseif(NOT EXISTS "${BIN}" OR IS_DIRECTORY "${BIN}")
    message(FATAL_ERROR "Provide -DBIN=path/to/clean.bin or, on Linux, -DCHD=path/to/disc.chd")
  endif()
  message(STATUS "English translation by Cabal Translations. See CREDITS.md")
  if(NOT EXISTS "${PATCH}")
    file(DOWNLOAD https://github.com/bigbanana23/london-seirei-tanteidan/releases/download/1.2.2/London.Seirei.Tanteidan.T-EN.xdelta
      "${CMAKE_BINARY_DIR}/english.xdelta" TLS_VERIFY ON SHOW_PROGRESS
      EXPECTED_HASH SHA256=331a2f5686ad5cfce10dd5c5f2ad4ab718b9a0d3d9719a9e13e4e8af8f617b4d)
    set(PATCH "${CMAKE_BINARY_DIR}/english.xdelta")
  endif()
  if(WIN32)
    set(SDL3_DIR "${DEPS}/SDL3/cmake")
  endif()
  find_package(SDL3 3.2 REQUIRED CONFIG)
  add_executable(LondonPrepare prepare.cpp)
  target_include_directories(LondonPrepare PRIVATE "${DEPS}")
  add_custom_command(OUTPUT "${LOCAL}/complete"
    COMMAND LondonPrepare "${BIN}" "${PATCH}" "${LOCAL}"
    COMMAND ${CMAKE_COMMAND} -E touch "${LOCAL}/complete"
    BYPRODUCTS "${GEN}/program.inc" "${GEN}/english/program.inc" "${LOCAL}/original.iso"
    DEPENDS LondonPrepare "${BIN}" "${PATCH}" VERBATIM)
  add_custom_target(prepare DEPENDS "${LOCAL}/complete")
endif()
foreach(lib program program_en)
  add_library(${lib} SHARED src/runtime/cpu/program.cpp)
  if(lib STREQUAL "program")
    target_include_directories(${lib} PRIVATE "${GEN}")
  else()
    target_include_directories(${lib} PRIVATE "${GEN}/english")
  endif()
  if(MSVC)
    target_compile_options(${lib} PRIVATE /bigobj /O1)
  else()
    target_compile_options(${lib} PRIVATE -O1 -Wno-tautological-compare -fvisibility=hidden)
  endif()
  if(NOT ANDROID)
    add_dependencies(${lib} prepare)
    set_target_properties(${lib} PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${OUT}" RUNTIME_OUTPUT_DIRECTORY "${OUT}")
  endif()
endforeach()
set(files host.cpp src/launcher/launcher.cpp src/launcher/update_check.cpp
  "${IMGUI}/imgui.cpp" "${IMGUI}/imgui_draw.cpp" "${IMGUI}/imgui_widgets.cpp" "${IMGUI}/imgui_tables.cpp"
  "${IMGUI}/backends/imgui_impl_sdl3.cpp" "${IMGUI}/backends/imgui_impl_sdlrenderer3.cpp")
if(ANDROID)
  add_library(main SHARED ${files})
  set(app main)
else()
  add_executable(LondonRecompiled ${files})
  set(app LondonRecompiled)
  set_target_properties(${app} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${OUT}")
  add_custom_target(stage ALL DEPENDS prepare
    COMMAND ${CMAKE_COMMAND} "-DLOCAL=${LOCAL}" "-DOUT=${OUT}" -P "${ROOT}/stage.cmake" VERBATIM)
  add_dependencies(${app} stage)
  if(WIN32)
    target_sources(${app} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/icon.rc")
    add_custom_command(TARGET ${app} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:SDL3::SDL3-shared>" "$<TARGET_FILE_DIR:${app}>")
  endif()
endif()
target_include_directories(${app} PRIVATE "${DEPS}" "${IMGUI}" "${IMGUI}/backends")
target_link_libraries(${app} PRIVATE SDL3::SDL3)
if(ANDROID)
  target_link_libraries(${app} PRIVATE log)
endif()
if(MSVC)
  target_compile_options(${app} PRIVATE /utf-8 /EHsc)
endif()
