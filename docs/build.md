# Build

All commands run on Linux (or Windows with WSL). Nothing here needs a file of the game, except the last section.

## PC

```
sudo apt install git cmake build-essential python3 libsdl2-dev
cmake --preset desktop-debug && cmake --build --preset desktop-debug
cmake --preset desktop-asan && cmake --build --preset desktop-asan && ctest --preset desktop-asan
```

Without a display use the `_headless` programs. Three tests need the game and are skipped.

## Miyoo Mini (OnionOS)

```
mkdir -p ~/opt/dl && cd ~/opt/dl
curl -sSfL -o miyoomini-toolchain.tar.xz \
  https://github.com/shauninman/miyoomini-toolchain-buildroot/releases/download/v0.0.3/miyoomini-toolchain.tar.xz
sha256sum miyoomini-toolchain.tar.xz   # e158b6ebde0c933ecd57b36760fb8602fad4176a09fb61559dc7bcffe6624f2e
cd ~/opt && tar xJf dl/miyoomini-toolchain.tar.xz
```

```
export MIYOO_TOOLCHAIN=~/opt/miyoomini-toolchain
cmake --preset miyoo-release && cmake --build --preset miyoo-release
```

The programs use the SDL 1.2 that OnionOS has. The toolchain has the same version to link against.

## 64-bit ARM handhelds (ROCKNIX)

```
mkdir -p ~/opt/dl/a64 ~/opt/aarch64 && cd ~/opt/dl/a64
curl -sSfLO https://developer.arm.com/-/media/Files/downloads/gnu-a/9.2-2019.12/binrel/gcc-arm-9.2-2019.12-x86_64-aarch64-none-linux-gnu.tar.xz
md5sum gcc-arm-9.2-2019.12-x86_64-aarch64-none-linux-gnu.tar.xz   # 23ecc1dc528253c43e43365c6d923ec3
cd ~/opt/aarch64 && tar xf ~/opt/dl/a64/gcc-arm-9.2-2019.12-x86_64-aarch64-none-linux-gnu.tar.xz
ln -s gcc-arm-9.2-2019.12-x86_64-aarch64-none-linux-gnu toolchain
```

SDL2 is only linked against; the device loads its own. Put the PC's SDL2 headers into `~/opt/aarch64/sdl2/include/SDL2/` and a 64-bit ARM `libSDL2-2.0.so.0` (for example from a ROCKNIX system image: `unsquashfs SYSTEM 'usr/lib/libSDL2-2.0.so.0.*'`) into `~/opt/aarch64/sdl2/lib/`.

```
export AARCH64_TOOLCHAIN=~/opt/aarch64/toolchain GRIDCORE_SDL2_AARCH64=~/opt/aarch64/sdl2
cmake --preset aarch64-release
cmake --build --preset aarch64-release --target gridcore_viewer gridcore_setup gridcore_screen
```

## A download for players

`python3 tools/release.py OUT_DIR miyoo --zip` (or `rocknix`). It takes the programs of the builds above and a fixed list of our own files, nothing else.

## The game's files on a PC

The device makes them at the first start. `tools/convert/make_pack.py "/path/to/Into the Breach" OUT_DIR` makes them on a PC, to compare. It also needs `vorbis-tools` and [vgmstream](https://github.com/vgmstream/vgmstream) (`vgmstream-cli`, tested with r2117). Never put its results into the repository or a release.
