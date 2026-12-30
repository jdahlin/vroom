# Floating-point settings together: `-ffp-model`

`-ffp-model` sets a group of floating-point options with one word, so that you don't have to know each of them.

| Model | What you get |
| --- | --- |
| `precise` | results that follow the standard; this is the default |
| `strict` | also code that changes the rounding mode or looks at floating-point errors; see [Floating-point environment](fp-environment.md) |
| `fast` | shortcuts that keep NaN and infinity working |
| `aggressive` | all of [`-ffast-math`](fast-math.md) |

If you give one of the single options after it, that one is changed and the rest of the model stays.

What `v++` does with each setting is on the pages of those options. In short, `strict` works in C, and `fast` gains you little yet.
