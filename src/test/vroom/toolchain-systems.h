/*
 * toolchain-systems.h: made-up systems, and what clang 23.1 finds there.
 *
 * Recorded once from `clang -###`, but for what a system has not: clang passes
 * a header or library directory on also when it is missing, vroom does not.
 * /vroom stands for the resource directory.  A header directory has S: in
 * front for -isystem, C: when it is extern "C" too, F: for frameworks.
 */
#ifndef VCC_TEST_VROOM_TOOLCHAIN_SYSTEMS_H
#define VCC_TEST_VROOM_TOOLCHAIN_SYSTEMS_H

#include <array>
#include <string_view>

/* All lists have a space behind each entry */
struct System {
    std::string_view target;
    std::string_view sysroot; /* an option, or nothing */
    std::string_view files;
    std::string_view cxx_headers, c_headers; /* of clang++ x.cc, clang x.c */
    std::string_view libraries;              /* where they are looked for */
    std::string_view dynamic_linker;
};
/* what is given to the linker, OBJECT for the source's own; `entry` in front */
struct Expected {
    const System *system;
    std::string_view command;
    std::string_view link;
};

inline constexpr System debian = {
    .target = "x86_64-linux-gnu",
    .sysroot = "",
    .files = "/usr/lib/gcc/x86_64-linux-gnu/14/crtbegin.o /usr/lib/gcc/x86_64-linux-gnu/14/crtbeginS.o /usr/lib/gcc/x86_64-linux-gnu/14/crtbeginT.o /usr/lib/gcc/x86_64-linux-gnu/14/crtend.o /usr/lib/gcc/x86_64-linux-gnu/14/crtendS.o /usr/lib/gcc/x86_64-linux-gnu/14/libgcc.a /usr/lib/gcc/x86_64-linux-gnu/15/crtbegin.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginT.o /usr/lib/gcc/x86_64-linux-gnu/15/crtend.o /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /usr/lib/gcc/x86_64-linux-gnu/15/libgcc.a /usr/include/c++/14/vector /usr/include/c++/14/backward/hash_map /usr/include/x86_64-linux-gnu/c++/14/bits/c++config.h /usr/include/c++/15/vector /usr/include/c++/15/backward/hash_map /usr/include/x86_64-linux-gnu/c++/15/bits/c++config.h /usr/lib/x86_64-linux-gnu/crt1.o /usr/lib/x86_64-linux-gnu/Scrt1.o /usr/lib/x86_64-linux-gnu/rcrt1.o /usr/lib/x86_64-linux-gnu/crti.o /usr/lib/x86_64-linux-gnu/crtn.o /usr/lib/x86_64-linux-gnu/libc.so /lib/x86_64-linux-gnu/crt1.o /lib/x86_64-linux-gnu/Scrt1.o /lib/x86_64-linux-gnu/rcrt1.o /lib/x86_64-linux-gnu/crti.o /lib/x86_64-linux-gnu/crtn.o /lib/x86_64-linux-gnu/libc.so /usr/include/stdio.h /usr/include/x86_64-linux-gnu/sys/types.h /usr/local/include/local.h /usr/lib64/ld-linux-x86-64.so.2 /lib64/ld-linux-x86-64.so.2 /usr/include/c++/v1/vector /vroom/include/stddef.h ",
    .cxx_headers = "S:/usr/lib/gcc/x86_64-linux-gnu/15/../../../../include/c++/15 S:/usr/lib/gcc/x86_64-linux-gnu/15/../../../../include/x86_64-linux-gnu/c++/15 S:/usr/lib/gcc/x86_64-linux-gnu/15/../../../../include/c++/15/backward S:/vroom/include S:/usr/local/include C:/usr/include/x86_64-linux-gnu C:/usr/include ",
    .c_headers = "S:/vroom/include S:/usr/local/include C:/usr/include/x86_64-linux-gnu C:/usr/include ",
    .libraries = "/usr/lib/gcc/x86_64-linux-gnu/15 /usr/lib/gcc/x86_64-linux-gnu/15/../../../../lib64 /lib/x86_64-linux-gnu /lib/../lib64 /usr/lib/x86_64-linux-gnu /usr/lib64 /lib /usr/lib ",
    .dynamic_linker = "/lib64/ld-linux-x86-64.so.2"};

inline constexpr System debian_a64 = {
    .target = "aarch64-linux-gnu",
    .sysroot = "",
    .files = "/usr/lib/gcc/aarch64-linux-gnu/14/crtbegin.o /usr/lib/gcc/aarch64-linux-gnu/14/crtbeginS.o /usr/lib/gcc/aarch64-linux-gnu/14/crtbeginT.o /usr/lib/gcc/aarch64-linux-gnu/14/crtend.o /usr/lib/gcc/aarch64-linux-gnu/14/crtendS.o /usr/lib/gcc/aarch64-linux-gnu/14/libgcc.a /usr/include/c++/14/vector /usr/include/c++/14/backward/hash_map /usr/include/aarch64-linux-gnu/c++/14/bits/c++config.h /usr/lib/aarch64-linux-gnu/crt1.o /usr/lib/aarch64-linux-gnu/Scrt1.o /usr/lib/aarch64-linux-gnu/rcrt1.o /usr/lib/aarch64-linux-gnu/crti.o /usr/lib/aarch64-linux-gnu/crtn.o /usr/lib/aarch64-linux-gnu/libc.so /lib/aarch64-linux-gnu/crt1.o /lib/aarch64-linux-gnu/Scrt1.o /lib/aarch64-linux-gnu/rcrt1.o /lib/aarch64-linux-gnu/crti.o /lib/aarch64-linux-gnu/crtn.o /lib/aarch64-linux-gnu/libc.so /usr/include/stdio.h /usr/include/aarch64-linux-gnu/sys/types.h /usr/local/include/local.h /vroom/include/stddef.h ",
    .cxx_headers = "S:/usr/lib/gcc/aarch64-linux-gnu/14/../../../../include/c++/14 S:/usr/lib/gcc/aarch64-linux-gnu/14/../../../../include/aarch64-linux-gnu/c++/14 S:/usr/lib/gcc/aarch64-linux-gnu/14/../../../../include/c++/14/backward S:/vroom/include S:/usr/local/include C:/usr/include/aarch64-linux-gnu C:/usr/include ",
    .c_headers = "S:/vroom/include S:/usr/local/include C:/usr/include/aarch64-linux-gnu C:/usr/include ",
    .libraries = "/usr/lib/gcc/aarch64-linux-gnu/14 /lib/aarch64-linux-gnu /usr/lib/aarch64-linux-gnu /lib /usr/lib ",
    .dynamic_linker = "/lib/ld-linux-aarch64.so.1"};

