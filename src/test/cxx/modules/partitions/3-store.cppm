export module store;
export import :types;
import :detail;
export int bill(Item i) { return total(i); }
module :private;
int never_seen;
