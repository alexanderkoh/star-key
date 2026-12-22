/* A small Game Boy Color emulator, written for this page and its one ROM.
   It covers what that ROM uses: the CPU at both speeds, MBC5 banking, the
   timer, the picture (a line at a time) and the four sound channels.
   const g = GBC(romBytes); g.keys = bits; g.frame(); then g.pixels holds
   160 x 144 RGBA and g.sound(n) gives the sound made since the last call.
   Key bits: 1 right, 2 left, 4 up, 8 down, 16 A, 32 B, 64 select, 128 start. */
function GBC(rom) {
  const banks = rom.length >> 14, vram = new Uint8Array(0x4000), wram = new Uint8Array(0x8000),
    sram = new Uint8Array(0x2000).fill(255), oam = new Uint8Array(160), hram = new Uint8Array(128), io = new Uint8Array(128),
    bgp = new Uint8Array(64).fill(255), obp = new Uint8Array(64).fill(255),
    rgb = new Uint32Array(64).fill(0xFFFFFFFF), pixels = new Uint32Array(160 * 144).fill(0xFFFFFFFF);
  const self = {keys: 0, pixels, frame, sound, fault: ""};

  /* ---- time: one tick is one CPU machine cycle ---- */
  let fast = 0, arm = 0, div = 0x1EA0, tima = 0, tma = 0, tac = 0, tcnt = 0, tper = 1024, iff = 1, ie = 0;
  let dot = 0, next = 80, mode = 2, ly = 0, lcdc = 0x91, stat = 0, statLine = false, done = false, wline = 0, idle = 0, sclk = 0;
  function tick() {
    div = div + 4 & 0xFFFF;
    if (tac & 4 && (tcnt += 4) >= tper) { tcnt -= tper; if (++tima > 255) { tima = tma; iff |= 4; } }
    const d = fast ? 2 : 4;
    if (lcdc & 128) { if ((dot += d) >= next) step(); }
    else if ((idle += d) >= 70224) { idle = 0; done = true; }
    if ((sclk += d) >= 128) { sclk -= 128; sample(); }
  }
  function step() {
    if (mode === 2) { mode = 3; next = 252 + (io[0x43] & 7) + 6 * pick(); }
    else if (mode === 3) { line(); mode = 0; next = 456; if (hdma) block(); }
    else {
      dot -= 456; ly++;
      if (ly === 144) { mode = 1; iff |= 1; done = true; }
      else if (ly === 154) { ly = 0; wline = 0; mode = 2; }
      else if (ly < 144) mode = 2;
      next = mode === 2 ? 80 : 456;
    }
    edge();
  }
  function edge() {
    const on = !!(lcdc & 128) && (!!(stat & 64) && ly === io[0x45] || !!(stat & 32) && mode === 2 || !!(stat & 16) && mode === 1 || !!(stat & 8) && mode === 0);
    if (on && !statLine) iff |= 2;
    statLine = on;
  }

  /* ---- picture ---- */
  const seen = new Uint8Array(10), bgc = new Uint8Array(160), bga = new Uint8Array(160);
  let nseen = 0;
  function pick() {   /* the ten sprites of this line */
    const h = lcdc & 4 ? 16 : 8; nseen = 0;
    if (lcdc & 2) for (let i = 0; i < 160 && nseen < 10; i += 4) { const y = ly + 16 - oam[i]; if (y >= 0 && y < h) seen[nseen++] = i; }
    return nseen;
  }
  function tiles(x, sx, sy, map) {   /* background or window, from screen column x */
    const row = map + (sy >> 3 & 31) * 32;
    for (; x < 160; x++, sx++) {
      const m = row + (sx >> 3 & 31), t = vram[m], a = vram[m + 0x2000];
      const y = a & 64 ? 7 - (sy & 7) : sy & 7, b = a & 32 ? sx & 7 : 7 - (sx & 7);
      const p = (lcdc & 16 ? t * 16 : 0x1000 + (t << 24 >> 24) * 16) + y * 2 + (a & 8 ? 0x2000 : 0);
      bgc[x] = vram[p] >> b & 1 | (vram[p + 1] >> b & 1) << 1; bga[x] = a;
    }
  }
  function line() {
    const o = ly * 160;
    tiles(0, io[0x43], ly + io[0x42] & 255, lcdc & 8 ? 0x1C00 : 0x1800);
    const wx = io[0x4B] - 7;
    if (lcdc & 32 && ly >= io[0x4A] && wx < 160) { tiles(Math.max(wx, 0), Math.max(-wx, 0), wline++, lcdc & 64 ? 0x1C00 : 0x1800); }
    for (let x = 0; x < 160; x++) pixels[o + x] = rgb[(bga[x] & 7) * 4 + bgc[x]];
    const h = lcdc & 4 ? 16 : 8;
    for (let k = nseen; k--;) {   /* the lowest number is drawn last, on top */
      const i = seen[k], a = oam[i + 3], x0 = oam[i + 1] - 8;
      let y = ly + 16 - oam[i]; if (a & 64) y = h - 1 - y;
      const p = (h === 16 ? oam[i + 2] & 254 : oam[i + 2]) * 16 + y * 2 + (a & 8 ? 0x2000 : 0);
      for (let n = 0; n < 8; n++) {
        const x = x0 + n; if (x < 0 || x > 159) continue;
        const b = a & 32 ? n : 7 - n, c = vram[p] >> b & 1 | (vram[p + 1] >> b & 1) << 1;
        if (!c || lcdc & 1 && bgc[x] && (a & 128 || bga[x] & 128)) continue;
        pixels[o + x] = rgb[32 + (a & 7) * 4 + c];
      }
    }
  }
  function colour(ram, base, idx, v) {
    ram[idx] = v;
    const c = ram[idx & 62] | ram[idx | 1] << 8, e = n => (c >> n & 31) * 255 / 31 | 0;
    rgb[base + (idx >> 1)] = 0xFF000000 | e(10) << 16 | (c >> 5 & 31) * 510 / 63 << 8 | e(0);   /* green as the page's stills have it */
  }

  /* ---- memory ---- */
  let bank = 1, rbank = 0, ramOn = false, vb = 0, wb = 1, hdma = 0, hsrc = 0, hdst = 0;
  function block() {
    for (let i = 0; i < 16; i++) vram[(hdst + i & 0x1FFF) + vb] = peek(hsrc + i & 0xFFFF);
    hsrc = hsrc + 16 & 0xFFFF; hdst = hdst + 16 & 0x1FFF; if (hdma) hdma--;
  }
  function peek(a) {
    if (a < 0x4000) return rom[a];
    if (a < 0x8000) return rom[bank * 0x4000 + a - 0x4000];
    if (a < 0xA000) return vram[a - 0x8000 + vb];
    if (a < 0xC000) return ramOn ? sram[a & 0x1FFF] : 255;
    if (a >= 0xE000 && a < 0xFE00) a -= 0x2000;
    if (a < 0xD000) return wram[a - 0xC000];
    if (a < 0xE000) return wram[a - 0xD000 + wb * 0x1000];
    if (a < 0xFEA0) return oam[a - 0xFE00];
    if (a < 0xFF00) return 0;
    if (a >= 0xFF80) return a === 0xFFFF ? ie : hram[a - 0xFF80];
    switch (a & 127) {
      case 0x00: { const s = io[0]; let v = 15; if (!(s & 16)) v &= ~self.keys & 15; if (!(s & 32)) v &= ~(self.keys >> 4) & 15; return 0xC0 | s & 48 | v; }
      case 0x04: return div >> 8;
      case 0x05: return tima;
      case 0x06: return tma;
      case 0x07: return 0xF8 | tac;
      case 0x0F: return 0xE0 | iff;
      case 0x26: return 0x70 | io[0x26] & 128 | ch[0].on | ch[1].on << 1 | ch[2].on << 2 | ch[3].on << 3;
      case 0x40: return lcdc;
      case 0x41: return 128 | stat | (ly === io[0x45] ? 4 : 0) | (lcdc & 128 ? mode : 0);
      case 0x44: return ly;
      case 0x4D: return 0x7E | fast << 7 | arm;
      case 0x4F: return 0xFE | vb >> 13;
      case 0x55: return hdma ? hdma - 1 : 255;
      case 0x69: return bgp[io[0x68] & 63];
      case 0x6B: return obp[io[0x6A] & 63];
      case 0x70: return 0xF8 | wb;
    }
    return io[a & 127];
  }
  function poke(a, v) {
    if (a < 0x2000) { ramOn = (v & 15) === 10; return; }
    if (a < 0x3000) { bank = (bank & 256 | v) % banks; return; }
    if (a < 0x4000) { bank = (bank & 255 | (v & 1) << 8) % banks; return; }
    if (a < 0x6000) { rbank = v & 15; return; }
    if (a < 0x8000) return;
    if (a < 0xA000) { vram[a - 0x8000 + vb] = v; return; }
    if (a < 0xC000) { if (ramOn) sram[a & 0x1FFF] = v; return; }
    if (a >= 0xE000 && a < 0xFE00) a -= 0x2000;
    if (a < 0xD000) { wram[a - 0xC000] = v; return; }
    if (a < 0xE000) { wram[a - 0xD000 + wb * 0x1000] = v; return; }
    if (a < 0xFEA0) { oam[a - 0xFE00] = v; return; }
    if (a < 0xFF00) return;
    if (a >= 0xFF80) { if (a === 0xFFFF) ie = v; else hram[a - 0xFF80] = v; return; }
    a &= 127;
    if (a >= 0x10 && a < 0x40) { voice(a, v); return; }
    switch (a) {
      case 0x04: div = 0; tcnt = 0; return;
      case 0x05: tima = v; return;
      case 0x06: tma = v; return;
      case 0x07: tac = v & 7; tper = [1024, 16, 64, 256][v & 3]; tcnt = 0; return;
      case 0x0F: iff = v & 31; return;
      case 0x40:
        if ((v ^ lcdc) & 128) { ly = 0; dot = 0; idle = 0; wline = 0; mode = 2; next = 80; if (!(v & 128)) pixels.fill(0xFFFFFFFF); }
        lcdc = v; edge(); return;
      case 0x41: stat = v & 0x78; edge(); return;
      case 0x44: return;
      case 0x45: io[a] = v; edge(); return;
      case 0x46: for (let i = 0; i < 160; i++) oam[i] = peek((v << 8) + i); return;
      case 0x4D: arm = v & 1; return;
      case 0x4F: vb = (v & 1) << 13; return;
      case 0x51: hsrc = hsrc & 0xF0 | v << 8; return;
      case 0x52: hsrc = hsrc & 0xFF00 | v & 0xF0; return;
      case 0x53: hdst = hdst & 0xF0 | (v & 31) << 8; return;
      case 0x54: hdst = hdst & 0x1F00 | v & 0xF0; return;
      case 0x55:
        if (v & 128) hdma = (v & 127) + 1;
        else if (hdma) hdma = 0;
        else for (let n = (v & 127) + 1; n--;) { block(); for (let k = fast ? 16 : 8; k--;) tick(); }
        return;
      case 0x69: case 0x6B: {   /* palette memory takes nothing while a line is drawn */
        const s = io[a - 1], i = s & 63;
        if (mode !== 3 || !(lcdc & 128)) a === 0x69 ? colour(bgp, 0, i, v) : colour(obp, 32, i, v);
        if (s & 128) io[a - 1] = 128 | i + 1 & 63;
        return;
      }
      case 0x70: wb = v & 7 || 1; return;
    }
    io[a] = v;
  }
  const rd = a => { tick(); return peek(a); }, wr = (a, v) => { tick(); poke(a, v); };

  /* ---- CPU ---- */
  const R = new Uint8Array(8);   /* B C D E H L - A */
  let Z = 0, N = 0, H = 0, C = 0, sp = 0xFFFE, pc = 0x100, ime = 0, eiSoon = 0, halted = false;
  R[7] = 0x11; R[2] = 0xFF; R[3] = 0x56; R[5] = 0x0D; Z = 1;
  const f8 = () => { const v = rd(pc); pc = pc + 1 & 0xFFFF; return v; }, f16 = () => { const l = f8(); return l | f8() << 8; };
  const hl = () => R[4] << 8 | R[5], getr = i => i === 6 ? rd(hl()) : R[i], setr = (i, v) => { i === 6 ? wr(hl(), v & 255) : R[i] = v; };
  const pair = p => p === 3 ? sp : R[p * 2] << 8 | R[p * 2 + 1], setp = (p, v) => { v &= 0xFFFF; if (p === 3) sp = v; else { R[p * 2] = v >> 8; R[p * 2 + 1] = v; } };
  const push = v => { tick(); sp = sp - 1 & 0xFFFF; wr(sp, v >> 8); sp = sp - 1 & 0xFFFF; wr(sp, v & 255); };
  const pop = () => { const l = rd(sp); sp = sp + 1 & 0xFFFF; const h = rd(sp); sp = sp + 1 & 0xFFFF; return h << 8 | l; };
  const cond = y => [!Z, Z, !C, C][y];
  function alu(op, v) {
    const a = R[7]; let r;
    switch (op) {
      case 0: case 1: { const c = op ? C : 0; r = a + v + c; H = (a & 15) + (v & 15) + c > 15 ? 1 : 0; C = r > 255 ? 1 : 0; N = 0; break; }
      case 2: case 3: case 7: { const c = op === 3 ? C : 0; r = a - v - c; H = (a & 15) - (v & 15) - c < 0 ? 1 : 0; C = r < 0 ? 1 : 0; N = 1; break; }
      case 4: r = a & v; N = 0; H = 1; C = 0; break;
      case 5: r = a ^ v; N = H = C = 0; break;
      default: r = a | v; N = H = C = 0;
    }
    Z = r & 255 ? 0 : 1; if (op !== 7) R[7] = r;
  }
  function rot(op, v) {
    let r;
    switch (op) {
      case 0: C = v >> 7; r = v << 1 | C; break;
      case 1: C = v & 1; r = v >> 1 | C << 7; break;
      case 2: r = v << 1 | C; C = v >> 7; break;
      case 3: r = v >> 1 | C << 7; C = v & 1; break;
      case 4: r = v << 1; C = v >> 7; break;
      case 5: r = v >> 1 | v & 128; C = v & 1; break;
      case 6: r = v << 4 | v >> 4; C = 0; break;
      default: r = v >> 1; C = v & 1;
    }
    r &= 255; Z = r ? 0 : 1; N = H = 0; return r;
  }
  const spoff = () => { const e = f8(), s = e << 24 >> 24; Z = N = 0; H = (sp & 15) + (e & 15) > 15 ? 1 : 0; C = (sp & 255) + e > 255 ? 1 : 0; return sp + s & 0xFFFF; };
  function run() {
    const want = ie & iff & 31;
    if (want) {
      halted = false;
      if (ime) {
        ime = 0; eiSoon = 0; tick(); tick(); push(pc); tick();
        const n = 31 - Math.clz32(want & -want); iff &= ~(1 << n); pc = 0x40 + n * 8; return;
      }
    }
    if (halted) { tick(); return; }
    if (eiSoon) { ime = 1; eiSoon = 0; }
    const op = f8(), x = op >> 6, y = op >> 3 & 7, z = op & 7;
    if (x === 1) { if (op === 0x76) halted = true; else setr(y, getr(z)); return; }
    if (x === 2) { alu(y, getr(z)); return; }
    if (x === 0) switch (z) {
      case 0:
        if (y === 0) return;
        if (y === 1) { const a = f16(); wr(a, sp & 255); wr(a + 1 & 0xFFFF, sp >> 8); return; }
        if (y === 2) { f8(); if (arm) { fast ^= 1; arm = 0; div = 0; } return; }
        { const e = f8() << 24 >> 24; if (y === 3 || cond(y - 4)) { tick(); pc = pc + e & 0xFFFF; } return; }
      case 1:
        if (y & 1) { const a = hl(), b = pair(y >> 1), r = a + b; N = 0; H = (a & 0xFFF) + (b & 0xFFF) > 0xFFF ? 1 : 0; C = r > 0xFFFF ? 1 : 0; setp(2, r); tick(); }
        else setp(y >> 1, f16());
        return;
      case 2: {
        const p = y >> 1, a = p < 2 ? pair(p) : hl();
        if (p === 2) setp(2, a + 1); else if (p === 3) setp(2, a - 1);
        if (y & 1) R[7] = rd(a); else wr(a, R[7]);
        return;
      }
      case 3: setp(y >> 1, pair(y >> 1) + (y & 1 ? -1 : 1)); tick(); return;
      case 4: { const v = getr(y) + 1 & 255; Z = v ? 0 : 1; N = 0; H = v & 15 ? 0 : 1; setr(y, v); return; }
      case 5: { const v = getr(y) - 1 & 255; Z = v ? 0 : 1; N = 1; H = (v & 15) === 15 ? 1 : 0; setr(y, v); return; }
      case 6: setr(y, f8()); return;
      default:
        if (y < 4) { R[7] = rot(y, R[7]); Z = 0; }
        else if (y === 4) { let a = R[7], k = 0; if (H || !N && (a & 15) > 9) k = 6; if (C || !N && a > 0x99) { k |= 0x60; C = 1; } a = N ? a - k : a + k; R[7] = a; Z = a & 255 ? 0 : 1; H = 0; }
        else if (y === 5) { R[7] = ~R[7]; N = H = 1; }
        else { C = y === 6 ? 1 : C ^ 1; N = H = 0; }
        return;
    }
    switch (z) {
      case 0:
        if (y < 4) { tick(); if (cond(y)) { pc = pop(); tick(); } return; }
        if (y === 4) { wr(0xFF00 | f8(), R[7]); return; }
        if (y === 6) { R[7] = rd(0xFF00 | f8()); return; }
        { const v = spoff(); tick(); if (y === 5) { sp = v; tick(); } else setp(2, v); return; }
      case 1:
        if (!(y & 1)) { const v = pop(); if (y === 6) { R[7] = v >> 8; Z = v >> 7 & 1; N = v >> 6 & 1; H = v >> 5 & 1; C = v >> 4 & 1; } else setp(y >> 1, v); return; }
        if (y === 1 || y === 3) { pc = pop(); tick(); if (y === 3) ime = 1; return; }
        if (y === 5) pc = hl(); else { sp = hl(); tick(); }
        return;
      case 2:
        if (y < 4) { const a = f16(); if (cond(y)) { pc = a; tick(); } return; }
        { const a = y & 1 ? f16() : 0xFF00 | R[1]; if (y < 6) wr(a, R[7]); else R[7] = rd(a); return; }
      case 3:
        if (y === 0) { pc = f16(); tick(); return; }
        if (y === 1) {
          const c = f8(), r = c & 7, b = c >> 3 & 7, v = getr(r);
          if (c < 64) setr(r, rot(b, v)); else if (c < 128) { Z = v >> b & 1 ? 0 : 1; N = 0; H = 1; } else setr(r, c < 192 ? v & ~(1 << b) : v | 1 << b);
          return;
        }
        if (y === 6) { ime = 0; eiSoon = 0; return; }
        if (y === 7) { eiSoon = 1; return; }
        break;
      case 4: if (y < 4) { const a = f16(); if (cond(y)) { push(pc); pc = a; } return; } break;
      case 5:
        if (!(y & 1)) { push(y === 6 ? R[7] << 8 | Z << 7 | N << 6 | H << 5 | C << 4 : pair(y >> 1)); return; }
        if (y === 1) { const a = f16(); push(pc); pc = a; return; }
        break;
      case 6: alu(y, f8()); return;
      default: push(pc); pc = y * 8; return;
    }
    self.fault = "unknown instruction " + op.toString(16) + " at " + pc.toString(16); halted = true; ie = 0;
  }

  /* ---- sound: 32,768 samples a second, good enough for a page ---- */
  const ch = [0, 1, 2, 3].map(() => ({on: 0, len: 0, vol: 0, env: 0, ph: 0, f: 0, sw: 0})), RATE = 32768;
  const wave = new Float32Array(RATE); let at = 0, seq = 0, lfsr = 0x7FFF;
  const DUTY = [1, 3, 15, 252];
  function voice(a, v) {
    if (a === 0x26) { io[a] = v & 128; if (!(v & 128)) { for (let i = 0x10; i < 0x26; i++) io[i] = 0; for (const c of ch) c.on = 0; } return; }
    if (a < 0x26 && !(io[0x26] & 128)) return;
    io[a] = v;
    if (a >= 0x24) return;
    const n = (a - 0x10) / 5 | 0, r = (a - 0x10) % 5, c = ch[n], b = 0x10 + n * 5;
    if (r === 1) c.len = n === 2 ? 256 - v : 64 - (v & 63);
    if (n === 2 ? r === 0 && !(v & 128) : r === 2 && !(v & 248)) c.on = 0;
    if (r === 3 || r === 4) c.f = io[b + 3] | (io[b + 4] & 7) << 8;
    if (r === 4 && v & 128) {
      c.on = n === 2 ? io[b] >> 7 : io[b + 2] & 248 ? 1 : 0;
      if (!c.len) c.len = n === 2 ? 256 : 64;
      c.vol = io[b + 2] >> 4; c.env = io[b + 2] & 7; c.sw = io[0x10] >> 4 & 7; if (n === 2) c.ph = 0; if (n === 3) lfsr = 0x7FFF;
    }
  }
  function sample() {
    if (!(++seq & 63)) {   /* 512 times a second */
      const s = seq >> 6 & 7;
      for (let n = 0; n < 4; n++) {
        const c = ch[n], b = 0x10 + n * 5;
        if (!(s & 1) && io[b + 4] & 64 && c.len && !--c.len) c.on = 0;
        if (s === 7 && n !== 2 && io[b + 2] & 7 && --c.env <= 0) { c.env = io[b + 2] & 7; const v = c.vol + (io[b + 2] & 8 ? 1 : -1); if (v >= 0 && v < 16) c.vol = v; }
      }
      if ((s & 3) === 2 && io[0x10] & 0x70 && ch[0].on && --ch[0].sw <= 0) {
        const c = ch[0], d = c.f >> (io[0x10] & 7); c.sw = io[0x10] >> 4 & 7;
        const f = io[0x10] & 8 ? c.f - d : c.f + d; if (f > 2047) c.on = 0; else if (io[0x10] & 7) c.f = f;
      }
    }
    if (!self.loud) return;
    let l = 0, r = 0;
    for (let n = 0; n < 4; n++) {
      const c = ch[n]; if (!c.on) continue;
      let v;
      if (n < 2) { c.ph = (c.ph + 131072 / (2048 - c.f) / RATE) % 1; v = (DUTY[io[0x11 + n * 5] >> 6] >> (c.ph * 8 | 0) & 1 ? 1 : -1) * c.vol / 15; }
      else if (n === 2) { c.ph = (c.ph + 65536 / (2048 - c.f) / RATE) % 1; const i = c.ph * 32 | 0, w = io[0x30 + (i >> 1)], s = i & 1 ? w & 15 : w >> 4, q = io[0x1C] >> 5 & 3; v = q ? (s / 7.5 - 1) / [1, 2, 4][q - 1] : 0; }
      else {
        const x = io[0x22]; c.ph += 524288 / ((x & 7) || .5) / (2 << (x >> 4)) / RATE;
        for (let k = Math.min(c.ph | 0, 32); k--;) { const b = (lfsr ^ lfsr >> 1) & 1; lfsr = lfsr >> 1 | b << 14; if (x & 8) lfsr = lfsr & ~64 | b << 6; }
        c.ph %= 1; v = (lfsr & 1 ? -1 : 1) * c.vol / 15;
      }
      const m = io[0x25] >> n; if (m & 16) l += v; if (m & 1) r += v;
    }
    if (at < RATE) wave[at++] = (l * ((io[0x24] >> 4 & 7) + 1) + r * ((io[0x24] & 7) + 1)) / 160;
  }
  function sound() { const s = wave.slice(0, at); at = 0; return s; }

  function frame() { done = false; while (!done) run(); }
  self.loud = false;
  self.peek = peek;
  self.sram = sram;   /* cartridge RAM: the page's wallet leaves the ROM a note there (docs/PAY.md) */
  return self;
}
if (typeof module !== "undefined") module.exports = GBC;
