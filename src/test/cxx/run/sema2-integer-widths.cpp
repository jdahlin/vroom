/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: objects of each integer width and signedness, static and
   automatic, with constant initializers converted to their types
   ([conv.integral]/3).  The exit status follows one chain: an unsigned
   long through locals and parameters of each narrower type down to
   signed char and back to int (7 only if every conversion keeps it);
   the other statics are read into locals of their types, which the
   exit status does not see (no operator combines two values yet). */
signed char static_schar = 263;            /* 7 */
short static_short = 65543;                /* 7 */
unsigned short static_ushort = 65543;      /* 7 */
unsigned static_uint = 4294967303;         /* 7 */
long static_long = 7;
unsigned long static_ulong = 7;
int from_schar(signed char v)
{
    return v;
}
signed char to_schar(short v)
{
    return v;
}
short to_short(unsigned short v)
{
    return v;
}
unsigned short to_ushort(unsigned v)
{
    return v;
}
unsigned to_uint(long v)
{
    return v;
}
long to_long(unsigned long v)
{
    return v;
}
int main()
{
    short local_short = static_short;
    unsigned short local_ushort = static_ushort;
    unsigned local_uint = static_uint;
    long local_long = static_long;
    unsigned long local_ulong = static_ulong;
    signed char local_schar = static_schar;
    return from_schar(to_schar(to_short(to_ushort(to_uint(to_long(
        local_ulong))))));
}
