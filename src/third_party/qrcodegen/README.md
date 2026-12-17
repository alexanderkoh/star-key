# qrcodegen (vendored)

- Source: https://github.com/nayuki/QR-Code-generator, directory `c/`
- Commit: 9a217d443937f60cc56c1458c39a211d7f2d3af5 (2026-11-03)
- License: MIT, the text is in the header of both files
- Changes: none.
- Use: not linked into the ROM. `tests/host/test_qr.c` compiles it on the host
  as the reference for `src/qr/qrenc.c`, which adapts parts of it and carries
  its notice. Up to v0.1.0 the ROM compiled it directly (in `src/qr/qr.c`).
