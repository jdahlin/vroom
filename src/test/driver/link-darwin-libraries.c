/* `v++ link-darwin-libraries.c -lz -framework Cocoa -o x`: a library and a framework of the SDK by their .tbd stubs
   (Cocoa re-exports AppKit, which is in a file of its own), and ld64's names of a section's bounds. */
#include <CoreFoundation/CFString.h>
#include <zlib.h>

extern int NSApplicationLoad(void);
extern const char text_start[] __asm("section$start$__TEXT$__text");
extern const char text_end[] __asm("section$end$__TEXT$__text");

int main(void)
{
    if (zlibVersion()[0] != '1')
        return 1;
    CFStringRef text =
        CFStringCreateWithCString(0, "hello", kCFStringEncodingUTF8);
    if (CFStringGetLength(text) != 5)
        return 2;
    CFRelease(text);
    if (!NSApplicationLoad)
        return 3;
    const char *here = (const char *)main;
    if (here < text_start || here >= text_end)
        return 4;
    return 0;
}
