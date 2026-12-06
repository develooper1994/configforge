# ClusterFuzzLite's builder: the OSS-Fuzz base image, with this
# repository at $SRC/configforge and build.sh beside it. The image is pinned by
# digest (OpenSSF Scorecard, PinnedDependencies); `latest` of 2026-11-24.
FROM gcr.io/oss-fuzz-base/base-builder@sha256:ef1a4280f887012c6ddd016b51e4452455902aacb2bb0f5d33ff03b9f17be0dd
RUN apt-get update && apt-get install -y --no-install-recommends cmake
COPY . $SRC/configforge
WORKDIR $SRC/configforge
COPY .clusterfuzzlite/build.sh $SRC/
