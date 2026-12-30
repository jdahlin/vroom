# Shared data used without its lock: `-Wthread-safety`

`v++` can check that you hold the right lock whenever you use shared data. You say which lock protects what, and it follows each function from start to end.

```cpp
struct __attribute__((capability("mutex"))) Mutex {
  void lock() __attribute__((acquire_capability()));
  void unlock() __attribute__((release_capability()));
};

Mutex mutex;
int balance __attribute__((guarded_by(mutex)));

void deposit(int amount) { balance += amount; }
```

```console
$ v++ -Wthread-safety -c account.cpp
account.cpp:9:28: warning: writing variable 'balance' requires holding mutex 'mutex' exclusively [-Wthread-safety-analysis]
    9 | void deposit(int amount) { balance += amount; }
      |                            ^
1 warning generated.
```

`guarded_by` says that `balance` belongs to `mutex`. `deposit` changes it without the lock, so two deposits at the same time can lose one of them. Take the lock:

```cpp
struct __attribute__((capability("mutex"))) Mutex {
  void lock() __attribute__((acquire_capability()));
  void unlock() __attribute__((release_capability()));
};

Mutex mutex;
int balance __attribute__((guarded_by(mutex)));

void deposit(int amount) {
  mutex.lock();
  balance += amount;
  mutex.unlock();
}
```

It also reports a lock that you take twice, one that you release without holding it, and one that you still hold when the function ends.

`requires_capability(mutex)` on a function says that its caller has to hold the lock. The attributes only affect these warnings, and never the program.

`-Wthread-safety` turns on the whole check, and `-Wthread-safety-analysis` is the name you see in the messages. The attributes are the same as in clang, so [clang's description](https://clang.llvm.org/docs/ThreadSafetyAnalysis.html) applies here too.

## Turn it on or off

It's off by default, and `-Wall` doesn't include it. `-Wthread-safety` turns it on. `-Wno-thread-safety` turns it off.
