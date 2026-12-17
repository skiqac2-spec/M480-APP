/* 소리 출력 (AudioWorklet). 65536Hz 스테레오 int16 을 받아
 * 기기 출력 속도로 바꾼다. 쌓인 양에 따라 재생 속도를 아주 조금(±0.5%) 조절해
 * 끊김과 지연을 함께 줄인다. */
class GbaOut extends AudioWorkletProcessor {
  constructor(opt) {
    super();
    this.srcRate = (opt.processorOptions && opt.processorOptions.srcRate) || 65536;
    this.size = 1 << 15;                     /* 32768 프레임 (약 0.5초) */
    this.L = new Float32Array(this.size);
    this.R = new Float32Array(this.size);
    this.w = 0; this.r = 0; this.frac = 0;
    this.target = 3000;                      /* 목표로 쌓아 둘 양 (약 46ms) */
    this.port.onmessage = (e) => {
      if (e.data === 'clear') { this.w = this.r = 0; return; }
      const s = new Int16Array(e.data);
      const mask = this.size - 1;
      for (let i = 0; i + 1 < s.length; i += 2) {
        if (((this.w + 1) & mask) === (this.r & mask)) break;   /* 가득 참 */
        this.L[this.w & mask] = s[i] / 32768;
        this.R[this.w & mask] = s[i + 1] / 32768;
        this.w = (this.w + 1) & mask;
      }
    };
  }
  process(inputs, outputs) {
    const out = outputs[0], oL = out[0], oR = out[1] || out[0];
    const mask = this.size - 1;
    let fill = (this.w - this.r) & mask;
    let step = this.srcRate / sampleRate;
    step *= 1 + Math.max(-0.005, Math.min(0.005, (fill - this.target) / this.target * 0.005));
    for (let i = 0; i < oL.length; i++) {
      fill = (this.w - this.r) & mask;
      if (fill < 2) { oL[i] = 0; if (oR !== oL) oR[i] = 0; continue; }
      const a = this.r, b = (this.r + 1) & mask, f = this.frac;
      oL[i] = this.L[a] + (this.L[b] - this.L[a]) * f;
      if (oR !== oL) oR[i] = this.R[a] + (this.R[b] - this.R[a]) * f;
      this.frac += step;
      const adv = Math.floor(this.frac);
      this.frac -= adv;
      this.r = (this.r + adv) & mask;
    }
    return true;
  }
}
registerProcessor('gba-out', GbaOut);
