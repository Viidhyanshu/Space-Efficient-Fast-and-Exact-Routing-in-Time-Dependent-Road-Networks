# Multi-stage Dockerfile for RouteWise Go API Gateway
FROM golang:1.22-alpine AS builder

WORKDIR /src
COPY go.mod ./
COPY cmd ./cmd
COPY internal ./internal

RUN CGO_ENABLED=0 GOOS=linux go build -trimpath -ldflags="-s -w" -o /out/gateway ./cmd/server

FROM alpine:3.20 AS runtime

RUN apk add --no-cache ca-certificates && adduser -D -u 10001 gateway
USER gateway
WORKDIR /app

COPY --from=builder /out/gateway ./gateway

ENV GATEWAY_ADDR=:8090
EXPOSE 8090

ENTRYPOINT ["./gateway"]
