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

RUN rm -rf build-demo \
    && cmake -S . -B build-demo \
        -DBUILD_DEMO_APPS=ON \
        -DBUILD_EXAMPLES=OFF \
        -DLIBURINGWEB_BUILD_TESTS=OFF \
    && cmake --build build-demo -j4

ENV PATH="/app/build-demo/bin:${PATH}"

CMD ["/bin/bash"]
