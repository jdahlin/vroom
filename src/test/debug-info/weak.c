/* A weak function and an ordinary one.  The debug information's addresses of both
 * (low_pc, the unit's ranges, line rows) must relocate against a section or a local
 * label: a weak or COMDAT symbol may be taken from another object at link time,
 * and a range from one copy's start to this copy's end then spans other files'
 * code (Stockfish: 14% of the cycles at no line). */
__attribute__((weak)) int chosen_elsewhere(int x)
{
	return x * 3 + 1;
}

int kept_here(int x)
{
	return chosen_elsewhere(x) - 2;
}
