FROM debian:bookworm-slim

RUN apt-get update \
 && apt-get install -y --no-install-recommends gcc make libc6-dev python3 \
 && rm -rf /var/lib/apt/lists/* \
 && useradd --system --create-home app

WORKDIR /app

COPY Makefile ./
COPY src ./src
RUN make

COPY server ./server
COPY web ./web
COPY seed ./seed

RUN chown -R app:app /app

USER app
ENV PORT=10000
ENV ATM_DATA_DIR=/app/data
EXPOSE 10000

CMD ["sh", "-c", "mkdir -p /app/data && [ -n \"$(ls -A /app/data 2>/dev/null)\" ] || cp /app/seed/*.dat /app/data/; exec python3 server/server.py"]
