#!/bin/sh
# engine.sh <pc|ps5> - builds the browser engine (NetSurf 3.11 + FruitSurf's changes) for one target and puts what the
# app links into /src/build/engine/<target>: libnetsurf.a (the browser, its main() renamed nsfb_main), lib/ (NetSurf's
# libraries; for ps5 also zlib, libpng, libjpeg, FreeType, expat) and res/ (the files it reads when it runs).
# Run inside the build image (build.ps1 does) with this folder at /src and a volume for sources and objects at /work.
set -e
T=$1; [ "$T" = ps5 ] || [ "$T" = pc ] || { echo "usage: $0 ps5|pc"; exit 2; }
VER=3.11; OUT=/src/build/engine/$T; J=${J:-2}
[ -f /work/netsurf-all-$VER.tar.gz ] || curl -fsSL -o /work/netsurf-all-$VER.tar.gz https://download.netsurf-browser.org/netsurf/releases/source-full/netsurf-all-$VER.tar.gz
if [ "$T" = pc ]; then
  TREE=/work/netsurf-all-$VER; OBJ=$TREE/netsurf/build/Linux-framebuffer; LIBDIR=$TREE/inst-framebuffer/lib; OBJCOPY=objcopy
  [ -d $TREE ] || tar xzf /work/netsurf-all-$VER.tar.gz -C /work
  python3 /src/tools/patch-netsurf.py $TREE pc
  rm -f $TREE/inst-framebuffer/build-stamp
  # the same choices as the console's build (no curl fetcher, no OpenSSL), so the PC tests run the console's code;
  # only the transport under FruitSurf's fetcher differs, and that one is curl here
  grep -qs 'USE_CURL=NO' /work/pc-engine.cfg || { rm -rf $OBJ; echo 'USE_CURL=NO' > /work/pc-engine.cfg; }
  (cd $TREE && LDFLAGS=-lcurl make -j$J TARGET=framebuffer NETSURF_FB_FONTLIB=freetype NETSURF_USE_CURL=NO NETSURF_USE_OPENSSL=NO >/work/pc-build.log 2>&1) || { grep -n " error" /work/pc-build.log | head -20; tail -5 /work/pc-build.log; exit 1; }
else
  SDK=${PS5_PAYLOAD_SDK:?}; W=/work/ps5; TREE=$W/netsurf-all-$VER; OBJ=$TREE/netsurf/build/x86_64-sie-ps5-framebuffer; LIBDIR=$W/root/lib; OBJCOPY=llvm-objcopy
  [ -f $W/root/lib/libexpat.a ] || sh /src/tools/ps5-deps.sh
  sh /src/tools/netsurf-ps5.sh >/work/ps5-libs.log 2>&1 || { tail -20 /work/ps5-libs.log; exit 1; }
  export PATH=$W/bin:$W/host/bin:$SDK/bin:$PATH PKG_CONFIG_LIBDIR=$W/root/lib/pkgconfig
  # the last step of this make (linking NetSurf's own program) fails by design: the app links the objects itself
  (cd $TREE/netsurf && CFLAGS="-I/src/engine/ps5 -include /src/engine/ps5/fs_compat.h" make -k -j$J HOST=x86_64-sie-ps5 TARGET=framebuffer \
     GCCSDK_INSTALL_CROSSBIN=$W/bin GCCSDK_INSTALL_ENV=$W/root NETSURF_USE_CURL=NO NETSURF_USE_OPENSSL=NO NETSURF_USE_WEBP=NO \
     NETSURF_USE_JPEGXL=NO NETSURF_USE_LIBICONV_PLUG=NO NETSURF_FB_FONTLIB=freetype >/work/ps5-build.log 2>&1) || true
  if grep " error:" /work/ps5-build.log | grep -qv "unable to find library\|linker command failed"; then
    grep -n " error:" /work/ps5-build.log | head -20; exit 1
  fi
fi
rm -rf $OUT /tmp/eng; mkdir -p $OUT/lib $OUT/res /tmp/eng
cp $OBJ/*.o /tmp/eng/
$OBJCOPY --redefine-sym main=nsfb_main /tmp/eng/frontends_framebuffer_gui.o
(cd /tmp/eng && ar rcs $OUT/libnetsurf.a *.o)
for l in css svgtiny dom hubbub parserutils wapcaplet nsutils utf8proc nsbmp nsgif nspsl nslog nsfb; do cp $LIBDIR/lib$l.a $OUT/lib/; done
[ "$T" = ps5 ] || cp $LIBDIR/librosprite.a $OUT/lib/
[ "$T" = pc ] || for l in jpeg expat freetype png16 z; do cp -L $LIBDIR/lib$l.a $OUT/lib/; done
# what the engine reads at run time: NetSurf's own resources, the fonts, our settings, start page and ad host list
cp -rL $TREE/netsurf/frontends/framebuffer/res/. $OUT/res/
rm -rf $OUT/res/fonts $OUT/res/de $OUT/res/fr $OUT/res/it $OUT/res/ja $OUT/res/nl $OUT/res/zh_CN
for f in DejaVuSans.ttf DejaVuSans-Bold.ttf DejaVuSansMono.ttf; do cp /usr/share/fonts/truetype/dejavu/$f $OUT/res/; done
cp /src/res/Choices /src/res/fs-video.png $OUT/res/
cp /src/res/welcome.html $OUT/res/welcome.html; cp /src/res/welcome.html $OUT/res/en/welcome.html
[ -f /work/hosts-src.txt ] || curl -fsSL -o /work/hosts-src.txt https://raw.githubusercontent.com/StevenBlack/hosts/master/hosts
python3 - $OUT/res/hosts.txt <<'PY'
import sys
names = []
for line in open('/work/hosts-src.txt', encoding='utf-8', errors='replace'):
    p = line.split('#')[0].split()
    if len(p) == 2 and p[0] == '0.0.0.0' and p[1] != '0.0.0.0':
        names.append(p[1])
open(sys.argv[1], 'w', newline='\n').write('# Ad and tracker hosts: StevenBlack/hosts (MIT), https://github.com/StevenBlack/hosts\n' + '\n'.join(names) + '\n')
print('hosts:', len(names))
PY
[ "$T" = pc ] || python3 /src/tools/pack-res.py $OUT/res /src/build/res.bin
echo "==== $T engine: done"; ls -la $OUT/libnetsurf.a; du -sh $OUT/res
