# Building Pico Advance

```sh
git clone --recursive https://github.com/ChunkLeChuck/pico-advance.git
cd pico-advance
./build_konkr_kpa.sh     # out/lk_a_kpa_signed.img and out/sdcard/ (the card)
```

It needs Linux, Python 3 with Pillow and numpy, `openssl`, and `arm-none-eabi-gcc` for the
emulator cores. The LK itself builds with the toolchain in `gcc/`.

Every push to `main` is built and tested on GitHub Actions (`.github/workflows/pico-advance.yml`).
A tag `v<VERSION>` (the `VERSION` file, which Settings > About shows) makes a draft release with
the flash package, the SD card package and Pico Advance Setup for Windows, macOS and Linux (each
setup zip holds the program beside the SD card package's files, and on Windows the flash
package's).
