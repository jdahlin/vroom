/*
 * initializer-section.h: the sections of the initializers that Microsoft's
 * run-time library calls before main.
 */
#pragma once
#include <array>
#include <stdio.h>

namespace codegen
{

/* the section of the initializers of `priority` (0: none asked for), which
   the linker sorts by name between .CRT$XCA and .CRT$XCZ.  [impl.clang]: 200
   and 400 are where cl puts #pragma init_seg(compiler) and (lib) */
inline std::array<char, 24> initializer_section(unsigned priority)
{
    std::array<char, 24> made{".CRT$XCU"};
    if (!priority)
        return made;
    char letter = 'T';
    if (priority < 200)
        letter = 'A';
    else if (priority < 400)
        letter = 'C';
    else if (priority == 400)
        letter = 'L';
    if (priority == 200 || priority == 400)
        (void)snprintf(made.data(), made.size(), ".CRT$XC%c", letter);
    else
        (void)snprintf(made.data(), made.size(), ".CRT$XC%c%05u", letter,
                       priority);
    return made;
}

} // namespace codegen
