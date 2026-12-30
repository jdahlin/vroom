# Stack protector: `-fstack-protector`

`-fstack-protector` stops a program when something has written past the end of an array on the stack. Without it, the program carries on with damaged data, and an attacker can sometimes use that to take control of it.

The function below copies a name into eight bytes without checking that it fits:

```cpp
#include <cstdio>
#include <cstring>

void greet(const char *name) {
  char buffer[8];
  std::strcpy(buffer, name);
  std::printf("Hello, %s\n", buffer);
}

int main(int argc, char **argv) {
  greet(argc > 1 ? argv[1] : "you");
}
```

With the option, a long name ends the program before `greet` returns:

```console
$ v++ -O2 -fstack-protector greet.cpp -o greet
$ ./greet you
Hello, you
$ ./greet "someone with a long name"
*** stack smashing detected ***: terminated
```

The compiler puts a secret value between the function's arrays and its return address, and checks it when the function returns. An overflow that reaches the return address has to change that value on the way.

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/stack-protector.svg"
</figure>

The check catches the damage after it has happened, so treat it as a safety net. The bug here is still `strcpy`, and the fix is to use `std::string`.

## Choose how much to protect

Each check costs a few instructions per call, so there are three levels:

| Option | Functions it protects |
| --- | --- |
| `-fstack-protector` | those with a character array of eight bytes or more |
| `-fstack-protector-strong` | those with any array, or a local variable whose address is taken |
| `-fstack-protector-all` | all of them |

`-fstack-protector-strong` is the usual choice for software you ship. The protector is off unless you ask for it, and `-fno-stack-protector` turns it off again.
