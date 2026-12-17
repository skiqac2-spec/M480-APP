/* M480Emu Web - audio output. Receives 16-bit stereo PCM at the core rate and
 * resamples to the device rate, nudging the speed to keep ~70ms buffered. */
class GbaAudio extends AudioWorkletProcessor {
  constructor() {
    super();
    this.size = 32768;
    this.buf = new Float32Array(this.size * 2);
    this.r = 0; this.w = 0; this.fill = 0;
    this.pos = 0; this.inRate = 32768;
    this.port.onmessage = (e) => {
      const m = e.data;
      if (m.rate) this.inRate = m.rate;
      if (m.clear) { this.r = this.w = this.fill = 0; this.pos = 0; }
      if (m.pcm) this.push(new Int16Array(m.pcm));
    };
    this.tick = 0;
  }
  push(p) {
    const frames = p.length >> 1;
    for (let i = 0; i < frames; i++) {
      if (this.fill >= this.size - 1) { this.r = (this.r + 1) % this.size; this.fill--; }
      this.buf[this.w * 2] = p[i * 2] / 32768;
      this.buf[this.w * 2 + 1] = p[i * 2 + 1] / 32768;
      this.w = (this.w + 1) % this.size; this.fill++;
    }
  }
  process(inputs, outputs) {
    const out = outputs[0], L = out[0], R = out[1] || out[0], n = L.length;
    const target = this.inRate * 0.07;
    let step = this.inRate / sampleRate;
    step *= 1 + Math.max(-0.01, Math.min(0.01, (this.fill - target) / target * 0.01));
    for (let i = 0; i < n; i++) {
      if (this.fill < 2) { L[i] = R[i] = 0; continue; }
      const a = this.r, b = (this.r + 1) % this.size, f = this.pos;
      L[i] = this.buf[a * 2] + (this.buf[b * 2] - this.buf[a * 2]) * f;
      if (R !== L) R[i] = this.buf[a * 2 + 1] + (this.buf[b * 2 + 1] - this.buf[a * 2 + 1]) * f;
      this.pos += step;
      while (this.pos >= 1) {
        if (this.fill <= 1) { this.pos = 0; break; }
        this.pos -= 1; this.r = (this.r + 1) % this.size; this.fill--;
      }
    }
    if (++this.tick % 50 === 0) this.port.postMessage({ fill: this.fill / this.inRate });
    return true;
  }
}
registerProcessor('gba-audio', GbaAudio);
