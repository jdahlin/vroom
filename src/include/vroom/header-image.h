/*
 * header-image.h: vroom's own C++ library, analysed once and kept in a file:
 * a compile of another process goes on from there.
 *
 * Purpose: what the command asks for it.  The first compile with an option set
 * makes the image; one that finds it maps it (port/image-zone.h) and begins with
 * its own source.
 * Boundary: the object and the messages are those of the compile without an
 * image.  What had none once is not tried again that day, as long as its source
 * stays as it is: a try that ends at the unit's end costs most of a compile.
 * unit-watch.h tells when a unit would be another one, which is then
 * compiled `again`, without: a unit sees no name or macro of a header that it
 * does not include.
 * Linux on x86-64 and arm64 and v++ alone; elsewhere a compile is an ordinary
 * one.
 */
#ifndef VCC_VROOM_HEADER_IMAGE_H
#define VCC_VROOM_HEADER_IMAGE_H

#include <string_view>

namespace vroom
{

struct HeaderImage {
    /* where the images are; it is made when it is not there */
    std::string_view directory;
    /* says what became of each compile (for who develops it) */
    bool is_told = false;
    /* this process was begun by `again`: the command has no image */
    bool is_missed = false;
    /* the command, from its beginning in a new process and without an image;
       does not return.  `why` is for is_told */
    void (*again)(void *context, std::string_view why) = nullptr;
    void *context = nullptr;
};

} // namespace vroom
#endif
