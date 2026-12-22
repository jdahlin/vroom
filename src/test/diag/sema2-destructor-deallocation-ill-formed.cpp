/* diag-vxx-flags: -fsema2 -std=c++20 -fsyntax-only */
/* [class.dtor]/16, /7: the deallocation function a virtual destructor
   calls is chosen, and checked, where the destructor is defined */
struct Deleted { virtual ~Deleted(); void operator delete(void *) = delete; };
Deleted::~Deleted() {}
struct X { void operator delete(void *); };
struct Y { void operator delete(void *); };
struct Ambiguous : X, Y { virtual ~Ambiguous() {} };
struct Unsuitable { void operator delete(void *, int); virtual ~Unsuitable() {} };
struct Private { private: void operator delete(void *); };
struct Inaccessible : Private { virtual ~Inaccessible() {} };
struct Defaulted : Private { virtual ~Defaulted() = default; };
void object() { Defaulted defaulted; }
struct Later { virtual ~Later(); void operator delete(void *) = delete; };
Later::~Later() = default;
template <class T> struct Instantiated {
    virtual ~Instantiated() {}
    void operator delete(void *) = delete;
};
void instance() { Instantiated<int> i; }
/* (no virtual destructor: nothing is chosen) */
struct Plain { ~Plain() {} void operator delete(void *) = delete; };
