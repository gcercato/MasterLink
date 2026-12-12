// Jitter-buffer playback for MasterLink. Receives Float32 planar chunks from the
// main thread and plays them out; rebuffers on underrun, trims on overrun.
class MasterLinkPlayer extends AudioWorkletProcessor {
  constructor(options) {
    super();
    const o = options.processorOptions;
    this.channels = o.channels;
    this.capacity = Math.ceil(o.sampleRate * 10); // 10 s ring
    this.target = Math.ceil(o.sampleRate * o.bufferSeconds);
    this.maxFill = this.target * 3;
    this.ring = Array.from({ length: this.channels }, () => new Float32Array(this.capacity));
    this.read = 0;
    this.write = 0;
    this.fill = 0;
    this.buffering = true;
    this.underruns = 0;
    this.peaks = new Float32Array(this.channels);
    this.frameCount = 0;

    this.port.onmessage = (e) => {
      const m = e.data;
      if (m.type === "audio") this.push(m.planes);
      else if (m.type === "reset") { this.read = this.write = this.fill = 0; this.buffering = true; }
    };
  }

  push(planes) {
    const n = planes[0].length;
    for (let i = 0; i < n; i++) {
      for (let c = 0; c < this.channels; c++) this.ring[c][this.write] = planes[c][i];
      this.write = (this.write + 1) % this.capacity;
    }
    this.fill += n;
    if (this.fill > this.capacity) { // overflow: keep the newest
      const drop = this.fill - this.capacity;
      this.read = (this.read + drop) % this.capacity;
      this.fill = this.capacity;
    }
    if (this.fill > this.maxFill) { // drifted too far behind: jump forward to target
      const drop = this.fill - this.target;
      this.read = (this.read + drop) % this.capacity;
      this.fill -= drop;
    }
    if (this.buffering && this.fill >= this.target) this.buffering = false;
  }

  process(_inputs, outputs) {
    const out = outputs[0];
    const frames = out[0].length;
    if (this.buffering || this.fill < frames) {
      if (!this.buffering) { this.buffering = true; this.underruns++; }
      for (const ch of out) ch.fill(0);
    } else {
      for (let i = 0; i < frames; i++) {
        for (let c = 0; c < out.length; c++) {
          const v = this.ring[Math.min(c, this.channels - 1)][this.read];
          out[c][i] = v;
          const a = v < 0 ? -v : v;
          if (c < this.channels && a > this.peaks[c]) this.peaks[c] = a;
        }
        this.read = (this.read + 1) % this.capacity;
      }
      this.fill -= frames;
    }
    if (++this.frameCount % 8 === 0) {
      this.port.postMessage({ type: "stats", fill: this.fill / sampleRate, buffering: this.buffering, underruns: this.underruns, peaks: Array.from(this.peaks) });
      this.peaks.fill(0);
    }
    return true;
  }
}
registerProcessor("masterlink-player", MasterLinkPlayer);
