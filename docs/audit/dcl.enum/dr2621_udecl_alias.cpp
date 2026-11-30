enum class E { a }; using T = E; void f() { using enum T; (void)a; }
