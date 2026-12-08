// A handler of a try block that allocated a variable length array runs with
// that storage released: the landing pad restores the stack pointer, as the
// block's normal end does.
// ROW: none
// TARGETS: x64 a64
// FLAGS: -fvir-cxx=only -fexceptions
// COUNT: _Z7handledi: stackrestore: 2
void use(char *);
void handled(int n)
{
    try {
        char bytes[n];
        use(bytes);
    } catch (...) {
    }
}
