// [ext:gnu_attributes] init_priority(N): the dynamic initialization of
// namespace-scope objects runs by priority, a smaller number first, before the
// objects without one, whatever their order in the translation unit (libc++'s
// memory_resource.cpp uses the reserved 100 in a system header).
static int log_[8];
static int count;
struct Note {
    explicit Note(int v) { log_[count++] = v; }
    ~Note() {}
};
Note unprioritized(1);
Note late __attribute__((init_priority(300)))(2);
Note early __attribute__((init_priority(200)))(3);
static Note same_first __attribute__((init_priority(300)))(4);
Note __attribute__((init_priority(150))) first(5);
int main() {
    int expected[] = {5, 3, 2, 4, 1};
    if (count != 5)
        return 1;
    for (int i = 0; i < 5; i++)
        if (log_[i] != expected[i])
            return 2 + i;
    return 0;
}