inline constexpr System debian_cross = {
    .target = "aarch64-linux-gnu",
    .sysroot = "",
    .files = "/usr/lib/gcc-cross/aarch64-linux-gnu/14/crtbegin.o /usr/lib/gcc-cross/aarch64-linux-gnu/14/crtbeginS.o /usr/lib/gcc-cross/aarch64-linux-gnu/14/crtbeginT.o /usr/lib/gcc-cross/aarch64-linux-gnu/14/crtend.o /usr/lib/gcc-cross/aarch64-linux-gnu/14/crtendS.o /usr/lib/gcc-cross/aarch64-linux-gnu/14/libgcc.a /usr/aarch64-linux-gnu/include/c++/14/vector /usr/aarch64-linux-gnu/include/c++/14/backward/hash_map /usr/aarch64-linux-gnu/include/c++/14/aarch64-linux-gnu/bits/c++config.h /usr/aarch64-linux-gnu/include/stdio.h /usr/include/stdio.h /usr/local/include/local.h /lib/x86_64-linux-gnu/crt1.o /usr/lib/x86_64-linux-gnu/crt1.o /usr/aarch64-linux-gnu/lib/crt1.o /usr/aarch64-linux-gnu/lib/Scrt1.o /usr/aarch64-linux-gnu/lib/rcrt1.o /usr/aarch64-linux-gnu/lib/crti.o /usr/aarch64-linux-gnu/lib/crtn.o /usr/aarch64-linux-gnu/lib/libc.so /vroom/include/stddef.h ",
    .cxx_headers = "S:/usr/lib/gcc-cross/aarch64-linux-gnu/14/../../../../aarch64-linux-gnu/include/c++/14 S:/usr/lib/gcc-cross/aarch64-linux-gnu/14/../../../../aarch64-linux-gnu/include/c++/14/aarch64-linux-gnu S:/usr/lib/gcc-cross/aarch64-linux-gnu/14/../../../../aarch64-linux-gnu/include/c++/14/backward S:/vroom/include S:/usr/local/include S:/usr/lib/gcc-cross/aarch64-linux-gnu/14/../../../../aarch64-linux-gnu/include C:/usr/include ",
    .c_headers = "S:/vroom/include S:/usr/local/include S:/usr/lib/gcc-cross/aarch64-linux-gnu/14/../../../../aarch64-linux-gnu/include C:/usr/include ",
    .libraries = "/usr/lib/gcc-cross/aarch64-linux-gnu/14 /usr/lib/gcc-cross/aarch64-linux-gnu/14/../../../../aarch64-linux-gnu/lib /lib /usr/lib ",
    .dynamic_linker = "/lib/ld-linux-aarch64.so.1"};

inline constexpr System fedora = {
    .target = "x86_64-linux-gnu",
    .sysroot = "",
    .files = "/usr/lib/gcc/x86_64-redhat-linux/15/crtbegin.o /usr/lib/gcc/x86_64-redhat-linux/15/crtbeginS.o /usr/lib/gcc/x86_64-redhat-linux/15/crtbeginT.o /usr/lib/gcc/x86_64-redhat-linux/15/crtend.o /usr/lib/gcc/x86_64-redhat-linux/15/crtendS.o /usr/lib/gcc/x86_64-redhat-linux/15/libgcc.a /usr/include/c++/15/vector /usr/include/c++/15/backward/hash_map /usr/include/c++/15/x86_64-redhat-linux/bits/c++config.h /usr/include/stdio.h /usr/local/include/local.h /usr/lib/os-release /lib/os-release /usr/lib64/crt1.o /usr/lib64/Scrt1.o /usr/lib64/rcrt1.o /usr/lib64/crti.o /usr/lib64/crtn.o /usr/lib64/libc.so /lib64/crt1.o /lib64/Scrt1.o /lib64/rcrt1.o /lib64/crti.o /lib64/crtn.o /lib64/libc.so /vroom/include/stddef.h ",
    .cxx_headers = "S:/usr/lib/gcc/x86_64-redhat-linux/15/../../../../include/c++/15 S:/usr/lib/gcc/x86_64-redhat-linux/15/../../../../include/c++/15/x86_64-redhat-linux S:/usr/lib/gcc/x86_64-redhat-linux/15/../../../../include/c++/15/backward S:/vroom/include S:/usr/local/include C:/usr/include ",
    .c_headers = "S:/vroom/include S:/usr/local/include C:/usr/include ",
    .libraries = "/usr/lib/gcc/x86_64-redhat-linux/15 /usr/lib/gcc/x86_64-redhat-linux/15/../../../../lib64 /lib/../lib64 /usr/lib64 /lib /usr/lib ",
    .dynamic_linker = "/lib64/ld-linux-x86-64.so.2"};

