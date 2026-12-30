# `compact`

`compact` renumbers the values after other passes have removed instructions. It changes no code, and it's off unless you ask for it with `-fvir-passes=+compact`. It's there for testing VIR itself.

## When it runs

It runs at no level by default. It works for every architecture.

## Source

The pass is in [`src/vir/compact.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/compact.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/compact`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/compact).
