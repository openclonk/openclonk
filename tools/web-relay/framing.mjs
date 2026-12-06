export const MAX_FRAME_PAYLOAD = 1024 * 1024;
const HEADER_SIZE = 5;

// A stream guard for little-endian C4NetIOTCP peers. Payload bytes stay opaque.
export class NativeFrameGuard {
  #partialHeader = Buffer.alloc(0);
  #payloadLeft = 0;

  push(chunk) {
    const data = this.#partialHeader.length ? Buffer.concat([this.#partialHeader, chunk]) : chunk;
    this.#partialHeader = Buffer.alloc(0);
    let cursor = 0;
    while (cursor < data.length) {
      if (this.#payloadLeft) {
        const size = Math.min(this.#payloadLeft, data.length - cursor);
        cursor += size;
        this.#payloadLeft -= size;
        continue;
      }
      if (data[cursor] !== 0xff) throw new Error('invalid native frame marker');
      if (data.length - cursor < HEADER_SIZE) {
        this.#partialHeader = Buffer.from(data.subarray(cursor));
        break;
      }
      const length = data.readUInt32LE(cursor + 1);
      if (length === 0 || length > MAX_FRAME_PAYLOAD) throw new Error('invalid native frame length');
      this.#payloadLeft = length;
      cursor += HEADER_SIZE;
    }
    return data.subarray(0, cursor);
  }

  get atBoundary() {
    return this.#partialHeader.length === 0 && this.#payloadLeft === 0;
  }
}
