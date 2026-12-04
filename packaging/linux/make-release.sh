#!/bin/sh
# Builds the Linux release in an Ubuntu 24.04 container and packs
#   dist/Web-Sampler-<version>-linux.tar.gz   (a "Web Sampler" folder: the app, READ ME FIRST.txt,
#                                              and empty Clips, Downloads, Logs, and Saves)
# Run on a Linux machine with Docker, from the repository root:  sh packaging/linux/make-release.sh
set -eu
root=$(pwd)
version=$(sed -n 's/^project(Bug VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
test -n "$version"

docker build -t websampler-build -f packaging/linux/Dockerfile packaging/linux
docker run --rm -v "$root:/src" --user "$(id -u):$(id -g)" websampler-build \
    sh -c 'cmake -S /src -B /src/build-linux -DCMAKE_BUILD_TYPE=Release && cmake --build /src/build-linux --target Bug -j"$(nproc)"'

stage=$(mktemp -d)
folder="$stage/Web Sampler"
mkdir -p "$folder/Clips" "$folder/Downloads" "$folder/Logs" "$folder/Saves"
cp "build-linux/Bug_artefacts/Release/Web Sampler" "$folder/"
strip "$folder/Web Sampler"
cp "packaging/linux/READ ME FIRST.txt" "$folder/"
mkdir -p dist
tar -czf "dist/Web-Sampler-$version-linux.tar.gz" -C "$stage" "Web Sampler"
rm -rf "$stage"
echo "dist/Web-Sampler-$version-linux.tar.gz"
