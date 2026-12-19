# OSS-Fuzz's builder: the base image, with the repository cloned to
# $SRC/configforge and build.sh beside it.
# The Ubuntu 24.04 builder (base_os_version in project.yaml names the same
# one), pinned to the digest its ubuntu-24-04 tag had on 2026-12-12.
FROM gcr.io/oss-fuzz-base/base-builder:ubuntu-24-04@sha256:e96426c2bc4ae3ed9052ee49fbe6e00dae56e5be0b2b272282bf9d36723dcb52
RUN apt-get update && apt-get install -y cmake
RUN git clone --depth 1 https://github.com/develooper1994/configforge $SRC/configforge
WORKDIR $SRC/configforge
COPY build.sh $SRC/
