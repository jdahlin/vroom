export module log;
export int events[8];
export int count = 0;
export int note(int n) { events[count++] = n; return n; }
