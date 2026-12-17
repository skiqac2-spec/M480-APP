package com.m480.emu;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import android.os.Build;
import android.view.SurfaceHolder;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayDeque;

/**
 * Runs the core.  All native calls happen here; other threads post Runnables.
 * Normal speed is paced by blocking AudioTrack writes (the sound card is the clock),
 * fast-forward is paced by time and runs without sound.
 */
final class EmuThread extends Thread {
    static final int FF_SPEED = 4;

    private final ArrayDeque<Runnable> queue = new ArrayDeque<>();
    private final ByteBuffer video = ByteBuffer.allocateDirect(240 * 160 * 2).order(ByteOrder.nativeOrder());
    private final Bitmap bitmap = Bitmap.createBitmap(240, 160, Bitmap.Config.RGB_565);
    private final Paint paint = new Paint();
    private final short[] audio = new short[8192];

    private volatile boolean quit;
    private volatile boolean running;      // game loaded and not paused
    private volatile boolean paused = true;
    private volatile boolean loaded;
    volatile boolean fastForward;
    volatile int input;
    volatile SurfaceHolder holder;
    volatile String sramPath;

    private AudioTrack track;
    private int trackRate;
    private int frameCount;

    EmuThread() {
        super("emu");
        setPriority(Thread.MAX_PRIORITY);
        paint.setFilterBitmap(false);
    }

    void post(Runnable r) {
        synchronized (queue) { queue.add(r); queue.notifyAll(); }
    }

    void setPaused(boolean p) {
        paused = p;
        post(() -> { });
    }

    boolean isLoaded() { return loaded; }

    void quit() { quit = true; post(() -> { }); }

    /** Called on this thread (inside a posted Runnable) after a successful load. */
    void onLoaded(boolean ok) {
        loaded = ok;
        frameCount = 0;
        if (ok) {
            NativeCore.setVideoBuffer(video);
            openAudio((int) Math.round(NativeCore.sampleRate()));
        }
    }

    /** Must run on this thread. */
    void saveSram() {
        String p = sramPath;
        if (loaded && p != null) NativeCore.sramSave(p);
    }

    /** Must run on this thread. */
    void unloadGame() {
        if (!loaded) return;
        saveSram();
        NativeCore.unload();
        loaded = false;
    }

    private void openAudio(int rate) {
        if (track != null && trackRate == rate) return;
        closeAudio();
        int min = AudioTrack.getMinBufferSize(rate, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_16BIT);
        int size = Math.max(min, rate / 60 * 4 * 4);   // about 4 frames
        try {
            AudioTrack.Builder b = new AudioTrack.Builder()
                    .setAudioAttributes(new AudioAttributes.Builder()
                            .setUsage(AudioAttributes.USAGE_GAME)
                            .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
                    .setAudioFormat(new AudioFormat.Builder()
                            .setSampleRate(rate)
                            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                            .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build())
                    .setBufferSizeInBytes(size)
                    .setTransferMode(AudioTrack.MODE_STREAM);
            if (Build.VERSION.SDK_INT >= 26) b.setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY);
            track = b.build();
            track.play();
            trackRate = rate;
        } catch (Exception e) {
            track = null;
        }
    }

    private void closeAudio() {
        if (track != null) {
            try { track.pause(); track.flush(); track.release(); } catch (Exception ignored) { }
            track = null;
        }
    }

    @Override
    public void run() {
        long nextTime = 0;
        boolean wasRunning = false;
        while (!quit) {
            Runnable job;
            synchronized (queue) {
                while ((job = queue.poll()) == null && !quit && (paused || !loaded)) {
                    try { queue.wait(); } catch (InterruptedException ignored) { }
                }
            }
            if (job != null) {
                try { job.run(); } catch (Throwable t) { android.util.Log.e("M480Emu", "job", t); }
                continue;
            }
            if (quit) break;
            running = !paused && loaded;
            if (!running) continue;
            if (!wasRunning) {
                if (track != null) { try { track.play(); } catch (Exception ignored) { } }
                nextTime = System.nanoTime();
                wasRunning = true;
            }

            boolean ff = fastForward;
            boolean draw = !ff || (frameCount % FF_SPEED) == 0;
            int n = NativeCore.runFrame(input, ff ? null : audio, draw);
            frameCount++;
            if (draw) present();

            if (!ff && track != null && n > 0) {
                track.write(audio, 0, n * 2);          // blocks: keeps real speed
                nextTime = System.nanoTime();
            } else {
                long period = (long) (1e9 / NativeCore.fps() / (ff ? FF_SPEED : 1));
                nextTime += period;
                long wait = nextTime - System.nanoTime();
                if (wait > 0) {
                    try { Thread.sleep(wait / 1000000, (int) (wait % 1000000)); } catch (InterruptedException ignored) { }
                } else if (wait < -100000000L) {
                    nextTime = System.nanoTime();
                }
            }
            if (frameCount % 300 == 0) saveSram();     // battery save about every 5 seconds

            if (paused) {
                wasRunning = false;
                saveSram();
                if (track != null) { try { track.pause(); } catch (Exception ignored) { } }
            }
        }
        unloadGame();
        closeAudio();
    }

    private void present() {
        SurfaceHolder h = holder;
        if (h == null || !h.getSurface().isValid()) return;
        video.rewind();
        bitmap.copyPixelsFromBuffer(video);
        Canvas c = null;
        try {
            c = Build.VERSION.SDK_INT >= 26 ? h.getSurface().lockHardwareCanvas() : h.lockCanvas();
            if (c == null) return;
            Rect dst = h.getSurfaceFrame();
            c.drawBitmap(bitmap, null, dst, paint);
        } catch (Exception e) {
            return;
        } finally {
            if (c != null) {
                try {
                    if (Build.VERSION.SDK_INT >= 26) h.getSurface().unlockCanvasAndPost(c);
                    else h.unlockCanvasAndPost(c);
                } catch (Exception ignored) { }
            }
        }
    }
}
