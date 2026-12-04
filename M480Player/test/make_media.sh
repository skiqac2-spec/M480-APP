#!/bin/sh
# makes small test files in many formats with the PC's ffmpeg (for 'make test')
set -e
D=$(cd "$(dirname "$0")" && pwd)/media
mkdir -p "$D" && cd "$D"
G="ffmpeg -hide_banner -loglevel error -y"
P="-pix_fmt yuv420p"
SRC="-f lavfi -i testsrc=size=320x180:rate=25:duration=6 -f lavfi -i sine=frequency=440:sample_rate=44100:duration=6"
$G $SRC -c:v libx264 $P -c:a aac h264_aac.mp4
$G $SRC -c:v libx265 $P -c:a aac hevc.mkv || true
$G $SRC -c:v mpeg4 -c:a libmp3lame mpeg4_mp3.avi
$G $SRC -c:v msmpeg4 -c:a libmp3lame divx3.avi
$G $SRC -c:v wmv2 -c:a wmav2 wmv2.wmv
$G $SRC -c:v libvpx -c:a libvorbis vp8.webm
$G $SRC -c:v libvpx-vp9 $P -deadline realtime -c:a libopus vp9.webm
$G $SRC -c:v flv -c:a libmp3lame flv.flv
$G $SRC -c:v mpeg2video -c:a mp2 mpeg2.mpg
$G $SRC -c:v mpeg2video -c:a ac3 mpeg2_ac3.ts
$G $SRC -c:v h263 -s 352x288 -c:a aac -ar 8000 -ac 1 h263.3gp
$G $SRC -c:v mjpeg -c:a pcm_s16le mjpeg.avi
$G $SRC -c:v libtheora -c:a libvorbis theora.ogv
$G $SRC -c:v libx264 -pix_fmt yuv444p -c:a flac h264_444.mkv
$G $SRC -c:v libx264 -pix_fmt yuv420p10le -c:a aac h264_10bit.mp4
$G $SRC -c:v cinepak -c:a pcm_u8 cinepak.mov || true
$G -f lavfi -i testsrc=size=180x320:rate=25:duration=4 -c:v libx264 $P portrait.mp4
$G -display_rotation 90 -i h264_aac.mp4 -c copy rotated.mp4 || true
$G -f lavfi -i testsrc=size=320x240:rate=25:duration=4 -c:v libx264 $P -vf setsar=4/3 anamorphic.mp4
$G -f lavfi -i sine=duration=5 -ac 6 -c:a ac3 surround51.ac3
$G -f lavfi -i sine=duration=5 -c:a libmp3lame audio.mp3
$G -f lavfi -i sine=duration=5 -c:a libopus audio.opus
$G -f lavfi -i sine=duration=5 -c:a wmav2 audio.wma
# M480Tube style: separate DASH picture (.v) and sound (.a)
$G -f lavfi -i testsrc=size=256x144:rate=30:duration=20 -c:v libx264 $P -profile:v main -movflags dash -f mp4 yt.v
$G -f lavfi -i sine=frequency=500:sample_rate=44100:duration=20 -c:a aac -movflags dash -f mp4 yt.a
ls -la
