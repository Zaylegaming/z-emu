#!/bin/bash -ex

GITREV="`git show -s --format='%h'`" || true

if [ "$GITHUB_REF_TYPE" = "tag" ]; then
    TAG_NAME=$GITHUB_REF_NAME
elif [[ -n $GITREV ]]; then
    TAG_NAME=$GITREV
else
    TAG_NAME=unknown
fi

echo "Tag name is: $TAG_NAME"

docker build --no-cache -f docker/z-emu-room/Dockerfile -t z-emu-room:$TAG_NAME .
mkdir -p build
FILENAME="z-emu-room-$TARGET-$TAG_NAME.dockerimage"
docker save z-emu-room:$TAG_NAME > build/$FILENAME

echo "DOCKER_IMAGE_PATH=artifacts/$FILENAME" >> $GITHUB_ENV
