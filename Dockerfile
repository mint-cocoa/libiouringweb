FROM node:20-bookworm-slim AS frontend-build

WORKDIR /app

COPY standalone-frontend/package.json standalone-frontend/package-lock.json /app/standalone-frontend/
RUN cd /app/standalone-frontend && npm ci

COPY . /app
RUN cd /app/standalone-frontend && npm run build

FROM ubuntu:24.04

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        ca-certificates \
        cmake \
        g++ \
        git \
        make \
        pkg-config \
        liburing-dev \
        libssl-dev \
        wget \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY . /app
COPY --from=frontend-build /app/apps/edge/public /app/apps/edge/public

RUN rm -rf build-demo \
    && cmake -S . -B build-demo \
        -DBUILD_DEMO_APPS=ON \
        -DBUILD_EXAMPLES=OFF \
        -DLIBURINGWEB_BUILD_TESTS=OFF \
    && cmake --build build-demo -j4

ENV PATH="/app/build-demo/bin:${PATH}"

CMD ["/bin/bash"]
