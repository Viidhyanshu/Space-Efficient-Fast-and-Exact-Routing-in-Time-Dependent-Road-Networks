# Multi-stage Dockerfile for RouteWise C++20 CATCHUp Routing Engine
FROM ubuntu:24.04 AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ \
    make \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY Makefile ./
COPY include ./include
COPY src ./src

RUN make CXX=g++ clean && make CXX=g++ bin/routing_engine

FROM ubuntu:24.04 AS runtime

RUN apt-get update && apt-get install -y --no-install-recommends \
    libstdc++6 \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/* \
    && useradd -r -u 10001 -s /usr/sbin/nologin routewise

WORKDIR /app
COPY --from=builder /app/bin/routing_engine ./bin/routing_engine
COPY data/bengaluru_central.graph ./data/bengaluru_central.graph

RUN chown -R routewise:routewise /app
USER routewise

ENV PORT=8080
ENV BIND_ADDR=127.0.0.1
ENV GRAPH_PATH=data/bengaluru_central.graph

EXPOSE 8080

CMD ["sh", "-c", "./bin/routing_engine --port ${PORT} --graph ${GRAPH_PATH}"]
