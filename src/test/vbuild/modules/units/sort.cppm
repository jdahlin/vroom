module list:sort;
import :node;
template <class T> void ordered(T *&from) { while (from && from->next && from->value > from->next->value) from = from->next; }
