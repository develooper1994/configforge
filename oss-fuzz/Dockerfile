# OSS-Fuzz's builder: the base image, with the repository cloned to
# $SRC/configforge and build.sh beside it.
FROM gcr.io/oss-fuzz-base/base-builder@sha256:8954f7ece3f9e0731a748ffd91ee966bc032b3340725e773aef3d7e82eb5d8b6
RUN apt-get update && apt-get install -y cmake
RUN git clone --depth 1 https://github.com/develooper1994/configforge $SRC/configforge
WORKDIR $SRC/configforge
COPY build.sh $SRC/
