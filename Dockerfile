# 1. base image, pinned
FROM ubuntu:26.04

# 2. stop apt from asking questions
ENV DEBIAN_FRONTEND=noninteractive
# 3. UTF-8 file names everywhere (the ASIO SDK zip has non-ASCII ones)
ENV LANG=C.UTF-8

# 4. system packages: one RUN with update, install and cleanup
RUN apt-get update && \
	apt-get install -y --no-install-recommends \
		build-essential \
		ca-certificates \
		clang \
		cmake \
		git \
		openssh-client \
		python3 \
		python3-venv \
		libasound2-dev \
		libjack-jackd2-dev \
		pkg-config \
		g++-mingw-w64-x86-64 \
	&& rm -rf /var/lib/apt/lists/*

# 5. Python venv, and put it on PATH
RUN python3 -m venv /opt/venv
ENV PATH="/opt/venv/bin:$PATH"

# 6. copy requirements.txt in and pip install it
COPY requirements.txt /tmp/
RUN python3 -m pip install --no-cache-dir -r /tmp/requirements.txt

# 7. working directory
WORKDIR /work
LABEL org.opencontainers.image.source=https://github.com/Floyd08/GuitarPedalDev