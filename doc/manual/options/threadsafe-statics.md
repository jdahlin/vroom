# Local static variables: `-fno-threadsafe-statics`

C++ promises that a `static` variable inside a function is initialized once, even if two threads call the function at the same moment. The compiler adds a lock for that:

```cpp
Config &config() {
  static Config instance = load_config();
  return instance;
}
```

`-fno-threadsafe-statics` leaves out the lock. The code gets a bit smaller, and you no longer need the library functions behind it, which matters mostly on systems without a C++ library.

If two threads can reach the function first, don't use it. Both may then initialize the variable.
