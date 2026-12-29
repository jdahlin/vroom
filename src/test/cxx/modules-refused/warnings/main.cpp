// modules-flags: -Wold-style-cast
// the warnings of an imported unit's text are its own compile's: not again here, this file's are
import w;
int main() { return cast(1.5) + cast_of(2.5) - (int)3.5; }
