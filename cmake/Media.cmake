# Only register FMOD sound banks. Other containers are unrelated to the disc importer.
set(vgm "${DEPS}/vgmstream/src")
file(READ "${vgm}/vgmstream_init.c" initializers)
string(REGEX REPLACE "init_vgmstream_functions\\[\\] = \\{[^}]*\\};"
    "init_vgmstream_functions[] = {init_vgmstream_fsb, init_vgmstream_fsb_encrypted};" initializers "${initializers}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/media_formats.c" CONTENT "${initializers}" @ONLY)
file(GLOB media_sources "${vgm}/base/*.c" "${vgm}/layout/*.c" "${vgm}/util/*.c"
     "${vgm}/coding/*.c" "${vgm}/coding/libs/*.c" "${vgm}/meta/fsb*.c")
# PS5 native titles receive SYSTEM_ILLEGAL_FUNCTION_CALL on dup(). Use
# vgmstream's normal buffered fopen path for every reopen, including the
# XMA decoder's private reader. Exercise the same path in the host tests.
set(bank_stdio "${vgm}/base/streamfile_stdio.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${bank_stdio}")
file(READ "${bank_stdio}" stdio_source)
string(REPLACE "#define USE_STDIO_FDUP 1" "/* Independent buffered file handles on PS5. */"
       stdio_reopen "${stdio_source}")
if(stdio_reopen STREQUAL stdio_source)
    message(FATAL_ERROR "Unexpected vgmstream stdio source. Verify bank reopen support.")
endif()
set(bank_reader "${CMAKE_CURRENT_BINARY_DIR}/media_stdio.c")
file(CONFIGURE OUTPUT "${bank_reader}" CONTENT "${stdio_reopen}" @ONLY)
set_source_files_properties("${bank_reader}" PROPERTIES INCLUDE_DIRECTORIES "${vgm}/base")
list(REMOVE_ITEM media_sources "${bank_stdio}")
list(APPEND media_sources "${bank_reader}")
add_library(gh_banks STATIC ${media_sources} "${CMAKE_CURRENT_BINARY_DIR}/media_formats.c"
    "${vgm}/streamfile.c" "${vgm}/formats.c" "${vgm}/vgmstream.c" "${vgm}/util.c")
target_compile_definitions(gh_banks PRIVATE VGM_USE_FFMPEG)
target_include_directories(gh_banks PRIVATE "${vgm}" "${vgm}/../ext_includes")
target_compile_options(gh_banks PRIVATE -ffunction-sections -fdata-sections -fno-strict-aliasing -w)
if(PS5)
    # Localize the private audio reader's FFmpeg symbols. ReXGlue's own
    # older XMA decoder and its public ABI must remain completely separate.
    set(av "${CMAKE_SOURCE_DIR}/build/media")
    target_include_directories(gh_banks BEFORE PRIVATE "${av}" "${DEPS}/import-ffmpeg")
    set(bank_object "${CMAKE_CURRENT_BINARY_DIR}/gh_ps5_banks.o")
    # LLVM 23's optional jump-table size metadata references code discarded
    # during a partial link. Remove just that metadata from temporary copies.
    set(media_inputs "")
    set(media_archives "")
    foreach(lib IN ITEMS "$<TARGET_FILE:gh_banks>" "${av}/libavformat.a" "${av}/libavcodec.a" "${av}/libavutil.a")
        list(LENGTH media_archives index)
        set(copy "${bank_object}.${index}.a")
        list(APPEND media_inputs COMMAND llvm-objcopy -R .llvm_jump_table_sizes "${lib}" "${copy}")
        list(APPEND media_archives "${copy}")
    endforeach()
    add_custom_command(OUTPUT "${bank_object}"
        ${media_inputs}
        COMMAND ld.lld -r --gc-sections -u libvgmstream_create -u libvgmstream_free
           -u libstreamfile_open_from_stdio -u libstreamfile_close -u libvgmstream_fill -u libvgmstream_seek
           -u libvgmstream_reset ${media_archives}
           -o "${bank_object}.temp"
        COMMAND llvm-objcopy --keep-global-symbol=libvgmstream_create --keep-global-symbol=libvgmstream_free
           --keep-global-symbol=libstreamfile_open_from_stdio --keep-global-symbol=libstreamfile_close
           --keep-global-symbol=libvgmstream_fill --keep-global-symbol=libvgmstream_seek
           --keep-global-symbol=libvgmstream_reset "${bank_object}.temp" "${bank_object}"
        COMMAND "${CMAKE_COMMAND}" -E rm -f ${media_archives} "${bank_object}.temp"
        DEPENDS gh_banks "${av}/libavformat.a" "${av}/libavcodec.a" "${av}/libavutil.a" VERBATIM)
    add_library(gh_audio STATIC "${bank_object}")
    set_target_properties(gh_audio PROPERTIES LINKER_LANGUAGE C)
else()
    add_library(gh_audio INTERFACE)
    target_link_libraries(gh_audio INTERFACE gh_banks avformat avcodec avutil)
endif()
target_include_directories(gh_audio INTERFACE "${vgm}")

set(ark "${DEPS}/onyx-arktool")
add_library(gh_archive STATIC "${ark}/HdrFile.cpp" "${ark}/FileCollection.cpp"
    "${ark}/FileEntry.cpp" "${ark}/DtbCrypt.cpp")
target_include_directories(gh_archive PUBLIC "${ark}")
target_compile_options(gh_archive PRIVATE -ffunction-sections -fdata-sections -fno-strict-aliasing)
