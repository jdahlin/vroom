enum direction { left='l', right='r' };
void g() { direction d; d = left; d = direction::right; }
enum class altitude { high='h', low='l' };
void h() { altitude a; a = altitude::low; }
