// Minimal standalone QR Code (Byte mode, Level L, versions 1..6) SVG renderer.
// No external CDN dependencies — suitable for air-gapped school deployments.
(function (global) {
  "use strict";

  // [version]: [size, totalDataCodewords, ecCodewordsPerBlock, alignmentCenters]
  const VERSIONS = {
    1: [21, 19, 7, []],
    2: [25, 34, 10, [6, 18]],
    3: [29, 55, 15, [6, 22]],
    4: [33, 80, 20, [6, 26]],
    5: [37, 108, 26, [6, 30]],
    6: [41, 136, 18, [6, 34]], // version 6-L uses 2 blocks of 68 data + 18 EC
  };

  function gfMul(a, b) {
    let r = 0;
    for (let i = 0; i < 8; i++) {
      if (b & 1) r ^= a;
      const hi = a & 0x80;
      a = (a << 1) & 0xff;
      if (hi) a ^= 0x1d;
      b >>= 1;
    }
    return r;
  }

  function rsGenerator(deg) {
    let g = [1];
    let root = 1;
    for (let i = 0; i < deg; i++) {
      const next = new Array(g.length + 1).fill(0);
      for (let j = 0; j < g.length; j++) {
        next[j] ^= g[j];
        next[j + 1] ^= gfMul(g[j], root);
      }
      g = next;
      root = gfMul(root, 2);
    }
    return g;
  }

  function rsCompute(data, ecLen) {
    const gen = rsGenerator(ecLen);
    const rem = new Array(ecLen).fill(0);
    for (const b of data) {
      const factor = b ^ rem.shift();
      rem.push(0);
      for (let i = 0; i < ecLen; i++) {
        rem[i] ^= gfMul(gen[i + 1], factor);
      }
    }
    return rem;
  }

  function encodeData(bytes) {
    let ver = 0;
    for (let v = 1; v <= 6; v++) {
      if (bytes.length + 2 <= VERSIONS[v][1]) {
        ver = v;
        break;
      }
    }
    if (!ver) return null;
    const [, dataCap, ecLen] = VERSIONS[ver];
    const bits = [];
    const push = (val, n) => { for (let i = n - 1; i >= 0; i--) bits.push((val >> i) & 1); };
    push(0b0100, 4); // Byte mode
    push(bytes.length, 8);
    for (const b of bytes) push(b, 8);
    const maxBits = dataCap * 8;
    for (let i = 0; i < 4 && bits.length < maxBits; i++) bits.push(0);
    while (bits.length % 8 !== 0) bits.push(0);
    const cw = [];
    for (let i = 0; i < bits.length; i += 8) {
      let b = 0;
      for (let j = 0; j < 8; j++) b = (b << 1) | bits[i + j];
      cw.push(b);
    }
    const pads = [0xec, 0x11];
    let pi = 0;
    while (cw.length < dataCap) cw.push(pads[pi++ & 1]);

    if (ver === 6) {
      const b1 = cw.slice(0, 68), b2 = cw.slice(68, 136);
      const e1 = rsCompute(b1, ecLen), e2 = rsCompute(b2, ecLen);
      const out = [];
      for (let i = 0; i < 68; i++) out.push(b1[i], b2[i]);
      for (let i = 0; i < ecLen; i++) out.push(e1[i], e2[i]);
      return { ver, codewords: out };
    }
    return { ver, codewords: cw.concat(rsCompute(cw, ecLen)) };
  }

  function buildMatrix(text) {
    const bytes = Array.from(new TextEncoder().encode(String(text)));
    const enc = encodeData(bytes);
    if (!enc) return null;
    const [size, , , align] = VERSIONS[enc.ver];
    const grid = Array.from({ length: size }, () => new Int8Array(size).fill(-1));
    const func = Array.from({ length: size }, () => new Uint8Array(size));

    const setFunc = (r, c, v) => {
      if (r < 0 || c < 0 || r >= size || c >= size) return;
      grid[r][c] = v ? 1 : 0;
      func[r][c] = 1;
    };

    const finder = (r0, c0) => {
      for (let dr = -1; dr <= 7; dr++) {
        for (let dc = -1; dc <= 7; dc++) {
          const r = r0 + dr, c = c0 + dc;
          if (r < 0 || c < 0 || r >= size || c >= size) continue;
          const on = (dr >= 0 && dr <= 6 && (dc === 0 || dc === 6))
            || (dc >= 0 && dc <= 6 && (dr === 0 || dr === 6))
            || (dr >= 2 && dr <= 4 && dc >= 2 && dc <= 4);
          setFunc(r, c, on ? 1 : 0);
        }
      }
    };
    finder(0, 0);
    finder(0, size - 7);
    finder(size - 7, 0);

    for (let i = 8; i < size - 8; i++) {
      setFunc(6, i, (i & 1) === 0 ? 1 : 0);
      setFunc(i, 6, (i & 1) === 0 ? 1 : 0);
    }

    for (const r0 of align) {
      for (const c0 of align) {
        if (func[r0][c0]) continue;
        for (let dr = -2; dr <= 2; dr++) {
          for (let dc = -2; dc <= 2; dc++) {
            const m = Math.max(Math.abs(dr), Math.abs(dc));
            setFunc(r0 + dr, c0 + dc, m !== 1 ? 1 : 0);
          }
        }
      }
    }

    // Reserve format info + dark module
    for (let i = 0; i <= 8; i++) {
      if (!func[8][i]) setFunc(8, i, 0);
      if (!func[i][8]) setFunc(i, 8, 0);
    }
    for (let i = 0; i < 8; i++) {
      setFunc(8, size - 1 - i, 0);
      setFunc(size - 1 - i, 8, 0);
    }
    setFunc(size - 8, 8, 1);

    // Place data bits with mask 0: (r + c) % 2 === 0
    const allBits = [];
    for (const b of enc.codewords) {
      for (let i = 7; i >= 0; i--) allBits.push((b >> i) & 1);
    }
    let bi = 0;
    let upward = true;
    for (let col = size - 1; col > 0; col -= 2) {
      if (col === 6) col--;
      for (let step = 0; step < size; step++) {
        const r = upward ? size - 1 - step : step;
        for (let dx = 0; dx < 2; dx++) {
          const c = col - dx;
          if (func[r][c]) continue;
          const bit = bi < allBits.length ? allBits[bi++] : 0;
          grid[r][c] = bit ^ (((r + c) & 1) === 0 ? 1 : 0);
        }
      }
      upward = !upward;
    }

    // Format bits for EC Level L (01) + Mask 0 (000) -> 0x77c4 (15 bits, MSB first)
    const fmt = 0x77c4;
    const fmtBit = (i) => (fmt >> (14 - i)) & 1;
    const coords1 = [
      [8, 0], [8, 1], [8, 2], [8, 3], [8, 4], [8, 5], [8, 7], [8, 8],
      [7, 8], [5, 8], [4, 8], [3, 8], [2, 8], [1, 8], [0, 8],
    ];
    for (let i = 0; i < 15; i++) {
      const [r, c] = coords1[i];
      grid[r][c] = fmtBit(i);
    }
    for (let i = 0; i < 7; i++) grid[size - 1 - i][8] = fmtBit(i);
    for (let i = 7; i < 15; i++) grid[8][size - 15 + i] = fmtBit(i);

    return grid;
  }

  function toSVG(text, px) {
    const grid = buildMatrix(text);
    if (!grid) return "";
    const n = grid.length;
    const q = 4;
    const total = n + q * 2;
    let d = "";
    for (let r = 0; r < n; r++) {
      for (let c = 0; c < n; c++) {
        if (grid[r][c] === 1) d += "M" + (c + q) + "," + (r + q) + "h1v1h-1z";
      }
    }
    const sz = px || 160;
    return '<svg xmlns="http://www.w3.org/2000/svg" width="' + sz + '" height="' + sz +
      '" viewBox="0 0 ' + total + " " + total + '" shape-rendering="crispEdges">' +
      '<rect width="100%" height="100%" fill="#ffffff"/>' +
      '<path d="' + d + '" fill="#000000"/></svg>';
  }

  global.BitrelayQR = { toSVG, buildMatrix };
})(typeof window !== "undefined" ? window : globalThis);
