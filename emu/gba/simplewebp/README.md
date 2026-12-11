# simplewebp

A WebP decoder in one C header, by Google Inc., Miku AuahDark and contributors. BSD-3-Clause, with Google's WebM patent grant; both are at the end of `simplewebp.h`.

Source: https://github.com/MikuAuahDark/simplewebp at commit 749fea43 (version 20260718).

Pico Advance decodes slot's cart label scans with it (`emu/gba/pico_labels.c`, behind its own guard and a fixed memory arena).

Two changes from the source, each marked "Pico Advance" in the code:

1. `swebp__proxy_read`: a read past a chunk's end gives only what is left. It returned more than was asked for, so a short chunk could overwrite the reader's buffer.
2. `swebp__decode_lossy`: the frame's first partition is checked against the bytes after the 10 byte frame header, the bytes `swebp__load_vp8_header` gets. It was checked against the whole chunk, so a bad length could read past the chunk.

`tools/pico_advance/test_pa_labels.c` decodes broken copies of real scans with the sanitizers on. The source without change 1 fails that test.
