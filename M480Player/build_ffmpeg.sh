#!/bin/sh
# Builds a static FFmpeg for M480Player with (almost) every common codec/container.
# Only integer (fixed-point) decoders where FFmpeg offers one: the SCH-M480 (PXA, ARMv5TE) has no FPU.
# usage: build_ffmpeg.sh ce|win|host  -> installs into ./ffmpeg-<target>
set -e
TARGET=${1:-ce}
FFVER=4.4.5
HERE=$(cd "$(dirname "$0")" && pwd)
PREFIX=$HERE/ffmpeg-$TARGET
SRC=$HERE/build/ffmpeg-$FFVER-$TARGET
[ -f "$PREFIX/lib/libavcodec.a" ] && { echo "ffmpeg-$TARGET already built"; exit 0; }
mkdir -p "$HERE/build"
if [ ! -d "$SRC" ]; then
  cd "$HERE/build"
  if [ ! -f ff.tar.xz ] && [ ! -f ff.tar.gz ]; then
    curl -sSL "https://ffmpeg.org/releases/ffmpeg-$FFVER.tar.xz" -o ff.tar.xz || \
    { rm -f ff.tar.xz; curl -sSL "https://github.com/FFmpeg/FFmpeg/archive/refs/tags/n$FFVER.tar.gz" -o ff.tar.gz; }
  fi
  rm -rf ffx && mkdir ffx && cd ffx
  if [ -f ../ff.tar.xz ]; then tar xJf ../ff.tar.xz; else tar xzf ../ff.tar.gz && mv FFmpeg-n$FFVER ffmpeg-$FFVER; fi
  mv ffmpeg-$FFVER "$SRC" && cd .. && rm -rf ffx
fi
cd "$SRC"
# Windows CE (PE/COFF) objects cannot align data to more than 8 bytes
for h in libavutil/mem_internal.h libavutil/mem.h; do
if ! grep -q "_WIN32_WCE" $h; then
  sed -i 's/^#elif defined(__DJGPP__)$/#elif defined(_WIN32_WCE)\n    #define DECLARE_ALIGNED(n,t,v)      t __attribute__ ((aligned (FFMIN(n, 8)))) v\n    #define DECLARE_ASM_ALIGNED(n,t,v)  t av_used __attribute__ ((aligned (FFMIN(n, 8)))) v\n    #define DECLARE_ASM_CONST(n,t,v)    static const t av_used __attribute__ ((aligned (FFMIN(n, 8)))) v\n#elif defined(__DJGPP__)/' $h
fi
done

# --- what the player can open -------------------------------------------------
VDEC="h264 hevc mpeg4 h263 h263i h263p flv msmpeg4v1 msmpeg4v2 msmpeg4v3 wmv1 wmv2 wmv3 vc1
 mpeg1video mpeg2video h261 vp3 theora vp5 vp6 vp6a vp6f vp8 vp9 mjpeg mjpegb rv10 rv20 rv30 rv40
 svq1 svq3 cinepak msvideo1 msrle indeo2 indeo3 indeo4 indeo5 dvvideo huffyuv ffvhuff rawvideo
 qtrle rpza smc gif bmp eightbps vmnc"
ADEC="aac_fixed aac_latm mp1 mp2 mp3 ac3_fixed eac3 vorbis opus flac alac wmav1 wmav2 wmapro
 pcm_s16le pcm_s16be pcm_u8 pcm_s8 pcm_s24le pcm_s24be pcm_s32le pcm_f32le pcm_alaw pcm_mulaw
 pcm_s16le_planar pcm_dvd pcm_bluray pcm_lxf
 adpcm_ima_wav adpcm_ms adpcm_ima_qt adpcm_swf adpcm_yamaha adpcm_g726 adpcm_ct adpcm_ima_amv
 amrnb amrwb qcelp evrc ape tta wavpack cook ra_144 ra_288 sipr atrac3 atrac3p gsm gsm_ms
 nellymoser qdm2 dca mlp truehd mace3 mace6 imc"
DEMUX="mov matroska avi asf flv mpegps mpegts mpegvideo m4v h264 hevc h261 h263 mp3 aac ac3 eac3
 ogg wav rm flac ape amr dts dv nut ivf wv tta caf aiff au w64 xwma mjpeg yuv4mpegpipe vc1 mpc truehd
 smjpeg bink"
PARSE="h264 hevc mpeg4video mpegvideo mpegaudio aac aac_latm ac3 vp3 vp8 vp9 flac opus vorbis dca
 h261 h263 mjpeg cook rv30 rv40 gsm vc1 mlp dvbsub"

EN=""
for d in $VDEC $ADEC; do EN="$EN --enable-decoder=$d"; done
for d in $DEMUX; do EN="$EN --enable-demuxer=$d"; done
for d in $PARSE; do EN="$EN --enable-parser=$d"; done

make distclean >/dev/null 2>&1 || true
COMMON="--prefix=$PREFIX --disable-everything --disable-programs --disable-doc --disable-avdevice
 --disable-postproc --disable-avfilter --disable-network
 --disable-pthreads --disable-w32threads --disable-os2threads --disable-autodetect
 --disable-iconv --disable-zlib --disable-bzlib --disable-lzma --disable-debug --enable-small
 --enable-swscale --enable-swresample --enable-runtime-cpudetect $EN"
if [ "$TARGET" = ce ]; then
  # SCH-M480 = Marvell PXA (XScale, ARMv5TE, no VFP)
  ./configure $COMMON --enable-cross-compile --target-os=none --cross-prefix=arm-mingw32ce- --arch=arm --cpu=xscale \
    --disable-vfp --disable-neon --disable-vfpv3 --disable-armv6 --disable-armv6t2 --enable-armv5te --disable-thumb \
    --extra-cflags="-D_WIN32_WCE=0x0502 -DWINCE -I$HERE/compat -include $HERE/compat/ce_compat.h" \
    || { tail -60 ffbuild/config.log; exit 1; }
  # math functions that the CE headers declare but configure could not link:
  # mark them present (implemented in src/ce_compat.c) to avoid conflicting static fallbacks
  for f in $(grep -E '^#define HAVE_[A-Z0-9]+ 0' config.h | sed -E 's/#define HAVE_([A-Z0-9]+) 0/\1/'); do
    lf=$(echo "$f" | tr 'A-Z' 'a-z')
    if grep -Eq "^#if !HAVE_$f\b" libavutil/libm.h && grep -Eqw "$lf" /opt/cegcc/arm-mingw32ce/include/math.h; then
      echo "math: $lf declared but missing -> compat"
      sed -i "s/#define HAVE_$f 0/#define HAVE_$f 1/" config.h
    fi
  done
elif [ "$TARGET" = win ]; then
  ./configure $COMMON --enable-cross-compile --target-os=none --cross-prefix=i686-w64-mingw32- --arch=x86 --disable-asm \
    || { tail -60 ffbuild/config.log; exit 1; }
else
  # host (Linux) build for the decode tests in test/
  ./configure $COMMON --disable-asm || { tail -60 ffbuild/config.log; exit 1; }
fi
grep -c "^#define CONFIG_.*_DECODER 1" config.h | sed 's/^/decoders enabled: /'
make -j"$(nproc)"
make install
