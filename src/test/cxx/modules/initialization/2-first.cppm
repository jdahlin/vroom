export module first;
import log;
export int a = note(1);
export inline int shared = note(2);
struct Guard { int n; Guard(int n) : n(note(n)) {} };
Guard kept(3);
