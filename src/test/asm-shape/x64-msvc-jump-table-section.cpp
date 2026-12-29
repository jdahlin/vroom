/* On Windows the jump table of an inline function is in a section associated with the function's, which
 * is dropped with it.
 *
 * Why: the table's words are relocations against the function's section; where the linker keeps another
 * object's copy they refer to nothing.  link.exe takes it, lld-link refuses the object.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O1
 * MATCH: "?plain@@YAHH@Z": \t\.pushsection\t\.rdata,"dr"\n
 * MATCH: "?linked@@YAHH@Z": \t\.pushsection\t\.rdata,"dr",associative,"\?linked@@YAHH@Z"\n
 */
int one(int);
int two(int);
int plain(int x)
{
    switch (x) {
    case 0: return one(1);
    case 1: return two(2);
    case 2: return one(5);
    case 3: return two(7);
    case 4: return one(9);
    case 5: return two(1);
    case 6: return two(99);
    }
    return 0;
}
inline int linked(int x)
{
    switch (x) {
    case 0: return two(1);
    case 1: return one(2);
    case 2: return two(5);
    case 3: return one(7);
    case 4: return two(9);
    case 5: return one(1);
    case 6: return one(99);
    }
    return 0;
}
int (*kept)(int) = linked;
