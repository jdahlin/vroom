**1**
Intro.
**2**
The operands shall be arithmetic. Otherwise the program is ill-formed. [*Note 1*: A note that shall be ignored. — *end note*]

```bnf
additive-expression:
    multiplicative-expression
    additive-expression '+' multiplicative-expression
    additive-expression '-' multiplicative-expression
```

**3**
Another paragraph, ill-formed if the type is void.
