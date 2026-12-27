// missed: ... and what its base class's namespace has
struct Related : beside::Parent {
};
int own(Related *p) { return asks_related(p); }
