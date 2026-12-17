package com.m480.emu;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.Configuration;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Rect;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.text.format.DateFormat;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.util.Date;

public class MainActivity extends Activity implements ControlsView.Listener, SurfaceHolder.Callback {
    private static final int REQ_OPEN = 1;
    private static final int SLOTS = 4;

    private final Handler ui = new Handler(Looper.getMainLooper());
    private EmuThread emu;
    private SurfaceView gameView;
    private ControlsView controls;
    private LinearLayout startPanel;
    private TextView startInfo;
    private Button resumeButton;
    private SharedPreferences prefs;
    private File baseDir;
    private String romName;          // display name of the loaded ROM
    private int touchMask, padMask, axisMask;
    private boolean menuOpen;

    // ---------------------------------------------------------------- lifecycle

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        prefs = getSharedPreferences("m480emu", MODE_PRIVATE);
        File ext = getExternalFilesDir(null);
        baseDir = ext != null ? ext : getFilesDir();
        new File(baseDir, "saves").mkdirs();
        new File(baseDir, "states").mkdirs();

        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);
        gameView = new SurfaceView(this);
        gameView.getHolder().addCallback(this);
        root.addView(gameView, new FrameLayout.LayoutParams(1, 1));
        controls = new ControlsView(this);
        controls.setListener(this);
        controls.setOpacity(prefs.getInt("opacity", 100));
        root.addView(controls, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        root.addView(buildStartPanel(), new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        setContentView(root);
        hideSystemBars();

        NativeCore.class.getName();
        emu = new EmuThread();
        final String sys = baseDir.getAbsolutePath();
        emu.post(() -> NativeCore.init(sys));
        emu.start();
        showStart(true);

        if (!handleIntent(getIntent())) {
            // nothing to open: the start panel offers "open" and "continue"
        }
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        handleIntent(intent);
    }

    @Override
    protected void onResume() {
        super.onResume();
        hideSystemBars();
        if (!menuOpen) emu.setPaused(false);
    }

    @Override
    protected void onPause() {
        emu.setPaused(true);
        emu.post(emu::saveSram);
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        emu.quit();
        try { emu.join(3000); } catch (InterruptedException ignored) { }
        super.onDestroy();
    }

    @Override
    public void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);
        hideSystemBars();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemBars();
    }

    @SuppressWarnings("deprecation")
    private void hideSystemBars() {
        Window w = getWindow();
        if (Build.VERSION.SDK_INT >= 30) {
            w.setDecorFitsSystemWindows(false);
            WindowInsetsController c = w.getInsetsController();
            if (c != null) {
                c.hide(WindowInsets.Type.systemBars());
                c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        }
    }

    // ---------------------------------------------------------------- start panel

    private View buildStartPanel() {
        float dp = getResources().getDisplayMetrics().density;
        startPanel = new LinearLayout(this);
        startPanel.setOrientation(LinearLayout.VERTICAL);
        startPanel.setGravity(Gravity.CENTER);
        startPanel.setBackgroundColor(0xFF101418);
        int pad = (int) (24 * dp);
        startPanel.setPadding(pad, pad, pad, pad);

        TextView title = new TextView(this);
        title.setText("M480 GBA 에뮬레이터");
        title.setTextColor(Color.WHITE);
        title.setTextSize(24);
        title.setGravity(Gravity.CENTER);
        startPanel.addView(title);

        startInfo = new TextView(this);
        startInfo.setTextColor(0xFFB0BEC5);
        startInfo.setTextSize(14);
        startInfo.setGravity(Gravity.CENTER);
        startInfo.setPadding(0, (int) (12 * dp), 0, (int) (20 * dp));
        startInfo.setText("GBA 롬 파일(.gba)을 골라 주세요.\nM480 확장 롬(32MB 초과)도 됩니다.");
        startPanel.addView(startInfo);

        Button open = new Button(this);
        open.setText("롬 파일 열기");
        open.setOnClickListener(v -> openPicker());
        startPanel.addView(open, new LinearLayout.LayoutParams((int) (260 * dp), ViewGroup.LayoutParams.WRAP_CONTENT));

        resumeButton = new Button(this);
        resumeButton.setOnClickListener(v -> {
            String u = prefs.getString("lastUri", null);
            if (u != null) loadUri(Uri.parse(u));
        });
        startPanel.addView(resumeButton, new LinearLayout.LayoutParams((int) (260 * dp), ViewGroup.LayoutParams.WRAP_CONTENT));
        return startPanel;
    }

    private void showStart(boolean show) {
        startPanel.setVisibility(show ? View.VISIBLE : View.GONE);
        controls.setVisibility(show ? View.GONE : View.VISIBLE);
        String last = prefs.getString("lastName", null);
        if (show && last != null && prefs.getString("lastUri", null) != null) {
            resumeButton.setText("이어서 하기: " + last);
            resumeButton.setVisibility(View.VISIBLE);
        } else {
            resumeButton.setVisibility(View.GONE);
        }
    }

    // ---------------------------------------------------------------- opening ROMs

    private void openPicker() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");
        try {
            startActivityForResult(i, REQ_OPEN);
        } catch (Exception e) {
            toast("파일 선택기를 열 수 없습니다.");
        }
    }

    @Override
    protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req != REQ_OPEN || res != RESULT_OK || data == null || data.getData() == null) return;
        Uri uri = data.getData();
        try {
            getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (Exception ignored) { }
        loadUri(uri);
    }

    private boolean handleIntent(Intent in) {
        if (in == null) return false;
        String path = in.getStringExtra("rom_path");      // for automated tests (adb)
        if (path != null) {
            loadPath(path);
            return true;
        }
        if (Intent.ACTION_VIEW.equals(in.getAction()) && in.getData() != null) {
            loadUri(in.getData());
            return true;
        }
        return false;
    }

    private String displayName(Uri uri) {
        String name = null;
        try (Cursor c = getContentResolver().query(uri, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst()) name = c.getString(0);
        } catch (Exception ignored) { }
        if (name == null) name = uri.getLastPathSegment();
        return name != null ? name : "game.gba";
    }

    private void loadUri(Uri uri) {
        final String name = displayName(uri);
        final ParcelFileDescriptor pfd;
        try {
            pfd = getContentResolver().openFileDescriptor(uri, "r");
        } catch (Exception e) {
            toast("파일을 열 수 없습니다: " + name);
            return;
        }
        if (pfd == null) { toast("파일을 열 수 없습니다: " + name); return; }
        emu.post(() -> {
            emu.unloadGame();
            int r = NativeCore.loadFd(pfd.getFd());
            try { pfd.close(); } catch (Exception ignored) { }
            finishLoad(r, name, uri.toString());
        });
    }

    private void loadPath(String path) {
        final String name = new File(path).getName();
        emu.post(() -> {
            emu.unloadGame();
            int r = NativeCore.loadPath(path);
            finishLoad(r, name, null);
        });
    }

    /** Runs on the emulation thread. */
    private void finishLoad(int r, String name, String uri) {
        if (r != 0) {
            emu.onLoaded(false);
            final String why = r == -2
                    ? "이 파일은 바로 읽을 수 없습니다. 휴대폰 저장공간(다운로드 폴더 등)에 있는 파일을 골라 주세요."
                    : "롬을 열지 못했습니다: " + name;
            ui.post(() -> { toast(why); showStart(true); });
            return;
        }
        String key = romKey(name);
        emu.sramPath = new File(new File(baseDir, "saves"), key + ".srm").getAbsolutePath();
        NativeCore.sramLoad(emu.sramPath);
        emu.onLoaded(true);
        ui.post(() -> {
            romName = name;
            if (uri != null) prefs.edit().putString("lastUri", uri).putString("lastName", name).apply();
            showStart(false);
            setFastForward(false);
            toast(name);
        });
    }

    private static String romKey(String name) {
        String n = name;
        int dot = n.lastIndexOf('.');
        if (dot > 0) n = n.substring(0, dot);
        return n.replaceAll("[\\\\/:*?\"<>|\\x00-\\x1f]", "_");
    }

    // ---------------------------------------------------------------- picture placement

    @Override
    public void onGameRect(Rect r) {
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(r.width(), r.height());
        lp.leftMargin = r.left;
        lp.topMargin = r.top;
        gameView.setLayoutParams(lp);
    }

    @Override public void surfaceCreated(SurfaceHolder h) { emu.holder = h; }
    @Override public void surfaceChanged(SurfaceHolder h, int f, int w, int hh) { emu.holder = h; }
    @Override public void surfaceDestroyed(SurfaceHolder h) { emu.holder = null; }

    // ---------------------------------------------------------------- input

    @Override
    public void onInput(int mask) {
        touchMask = mask;
        pushInput();
    }

    private void pushInput() { emu.input = touchMask | padMask | axisMask; }

    private static int padBit(int code) {
        switch (code) {
            case KeyEvent.KEYCODE_DPAD_UP: return NativeCore.UP;
            case KeyEvent.KEYCODE_DPAD_DOWN: return NativeCore.DOWN;
            case KeyEvent.KEYCODE_DPAD_LEFT: return NativeCore.LEFT;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return NativeCore.RIGHT;
            // positional, like RetroArch: right face button = GBA A, bottom = GBA B
            case KeyEvent.KEYCODE_BUTTON_B: case KeyEvent.KEYCODE_BUTTON_X: return NativeCore.A;
            case KeyEvent.KEYCODE_BUTTON_A: case KeyEvent.KEYCODE_BUTTON_Y: return NativeCore.B;
            case KeyEvent.KEYCODE_BUTTON_L1: case KeyEvent.KEYCODE_BUTTON_L2: return NativeCore.L;
            case KeyEvent.KEYCODE_BUTTON_R1: case KeyEvent.KEYCODE_BUTTON_R2: return NativeCore.R;
            case KeyEvent.KEYCODE_BUTTON_START: case KeyEvent.KEYCODE_ENTER: return NativeCore.START;
            case KeyEvent.KEYCODE_BUTTON_SELECT: case KeyEvent.KEYCODE_SPACE: return NativeCore.SELECT;
            // keyboard
            case KeyEvent.KEYCODE_X: return NativeCore.A;
            case KeyEvent.KEYCODE_Z: return NativeCore.B;
            case KeyEvent.KEYCODE_A: return NativeCore.L;
            case KeyEvent.KEYCODE_S: return NativeCore.R;
            default: return 0;
        }
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        int code = e.getKeyCode();
        if (startPanel.getVisibility() == View.VISIBLE || menuOpen) return super.dispatchKeyEvent(e);
        if (code == KeyEvent.KEYCODE_BUTTON_MODE || code == KeyEvent.KEYCODE_BUTTON_THUMBR) {
            if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0) onFastForward();
            return true;
        }
        if (code == KeyEvent.KEYCODE_BUTTON_THUMBL) {
            if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0) onMenu();
            return true;
        }
        int bit = padBit(code);
        if (bit == 0) return super.dispatchKeyEvent(e);
        if (e.getAction() == KeyEvent.ACTION_DOWN) padMask |= bit;
        else if (e.getAction() == KeyEvent.ACTION_UP) padMask &= ~bit;
        if ((e.getSource() & (InputDevice.SOURCE_GAMEPAD | InputDevice.SOURCE_JOYSTICK)) != 0) controls.hideForPad();
        pushInput();
        return true;
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if ((e.getSource() & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK
                && e.getAction() == MotionEvent.ACTION_MOVE) {
            float x = e.getAxisValue(MotionEvent.AXIS_X), y = e.getAxisValue(MotionEvent.AXIS_Y);
            float hx = e.getAxisValue(MotionEvent.AXIS_HAT_X), hy = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
            int m = 0;
            if (x < -0.5f || hx < -0.5f) m |= NativeCore.LEFT;
            if (x > 0.5f || hx > 0.5f) m |= NativeCore.RIGHT;
            if (y < -0.5f || hy < -0.5f) m |= NativeCore.UP;
            if (y > 0.5f || hy > 0.5f) m |= NativeCore.DOWN;
            if (e.getAxisValue(MotionEvent.AXIS_LTRIGGER) > 0.5f || e.getAxisValue(MotionEvent.AXIS_BRAKE) > 0.5f) m |= NativeCore.L;
            if (e.getAxisValue(MotionEvent.AXIS_RTRIGGER) > 0.5f || e.getAxisValue(MotionEvent.AXIS_GAS) > 0.5f) m |= NativeCore.R;
            if (m != 0) controls.hideForPad();
            axisMask = m;
            pushInput();
            return true;
        }
        return super.dispatchGenericMotionEvent(e);
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        if (startPanel.getVisibility() == View.VISIBLE) { super.onBackPressed(); return; }
        onMenu();
    }

    // ---------------------------------------------------------------- menu

    @Override
    public void onFastForward() { setFastForward(!emu.fastForward); }

    private void setFastForward(boolean on) {
        emu.fastForward = on;
        controls.setFastForward(on);
    }

    @Override
    public void onMenu() {
        if (menuOpen || !emu.isLoaded()) return;
        menuOpen = true;
        emu.setPaused(true);
        touchMask = padMask = axisMask = 0;
        pushInput();
        String[] items = {
                "상태 저장", "상태 불러오기",
                emu.fastForward ? "빨리 감기 끄기" : "빨리 감기 켜기 (" + EmuThread.FF_SPEED + "배)",
                "터치 버튼 투명도", "다른 롬 열기", "처음부터 다시 시작", "게임으로 돌아가기"};
        new AlertDialog.Builder(this)
                .setTitle(romName != null ? romName : "메뉴")
                .setItems(items, (d, which) -> {
                    switch (which) {
                        case 0: chooseSlot(true); return;
                        case 1: chooseSlot(false); return;
                        case 2: setFastForward(!emu.fastForward); break;
                        case 3: chooseOpacity(); return;
                        case 4: closeMenu(); openPicker(); return;
                        case 5: emu.post(NativeCore::reset); toast("처음부터 다시 시작합니다."); break;
                        default: break;
                    }
                    closeMenu();
                })
                .setOnCancelListener(d -> closeMenu())
                .show();
    }

    private void closeMenu() {
        menuOpen = false;
        hideSystemBars();
        emu.setPaused(false);
    }

    private File slotFile(int slot) {
        return new File(new File(baseDir, "states"), romKey(romName != null ? romName : "game") + ".st" + slot);
    }

    private void chooseSlot(final boolean save) {
        String[] items = new String[SLOTS];
        for (int i = 0; i < SLOTS; i++) {
            File f = slotFile(i + 1);
            items[i] = (i + 1) + "번  " + (f.exists()
                    ? DateFormat.format("MM/dd HH:mm", new Date(f.lastModified())) : "(비어 있음)");
        }
        new AlertDialog.Builder(this)
                .setTitle(save ? "어느 칸에 저장할까요?" : "어느 칸을 불러올까요?")
                .setItems(items, (d, which) -> {
                    final int slot = which + 1;
                    final String p = slotFile(slot).getAbsolutePath();
                    emu.post(() -> {
                        int r = save ? NativeCore.stateSave(p) : NativeCore.stateLoad(p);
                        String msg = r == 0 ? (slot + "번 칸에 " + (save ? "저장했습니다." : "불러왔습니다."))
                                : (save ? "저장하지 못했습니다." : "불러오지 못했습니다.");
                        ui.post(() -> toast(msg));
                    });
                    closeMenu();
                })
                .setOnCancelListener(d -> closeMenu())
                .show();
    }

    private void chooseOpacity() {
        final int[] vals = {100, 70, 40, 0};
        String[] items = {"진하게", "보통", "흐리게", "숨기기 (패드 전용)"};
        new AlertDialog.Builder(this)
                .setTitle("터치 버튼 투명도")
                .setItems(items, (d, which) -> {
                    controls.setOpacity(vals[which]);
                    prefs.edit().putInt("opacity", vals[which]).apply();
                    closeMenu();
                })
                .setOnCancelListener(d -> closeMenu())
                .show();
    }

    private void toast(String s) { Toast.makeText(this, s, Toast.LENGTH_SHORT).show(); }
}
