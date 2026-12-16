#!/bin/sh
# media.sh: the test videos (needs ffmpeg), 20 s of a counting test picture with a tone, into build/media
set -e
[ -f build/media/x.webm ] && exit 0
mkdir -p build/media
G="-v error -y -f lavfi -i testsrc2=s=1280x720:r=30:d=20 -f lavfi -i sine=440:d=20"
V="-c:v libx264 -preset veryfast -b:v 4M -pix_fmt yuv420p"
ffmpeg $G $V -c:a aac -shortest -movflags +faststart build/media/clip.mp4
ffmpeg $G $V -c:a aac -shortest build/media/tail.mp4
ffmpeg $G -map 0:v $V -movflags +faststart build/media/silent.mp4
ffmpeg $G -t 2 -c:v libvpx -deadline realtime -c:a libopus build/media/x.webm
