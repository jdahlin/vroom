// [basic.stc.thread] an external thread_local declaration nothing uses has no wrapper
extern thread_local int missing;
extern thread_local int used_elsewhere;
int main() { return 0; }
