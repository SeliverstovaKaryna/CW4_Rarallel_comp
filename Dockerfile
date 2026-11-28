FROM ubuntu:24.04 AS builder

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y \
    build-essential \
    cmake \
    git \
    libasio-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY CMakeLists.txt .
COPY Src ./Src

RUN mkdir -p build && cd build \
    && cmake .. \
    && cmake --build . -j$(nproc)

FROM ubuntu:24.04

WORKDIR /app
COPY --from=builder /app/build/Bin/search_server /app/search_server
COPY --from=builder /app/build/Bin/search /app/search
COPY Web /app/Web

ENV SERVER_PORT=8080
ENV DATA_DIR=/data
ENV WEB_DIR=/app/Web
ENV OLLAMA_HOST=ollama
ENV OLLAMA_PORT=11434
ENV OLLAMA_MODEL=llama3.2:1b

EXPOSE 8080
CMD ["/app/search_server"]