inline constexpr System arch = {
    .target = "x86_64-linux-gnu",
    .sysroot = "",
    .files = "/usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/crtbegin.o /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/crtbeginS.o /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/crtbeginT.o /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/crtend.o /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/crtendS.o /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/libgcc.a /usr/include/c++/14.2.1/vector /usr/include/c++/14.2.1/backward/hash_map /usr/include/c++/14.2.1/x86_64-pc-linux-gnu/bits/c++config.h /usr/include/stdio.h /usr/lib/crt1.o /usr/lib/Scrt1.o /usr/lib/rcrt1.o /usr/lib/crti.o /usr/lib/crtn.o /usr/lib/libc.so /lib/crt1.o /lib/Scrt1.o /lib/rcrt1.o /lib/crti.o /lib/crtn.o /lib/libc.so /usr/lib64/crt1.o /usr/lib64/Scrt1.o /usr/lib64/rcrt1.o /usr/lib64/crti.o /usr/lib64/crtn.o /usr/lib64/libc.so /lib64/crt1.o /lib64/Scrt1.o /lib64/rcrt1.o /lib64/crti.o /lib64/crtn.o /lib64/libc.so /vroom/include/stddef.h ",
    .cxx_headers = "S:/usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/../../../../include/c++/14.2.1 S:/usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/../../../../include/c++/14.2.1/x86_64-pc-linux-gnu S:/usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/../../../../include/c++/14.2.1/backward S:/vroom/include C:/usr/include ",
    .c_headers = "S:/vroom/include C:/usr/include ",
    .libraries = "/usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1 /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/../../../../lib64 /lib/../lib64 /usr/lib64 /lib /usr/lib ",
    .dynamic_linker = "/lib64/ld-linux-x86-64.so.2"};

inline constexpr System alpine = {
    .target = "x86_64-alpine-linux-musl",
    .sysroot = "",
    .files = "/usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/crtbegin.o /usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/crtbeginS.o /usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/crtbeginT.o /usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/crtend.o /usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/crtendS.o /usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/libgcc.a /usr/include/c++/14.2.0/vector /usr/include/c++/14.2.0/backward/hash_map /usr/include/c++/14.2.0/x86_64-alpine-linux-musl/bits/c++config.h /usr/include/stdio.h /lib/ld-musl-x86_64.so.1 /usr/lib/crt1.o /usr/lib/Scrt1.o /usr/lib/rcrt1.o /usr/lib/crti.o /usr/lib/crtn.o /usr/lib/libc.so /vroom/include/stddef.h ",
    .cxx_headers = "S:/usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/../../../../include/c++/14.2.0 S:/usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/../../../../include/c++/14.2.0/x86_64-alpine-linux-musl S:/usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/../../../../include/c++/14.2.0/backward C:/usr/include S:/vroom/include ",
    .c_headers = "C:/usr/include S:/vroom/include ",
    .libraries = "/usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0 /lib /usr/lib ",
    .dynamic_linker = "/lib/ld-musl-x86_64.so.1"};

inline constexpr System macos = {
    .target = "arm64-apple-macosx14.0",
    .sysroot = "--sysroot=/",
    .files = "/usr/include/stdio.h /usr/include/c++/v1/vector /usr/lib/libSystem.tbd /usr/lib/libc++.tbd /System/Library/Frameworks/CoreFoundation.framework/CoreFoundation.tbd /System/Library/SubFrameworks/a /SDKSettings.json /vroom/include/stddef.h ",
    .cxx_headers = "S:/usr/include/c++/v1 S:/vroom/include C:/usr/include F:/System/Library/Frameworks F:/System/Library/SubFrameworks ",
    .c_headers = "S:/vroom/include C:/usr/include F:/System/Library/Frameworks F:/System/Library/SubFrameworks ",
    .libraries = "/usr/lib ",
    .dynamic_linker = ""};

inline constexpr System emscripten = {
    .target = "wasm32-unknown-emscripten",
    .sysroot = "",
    .files = "/include/stdio.h /include/c++/v1/vector /include/wasm32-emscripten/a.h /lib/wasm32-emscripten/crt1.o /lib/wasm32-emscripten/libc.a /lib/wasm32-emscripten/libc++.a /vroom/include/stddef.h /vroom/lib/wasm32-unknown-emscripten/libclang_rt.builtins.a ",
    .cxx_headers = "S:/include/c++/v1 S:/vroom/include S:/include/wasm32-emscripten S:/include ",
    .c_headers = "S:/vroom/include S:/include/wasm32-emscripten S:/include ",
    .libraries = "/lib/wasm32-emscripten ",
    .dynamic_linker = ""};

inline constexpr System wasi = {
    .target = "wasm32-wasip1",
    .sysroot = "",
    .files = "/include/wasm32-wasip1/stdio.h /include/wasm32-wasip1/c++/v1/vector /lib/wasm32-wasip1/crt1.o /lib/wasm32-wasip1/crt1-command.o /lib/wasm32-wasip1/crt1-reactor.o /lib/wasm32-wasip1/libc.a /lib/wasm32-wasip1/libc++.a /vroom/include/stddef.h /vroom/lib/wasm32-unknown-wasip1/libclang_rt.builtins.a ",
    .cxx_headers = "S:/include/wasm32-wasip1/c++/v1 S:/vroom/include S:/include/wasm32-wasip1 S:/include ",
    .c_headers = "S:/vroom/include S:/include/wasm32-wasip1 S:/include ",
    .libraries = "/lib/wasm32-wasip1 ",
    .dynamic_linker = ""};

