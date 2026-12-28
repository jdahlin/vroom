import store;
auto third = [] { return Box<long>{3}.get(); };
long call_third() { return third(); }
