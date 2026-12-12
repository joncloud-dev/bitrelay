# Layers the Bitrelay classroom add-on onto the unmodified published iotcore binary.
# Build from the bitrelay/ directory:
#   docker build -f deploy/Dockerfile -t bitrelay-classroom .
FROM ghcr.io/joncloud-dev/oscore-server:latest

COPY server/pb_hooks /pb_hooks
COPY server/pb_migrations /pb_migrations
COPY server/pb_public /pb_public

# Only school members may relay frames through the browser USB bridge.
ENV PB_HOOKS_DIR="/pb_hooks" \
    PB_JS_MIGRATIONS_DIR="/pb_migrations" \
    PB_PUBLIC_DIR="/pb_public" \
    MICROBIT_RELAY_RULE="@collection.memberships.user ?= @request.auth.id"
