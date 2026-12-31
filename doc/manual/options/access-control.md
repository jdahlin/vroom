# Ignore `private`: `-fno-access-control`

`-fno-access-control` lets any code use private and protected members. It's meant for tests that need to look inside a class.

```cpp
class Account {
  int balance = 0;
};

int peek(Account &account) {
  return account.balance;
}
```

This is normally an error. With the option it compiles.

Keep it to test files. It doesn't change the layout of a class or the names of functions, so a test compiled with it can link with code compiled without.
