enum E { a = 1 }; static_assert(sizeof(E) <= sizeof(int));
enum G { g = 0x100000000ll }; static_assert(sizeof(G) == 8);
enum H { h = -1 }; static_assert((__underlying_type(H))-1 < 0);
