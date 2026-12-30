# Spelling suggestions: `-fno-spell-checking`

When you use a name that doesn't exist, `v++` looks for one that's spelled almost the same and suggests it. `-fno-spell-checking` turns that off, and `-fspell-checking-limit=N` stops after `N` suggestions.

There's little reason to turn it off by hand. Scripts that compile broken code on purpose do it to get the same messages every time.

Suggestions are for C only at the moment. A misspelled name in C++ gives an error without one.
