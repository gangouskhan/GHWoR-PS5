# Disc-only GXNova converter. Keep its slightly different QB types and
# functions in their own namespace when linking into the game.
set(GX "${DEPS}/GXNovaLauncher")
set(GH_MODULE "${GX}/modules/guitar_hero")
set(GH_PORT "${CMAKE_CURRENT_SOURCE_DIR}/build/port")
include(cmake/Media.cmake)
add_library(gh_tracks STATIC
    src/tracklists.cpp src/gh3_disc.cpp src/legacy.cpp src/legacy_audio.cpp src/gh2_stream.cpp
    "${GH_PORT}/tracks/gh2_midi.cpp"
    "${GH_PORT}/tracks/character_import.cpp" "${GH_PORT}/tracks/xenos_tex.cpp"
    "${GH_MODULE}/hair_cloth.cpp" "${GH_MODULE}/stage_show.cpp"
    "${GH_PORT}/tracks/song_import.cpp" "${GH_PORT}/tracks/dlc_index.cpp"
    "${GH_PORT}/tracks/gh_formats.cpp" "${GH_PORT}/tracks/qb_script.cpp"
    "${GH_MODULE}/gh_qb_files.cpp" "${GH_MODULE}/gh_models.cpp"
    "${GH_MODULE}/ska_v0.cpp" "${GH_MODULE}/venue_wt_anims.cpp"
    "${GH_MODULE}/setlists.cpp" "${GH_MODULE}/import_versions.cpp")
target_compile_definitions(gh_tracks PRIVATE qb=gh_import_qb)
target_compile_options(gh_tracks PRIVATE -ffunction-sections -fdata-sections -fno-strict-aliasing -ffp-contract=off)
target_include_directories(gh_tracks PRIVATE include "${GH_MODULE}" "${GX}/src/services"
    "${GX}/include" "${GX}/src/core" "${GX}/thirdparty/stb" "${DEPS}/runtime/thirdparty/stb"
    "${GH_PORT}/launcher" "${GH_PORT}/res" "${GH_PORT}/src")
target_link_libraries(gh_tracks PRIVATE gh_audio gh_archive)
if(NOT PS5)
    find_package(Threads REQUIRED)
    target_link_libraries(gh_tracks PRIVATE Threads::Threads)
    include("${GX}/RecompLauncher.cmake")
    recomp_launcher_audio()
    set_property(TARGET recomp_launcher_audio PROPERTY SOURCES
      "${GH_PORT}/launcher/audio_file.cpp" "${GH_MODULE}/vorbis.cpp" "${GH_MODULE}/loudness.cpp")
endif()
target_link_libraries(gh_tracks PRIVATE recomp_launcher_audio)
