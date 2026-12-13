#!/bin/bash

# change into this directory
pushd "$(dirname "$0")"


# checkout and build copasi-dependencies if they dont exist
if [ ! -f em-dependencies/lib/libCombine-static.a ]; then
    if [ ! -d copasi-dependencies ]; then
        git clone https://github.com/copasi/copasi-dependencies
    fi

    # All WASM code must use the same exception model (native WASM
    # exceptions). copasi-dependencies does not forward CMAKE_C(XX)_FLAGS
    # to its sub-builds, but each sub-build picks up CFLAGS/CXXFLAGS from
    # the environment when it is configured during the build.
    export CFLAGS=-fwasm-exceptions CXXFLAGS=-fwasm-exceptions
    emcmake cmake -G Ninja -B em-build-dependencies -S copasi-dependencies \
          -DCMAKE_INSTALL_PREFIX=em-dependencies \
          -DCMAKE_BUILD_TYPE=Release \
          -DBUILD_UI_DEPS=OFF \
          -DBUILD_zlib=ON \
          -DBUILD_archive=OFF \
          -DBUILD_NativeJIT=OFF \
          -DBUILD_clapack=ON \
          -DBUILD_uuid=OFF \
          -DBUILD_crossguid=OFF \
          -DCMAKE_PREFIX_PATH=em-dependencies
    cmake --build em-build-dependencies --config=Release
    unset CFLAGS CXXFLAGS
fi

# build COPASI SE if it doesn't exist
if [ ! -f em-dependencies/lib/libcopasise-static.a ]; then
    if [ ! -d COPASI ]; then
        git clone https://github.com/copasi/COPASI
        cd COPASI && git checkout release/Version-4.49 && cd ..
        cd COPASI && gitTools/UpdateCopasiVersion --force && cd ..
    fi

    cp COPASI/copasi/lapack/f2c.h em-dependencies/include 
    cp COPASI/copasi/lapack/blaswrap.h em-dependencies/include
    
    emcmake cmake -G Ninja -B em-build-copasi -S COPASI \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_GUI=OFF \
        -DENABLE_JIT:BOOL=OFF \
        -DDATAVALUE_NEEDS_SIZE_T_MEMBERS=1 \
        -DCOPASI_INSTALL_C_API=ON \
        -DCMAKE_INSTALL_PREFIX=em-dependencies \
        -DCOPASI_DEPENDENCY_DIR=em-dependencies \
        -DCMAKE_PREFIX_PATH=em-dependencies \
        -DDISABLE_STACK_PROTECTOR=ON \
        -DCOPASI_USE_CROSSGUID=OFF \
        -DF2C_INTEGER=int \
        -DF2C_LOGICAL=int \
        -DCOPASI_EMSCRIPTEN_WASM_EXCEPTIONS=ON
    
    cmake --build em-build-copasi --config=Release
    cmake --install em-build-copasi --config=Release
fi

popd

