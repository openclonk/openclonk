(() => {
  const support = {
    audioContext: typeof window.AudioContext,
    prefixedAudioContext: typeof window.webkitAudioContext,
    scriptProcessor: typeof window.ScriptProcessorNode,
  };
  if (typeof window.AudioNode !== "function" || support.scriptProcessor !== "function") {
    window.ocAudioProbe = { support, states: () => [] };
    return;
  }
  const contexts = [];
  let capture;
  const connect = AudioNode.prototype.connect;
  const observed = new WeakSet();

  // OpenAL connects a gain node to the destination. Only ScriptProcessorNode exposes PCM buffers.
  AudioNode.prototype.connect = function (destination, ...options) {
    const result = connect.call(this, destination, ...options);
    if (destination !== this.context.destination) return result;
    if (!contexts.includes(this.context)) contexts.push(this.context);
    if (this instanceof ScriptProcessorNode && !observed.has(this)) {
      observed.add(this);
      this.addEventListener("audioprocess", ({ outputBuffer }) => {
        if (!capture || capture.frames >= outputBuffer.sampleRate * capture.seconds) return;
        const channels = outputBuffer.numberOfChannels;
        capture.sampleRate = outputBuffer.sampleRate;
        capture.channels = channels;
        const inputs = Array.from({ length: channels }, (_, i) => outputBuffer.getChannelData(i));
        const samples = new Int16Array(outputBuffer.length * channels);
        for (let frame = 0; frame < outputBuffer.length; frame++) {
          let nonzero = false;
          for (let ch = 0; ch < channels; ch++) {
            const value = inputs[ch][frame];
            samples[frame * channels + ch] = Math.round(Math.max(-1, Math.min(1, value)) * 32767);
            capture.squareSum += value ** 2;
            capture.peak = Math.max(capture.peak, Math.abs(value));
            nonzero ||= Math.abs(value) >= 0.0001;
          }
          if (nonzero) {
            capture.nonzeroFrames++;
            capture.silentRun = 0;
          } else {
            capture.silentRun++;
            capture.longestSilence = Math.max(capture.longestSilence, capture.silentRun);
          }
        }
        capture.frames += outputBuffer.length;
        capture.chunks.push(samples);
      });
    }
    return result;
  };

  window.ocAudioProbe = {
    support,
    states: () => contexts.map((context) => context.state),
    suspend: () => contexts.at(-1).suspend(),
    begin(seconds) {
      capture = {
        seconds, frames: 0, nonzeroFrames: 0, silentRun: 0, longestSilence: 0, squareSum: 0, peak: 0, chunks: [],
      };
    },
    complete: () => !!capture?.sampleRate && capture.frames >= capture.sampleRate * capture.seconds,
    finish() {
      const { frames, channels, sampleRate, nonzeroFrames, peak, squareSum, chunks, longestSilence } = capture;
      capture = undefined;
      const stats = {
        frames, channels, sampleRate, nonzeroFrames, longestSilence, peak,
        rms: frames ? Math.sqrt(squareSum / (frames * channels)) : 0,
      };
      if (!frames) return { stats };
      const wav = new ArrayBuffer(44 + frames * channels * 2);
      const header = new DataView(wav);
      function writeText(offset, text) {
        for (let i = 0; i < text.length; i++) header.setUint8(offset + i, text.charCodeAt(i));
      }
      writeText(0, "RIFF");
      header.setUint32(4, wav.byteLength - 8, true);
      writeText(8, "WAVEfmt ");
      header.setUint32(16, 16, true);
      header.setUint16(20, 1, true);
      header.setUint16(22, channels, true);
      header.setUint32(24, sampleRate, true);
      header.setUint32(28, sampleRate * channels * 2, true);
      header.setUint16(32, channels * 2, true);
      header.setUint16(34, 16, true);
      writeText(36, "data");
      header.setUint32(40, wav.byteLength - 44, true);
      const pcm = new Int16Array(wav, 44);
      let offset = 0;
      for (const chunk of chunks) {
        pcm.set(chunk, offset);
        offset += chunk.length;
      }
      return new Promise((resolve, reject) => {
        const reader = new FileReader();
        reader.onload = () => resolve({ stats, base64: reader.result.split(",")[1] });
        reader.onerror = () => reject(reader.error);
        reader.readAsDataURL(new Blob([wav], { type: "audio/wav" }));
      });
    },
  };
})();
