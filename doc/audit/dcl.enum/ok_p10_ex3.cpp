enum color { red, yellow, green=20, blue };
color col = red; color* cp = &col;
void f() { if (*cp == blue) {} }
int i = yellow;
static_assert(blue == 21);
