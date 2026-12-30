# Threads: `-pthread`

`-pthread` compiles and links a program that uses threads.

```sh
v++ -pthread server.cpp -o server
```

With glibc 2.34 or later, threads are a part of the C library and programs link without it. Use it anyway. Older systems need it, and it defines the macro `_REENTRANT`, which some headers look at.
