// Reads a QR code off the handheld's screen (the page's 160 x 144 canvas), and
// leaves the ROM a note to show on it.
import jsQR from "jsqr";

const SCALE = 3; // the ROM draws big QR codes at 2 px a module: too fine to read unscaled

export function readQr(lcd: HTMLCanvasElement): string | null {
  const ctx = lcd.getContext("2d");
  if (!ctx) return null;
  const { width: w, height: h } = lcd;
  const src = ctx.getImageData(0, 0, w, h).data;
  const big = new Uint8ClampedArray(w * SCALE * h * SCALE * 4);
  for (let y = 0; y < h * SCALE; y++) {
    const row = ((y / SCALE) | 0) * w;
    for (let x = 0; x < w * SCALE; x++) {
      const s = (row + ((x / SCALE) | 0)) * 4;
      const d = (y * w * SCALE + x) * 4;
      big[d] = src[s];
      big[d + 1] = src[s + 1];
      big[d + 2] = src[s + 2];
      big[d + 3] = 255;
    }
  }
  return jsQR(big, w * SCALE, h * SCALE)?.data || null;
}

// The page makes its emulator with the global GBC(rom). Wrapping it gives us
// the running console, whose cartridge RAM is where the ROM looks for a note.
interface Console { sram?: Uint8Array }
let running: Console | null = null;
const page = window as unknown as { GBC?: (rom: Uint8Array) => Console };
const make = page.GBC;
if (make) page.GBC = (rom) => (running = make(rom));

const MSG = 0x300; // 0xA300 in the console's memory, see src/platform/gbc.h
const MSG_MAX = 108;
const COLS = 18;

/** Breaks text into the screen's 18-column lines, at spaces where it can. */
export function wrap(text: string): string {
  const lines: string[] = [];
  for (const para of text.split("\n")) {
    let line = "";
    for (let word of para.split(" ")) {
      while (word.length > COLS) {
        if (line) { lines.push(line); line = ""; }
        lines.push(word.slice(0, COLS));
        word = word.slice(COLS);
      }
      if (line && line.length + 1 + word.length > COLS) { lines.push(line); line = word; }
      else line = line ? `${line} ${word}` : word;
    }
    lines.push(line);
  }
  return lines.join("\n");
}

function leave(kind: 1 | 2, text: string) {
  const ram = running?.sram;
  if (!ram) return;
  const bytes = [...text.slice(0, MSG_MAX)].map((c) => {
    const n = c.charCodeAt(0);
    return c === "\n" || (n >= 32 && n < 127) ? n : 63;
  });
  ram[MSG] = 0; // not a note while it is being written
  ram[MSG + 3] = kind;
  ram[MSG + 4] = bytes.length;
  ram.set(bytes, MSG + 5);
  ram[MSG + 1] = 0x4b; // "K"
  ram[MSG + 2] = 0x4d; // "M"
  ram[MSG] = 0x53; // "S" last: the ROM takes the note once this is there
}

/** A screen of its own on the console, in place of the QR: a title and what came of it. */
export const showResult = (title: string, body: string) => leave(1, `${title.slice(0, 13)}\n${wrap(body)}`);
/** One line in the footer under the QR. */
export const showNote = (text: string) => leave(2, text.slice(0, COLS));
