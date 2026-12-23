# syntax=docker/dockerfile:1
# ==============================================================================
# @file Dockerfile
# @brief Рецепт сборки Docker-образа с кросс-компилятором `x86_64-elf-toolchain`.
#
# Зачем нужен этот файл:
#   Для компиляции ядра ОС нельзя использовать обычный системный `gcc`, так как он
#   рассчитан на сборку программ под Linux/glibc. Этот многоэтапный (multi-stage)
#   Dockerfile в первой стадии (`builder`) компилирует из исходников чистые `binutils`
#   и `gcc` для целевой платформы `x86_64-elf` (без стандартной библиотеки), а во
#   второй стадии переносит готовый тулчейн в лёгкий образ `debian:bookworm-slim`
#   вместе с `xorriso`, `mtools` и `grub` для сборки загрузочных ISO-образов.
#
# Словарь терминов:
#   - Multi-stage build: приём Docker, позволяющий не тащить компилятор хоста и исходники
#     GCC в финальный образ (экономит гигабайты места).
#   - `--without-headers` / `--enable-languages=c`: сборка «голого» компилятора C для ядра.
# ==============================================================================

FROM debian:bookworm AS builder

ARG MAKE_JOBS=2

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    bison \
    flex \
    libgmp-dev \
    libmpc-dev \
    libmpfr-dev \
    libisl-dev \
    texinfo \
    wget \
    xz-utils \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/*

ENV PREFIX=/opt/cross
ENV TARGET=x86_64-elf

WORKDIR /src

RUN wget -q https://ftp.gnu.org/gnu/binutils/binutils-2.47.tar.xz && \
    wget -q https://ftp.gnu.org/gnu/gcc/gcc-16.2.0/gcc-16.2.0.tar.xz && \
    tar -xf binutils-2.47.tar.xz && \
    tar -xf gcc-16.2.0.tar.xz && \
    rm -f binutils-2.47.tar.xz gcc-16.2.0.tar.xz

# Сборка binutils
RUN mkdir build-binutils && cd build-binutils && \
    ../binutils-2.47/configure \
        --target="$TARGET" \
        --prefix="$PREFIX" \
        --with-sysroot \
        --disable-nls \
        --disable-werror \
        --disable-gprof \
        --disable-gold \
        --disable-sim \
        --disable-readline && \
    make -j"${MAKE_JOBS}" && \
    make install

# Сборка GCC
RUN mkdir build-gcc && cd build-gcc && \
    ../gcc-16.2.0/configure \
        --target="$TARGET" \
        --prefix="$PREFIX" \
        --disable-nls \
        --enable-languages=c \
        --without-headers \
        --disable-bootstrap \
        --disable-multilib \
        --disable-shared \
        --disable-threads \
        --disable-libssp \
        --disable-libquadmath \
        --disable-libgomp \
        --disable-libatomic \
        --disable-libvtv \
        --disable-libstdc++-v3 && \
    make -j"${MAKE_JOBS}" all-gcc all-target-libgcc && \
    make install-gcc install-target-libgcc

# Удаление документации и отладочные символы
RUN rm -rf "$PREFIX/share/doc" "$PREFIX/share/man" "$PREFIX/share/info" "$PREFIX/share/locale" && \
    find "$PREFIX" -type f -perm -111 -exec strip --strip-unneeded {} \; 2>/dev/null || true


FROM debian:bookworm-slim

# Для сборки host-утилиты Limine
RUN apt-get update && apt-get install -y --no-install-recommends \
    make \
    gcc \
    libc6-dev \
    git \
    ca-certificates \
    xorriso \
    nasm \
    libgmp10 \
    libmpc3 \
    libmpfr6 \
    libisl23 \
    libstdc++6 \
    zlib1g \
    libzstd1 \
    && rm -rf /var/lib/apt/lists/*

COPY --from=builder /opt/cross /opt/cross

ENV PREFIX=/opt/cross
ENV TARGET=x86_64-elf
ENV PATH="$PREFIX/bin:$PATH"

WORKDIR /workdir
