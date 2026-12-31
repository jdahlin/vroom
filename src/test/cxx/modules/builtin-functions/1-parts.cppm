// a builtin's function (frontend/builtin-bodies.h) is every unit's: the imported one's, its private fragment's and the importer's
export module parts;
export inline int noted(int x) { return __builtin_annotation(x, "imported"); }
export template<class T> T same(T x) { return __builtin_annotation(x, "a template"); }
export unsigned long long hidden(void *p);
module :private;
unsigned long long hidden(void *p) { return __builtin_extend_pointer(p); }
