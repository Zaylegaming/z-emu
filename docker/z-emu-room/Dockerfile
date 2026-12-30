# This Dockerfile assumes that it is being built from the project root directory, e.g.:
# $ docker build -f docker/z-emu-room/Dockerfile -t z-emu-room .

# --- Builder ----------------
FROM opensauce04/azahar-build-environment:latest AS builder

RUN mkdir /var/z-emu-src/
COPY ./ /var/z-emu-src/

RUN mkdir ./builddir/
WORKDIR ./builddir/
RUN cmake /var/z-emu-src -G Ninja \
                          -DENABLE_QT=OFF \
                          -DENABLE_GDBSTUB=OFF \
                          -DENABLE_TESTS=OFF \
                          -DENABLE_ROOM=ON \
                          -DENABLE_ROOM_STANDALONE=ON
RUN ninja
RUN mv ./bin/Release/z-emu-room /usr/local/bin/

# --- Final ------------------
FROM debian:trixie AS final

RUN apt-get update && apt-get -y full-upgrade
RUN apt-get install -y iputils-ping net-tools

COPY --from=builder /usr/local/bin/z-emu-room /usr/local/bin/z-emu-room
