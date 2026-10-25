FROM debian:bookworm

RUN apt-get update && apt-get install -y \
    build-essential \
    bison \
    flex \
    libgmp-dev \
    libmpc-dev \
    libmpfr-dev \
    texinfo \
    libisl-dev \
    wget \
    nasm \
    xorriso \
    git \
    && rm -rf /var/lib/apt/lists/*

ENV PREFIX=/opt/cross
ENV TARGET=x86_64-elf
ENV PATH="$PREFIX/bin:$PATH"

WORKDIR /src
RUN wget https://ftp.gnu.org/gnu/binutils/binutils-2.47.tar.xz && \
    wget https://ftp.gnu.org/gnu/gcc/gcc-16.2.0/gcc-16.2.0.tar.xz

RUN tar -xf binutils-2.47.tar.xz && \
    tar -xf gcc-16.2.0.tar.xz

# Сборка binutils
RUN mkdir build-binutils && cd build-binutils && \
    ../binutils-2.47/configure \
        --target=$TARGET \
        --prefix="$PREFIX" \
        --with-sysroot \
        --disable-nls \
        --disable-werror && \
    make -j$(nproc) && \
    make install

# Сборка GCC
RUN mkdir build-gcc && cd build-gcc && \
    ../gcc-16.2.0/configure \
        --target=$TARGET \
        --prefix="$PREFIX" \
        --disable-nls \
        --enable-languages=c,c++ \
        --without-headers && \
    make -j$(nproc) all-gcc && \
    make -j$(nproc) all-target-libgcc && \
    make install-gcc && \
    make install-target-libgcc

# Очистка исходников
RUN cd / && rm -rf /src

WORKDIR /workdir
