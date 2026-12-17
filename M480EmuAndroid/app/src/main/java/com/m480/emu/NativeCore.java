package com.m480.emu;

import java.nio.ByteBuffer;

/** gpSP core with the M480 mapper (libm480emu.so). Only call from EmuThread. */
final class NativeCore {
    static { System.loadLibrary("m480emu"); }

    // RetroPad bits
    static final int B = 1, SELECT = 1 << 2, START = 1 << 3, UP = 1 << 4, DOWN = 1 << 5,
            LEFT = 1 << 6, RIGHT = 1 << 7, A = 1 << 8, L = 1 << 10, R = 1 << 11;

    static native void init(String sysDir);
    static native void setOption(String key, String value);
    static native int loadFd(int fd);
    static native int loadPath(String path);
    static native void unload();
    static native void reset();
    static native void setVideoBuffer(ByteBuffer direct);
    static native int runFrame(int mask, short[] audio, boolean copyVideo);
    static native double fps();
    static native double sampleRate();
    static native int sramLoad(String path);
    static native int sramSave(String path);
    static native int stateSave(String path);
    static native int stateLoad(String path);
    static native String lastMessage();

    private NativeCore() {}
}
