namespace N { inline namespace I { enum E : int; } } enum N::E : int { x };
int v = N::x;
