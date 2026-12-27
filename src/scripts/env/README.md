# env: build environments

| Path | What |
|---|---|
| [linux/](linux/) | Dockerfile and `run.sh`, a command inside the Linux container; `vm.sh`, the same in an arm64 QEMU virtual machine on a Mac (no Docker) |
| [macos-env.sh](macos-env.sh) | source for GNU tools and `kmake` on macOS |
| [setup-macos.sh](setup-macos.sh) | kernel build setup on macOS |
| [mkconfig.sh](mkconfig.sh) | regenerates `vroom.config` |
| [host-include/](host-include/) | headers for building kernel host tools on macOS |
| [allmod.config](allmod.config) | kernel config fragment (likewise `fas1.config`, `vroom*.config`) |
