module;
#include "values.h"
module list:node;
extern "C++" { struct Node { int value; Node *next; int most() const { return larger(value, limit()); } }; }
inline Node *first = nullptr;
int shown(const Node &node) { return node.value; }
