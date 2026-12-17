/* M480Emu Web - emulation worker.
 * Runs libretro gpSP (WebAssembly) off the main thread. The ROM File is
 * mounted with WORKERFS: the core reads it with File.slice + FileReaderSync,
 * so a 315MB expanded ROM never sits in memory as a whole (front 16MB +
 * the selected 4MB blocks only). */
'use strict';
let M = null, loaded = false, saveCrc = 0, frameNo = 0, romPath = '';

function crc32(u8) {
  let c, crc = 0xFFFFFFFF;
  if (!crc32.t) {
    crc32.t = new Uint32Array(256);
    for (let n = 0; n < 256; n++) { c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; crc32.t[n] = c >>> 0; }
  }
  for (let i = 0; i < u8.length; i++) crc = crc32.t[(crc ^ u8[i]) & 0xFF] ^ (crc >>> 8);
  return (crc ^ 0xFFFFFFFF) >>> 0;
}

async function createCore() {
  let wasmOk = typeof WebAssembly === 'object';
  if (wasmOk) {
    try { new WebAssembly.Module(new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0])); } catch (e) { wasmOk = false; }
  }
  const opts = { print: s => postMessage({ type: 'log', text: s }), printErr: s => postMessage({ type: 'log', text: s }) };
  if (wasmOk) {
    try {
      importScripts('gpsp-core.js');
      return { mod: await createGpsp(opts), kind: 'wasm' };
    } catch (e) {
      postMessage({ type: 'log', text: 'wasm failed: ' + e });
    }
  }
  self.createGpsp = undefined;
  importScripts('gpsp-core-asmjs.js');
  return { mod: await createGpsp(opts), kind: 'js' };
}

function saveBytes() {
  const p = M._wm_save_ptr(), n = M._wm_save_size();
  return M.HEAPU8.subarray(p, p + n);
}

function xromInfo() {
  const b = M._wm_xrom_banks() >>> 0;
  return { resident: !!M._wm_xrom_resident(), banks: [b & 255, (b >> 8) & 255, (b >> 16) & 255, b >>> 24],
           loads: M._wm_xrom_loads(), slots: M._wm_xrom_slots(), memMB: Math.round(M.HEAPU8.length / 1048576) };
}

function cstr(s) {
  const n = s.length * 4 + 1, p = M._malloc(n);
  M.stringToUTF8(s, p, n);
  return p;
}

async function load(msg) {
  const file = msg.file;
  const core = await createCore();
  M = core.mod;
  M.FS.mkdir('/rom');
  M.FS.mkdir('/sys');
  /* WORKERFS keeps the File object; reads go through FileReaderSync on slices. */
  const name = 'game.gba';
  M.FS.mount(M.WORKERFS, { blobs: [{ name, data: file }] }, '/rom');
  romPath = '/rom/' + name;
  M._wm_init();
  const t0 = performance.now();
  const r = M._wm_load(cstr(romPath));
  if (r !== 0) { postMessage({ type: 'error', text: 'load' }); return; }
  if (msg.save && msg.save.byteLength) {
    const d = new Uint8Array(msg.save), s = saveBytes();
    s.set(d.subarray(0, Math.min(d.length, s.length)));
  }
  saveCrc = crc32(saveBytes());
  loaded = true;
  postMessage({ type: 'loaded', kind: core.kind, sampleRate: M._wm_sample_rate(), fps: M._wm_fps(),
                size: file.size, loadMs: Math.round(performance.now() - t0), xrom: xromInfo() });
}

function runFrames(msg) {
  if (!loaded) return;
  const n = Math.max(1, Math.min(4, msg.n | 0));
  let audio = [], total = 0;
  const t0 = performance.now();
  for (let i = 0; i < n; i++) {
    M._wm_run(msg.keys >>> 0);
    const c = M._wm_audio_count();
    if (c) {
      const p = M._wm_audio() >> 1;
      audio.push(M.HEAP16.slice(p, p + c * 2));
      total += c;
    }
    frameNo++;
  }
  const ms = performance.now() - t0;
  const fbp = M._wm_fb();
  const video = M.HEAPU8.slice(fbp, fbp + 240 * 160 * 4).buffer;
  let pcm = new Int16Array(total * 2), o = 0;
  for (const a of audio) { pcm.set(a, o); o += a.length; }
  const out = { type: 'frame', video, pcm: pcm.buffer, ms, frames: n };
  if (frameNo % 30 < n) {
    out.xrom = xromInfo();
    const s = saveBytes(), c = crc32(s);
    if (c !== saveCrc) { saveCrc = c; out.save = s.slice().buffer; out.backupType = M._wm_backup_type(); }
  }
  const tr = [video, pcm.buffer];
  if (out.save) tr.push(out.save);
  postMessage(out, tr);
}

onmessage = async (e) => {
  const m = e.data;
  try {
    switch (m.type) {
      case 'load': await load(m); break;
      case 'frame': runFrames(m); break;
      case 'reset': if (loaded) M._wm_reset(); break;
      case 'getSave': {
        if (!loaded) break;
        const s = saveBytes().slice();
        postMessage({ type: 'save', save: s.buffer, backupType: M._wm_backup_type(), reply: m.reply }, [s.buffer]);
        break;
      }
      case 'setSave': {
        if (!loaded) break;
        const d = new Uint8Array(m.data), s = saveBytes();
        s.fill(0xFF);
        s.set(d.subarray(0, Math.min(d.length, s.length)));
        saveCrc = crc32(s);
        M._wm_reset();
        postMessage({ type: 'info', text: 'saveImported' });
        break;
      }
      case 'stateSave': {
        if (!loaded) break;
        const n = M._wm_state_save();
        if (n < 0) { postMessage({ type: 'state', ok: false, slot: m.slot }); break; }
        const p = M._wm_state_buf(n);
        const d = M.HEAPU8.slice(p, p + n);
        postMessage({ type: 'state', ok: true, slot: m.slot, data: d.buffer }, [d.buffer]);
        break;
      }
      case 'stateLoad': {
        if (!loaded) break;
        const d = new Uint8Array(m.data), p = M._wm_state_buf(d.length);
        M.HEAPU8.set(d, p);
        const ok = M._wm_state_load(d.length) === 0;
        postMessage({ type: 'stateLoaded', ok, slot: m.slot, xrom: xromInfo() });
        break;
      }
    }
  } catch (err) {
    postMessage({ type: 'error', text: String(err && err.stack || err) });
  }
};
