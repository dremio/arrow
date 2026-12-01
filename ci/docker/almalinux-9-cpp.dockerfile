# Licensed to the Apache Software Foundation (ASF) under one
# or more contributor license agreements.  See the NOTICE file
# distributed with this work for additional information
# regarding copyright ownership.  The ASF licenses this file
# to you under the Apache License, Version 2.0 (the
# "License"); you may not use this file except in compliance
# with the License.  You may obtain a copy of the License at
#
#   http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing,
# software distributed under the License is distributed on an
# "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
# KIND, either express or implied.  See the License for the
# specific language governing permissions and limitations
# under the License.

ARG arch=amd64
ARG base=almalinux:9
FROM --platform=linux/${arch} ${base}

SHELL ["/bin/bash", "-o", "pipefail", "-c"]

# Build on the oldest supported release (AlmaLinux 9) so the resulting binary
# also runs on newer releases. Only OpenSSL, unixODBC and the C/C++ runtime are
# expected from the system, all other dependencies are bundled.
ARG gcc_toolset=12

RUN dnf install -y epel-release && \
    dnf install -y --enablerepo=crb \
        autoconf \
        ccache \
        cmake \
        gcc-toolset-${gcc_toolset} \
        git \
        make \
        ninja-build \
        openssl-devel \
        patch \
        python3 \
        rpm-build \
        sqlite-devel \
        sudo \
        tar \
        unixODBC \
        unixODBC-devel \
        wget \
        which \
        zlib-devel && \
    dnf clean all

# Equivalent of `scl enable gcc-toolset-N`, which needs a login shell.
ENV PATH=/opt/rh/gcc-toolset-${gcc_toolset}/root/usr/bin:${PATH} \
    LD_LIBRARY_PATH=/opt/rh/gcc-toolset-${gcc_toolset}/root/usr/lib64:/opt/rh/gcc-toolset-${gcc_toolset}/root/usr/lib:${LD_LIBRARY_PATH:-}

ENV ARROW_BUILD_TESTS=ON \
    ARROW_HOME=/usr/local \
    ARROW_USE_CCACHE=ON \
    CC=gcc \
    CXX=g++
