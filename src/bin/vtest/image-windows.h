#ifndef VCC_BIN_VTEST_IMAGE_WINDOWS_H
#define VCC_BIN_VTEST_IMAGE_WINDOWS_H
/*
 * Running a built PE image inside vtest's own process, as the ELF loader does on Linux: a process
 * per test is what makes Windows runs slow (process creation, the loader, Defender).
 *
 * The image is mapped by Windows' own loader (LoadLibrary accepts an executable that has base
 * relocations, which vlink writes), so imports, exception tables, thread-local storage and C++
 * exceptions work as in a process.  Its entry point, the CRT's start-up, runs on a thread of its
 * own with the image's stack size; what ends a process (exit, _exit, abort, ExitProcess, an
 * unhandled exception) is turned, by patching the image's import table, into the end of that
 * thread, with the same exit code.  Standard input, output and error are whatever file descriptors
 * 0 to 2 of this process are (the C runtime is the shared DLL, one for vtest and the image).
 */

namespace vtest_windows
{

enum class ImageResult {
    NotRun, /* could not be loaded or patched here: run it as a process */
    Exited, /* *code is the exit status (an exception's code when the program crashed) */
    TimedOut,
};

/* argv[argc] is null; timeout in milliseconds, 0 for none */
ImageResult image_run(const char *path, int argc, char **argv, int timeout,
                      int *code);

} // namespace vtest_windows

#endif
