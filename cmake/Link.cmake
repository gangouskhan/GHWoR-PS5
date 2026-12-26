# RADV has weak dispatch table entries. All of them must be linked, even if no
# other object references the implementation. The same applies to guest exports.
set(GH_RADV "${CMAKE_CURRENT_SOURCE_DIR}/build/radv.a" CACHE FILEPATH "PS5 RADV static library")
set(GH_ZLIB "${DEPS}/libz.a" CACHE FILEPATH "PS5 zlib static library")
# The CPU probe executes before main, before it can dispatch on CPU features.
# A host compiler-rt archive can already require AVX-512 at that point.
# Build only the missing routines for the target. The PS5 SDK provides emutls.
set(gh_compiler_rt "${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiler-rt")
add_library(gh_ps5_builtins STATIC
    "${gh_compiler_rt}/cpu_model/x86.c" "${gh_compiler_rt}/divti3.c"
    "${gh_compiler_rt}/udivti3.c" "${gh_compiler_rt}/udivmodti4.c")
target_include_directories(gh_ps5_builtins PRIVATE "${gh_compiler_rt}")
target_compile_options(gh_ps5_builtins PRIVATE -march=x86-64-v2 -mno-avx
    -ffreestanding -fvisibility=hidden -fno-vectorize -fno-slp-vectorize)

function(gh_link_runtime target)
  set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${PLATFORM}/build/ps5/libps5platform.a")
  target_link_libraries(${target} PRIVATE gh_platform rexfilesystem rexapu rexui rexhid rexgpu
    rexgpu-xenos-vulkan -Wl,--whole-archive rexkernel rexxam rexxbdm "${GH_RADV}"
    -Wl,--no-whole-archive "${GH_ZLIB}" gh_ps5_builtins ps5platform
    SceVideoOut SceSystemService SceUserService ScePad SceAudioOut SceAgc SceAgcDriver
    SceGnmDriver SceNet SceNetCtl SceSysmodule kernel)
  # Use the homebrew platform's direct-memory heap, thread stacks and libc
  # implementations for routines absent from the console runtime.
  foreach(name IN ITEMS pthread_create pthread_join pthread_detach fclose fflush
      malloc calloc realloc free posix_memalign aligned_alloc memalign
      malloc_usable_size reallocf reallocarray getline getdelim)
    target_link_options(${target} PRIVATE "-Wl,--wrap=${name}")
  endforeach()
  foreach(name IN ITEMS qsort_r mkstemps openlog popen pclose open_memstream __xuname
      __assert __memset_chk regcomp regexec regfree regerror localtime_r newlocale
      freelocale strtod_l strtof_l dladdr utimensat localeconv_l strtoll_l strtoull_l
      strtold_l snprintf_l sscanf_l asprintf_l strcoll_l strxfrm_l strftime_l wcscoll_l
      wcsxfrm_l btowc_l wctob_l iswctype_l mbrlen_l mbrtowc_l mbsrtowcs_l mbsnrtowcs_l
      wcrtomb_l wcsnrtombs_l mbtowc_l ___mb_cur_max_l ___runetype_l ___tolower_l
      ___toupper_l __runes_for_locale catopen catgets catclose backtrace
      backtrace_symbols_fd __cxa_thread_atexit_impl localeconv arc4random
      arc4random_buf arc4random_uniform gmtime_r statvfs fstatvfs futimens clock_nanosleep
      getaddrinfo freeaddrinfo if_nameindex if_freenameindex opendir fdopendir readdir
      rewinddir dirfd closedir nl_langinfo nl_langinfo_l getpwuid_r posix_fallocate
      access openat unlinkat fchmodat fstatat mkdirat renameat memfd_create strcasestr
      mkstemp readlink link symlink)
    target_link_options(${target} PRIVATE "-Wl,--defsym=${name}=ps5_${name}")
  endforeach()
  target_link_options(${target} PRIVATE -Wl,--error-limit=0 "-Wl,--why-extract=${target}.archives.tsv")
endfunction()
