cmake_minimum_required(VERSION 3.20)
project(test C)

add_executable(test main.c)
# GNU C99: the tests need long long, _Complex, __thread and __float128.
set_target_properties(test PROPERTIES
        C_STANDARD 99
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS ON
)
target_compile_options(test PRIVATE -Wall -Wextra)
# Keep the floating-point environment tests honest: no constant folding across mode changes.
target_compile_options(test PRIVATE -frounding-math -ftrapping-math)
# Pull in libssp and protect every function with a buffer.
target_compile_options(test PRIVATE -fstack-protector-strong)

# Pentium (P54C) codegen; Win95-era API surface in the headers.
target_compile_options(test PRIVATE -march=pentium -mtune=pentium)
target_compile_definitions(test PRIVATE _WIN32_WINNT=0x0400 WINVER=0x0400 _WIN32_WINDOWS=0x0400)
# Use CRTDLL's own printf family. Otherwise C99+ mode routes printf to mingw-w64's
# __mingw_printf (libmingwex), which is prebuilt for i686 and contains CMOV -> #UD on a P5.
# Side effect: no %lld/%zu/%Lf (CRTDLL doesn't support them).
target_compile_definitions(test PRIVATE __USE_MINGW_ANSI_STDIO=0)

# GCC's and mingw-w64's optional static libraries, built for the P5 by build-sysroot.sh.
target_link_libraries(test PRIVATE quadmath atomic ssp)

# PE header: subsystem + OS version 4.0, otherwise Win95's loader refuses the image.
# Use "console" for main()/printf programs, "windows" for WinMain GUI programs.
target_link_options(test PRIVATE
        -static
        -fstack-protector-strong
        -Wl,--subsystem,console:4.0
        -Wl,--major-os-version,4 -Wl,--minor-os-version,0)

# P5 / Win95 guard (see cmake/check-p5.cmake: P6-only instructions, pseudo-relocations, imports), run on the unstripped image so function names are
# available; Release/MinSizeRel are stripped afterwards (replaces the old -s link flag).
add_custom_command(TARGET test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -DOBJDUMP=${CMAKE_OBJDUMP} -DNM=${CMAKE_NM}
                -DWIN95_EXPORTS=${WIN95_EXPORTS}
                -DEXE=$<TARGET_FILE:test> -P ${CMAKE_SOURCE_DIR}/cmake/check-p5.cmake
        VERBATIM)
if(CMAKE_BUILD_TYPE MATCHES "^(Release|MinSizeRel)$")
    add_custom_command(TARGET test POST_BUILD
            COMMAND ${CMAKE_STRIP} $<TARGET_FILE:test>
            VERBATIM)
endif()
