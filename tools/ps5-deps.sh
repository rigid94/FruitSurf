#!/bin/sh
# ps5-deps.sh - cross-builds the libraries NetSurf needs (zlib, libpng, libjpeg-turbo, FreeType) for the PS5, static,
# into /work/ps5/root. tools/engine.sh ps5 runs it when they are missing.
# Sources are fetched from each project's repository at a fixed tag.
set -e
SDK=${PS5_PAYLOAD_SDK:?}
W=/work/ps5; P=$W/root; mkdir -p $W/src $P/lib $P/include
J=${J:-2}
export PATH=$SDK/bin:$PATH
get() { [ -d $W/src/$1 ] || git -c advice.detachedHead=false clone -q --depth 1 -b $3 $2 $W/src/$1; }
log() { echo "==== $*"; }

get zlib https://github.com/madler/zlib v1.3.1
get libpng https://github.com/pnggroup/libpng v1.6.44
get libjpeg-turbo https://github.com/libjpeg-turbo/libjpeg-turbo 3.0.4
get freetype https://github.com/freetype/freetype VER-2-13-3
get expat https://github.com/libexpat/libexpat R_2_6_4

if [ ! -f $P/lib/libz.a ]; then
  log zlib; cd $W/src/zlib
  CC=prospero-clang AR=llvm-ar RANLIB=llvm-ranlib CFLAGS="-O2 -fPIC" ./configure --static --prefix=$P >$W/zlib.log 2>&1
  make -j$J libz.a >>$W/zlib.log 2>&1 && make install >>$W/zlib.log 2>&1 || { tail -30 $W/zlib.log; exit 1; }
fi
cm() {   # cm <name> <cmake args...>
  n=$1; shift
  rm -rf $W/build-$n
  prospero-cmake -S $W/src/$n -B $W/build-$n -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$P -DCMAKE_PREFIX_PATH=$P \
    -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON "$@" >$W/$n.log 2>&1 || { tail -40 $W/$n.log; exit 1; }
  cmake --build $W/build-$n -j$J >>$W/$n.log 2>&1 || { grep -n "error" $W/$n.log | head -20; tail -30 $W/$n.log; exit 1; }
  cmake --install $W/build-$n >>$W/$n.log 2>&1 || { tail -30 $W/$n.log; exit 1; }
}
[ -f $P/lib/libpng.a ] || { log libpng; cm libpng -DPNG_SHARED=OFF -DPNG_STATIC=ON -DPNG_TESTS=OFF -DPNG_TOOLS=OFF -DPNG_FRAMEWORK=OFF \
    -DZLIB_ROOT=$P -DZLIB_LIBRARY=$P/lib/libz.a -DZLIB_INCLUDE_DIR=$P/include; }
[ -f $P/lib/libjpeg.a ] || { log libjpeg-turbo; cm libjpeg-turbo -DENABLE_SHARED=OFF -DENABLE_STATIC=ON -DWITH_SIMD=OFF -DWITH_TURBOJPEG=OFF; }
[ -f $P/lib/libfreetype.a ] || { log freetype; cm freetype -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON -DFT_DISABLE_BZIP2=ON \
    -DFT_REQUIRE_ZLIB=ON -DFT_REQUIRE_PNG=ON -DZLIB_LIBRARY=$P/lib/libz.a -DZLIB_INCLUDE_DIR=$P/include \
    -DPNG_LIBRARY=$P/lib/libpng.a -DPNG_PNG_INCLUDE_DIR=$P/include; }
[ -f $P/lib/libexpat.a ] || { log expat; rm -rf $W/src/expat-top; cp -r $W/src/expat/expat $W/src/expat-top; cm expat-top -DEXPAT_BUILD_TOOLS=OFF -DEXPAT_BUILD_EXAMPLES=OFF \
    -DEXPAT_BUILD_TESTS=OFF -DEXPAT_BUILD_DOCS=OFF -DEXPAT_SHARED_LIBS=OFF; }
log done; ls -la $P/lib/*.a
