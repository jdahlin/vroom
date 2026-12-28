// shared: a base class that brings nothing
struct Bare {
};
struct Related : Bare {
};
int own(Related *p) { return asks_related(p); }
