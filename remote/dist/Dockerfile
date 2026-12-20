# SPDX-License-Identifier: GPL-2.0-only
# zenith-render in a container (docs/d119-render-install.md): the Go program built in the first stage, then Debian's
# slim image with its own Firefox (ESR) and fonts, run as a user without root. Builds on any architecture Debian and
# Go have (x86-64, arm64, ...): nothing here names one. Build from the repository's remote/ folder:
#   docker build -f dist/Dockerfile -t zenith-render .
# The token: the environment variable ZENITH_RENDER_TOKEN, or the file /data/token (mounted, or made at the first
# start and printed in the log). Firefox's profile lives in /data too (a volume).
FROM golang:1.23-bookworm AS build
WORKDIR /src
COPY go.mod ./
COPY *.go ./
RUN CGO_ENABLED=0 go build -trimpath -ldflags="-s -w" -o /zenith-render .

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
        firefox-esr fonts-dejavu-core fonts-liberation2 fonts-noto-core fonts-noto-color-emoji ca-certificates \
    && rm -rf /var/lib/apt/lists/* \
    && useradd --system --create-home --home-dir /home/render --uid 10119 render \
    && mkdir /data && chown render /data
COPY --from=build /zenith-render /usr/local/bin/zenith-render
USER render
ENV ZENITH_RENDER_DATA=/data HOME=/home/render
VOLUME /data
EXPOSE 8119
HEALTHCHECK --interval=60s --timeout=10s CMD ["/usr/local/bin/zenith-render", "-ping", "127.0.0.1:8119"]
ENTRYPOINT ["/usr/local/bin/zenith-render", "-listen", "0.0.0.0:8119"]
