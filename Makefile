# make                 build/fruitsurf.elf (needs FruitBasket running on the console)
# make release         build/install-fruitsurf.elf, the installer
# make test            PC tests: ad block, iconv, addresses, and the app against the engine (needs the PC engine)
# The browser engine comes first, once per target, inside the build images: tools/engine.sh ps5 | pc
APP := fruitsurf
E := build/engine/ps5
# FFmpeg's MP4 reader and H.264 + AAC decoders (static, LGPL), once per target: sh tools/ffmpeg-libs.sh ps5 | pc
FF := build/ffmpeg/ps5
FF_LIBS := -lavformat -lavcodec -lswscale -lswresample -lavutil
# page 0 is the live page: its textures are repainted from the engine's picture, and the pad is read there
APP_CFLAGS := -DPHONE_LIVE_PAGE=0 -DPHONE_LIVE_PAD=1 -DPHONE_LIVE_TILES=1 -DFS_EMBED_RES -I. -Iengine -I$(FF)/include
VIDEO_SRCS := video/source.c video/player.c video/ffstub.c
APP_SRCS := res.c res.S app/fs_bc7.c engine/ps5/fs_iconv.c $(VIDEO_SRCS)
ENGINE_LIBS = -ljpeg -lcss -lsvgtiny -ldom -lexpat -lhubbub -lparserutils -lwapcaplet -lnsutils -lutf8proc -lnsbmp -lnsgif \
              -lnspsl -lnslog -lfreetype -lpng16 -lz
APP_LIBS = -L$(FF)/lib $(FF_LIBS) $(E)/libnetsurf.a -L$(E)/lib $(ENGINE_LIBS) -Wl,--whole-archive -lnsfb -Wl,--no-whole-archive \
           -lSceNet -lSceSsl -lSceHttp -lpthread -Wl,-s
APP_TEST := test-pc
# FruitBasket's source (its SDK builds the app): a clone next to this folder, or FRUITBASKET=/path/to/FruitBasket
FRUITBASKET ?= ../FruitBasket
ifeq ($(wildcard $(FRUITBASKET)/sdk/app.mk),)
$(error FruitBasket not found at $(FRUITBASKET): git clone --branch v0.3.0 https://github.com/hadobedo/FruitBasket next to this folder, or set FRUITBASKET=)
endif
export FRUITBASKET
include $(FRUITBASKET)/sdk/app.mk
$(B)/$(APP).elf: $(B)/res.bin $(E)/libnetsurf.a app/fs_app.h app/fs_bc7.h app/fs_url.h engine/fs_screen.h engine/fs_adblock.h video/source.h video/player.h

# (in place of the SDK's own rule, which make says it is overriding: see tools/installer.py)
$(B)/install_gen.h: tools/installer.py
	python3 tools/installer.py $(FRUITBASKET) $(B)

# PC tests. The last one runs app.c against the real engine (PC build) and the desktop phone, loads a local page,
# moves the pointer, and writes what the phone would show to build/test-*.png
EP := build/engine/pc
FP := build/ffmpeg/pc
SAN := -fsanitize=address,undefined -g -O1 -Wall -Wextra
test-pc: layout
	mkdir -p build
	cc $(SAN) -o build/test_adblock tests/test_adblock.c engine/fs_adblock.c && build/test_adblock
	cc $(SAN) -o build/test_iconv tests/test_iconv.c engine/ps5/fs_iconv.c && build/test_iconv
	cc $(SAN) -o build/test_url tests/test_url.c && build/test_url
	cc -g -O1 -Wall -Wno-unused-parameter -I$(RT) -I$(B) -I$(DESKTOP) -I. -Iengine -I$(FP)/include -DPHONE_LIVE_PAGE=0 -DPHONE_LIVE_PAD=1 -DPHONE_LIVE_TILES=1 \
	   -o build/test_app tests/test_app.c app.c res.c app/fs_bc7.c $(VIDEO_SRCS) $(DESKTOP)/phone.c \
	   -L$(FP)/lib $(FF_LIBS) \
	   $(EP)/libnetsurf.a -L$(EP)/lib $(ENGINE_LIBS) -lrosprite -Wl,--whole-archive -lnsfb -Wl,--no-whole-archive \
	   -lcurl -lm -pthread
	tr -d '\r' < tests/media.sh | sh
	tr -d '\r' < tests/run-app.sh | sh -s $(EP)/res
.PHONY: test-pc
