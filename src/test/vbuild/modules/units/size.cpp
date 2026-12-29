/* no header, and a name that the partition has too */
module list;
import :node;
namespace { int shown(int n) { return n; } }
int size() { int n = 0; for (Node *at = first; at; at = at->next) n += at->most() ? shown(1) : shown(*at); return n; }
