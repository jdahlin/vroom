# Keep the library ready: `-fstd-image`

With [`-stdlib=vroom`](cxx-library.md), `-fstd-image=DIR` keeps vroom's C++ library in memory form in the directory `DIR`, so that `v++` doesn't read its headers again for every file.

```sh
v++ -stdlib=vroom -fstd-image=build/image -O2 -c hello.cpp
```

The first compile reads all headers of the library, and writes what it knows about them to a file. That takes a little longer than usual. Later compiles load the file and go straight to your code. Add the option to all compiles of a project, and give them the same directory.

The object files and the messages are the same with and without the option. Your program still sees only the headers that it includes.

## How much it helps

It helps most in small files, where reading headers takes most of the time. A file with `<vector>` and a few other headers went from 22 to 9 ms. In a large file, most of the time goes to your own code, and you may not notice a difference.

## When a file can't use it

Sometimes your file changes what a library header means, for example with a macro that the header looks at. `v++` notices that, and compiles the file again from the start without the image. It remembers the file, and doesn't try again that day until the file changes.

To see which files don't use the image and why, add `-fstd-image-told`:

```console
$ v++ -stdlib=vroom -fstd-image=build/image -fstd-image-told -c built.cpp
image: not used: time
```

This file has `__TIME__` in it, so it's different in each compile.

## The directory

An image takes about 94 MB. Compiles with other options that matter to the library, such as `-std`, `-O`, or `-I`, get an image of their own. `v++` removes the oldest ones when the directory grows beyond 5 GiB. You can delete the directory at any time.

`v++` makes a new image when a header of the library, or `v++` itself, changes. It only uses images that belong to you and that nobody else can write to.

## Turn it off

It's off by default. `-fno-std-image` turns it off again when an earlier option turned it on.

It works on Linux, and only with `-stdlib=vroom`. Compiles with `-g`, with `-U`, or with a precompiled header don't use an image yet.
