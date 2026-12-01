// [expr.const]: taking the address of a function template specialization whose
// template argument is nested inside a lambda (an unnamed closure type) in a
// constant expression (libc++ std::function's __policy table).

template <typename T>
int invoke(void* p) {
    return (*static_cast<T*>(p))();
}

struct Policy {
    int (*fn)(void*);
};

template <typename Fun>
const Policy* make_policy() {
    static constexpr Policy p = {&invoke<Fun>};
    return &p;
}

int main() {
    auto outer = []() {
        auto inner = []() { return 42; };
        const Policy* p = make_policy<decltype(inner)>();
        return p->fn(&inner);
    };
    return outer() == 42 ? 0 : 1;
}
