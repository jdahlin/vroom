struct S { enum E : int; }; S s;
enum decltype(s)::E : int {};
