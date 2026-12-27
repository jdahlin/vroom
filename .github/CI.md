# .github: CI

`workflows/`: `premerge.yml` runs one reusable workflow per target (`arm64.yml`, `x86.yml`, `musl.yml`, `macos.yml`, `windows.yml`, `msvc.yml`; `win64.yml` is manual); `nightly.yml` runs random tests and builds and tests the projects of `packages/tests.cmake`, at 03:07 in Stockholm; `ci-image.yml` publishes the container image.
`ci/`: the image's Dockerfiles and the setup scripts. The commands the jobs run are in `src/ci-tests.cmake`.
