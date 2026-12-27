// missed: a class whose bases were asked
struct Derived : Base {}; int own(Derived *d) { return asks_base(d); }
