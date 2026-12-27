//% flags -fblocks -std=c++20
/* __builtin_classify_type of a block pointer is no_type_class, -1 as an int */
int (^block)();
static_assert(__builtin_classify_type(block) == -1);
static_assert(__builtin_classify_type(block) < 0);
int main() { return 0; }
