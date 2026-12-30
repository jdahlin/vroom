/* A checked call that checks nothing is the plain one on Windows too, whose library has no
 * __memmove_chk, with the arguments in the registers of Microsoft's convention.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O1
 * MATCH: moved: \t(?:callq|jmp)\tmemmove\n
 * NO-MATCH: moved: %[re](?:di|si)
 */
template <int size> void *move(void *to, const void *from)
{
    return __builtin___memmove_chk(to, from, size, __builtin_object_size(to, 0));
}
extern "C" void *moved(int, void *to, const void *from)
{
    return move<200>(to, from);
}
