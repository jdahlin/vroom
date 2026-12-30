# Explain a message: `--explain`

`--explain=ID` prints a longer description of a message, with an example of the mistake and a fix. To find the ID, compile with `-fdiagnostics-show-id`, which puts it in brackets at the end of each message.

```sh
v++ -x c -c main.c -fdiagnostics-show-id
v++ --explain=err_expected
```

`--explain=` without an ID lists those that have a description. There are 12 so far, all for C. Most C++ errors have the ID `vcc_diag`, which has none. The label at the end of a C++ error, such as `[expr.ass]`, names the section of the C++ standard behind it, and you can look that up on [eel.is/c++draft](https://eel.is/c++draft/).
