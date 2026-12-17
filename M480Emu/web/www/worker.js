/* 에뮬레이터 작업 스레드 (Web Worker).
 * gpsp-core.js(createGpsp) 뒤에 이어 붙여 한 덩어리로 쓴다.
 * 롬은 File 그대로 받아 필요한 부분만 File.slice + FileReaderSync 로 읽는다. */
'use strict';
let M = null, file = null, romSize = 0, reader = null;
const CH = 1 << 20, MAXCH = 4;           /* 1MB 읽기 단위, 최근 4개만 보관 */
let chunks = new Map(), bytesRead = 0, reads = 0;
let backupSize = 0x10000, lastHash = -1, frameNo = 0;

function getChunk(i) {
  let c = chunks.get(i);
  if (c) { chunks.delete(i); chunks.set(i, c); return c; }
  const start = i * CH, end = Math.min(romSize, start + CH);
  c = new Uint8Array(reader.readAsArrayBuffer(file.slice(start, end)));
  bytesRead += c.length; reads++;
  chunks.set(i, c);
  if (chunks.size > MAXCH) chunks.delete(chunks.keys().next().value);
  return c;
}

function romRead(off, ptr, len) {
  let done = 0;
  const heap = M.HEAPU8;
  while (done < len) {
    const pos = off + done;
    if (pos >= romSize) break;
    const ci = Math.floor(pos / CH), c = getChunk(ci), o = pos - ci * CH;
    const n = Math.min(len - done, c.length - o);
    if (n <= 0) break;
    heap.set(c.subarray(o, o + n), ptr + done);
    done += n;
  }
  return done;
}

function hashBackup() {
  const b = new Int32Array(M.HEAPU8.buffer, M._web_backup(), backupSize >> 2);
  let h = 0;
  for (let i = 0; i < b.length; i++) h = (Math.imul(h, 31) + b[i]) | 0;
  return h;
}
function backupCopy() {
  return M.HEAPU8.slice(M._web_backup(), M._web_backup() + backupSize);
}
function info() {
  const b = new Uint16Array(M.HEAPU8.buffer, M._web_banks(), 4);
  return { banks: Array.from(b), mbRead: bytesRead / 1048576, reads };
}

self.onmessage = async (e) => {
  const m = e.data;
  try {
    switch (m.t) {
      case 'open': {
        file = m.file; romSize = file.size; reader = new FileReaderSync();
        const mod = { romSize: () => romSize, romRead, log: (s) => console.log('[gpsp]', s) };
        M = await createGpsp(mod);
        M._web_init();
        const ok = M._web_load();
        if (!ok) { postMessage({ t: 'loaded', ok: false }); return; }
        backupSize = M._web_backup_size();
        if (m.sram) {
          const s = new Uint8Array(m.sram);
          M.HEAPU8.set(s.subarray(0, Math.min(s.length, 0x20000)), M._web_backup());
          M._web_reset();
        }
        lastHash = hashBackup();
        postMessage({ t: 'loaded', ok: true, big: romSize > 0x2000000, ...info() });
        break;
      }
      case 'run': {
        const drew = M._web_run(m.n, m.keys);
        frameNo += m.n;
        const out = { t: 'frame', n: m.n };
        const tr = [];
        if (drew) {
          out.px = M.HEAPU8.slice(M._web_fb(), M._web_fb() + 240 * 160 * 4).buffer;
          tr.push(out.px);
        }
        const na = M._web_audio_count();
        if (na > 0 && !m.mute) {
          out.au = M.HEAP16.slice(M._web_audio() >> 1, (M._web_audio() >> 1) + na).buffer;
          tr.push(out.au);
        }
        if (m.info) Object.assign(out, info());
        if (frameNo % 30 < m.n) {            /* 약 0.5초마다 세이브 변화 확인 */
          backupSize = M._web_backup_size();
          const h = hashBackup();
          if (h !== lastHash) {
            lastHash = h;
            out.sram = backupCopy().buffer; tr.push(out.sram);
          }
        }
        postMessage(out, tr);
        break;
      }
      case 'getSram': {
        backupSize = M._web_backup_size();
        lastHash = hashBackup();
        const s = backupCopy().buffer;
        postMessage({ t: 'sramNow', id: m.id, sram: s }, [s]);
        break;
      }
      case 'setSram': {
        const s = new Uint8Array(m.sram);
        M.HEAPU8.fill(0xFF, M._web_backup(), M._web_backup() + 0x20000);
        M.HEAPU8.set(s.subarray(0, Math.min(s.length, 0x20000)), M._web_backup());
        M._web_reset();
        lastHash = hashBackup();
        postMessage({ t: 'done', id: m.id });
        break;
      }
      case 'saveState': {
        const n = M._web_state_size(), p = M._malloc(n);
        const ok = M._web_state_save(p, n);
        const s = M.HEAPU8.slice(p, p + n).buffer;
        M._free(p);
        postMessage({ t: 'state', id: m.id, ok: !!ok, state: s }, [s]);
        break;
      }
      case 'loadState': {
        const s = new Uint8Array(m.state), p = M._malloc(s.length);
        M.HEAPU8.set(s, p);
        const ok = M._web_state_load(p, s.length);
        M._free(p);
        postMessage({ t: 'done', id: m.id, ok: !!ok });
        break;
      }
      case 'reset':
        M._web_reset();
        postMessage({ t: 'done', id: m.id });
        break;
    }
  } catch (err) {
    postMessage({ t: 'error', id: m.id, msg: String(err && err.message || err) });
  }
};
