if(NOT PS5)
  message(FATAL_ERROR "Use cmake/PS5.cmake to build the runtime")
endif()
set(REXGLUE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(REXGLUE_ENABLE_PERF_COUNTERS ON CACHE BOOL "" FORCE)
set(REXGLUE_ENABLE_TRACY OFF CACHE BOOL "" FORCE)
set(REXGLUE_BUILD_TEXPACK OFF CACHE BOOL "" FORCE)
set(RUNTIME "${DEPS}/runtime")
set(PLATFORM "${DEPS}/platform-sdk/platform")
include_directories(SYSTEM "${PLATFORM}/include")
link_directories("${PLATFORM}/build/ps5")
add_subdirectory("${RUNTIME}" rex EXCLUDE_FROM_ALL)
foreach(target IN ITEMS rexapu-objects rexapu-prospero rexapp-objects)
  target_include_directories(${target} PRIVATE "${CMAKE_SOURCE_DIR}/include")
endforeach()
set(fsr_dir "${CMAKE_SOURCE_DIR}/build/fsr")
add_custom_command(OUTPUT "${fsr_dir}/gh_fsr_spirv.h"
    COMMAND "${CMAKE_SOURCE_DIR}/scripts/build-fsr.sh" "${fsr_dir}"
    DEPENDS scripts/build-fsr.sh shaders/ps5_fsr.frag
        "${DEPS}/NativeXRenderer/thirdparty/fsr1/ffx_a.h"
        "${DEPS}/NativeXRenderer/thirdparty/fsr1/ffx_fsr1.h"
    BYPRODUCTS "${fsr_dir}/easu.spv" "${fsr_dir}/rcas.spv"
    VERBATIM)
add_custom_target(ps5_fsr DEPENDS "${fsr_dir}/gh_fsr_spirv.h")
add_dependencies(rexgpu-xenos-vulkan ps5_fsr)
target_include_directories(rexgpu-xenos-vulkan PRIVATE "${CMAKE_SOURCE_DIR}/include" "${fsr_dir}")
target_include_directories(rexgpu-xenos-base PRIVATE "${CMAKE_SOURCE_DIR}/include")
target_include_directories(rexui-prospero PRIVATE "${CMAKE_SOURCE_DIR}/include")
# FFmpeg embeds __FILE__ in its runtime diagnostics. Keep useful relative
# filenames without exposing the builder's home directory in the player ELF.
foreach(tgt IN ITEMS libavcodec libavutil)
  target_compile_options(${tgt} PRIVATE "-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}/=")
endforeach()
add_custom_target(ps5_runtime ALL DEPENDS rexapp rexapu rexui rexhid rexgpu-xenos-vulkan
                  rexkernel rexxam rexxbdm rexfilesystem)
foreach(tgt IN ITEMS rexfilesystem rexapu rexui rexhid rexgpu rexxam rexxbdm rexkernel rexgpu-xenos-vulkan)
  string(REPLACE "-" "_" symbol "${tgt}")
  target_compile_definitions("${tgt}" PRIVATE GH_PS5_MODULE=gh_${symbol})
endforeach()

set(PORT "${CMAKE_CURRENT_SOURCE_DIR}/build/port")
if(NOT EXISTS "${PORT}/src/startup.cpp")
  message(FATAL_ERROR "Run scripts/stage.py with your GHWoR 2.2.0 source directory")
endif()
include("${DEPS}/GXNovaLauncher/RecompLauncher.cmake")
recomp_launcher_audio()
# Only the span reader needs PS5 file APIs. Keep the launcher's original codecs.
set_property(TARGET recomp_launcher_audio PROPERTY SOURCES
  "${PORT}/launcher/audio_file.cpp"
  "${RECOMP_LAUNCHER_DIR}/modules/guitar_hero/vorbis.cpp"
  "${RECOMP_LAUNCHER_DIR}/modules/guitar_hero/loudness.cpp")
file(GLOB hooks CONFIGURE_DEPENDS "${PORT}/src/*.cpp")
list(REMOVE_ITEM hooks "${PORT}/src/main.cpp" "${PORT}/src/native_x_renderer_ghwor.cpp")
add_library(ghwor_host OBJECT ${hooks} src/xenos_features.cpp src/ps5_song.cpp)
set_source_files_properties(src/xenos_features.cpp "${PORT}/src/clonehero_audio.cpp" PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/include")
target_include_directories(ghwor_host PRIVATE "${PORT}/src" "${PORT}/res" "${PORT}/launcher"
    "${DEPS}/NativeXRenderer/include" ${RECOMP_LAUNCHER_INCLUDE_DIRS})
target_link_libraries(ghwor_host PRIVATE rexapp tomlplusplus xxHash::xxhash recomp_launcher_audio)
target_compile_options(ghwor_host PRIVATE -fno-strict-aliasing -ffp-model=strict)
target_compile_definitions(ghwor_host PRIVATE GHWOR_PS5=1)
target_precompile_headers(ghwor_host PRIVATE <rex/ppc/context.h> <rex/kernel/title_runtime.h>
    <rex/logging/log_category.h> <rex/settings_registry.h>)
add_library(ghwor_text OBJECT "${PORT}/launcher/game.cpp" "${PORT}/launcher/texts.cpp")
target_include_directories(ghwor_text PRIVATE ${RECOMP_LAUNCHER_INCLUDE_DIRS}
    "${PORT}/launcher" "${PORT}/src" "${PORT}/res")

include("${CMAKE_CURRENT_LIST_DIR}/Link.cmake")
add_library(gh_platform STATIC src/registration.cpp src/registration_ps5.cpp
    src/graphics.cpp src/ps5_title.cpp src/profile.cpp src/rex_guitar.cpp src/usb_ps5.cpp src/guitar.cpp)
target_include_directories(gh_platform PUBLIC include)
target_link_libraries(gh_platform PUBLIC rexapp)
add_executable(runtime_probe EXCLUDE_FROM_ALL tests/runtime_smoke.cpp)
gh_link_runtime(runtime_probe)

set(GENERATED_DIR "${PORT}/generated/default")
if(EXISTS "${GENERATED_DIR}/sources.cmake" AND EXISTS "${DEPS}/native-app/tooling/native/app_crt.cpp")
  include("${GENERATED_DIR}/sources.cmake")
  if(NOT GENERATED_PREFIX STREQUAL "ghwor" OR NOT GENERATED_SOURCES)
    message(FATAL_ERROR "Expected GHWoR codegen output")
  endif()
  add_library(ghwor_guest OBJECT ${GENERATED_SOURCES})
  target_link_libraries(ghwor_guest PRIVATE rexapp)
  target_include_directories(ghwor_guest PRIVATE "${PORT}" "${PORT}/src" "${GENERATED_DIR}")
  target_precompile_headers(ghwor_guest PRIVATE "${GENERATED_DIR}/ghwor_pch.h")
  set(GH_OPTIMIZATION "2" CACHE STRING "Clang optimization level of generated code")
  target_compile_options(ghwor_guest PRIVATE -O${GH_OPTIMIZATION} -ffp-model=strict
    -fno-strict-aliasing -fasynchronous-unwind-tables -g0)
  set(native "${DEPS}/native-app/tooling/native")
  add_executable(GHWoR src/main_ps5.cpp src/storage_ps5.cpp src/installer.cpp src/iso.cpp
      src/install_screen.cpp src/video_ps5.cpp src/diagnostic.cpp "${native}/app_crt.cpp")
  set_source_files_properties("${native}/app_crt.cpp" PROPERTIES COMPILE_OPTIONS "-fno-exceptions;-fno-rtti")
  target_include_directories(GHWoR PRIVATE "${PORT}" "${PORT}/src" "${GENERATED_DIR}")
  target_compile_definitions(GHWoR PRIVATE GHWOR_PS5=1 GH_NATIVE_APP=1)
  target_link_libraries(GHWoR PRIVATE ghwor_host ghwor_text ghwor_guest gh_tracks)
  gh_link_runtime(GHWoR)
  # Normal application entry, C++ constructors, unwind bounds and native
  # module imports. A payload CRT expects a different argument block.
  set(layout "${native}/ps5-pie.ld")
  set(bounds "${CMAKE_CURRENT_LIST_DIR}/unwind.ld")
  set(exports "${CMAKE_CURRENT_LIST_DIR}/native.map")
  set_property(TARGET GHWoR APPEND PROPERTY LINK_DEPENDS "${layout};${bounds};${exports}")
  target_link_options(GHWoR PRIVATE -nostartfiles -nostdlib
    "-Wl,-T,${layout},-T,${bounds},--version-script,${exports}"
    -Wl,--no-dynamic-linker,--as-needed,--build-id=none,-e,_start
    -Wl,--wrap=scePadInit -Wl,--wrap=lstat)
  # This app statically links its modules. Use the SDK's null fallback for
  # optional hooks in its dlfcn wrappers.
  foreach(name IN ITEMS dlopen dlsym dladdr dlclose dlerror)
    target_link_options(GHWoR PRIVATE "-Wl,--defsym=__${name}=0")
  endforeach()
  target_link_libraries(GHWoR PRIVATE c++ c++abi unwind c SceLibcInternal kernel SceNet)
endif()
