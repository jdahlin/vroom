# The premerge jobs' container (.github/workflows/ci-image.yml publishes it as
# ghcr.io/jdahlin/vroom-ci:TAG-VARIANT, TAG from ci/image-tag.sh): Debian 13
# with what ci/setup-debian.sh installs, so that a job pulls one image instead
# of installing from apt.llvm.org and Debian every run.
#
#   docker build -f ci/Dockerfile .                          base (arm64 or amd64)
#   docker build -f ci/Dockerfile --build-arg VARIANT=win64 .   + Wine, llvm-mingw (amd64)
#
# In the image setup-debian.sh finds /etc/vroom-ci-image and only does its
# per-job part (exports, work/llvm-mingw link, toolfp).
FROM debian:trixie
ARG VARIANT=base
COPY ci/setup-debian.sh /opt/vroom-ci/ci/setup-debian.sh
COPY bench/fetch-testsuites.sh /opt/vroom-ci/bench/fetch-testsuites.sh
RUN set -eu; \
    if [ "$VARIANT" = base ]; then a=; else a=$VARIANT; fi; \
    cd /opt/vroom-ci && sh ci/setup-debian.sh $a; \
    rm -f work/llvm-mingw/*.tar.xz; \
    apt-get clean; rm -rf /var/lib/apt/lists/*; \
    echo "$VARIANT" > /etc/vroom-ci-image
