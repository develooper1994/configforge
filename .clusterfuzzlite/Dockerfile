# ClusterFuzzLite's builder: the OSS-Fuzz base image, with this
# repository at $SRC/configforge and build.sh beside it. The image is pinned by
# digest (OpenSSF Scorecard, PinnedDependencies); `latest` of 2026-11-24.
FROM gcr.io/oss-fuzz-base/base-builder@sha256:a8afac76d8d4c0a9df880108400a35421ba02a94fe6fe8bd6a11ce17bad5600f
RUN apt-get update && apt-get install -y --no-install-recommends cmake
COPY . $SRC/configforge
WORKDIR $SRC/configforge
COPY .clusterfuzzlite/build.sh $SRC/