inline constexpr System windows = {
    .target = "x86_64-pc-windows-msvc",
    .sysroot = "",
    .files = "/VS/VC/Tools/MSVC/14.44.35207/include/vcruntime.h /VS/VC/Tools/MSVC/14.44.35207/atlmfc/include/afx.h /VS/VC/Tools/MSVC/14.44.35207/lib/x64/msvcrt.lib /VS/VC/Tools/MSVC/14.44.35207/atlmfc/lib/x64/mfc.lib /Kits/Include/10.0.22621.0/ucrt/stdio.h /Kits/Include/10.0.22621.0/shared/winerror.h /Kits/Include/10.0.22621.0/um/windows.h /Kits/Include/10.0.22621.0/winrt/a.h /Kits/Include/10.0.22621.0/cppwinrt/a.h /Kits/Include/10.0.26100.0/ucrt/stdio.h /Kits/Include/10.0.26100.0/shared/winerror.h /Kits/Include/10.0.26100.0/um/windows.h /Kits/Include/10.0.26100.0/winrt/a.h /Kits/Include/10.0.26100.0/cppwinrt/a.h /Kits/Lib/10.0.22621.0/ucrt/x64/a.lib /Kits/Lib/10.0.22621.0/um/x64/a.lib /Kits/Lib/10.0.26100.0/ucrt/x64/a.lib /Kits/Lib/10.0.26100.0/um/x64/a.lib /vroom/include/stddef.h ",
    .cxx_headers = "S:/vroom/include S:/VS/VC/Tools/MSVC/14.44.35207/include S:/VS/VC/Tools/MSVC/14.44.35207/atlmfc/include S:/Kits/Include/10.0.26100.0/ucrt S:/Kits/Include/10.0.26100.0/shared S:/Kits/Include/10.0.26100.0/um S:/Kits/Include/10.0.26100.0/winrt S:/Kits/Include/10.0.26100.0/cppwinrt ",
    .c_headers = "S:/vroom/include S:/VS/VC/Tools/MSVC/14.44.35207/include S:/VS/VC/Tools/MSVC/14.44.35207/atlmfc/include S:/Kits/Include/10.0.26100.0/ucrt S:/Kits/Include/10.0.26100.0/shared S:/Kits/Include/10.0.26100.0/um S:/Kits/Include/10.0.26100.0/winrt S:/Kits/Include/10.0.26100.0/cppwinrt ",
    .libraries = "/VS/VC/Tools/MSVC/14.44.35207/lib/x64 /VS/VC/Tools/MSVC/14.44.35207/atlmfc/lib/x64 /Kits/Lib/10.0.26100.0/ucrt/x64 /Kits/Lib/10.0.26100.0/um/x64 ",
    .dynamic_linker = ""};

inline constexpr System mingw_llvm = {
    .target = "x86_64-w64-mingw32",
    .sysroot = "--sysroot=/",
    .files = "/x86_64-w64-mingw32/include/windows.h /include/c++/v1/vector /x86_64-w64-mingw32/lib/crt2.o /x86_64-w64-mingw32/lib/crt2u.o /x86_64-w64-mingw32/lib/dllcrt2.o /x86_64-w64-mingw32/lib/crtbegin.o /x86_64-w64-mingw32/lib/crtend.o /x86_64-w64-mingw32/lib/libmingw32.a /x86_64-w64-mingw32/lib/libc++.a /x86_64-w64-mingw32/lib/libgcc.a /vroom/include/stddef.h ",
    .cxx_headers = "S:/include/c++/v1 S:/vroom/include S:/x86_64-w64-mingw32/include S:/include ",
    .c_headers = "S:/vroom/include S:/x86_64-w64-mingw32/include S:/include ",
    .libraries = "/x86_64-w64-mingw32/lib ",
    .dynamic_linker = ""};

inline constexpr System mingw_debian = {
    .target = "x86_64-w64-mingw32",
    .sysroot = "",
    .files = "/usr/x86_64-w64-mingw32/include/windows.h /usr/x86_64-w64-mingw32/lib/crt2.o /usr/x86_64-w64-mingw32/lib/crt2u.o /usr/x86_64-w64-mingw32/lib/dllcrt2.o /usr/x86_64-w64-mingw32/lib/libmingw32.a /usr/lib/gcc/x86_64-w64-mingw32/13-posix/crtbegin.o /usr/lib/gcc/x86_64-w64-mingw32/13-posix/crtend.o /usr/lib/gcc/x86_64-w64-mingw32/13-posix/libgcc.a /usr/lib/gcc/x86_64-w64-mingw32/13-posix/libstdc++.a /usr/lib/gcc/x86_64-w64-mingw32/13-posix/include/c++/vector /usr/lib/gcc/x86_64-w64-mingw32/13-posix/include/c++/x86_64-w64-mingw32/bits/c++config.h /usr/lib/gcc/x86_64-w64-mingw32/13-posix/include/c++/backward/hash_map /usr/lib/gcc/x86_64-w64-mingw32/13-win32/crtbegin.o /usr/lib/gcc/x86_64-w64-mingw32/13-win32/crtend.o /usr/lib/gcc/x86_64-w64-mingw32/13-win32/libgcc.a /usr/lib/gcc/x86_64-w64-mingw32/13-win32/libstdc++.a /usr/lib/gcc/x86_64-w64-mingw32/13-win32/include/c++/vector /usr/lib/gcc/x86_64-w64-mingw32/13-win32/include/c++/x86_64-w64-mingw32/bits/c++config.h /usr/lib/gcc/x86_64-w64-mingw32/13-win32/include/c++/backward/hash_map /vroom/include/stddef.h ",
    .cxx_headers = "S:/usr/lib/gcc/x86_64-w64-mingw32/13-win32/include/c++ S:/usr/lib/gcc/x86_64-w64-mingw32/13-win32/include/c++/x86_64-w64-mingw32 S:/usr/lib/gcc/x86_64-w64-mingw32/13-win32/include/c++/backward S:/vroom/include S:/usr/x86_64-w64-mingw32/include ",
    .c_headers = "S:/vroom/include S:/usr/x86_64-w64-mingw32/include ",
    .libraries = "/usr/lib/gcc/x86_64-w64-mingw32/13-win32 /usr/x86_64-w64-mingw32/lib ",
    .dynamic_linker = ""};

