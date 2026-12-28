module store:detail;
import :types;
int total(const Item &i) { return i.price + tax(i.price); }
