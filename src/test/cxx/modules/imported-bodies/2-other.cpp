import parts;
int &other() { counter()++; return counter(); }
int other_closed() { return closed(5); }