inline constexpr auto expectations = std::to_array<Expected>({
    Expected{.system = &debian,
             .command = "clang++ x.cc",
             .link = "/lib/x86_64-linux-gnu/Scrt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -lstdc++ -lm -lgcc_s -lgcc -lc -lgcc_s -lgcc /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang x.c",
             .link = "/lib/x86_64-linux-gnu/Scrt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -lgcc --as-needed -lgcc_s --no-as-needed -lc -lgcc --as-needed -lgcc_s --no-as-needed /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang x.cc",
             .link = "/lib/x86_64-linux-gnu/Scrt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -lgcc --as-needed -lgcc_s --no-as-needed -lc -lgcc --as-needed -lgcc_s --no-as-needed /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -stdlib=libc++",
             .link = "/lib/x86_64-linux-gnu/Scrt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -lc++ -lm -lgcc_s -lgcc -lc -lgcc_s -lgcc /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -no-pie",
             .link = "/lib/x86_64-linux-gnu/crt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbegin.o OBJECT -lstdc++ -lm -lgcc_s -lgcc -lc -lgcc_s -lgcc /usr/lib/gcc/x86_64-linux-gnu/15/crtend.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -static",
             .link = "/lib/x86_64-linux-gnu/crt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginT.o OBJECT -lstdc++ -lm --start-group -lgcc -lgcc_eh -lc --end-group /usr/lib/gcc/x86_64-linux-gnu/15/crtend.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -static-pie",
             .link = "/lib/x86_64-linux-gnu/rcrt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -lstdc++ -lm --start-group -lgcc -lgcc_eh -lc --end-group /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -shared",
             .link = "/lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -lstdc++ -lm -lgcc_s -lgcc -lc -lgcc_s -lgcc /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -r",
             .link = "OBJECT "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -pthread",
             .link = "/lib/x86_64-linux-gnu/Scrt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -lstdc++ -lm -lgcc_s -lgcc -lpthread -lc -lgcc_s -lgcc /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -pthread -static",
             .link = "/lib/x86_64-linux-gnu/crt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginT.o OBJECT -lstdc++ -lm --start-group -lgcc -lgcc_eh -lpthread -lc --end-group /usr/lib/gcc/x86_64-linux-gnu/15/crtend.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -static-libgcc",
             .link = "/lib/x86_64-linux-gnu/Scrt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -lstdc++ -lm -lgcc -lgcc_eh -lc -lgcc -lgcc_eh /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -static-libstdc++",
             .link = "/lib/x86_64-linux-gnu/Scrt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -Bstatic -lstdc++ -Bdynamic -lm -lgcc_s -lgcc -lc -lgcc_s -lgcc /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -static-libstdc++ -static",
             .link = "/lib/x86_64-linux-gnu/crt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginT.o OBJECT -lstdc++ -lm --start-group -lgcc -lgcc_eh -lc --end-group /usr/lib/gcc/x86_64-linux-gnu/15/crtend.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -nostartfiles",
             .link = "OBJECT -lstdc++ -lm -lgcc_s -lgcc -lc -lgcc_s -lgcc "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -nodefaultlibs",
             .link = "/lib/x86_64-linux-gnu/Scrt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -nostdlib++",
             .link = "/lib/x86_64-linux-gnu/Scrt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -lm -lgcc_s -lgcc -lc -lgcc_s -lgcc /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -nostdlib",
             .link = "OBJECT "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -stdlib=libc++ -static-libstdc++",
             .link = "/lib/x86_64-linux-gnu/Scrt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -Bstatic -lc++ -Bdynamic -lm -lgcc_s -lgcc -lc -lgcc_s -lgcc /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang++ x.cc -static-libgcc -shared",
             .link = "/lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -lstdc++ -lm -lgcc -lgcc_eh -lc -lgcc -lgcc_eh /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang x.c -static",
             .link = "/lib/x86_64-linux-gnu/crt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginT.o OBJECT --start-group -lgcc -lgcc_eh -lc --end-group /usr/lib/gcc/x86_64-linux-gnu/15/crtend.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang x.c -shared",
             .link = "/lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -lgcc --as-needed -lgcc_s --no-as-needed -lc -lgcc --as-needed -lgcc_s --no-as-needed /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian,
             .command = "clang x.c -static-libgcc",
             .link = "/lib/x86_64-linux-gnu/Scrt1.o /lib/x86_64-linux-gnu/crti.o /usr/lib/gcc/x86_64-linux-gnu/15/crtbeginS.o OBJECT -lgcc -lgcc_eh -lc -lgcc -lgcc_eh /usr/lib/gcc/x86_64-linux-gnu/15/crtendS.o /lib/x86_64-linux-gnu/crtn.o "},
    Expected{.system = &debian_a64,
             .command = "clang++ x.cc",
             .link = "/lib/aarch64-linux-gnu/Scrt1.o /lib/aarch64-linux-gnu/crti.o /usr/lib/gcc/aarch64-linux-gnu/14/crtbeginS.o OBJECT -lstdc++ -lm -lgcc_s -lgcc -lc -lgcc_s -lgcc /usr/lib/gcc/aarch64-linux-gnu/14/crtendS.o /lib/aarch64-linux-gnu/crtn.o "},
    Expected{.system = &debian_a64,
             .command = "clang x.c",
             .link = "/lib/aarch64-linux-gnu/Scrt1.o /lib/aarch64-linux-gnu/crti.o /usr/lib/gcc/aarch64-linux-gnu/14/crtbeginS.o OBJECT -lgcc --as-needed -lgcc_s --no-as-needed -lc -lgcc --as-needed -lgcc_s --no-as-needed /usr/lib/gcc/aarch64-linux-gnu/14/crtendS.o /lib/aarch64-linux-gnu/crtn.o "},
    Expected{.system = &debian_a64,
             .command = "clang++ x.cc -static",
             .link = "/lib/aarch64-linux-gnu/crt1.o /lib/aarch64-linux-gnu/crti.o /usr/lib/gcc/aarch64-linux-gnu/14/crtbeginT.o OBJECT -lstdc++ -lm --start-group -lgcc -lgcc_eh -lc --end-group /usr/lib/gcc/aarch64-linux-gnu/14/crtend.o /lib/aarch64-linux-gnu/crtn.o "},
    Expected{.system = &debian_cross,
             .command = "clang++ x.cc",
             .link = "/usr/lib/gcc-cross/aarch64-linux-gnu/14/../../../../aarch64-linux-gnu/lib/Scrt1.o /usr/lib/gcc-cross/aarch64-linux-gnu/14/../../../../aarch64-linux-gnu/lib/crti.o /usr/lib/gcc-cross/aarch64-linux-gnu/14/crtbeginS.o OBJECT -lstdc++ -lm -lgcc_s -lgcc -lc -lgcc_s -lgcc /usr/lib/gcc-cross/aarch64-linux-gnu/14/crtendS.o /usr/lib/gcc-cross/aarch64-linux-gnu/14/../../../../aarch64-linux-gnu/lib/crtn.o "},
    Expected{.system = &debian_cross,
             .command = "clang x.c",
             .link = "/usr/lib/gcc-cross/aarch64-linux-gnu/14/../../../../aarch64-linux-gnu/lib/Scrt1.o /usr/lib/gcc-cross/aarch64-linux-gnu/14/../../../../aarch64-linux-gnu/lib/crti.o /usr/lib/gcc-cross/aarch64-linux-gnu/14/crtbeginS.o OBJECT -lgcc --as-needed -lgcc_s --no-as-needed -lc -lgcc --as-needed -lgcc_s --no-as-needed /usr/lib/gcc-cross/aarch64-linux-gnu/14/crtendS.o /usr/lib/gcc-cross/aarch64-linux-gnu/14/../../../../aarch64-linux-gnu/lib/crtn.o "},
    Expected{.system = &fedora,
             .command = "clang++ x.cc",
             .link = "/usr/lib/gcc/x86_64-redhat-linux/15/../../../../lib64/Scrt1.o /usr/lib/gcc/x86_64-redhat-linux/15/../../../../lib64/crti.o /usr/lib/gcc/x86_64-redhat-linux/15/crtbeginS.o OBJECT -lstdc++ -lm -lgcc_s -lgcc -lc -lgcc_s -lgcc /usr/lib/gcc/x86_64-redhat-linux/15/crtendS.o /usr/lib/gcc/x86_64-redhat-linux/15/../../../../lib64/crtn.o "},
    Expected{.system = &fedora,
             .command = "clang x.c",
             .link = "/usr/lib/gcc/x86_64-redhat-linux/15/../../../../lib64/Scrt1.o /usr/lib/gcc/x86_64-redhat-linux/15/../../../../lib64/crti.o /usr/lib/gcc/x86_64-redhat-linux/15/crtbeginS.o OBJECT -lgcc --as-needed -lgcc_s --no-as-needed -lc -lgcc --as-needed -lgcc_s --no-as-needed /usr/lib/gcc/x86_64-redhat-linux/15/crtendS.o /usr/lib/gcc/x86_64-redhat-linux/15/../../../../lib64/crtn.o "},
    Expected{.system = &arch,
             .command = "clang++ x.cc",
             .link = "/usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/../../../../lib64/Scrt1.o /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/../../../../lib64/crti.o /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/crtbeginS.o OBJECT -lstdc++ -lm -lgcc_s -lgcc -lc -lgcc_s -lgcc /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/crtendS.o /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/../../../../lib64/crtn.o "},
    Expected{.system = &arch,
             .command = "clang x.c",
             .link = "/usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/../../../../lib64/Scrt1.o /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/../../../../lib64/crti.o /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/crtbeginS.o OBJECT -lgcc --as-needed -lgcc_s --no-as-needed -lc -lgcc --as-needed -lgcc_s --no-as-needed /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/crtendS.o /usr/lib/gcc/x86_64-pc-linux-gnu/14.2.1/../../../../lib64/crtn.o "},
    Expected{.system = &alpine,
             .command = "clang++ x.cc",
             .link = "/usr/lib/Scrt1.o /usr/lib/crti.o /usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/crtbeginS.o OBJECT -lstdc++ -lm -lgcc_s -lgcc -lc -lgcc_s -lgcc /usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/crtendS.o /usr/lib/crtn.o "},
    Expected{.system = &alpine,
             .command = "clang x.c",
             .link = "/usr/lib/Scrt1.o /usr/lib/crti.o /usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/crtbeginS.o OBJECT -lgcc --as-needed -lgcc_s --no-as-needed -lc -lgcc --as-needed -lgcc_s --no-as-needed /usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/crtendS.o /usr/lib/crtn.o "},
    Expected{.system = &alpine,
             .command = "clang++ x.cc -static-pie",
             .link = "/usr/lib/rcrt1.o /usr/lib/crti.o /usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/crtbeginS.o OBJECT -lstdc++ -lm --start-group -lgcc -lgcc_eh -lc --end-group /usr/lib/gcc/x86_64-alpine-linux-musl/14.2.0/crtendS.o /usr/lib/crtn.o "},
    Expected{.system = &macos,
             .command = "clang++ x.cc",
             .link = "OBJECT -lc++ -lSystem "},
    Expected{.system = &macos,
             .command = "clang x.c",
             .link = "OBJECT -lSystem "},
    Expected{.system = &macos,
             .command = "clang++ x.cc -shared",
             .link = "OBJECT -lc++ -lSystem "},
    Expected{.system = &macos,
             .command = "clang++ x.cc -nostdlib",
             .link = "OBJECT "},
    Expected{.system = &macos,
             .command = "clang++ x.cc -nodefaultlibs",
             .link = "OBJECT "},
    Expected{.system = &macos,
             .command = "clang++ x.cc -nostdlib++",
             .link = "OBJECT -lSystem "},
    Expected{.system = &macos,
             .command = "clang++ x.cc -pthread",
             .link = "OBJECT -lc++ -lSystem "},
    Expected{.system = &emscripten,
             .command = "clang++ x.cc",
             .link = "/lib/wasm32-emscripten/crt1.o OBJECT -lc++ -lc++abi -lc /vroom/lib/wasm32-unknown-emscripten/libclang_rt.builtins.a "},
    Expected{.system = &emscripten,
             .command = "clang x.c",
             .link = "/lib/wasm32-emscripten/crt1.o OBJECT -lc /vroom/lib/wasm32-unknown-emscripten/libclang_rt.builtins.a "},
    Expected{.system = &emscripten,
             .command = "clang++ x.cc -pthread",
             .link = "/lib/wasm32-emscripten/crt1.o OBJECT -lc++ -lc++abi -lpthread -lc /vroom/lib/wasm32-unknown-emscripten/libclang_rt.builtins.a "},
    Expected{.system = &emscripten,
             .command = "clang++ x.cc -nostdlib++",
             .link = "/lib/wasm32-emscripten/crt1.o OBJECT -lc /vroom/lib/wasm32-unknown-emscripten/libclang_rt.builtins.a "},
    Expected{.system = &emscripten,
             .command = "clang++ x.cc -nodefaultlibs",
             .link = "/lib/wasm32-emscripten/crt1.o OBJECT "},
    Expected{.system = &emscripten,
             .command = "clang++ x.cc -nostartfiles",
             .link = "OBJECT -lc++ -lc++abi -lc /vroom/lib/wasm32-unknown-emscripten/libclang_rt.builtins.a "},
    Expected{.system = &wasi,
             .command = "clang++ x.cc",
             .link = "/lib/wasm32-wasip1/crt1-command.o OBJECT -lc++ -lc++abi -lc /vroom/lib/wasm32-unknown-wasip1/libclang_rt.builtins.a "},
    Expected{.system = &wasi,
             .command = "clang x.c",
             .link = "/lib/wasm32-wasip1/crt1-command.o OBJECT -lc /vroom/lib/wasm32-unknown-wasip1/libclang_rt.builtins.a "},
    Expected{.system = &wasi,
             .command = "clang++ x.cc -shared",
             .link = "--entry=_initialize /lib/wasm32-wasip1/crt1-reactor.o OBJECT -lc++ -lc++abi -lc /vroom/lib/wasm32-unknown-wasip1/libclang_rt.builtins.a "},
    Expected{.system = &windows,
             .command = "clang++ x.cc",
             .link = "OBJECT -llibcmt -loldnames "},
    Expected{.system = &windows,
             .command = "clang x.c",
             .link = "OBJECT -llibcmt -loldnames "},
    Expected{.system = &windows,
             .command = "clang++ x.cc -shared",
             .link = "OBJECT -llibcmt -loldnames "},
    Expected{.system = &windows,
             .command = "clang++ x.cc -nostdlib",
             .link = "OBJECT "},
    Expected{.system = &mingw_llvm,
             .command = "clang x.c",
             .link = "/x86_64-w64-mingw32/lib/crt2.o /x86_64-w64-mingw32/lib/crtbegin.o OBJECT -lmingw32 -lgcc -lgcc_eh -lmoldname -lmingwex -lmsvcrt -ladvapi32 -lshell32 -luser32 -lkernel32 -lmingw32 -lgcc -lgcc_eh -lmoldname -lmingwex -lmsvcrt -lkernel32 /x86_64-w64-mingw32/lib/crtend.o "},
    Expected{.system = &mingw_llvm,
             .command = "clang++ x.cc -stdlib=libc++",
             .link = "/x86_64-w64-mingw32/lib/crt2.o /x86_64-w64-mingw32/lib/crtbegin.o OBJECT -lc++ -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -ladvapi32 -lshell32 -luser32 -lkernel32 -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -lkernel32 /x86_64-w64-mingw32/lib/crtend.o "},
    Expected{.system = &mingw_llvm,
             .command = "clang++ x.cc -stdlib=libc++ -static",
             .link = "/x86_64-w64-mingw32/lib/crt2.o /x86_64-w64-mingw32/lib/crtbegin.o OBJECT -lc++ --start-group -lmingw32 -lgcc -lgcc_eh -lmoldname -lmingwex -lmsvcrt -ladvapi32 -lshell32 -luser32 -lkernel32 --end-group /x86_64-w64-mingw32/lib/crtend.o "},
    Expected{.system = &mingw_llvm,
             .command = "clang++ x.cc -stdlib=libc++ -shared",
             .link = "--entry=DllMainCRTStartup /x86_64-w64-mingw32/lib/dllcrt2.o /x86_64-w64-mingw32/lib/crtbegin.o OBJECT -lc++ -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -ladvapi32 -lshell32 -luser32 -lkernel32 -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -lkernel32 /x86_64-w64-mingw32/lib/crtend.o "},
    Expected{.system = &mingw_llvm,
             .command = "clang++ x.cc -stdlib=libc++ -municode",
             .link = "/x86_64-w64-mingw32/lib/crt2u.o /x86_64-w64-mingw32/lib/crtbegin.o OBJECT -lc++ -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -ladvapi32 -lshell32 -luser32 -lkernel32 -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -lkernel32 /x86_64-w64-mingw32/lib/crtend.o "},
    Expected{.system = &mingw_llvm,
             .command = "clang++ x.cc -stdlib=libc++ -pthread",
             .link = "/x86_64-w64-mingw32/lib/crt2.o /x86_64-w64-mingw32/lib/crtbegin.o OBJECT -lc++ -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -lpthread -ladvapi32 -lshell32 -luser32 -lkernel32 -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -lkernel32 /x86_64-w64-mingw32/lib/crtend.o "},
    Expected{.system = &mingw_llvm,
             .command = "clang++ x.cc -stdlib=libc++ -static-libgcc",
             .link = "/x86_64-w64-mingw32/lib/crt2.o /x86_64-w64-mingw32/lib/crtbegin.o OBJECT -lc++ -lmingw32 -lgcc -lgcc_eh -lmoldname -lmingwex -lmsvcrt -ladvapi32 -lshell32 -luser32 -lkernel32 -lmingw32 -lgcc -lgcc_eh -lmoldname -lmingwex -lmsvcrt -lkernel32 /x86_64-w64-mingw32/lib/crtend.o "},
    Expected{.system = &mingw_llvm,
             .command = "clang++ x.cc -stdlib=libc++ -static-libstdc++",
             .link = "/x86_64-w64-mingw32/lib/crt2.o /x86_64-w64-mingw32/lib/crtbegin.o OBJECT -Bstatic -lc++ -Bdynamic -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -ladvapi32 -lshell32 -luser32 -lkernel32 -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -lkernel32 /x86_64-w64-mingw32/lib/crtend.o "},
    Expected{.system = &mingw_llvm,
             .command = "clang++ x.cc -stdlib=libc++ -nostdlib++",
             .link = "/x86_64-w64-mingw32/lib/crt2.o /x86_64-w64-mingw32/lib/crtbegin.o OBJECT -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -ladvapi32 -lshell32 -luser32 -lkernel32 -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -lkernel32 /x86_64-w64-mingw32/lib/crtend.o "},
    Expected{.system = &mingw_llvm,
             .command = "clang++ x.cc -stdlib=libc++ -nodefaultlibs",
             .link = "/x86_64-w64-mingw32/lib/crt2.o /x86_64-w64-mingw32/lib/crtbegin.o OBJECT /x86_64-w64-mingw32/lib/crtend.o "},
    Expected{.system = &mingw_debian,
             .command = "clang++ x.cc",
             .link = "/usr/x86_64-w64-mingw32/lib/crt2.o /usr/lib/gcc/x86_64-w64-mingw32/13-win32/crtbegin.o OBJECT -lstdc++ -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -ladvapi32 -lshell32 -luser32 -lkernel32 -lmingw32 -lgcc_s -lgcc -lmoldname -lmingwex -lmsvcrt -lkernel32 /usr/lib/gcc/x86_64-w64-mingw32/13-win32/crtend.o "},
    Expected{.system = &mingw_debian,
             .command = "clang x.c",
             .link = "/usr/x86_64-w64-mingw32/lib/crt2.o /usr/lib/gcc/x86_64-w64-mingw32/13-win32/crtbegin.o OBJECT -lmingw32 -lgcc -lgcc_eh -lmoldname -lmingwex -lmsvcrt -ladvapi32 -lshell32 -luser32 -lkernel32 -lmingw32 -lgcc -lgcc_eh -lmoldname -lmingwex -lmsvcrt -lkernel32 /usr/lib/gcc/x86_64-w64-mingw32/13-win32/crtend.o "},
    Expected{.system = &mingw_debian,
             .command = "clang++ x.cc -static",
             .link = "/usr/x86_64-w64-mingw32/lib/crt2.o /usr/lib/gcc/x86_64-w64-mingw32/13-win32/crtbegin.o OBJECT -lstdc++ --start-group -lmingw32 -lgcc -lgcc_eh -lmoldname -lmingwex -lmsvcrt -ladvapi32 -lshell32 -luser32 -lkernel32 --end-group /usr/lib/gcc/x86_64-w64-mingw32/13-win32/crtend.o "}});

#endif
