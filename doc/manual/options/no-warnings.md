# No warnings: `-w`

`-w` silences every warning. Errors still show.

It's right for code that you build but don't maintain, such as a library you've copied into your project. For your own code, turn off the one that bothers you with `-Wno-NAME`, and keep the others.

`-w` wins over `-Wall` and `-Werror`, whatever the order. If only the headers of a library are noisy, use [`-isystem`](include-directories.md) for its directory.
