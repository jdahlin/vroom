# Static programs: `-static`

`-static` puts every library inside the program. The file then runs on any Linux system with the same processor, whatever is installed there.

```console
$ v++ hello.cpp -o hello
$ v++ -static hello.cpp -o hello-static
$ ls -l hello hello-static
-rwxr-xr-x 1 ada ada    6160 hello
-rwxr-xr-x 1 ada ada 2458152 hello-static
```

The program is larger, and you have to build it again to get a security fix in a library. With glibc, functions that look up users or host names may still need files from the system. If that's a problem, use musl.

To include only the C++ library, which is the part most likely to be too old on another system, use these instead:

```sh
v++ -static-libstdc++ -static-libgcc hello.cpp -o hello
```

`-static-pie` would load a static program at a random address. It isn't implemented, and gives an error.
