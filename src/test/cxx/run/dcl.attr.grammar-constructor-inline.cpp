// [ext:gnu_attributes] constructor on an inline function nothing else
// refers to: still emitted and run before main.
int ran;
__attribute__((constructor)) static inline void early() { ran += 1; }
__attribute__((used)) inline void kept() {}
__attribute__((constructor)) inline void early_external() { ran += 2; }

int main() { return ran != 3; }
