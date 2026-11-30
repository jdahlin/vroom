enum E : int { a = sizeof(E) }; static_assert(a == 4);
