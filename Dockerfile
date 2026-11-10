FROM skylyrac/blocksds@sha256:953f7df6790532bd4fd17eb9b6863ef9edff2e6beed254f6528163f586f2655f
# Pin the target crypto package as well as the base toolchain image.
RUN curl -fL https://blocksds.skylyrac.net/packages/rolling/linux/x86_64/blocksds-mbedtls-3.6.4-2-any.pkg.tar.xz -o /tmp/mbedtls.pkg.tar.xz \
 && echo '8ad334d1b22b009bc7c37ae1d7e6e7c618401a93c03a4fc0fcfddbc071e0f69a  /tmp/mbedtls.pkg.tar.xz' | sha256sum -c - \
 && wf-pacman -U --noconfirm /tmp/mbedtls.pkg.tar.xz \
 && rm /tmp/mbedtls.pkg.tar.xz
RUN apt-get update && apt-get install -y --no-install-recommends cmake ninja-build build-essential libmbedtls-dev openssh-server openssh-client python3 clang-format && rm -rf /var/lib/apt/lists/*
WORKDIR /work
