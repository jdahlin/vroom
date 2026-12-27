/*
 * usage.h: what vlink answers to --version and --help, and v++ to
 * -Wl,--version and -Wl,--help without an input.  Build systems read both:
 * the kernel takes the word after "LLD", WebKit and others look for the
 * options they would use in the help.
 */
#ifndef VCC_LD_USAGE_H
#define VCC_LD_USAGE_H

namespace ld
{

inline constexpr const char *version_text =
    "vld (vroom) LLD 23.1.4 (compatible with GNU linkers)\n";

inline constexpr const char *help_text =
    R"(USAGE: vlink [options] file...

OPTIONS:
  --as-needed             Only set DT_NEEDED for shared libraries if used
  --no-as-needed          Always set DT_NEEDED for shared libraries
  -Bdynamic               Link against shared libraries
  -Bstatic                Do not link against shared libraries
  -Bsymbolic              Bind references to global symbols locally
  -Bsymbolic-functions    Bind references to global functions locally
  -Bno-symbolic           Do not bind references to global symbols locally
  --build-id=<value>      Generate a build ID note
  --disable-new-dtags     Emit DT_RPATH
  --enable-new-dtags      Emit DT_RUNPATH
  --discard-all           Delete all local symbols
  --discard-locals        Delete temporary local symbols
  --dynamic-linker=<path> Which dynamic linker to use
  --no-dynamic-linker     Inhibit output of an .interp section
  --dynamic-list=<file>   Read a list of dynamic symbols
  --eh-frame-hdr          Request creation of the .eh_frame_hdr section
  --end-group             End a group (which changes nothing here)
  --start-group           Begin a group (which changes nothing here)
  --entry=<name>          Name of the entry point symbol
  --error-limit=<n>       Errors to print before stopping (0: no limit)
  --export-dynamic        Put symbols in the dynamic symbol table
  --no-export-dynamic     Do not put symbols in the dynamic symbol table
  --fatal-warnings        Treat warnings as errors
  --gc-sections           Enable garbage collection of unused sections
  --no-gc-sections        Disable garbage collection of unused sections
  --print-gc-sections     List removed unused sections
  --hash-style=<value>    Hash style: sysv, gnu or both
  -L <dir>                Add a directory to the library search path
  -l <name>               Root name of a library to use
  -m <emulation>          Set the target emulation
  -Map=<file>             Print a link map to the file
  -n                      Do not page align sections
  --no-relax              Disable target-specific relaxations
  --no-undefined          Report unresolved symbols in a shared library too
  -o <path>               Path to the output file
  --orphan-handling=<v>   How sections the script does not name are placed
  -pie                    Create a position independent executable
  -no-pie                 Do not create a position independent executable
  -r                      Create a relocatable object file
  -rpath=<dir>            Add a DT_RUNPATH to the output
  -shared                 Build a shared object
  -soname=<name>          Set DT_SONAME
  --strip-debug           Strip debugging information
  -T <file>               Read a linker script
  --threads=<n>           Number of threads
  --version               Display the version number
  --version-script=<file> Read a version script
  --whole-archive         Force load of all members in a static library
  --no-whole-archive      Do not force load all members (default)
  -z <option>             Linker option extensions: defs, lazy, max-page-size,
                          nodefaultlib, noexecstack, norelro, notext, now, ...

vlink: supported targets: elf
)";

} // namespace ld

#endif
