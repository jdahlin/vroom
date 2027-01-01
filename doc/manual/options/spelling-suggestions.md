# Spelling suggestions: `-fno-spell-checking`

When you use a name that doesn't exist, `v++` looks for one that's spelled almost the same and suggests it. `-fno-spell-checking` turns that off, and `-fspell-checking-limit=N` stops after `N` suggestions.

There's little reason to turn it off by hand. Scripts that compile broken code on purpose do it to get the same messages every time.

You get no suggestion when two names are equally close. In C++ there's also none for a member after `.` or `->`.

For a name from the C library, such as `puts`, `v++` says which header to include instead. `-fno-spell-checking` doesn't turn that off.
