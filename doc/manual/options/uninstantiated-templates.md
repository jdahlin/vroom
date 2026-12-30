# Check unused templates: `-fcheck-uninstantiated-templates`

`v++` saves time by checking the body of a template only when something uses it. A mistake in a template that nothing uses goes unnoticed:

```cpp
template <class T>
void f() {
  int x = undefined_name;
}
```

With `-fcheck-uninstantiated-templates`, this is an error, as in clang.

Turn it on if you write a library, where the templates are for others to use. An occasional build in CI is enough.
