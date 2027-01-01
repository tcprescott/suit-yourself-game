# The server for online matches, without Cloudflare. Build it from the top folder of the repository:
#   docker build -f server/Dockerfile -t suit-yourself-server .
FROM ubuntu:24.04 AS build
RUN apt-get update && apt-get install -y --no-install-recommends g++ cmake ninja-build
WORKDIR /src
COPY libs/netplay libs/netplay
COPY relay/public relay/public
COPY server/inbox server/inbox
RUN cmake -S libs/netplay -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DNETPLAY_TESTS=OFF "-DCMAKE_EXE_LINKER_FLAGS=-static -s" \
 && cmake --build /build --target roomserver

FROM scratch
COPY --from=build /build/roomserver /roomserver
COPY LICENSE /LICENSE
USER 65534:65534
EXPOSE 24517
ENTRYPOINT ["/roomserver"]
