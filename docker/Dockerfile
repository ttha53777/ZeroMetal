FROM ubuntu:24.04

COPY scripts/install-deps.sh /tmp/install-deps.sh
RUN /tmp/install-deps.sh && rm -rf /var/lib/apt/lists/* /tmp/install-deps.sh

# Match the host user so files written to the bind mount keep sensible ownership.
ARG UID=1000
ARG GID=1000
RUN (getent group "${GID}" || groupadd --gid "${GID}" dev) >/dev/null \
    && (getent passwd "${UID}" || useradd --uid "${UID}" --gid "${GID}" --create-home dev) >/dev/null \
    && install -d -o "${UID}" -g "${GID}" /workspace /workspace/build

USER ${UID}:${GID}
WORKDIR /workspace
