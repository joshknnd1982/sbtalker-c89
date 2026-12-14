# SBTalker (SmoothTalker 3.5) in portable C89

A reimplementation of First Byte SmoothTalker 3.5, the Sound Blaster `SBTALKER.EXE` engine and voice of Dr. Sbaitso, with an NVDA synthesizer add-on. It produces exactly the original phoneme strings and audio samples.

- All engine data embedded
- Text to phonemes, speech and exception dictionary
- NVDA add-on for 32-bit and 64-bit NVDA

## Download

Compiled packages are under [Releases](https://github.com/joshknnd1982/sbtalker-c89/releases). To install the NVDA add-on, open the `.nvda-addon` file while NVDA is running.

## Build

```sh
make
make check ORIG=/path/to/SBTALKER.EXE
```

The add-on is built on Windows with `nvda\build_addon.bat` and both MinGW-w64 toolchains.

## Documentation

- [Full technical README](https://github.com/joshknnd1982/sbtalker-c89/blob/main/README.md)
- [NVDA add-on notes](https://github.com/joshknnd1982/sbtalker-c89/blob/main/nvda/README.md)

## Rights

The embedded tables and waveforms were extracted from `SBTALKER.EXE` ((c) 1983-1990 First Byte) and remain subject to the original copyright. This repository has no licence file.
