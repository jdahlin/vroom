# Destructor called by an odd name: `-Wdtor-name`

You call a destructor with a class name in front, and the two names aren't found in the same place.

```cpp
namespace net { template <class T> struct Buffer {}; }
typedef net::Buffer<int> IntBuffer;

void destroy(net::Buffer<int> *b) { b->net::Buffer<int>::~IntBuffer(); }
```

```console
$ v++ -c pool.cpp
pool.cpp:4:59: warning: qualified destructor name only found in lexical scope; omit the qualifier to find this type name by unqualified lookup [-Wdtor-name]
    2 | typedef net::Buffer<int> IntBuffer;
      |                          - type 'net::Buffer<int>' found by destructor name lookup
    3 | 
    4 | void destroy(net::Buffer<int> *b) { b->net::Buffer<int>::~IntBuffer(); }
      |                                                           ^
pool.cpp:2:26: note: type 'net::Buffer<int>' found by destructor name lookup
1 warning generated.
```

Compilers disagree about which names are allowed here. Leave out the part in front, and they all accept it:

```cpp
namespace net { template <class T> struct Buffer {}; }
typedef net::Buffer<int> IntBuffer;

void destroy(net::Buffer<int> *b) { b->~IntBuffer(); }
```

`std::destroy_at(b)`, from `<memory>`, does the same without any name at all.

## Turn it on or off

In C++, it's on by default. `-Wno-dtor-name` turns it off.
