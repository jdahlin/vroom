# .github: CI

`workflows/`: `premerge.yml` runs one reusable workflow per target (`arm64.yml`, `x86.yml`, `musl.yml`, `macos.yml`, `windows.yml`, `msvc.yml`; `win64.yml` is manual); `nightly.yml`, around 01:00 in Stockholm, builds vcc, runs every test on every target v++ makes programs for (x86-64 and arm64 Linux, arm64 macOS, x86-64 Windows, WebAssembly), random tests and the projects of `packages/tests.cmake`, and publishes it as the prerelease `nightly`; `ci-image.yml` publishes the container image.
`ci/`: the image's Dockerfiles and the setup scripts. The commands the jobs run are in `src/ci-tests.cmake`.
