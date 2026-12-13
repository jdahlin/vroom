void f()
{
    auto a = nullptr;
    auto b = decltype(nullptr)();
    using T = std::nullptr_t;
    const char *s = R"(
/*
)"; auto p = nullptr;
    auto n = 1'000; auto q = nullptr;
    char c = 'a'; // nullptr
    auto t = "nullptr";
    auto u = R"x(a)" )x" + nullptr;
    /* nullptr */ auto z = nullptr;
}
