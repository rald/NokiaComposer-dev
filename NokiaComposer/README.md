# Nokia Composer (C + SDL2)

A lightweight, zero-extra-dependency C program that parses **Nokia Composer** notation text files, synthesizes classic piezo square-wave audio, exports a 16-bit PCM `.wav` file, and optionally plays the result through **SDL2**.

> **Note on MP3:** SDL2 does not include an MP3 encoder, and writing a compliant MPEG-1 Layer III encoder from scratch in C requires substantial DSP code. This tool outputs standard `.wav` files directly and can be paired with `ffmpeg` or `lame` to produce `.mp3` files.

## Features

* **Full Nokia Composer Notation Support:**
  * **Note lengths:** `1`, `2`, `4`, `8`, `16`, `32`
  * **Dotted durations:** `4.e2`, `8.-`, `16.#f1` (1.5x duration)
  * **Accidentals:** Prefix or postfix sharps (`#f2`, `f#2`) and flats (`eb2`, `bb1`)
  * **Rests:** `-` or `p` (`4-`, `8p`)
  * **Octaves:** Nokia octaves `1`–`3` (`C4`–`C6`) and extended octaves `4`–`7`
  * **Inline tempo changes:** `BPM=160` or `T=160` anywhere in the tune file
* **Authentic Piezo Articulation:** Applies a short end-of-note gap (up to 15 ms) and micro-fades to avoid clicks and keep repeated notes distinct.
* **Silent WAV Export by Default:** Writes `.wav` without auto-playing; pass `--play` or `-p` to audition via SDL2.
* **Minimal Dependencies:** Standard C library, math library (`-lm`), and SDL2 (`-lSDL2`).

## Dependencies

* A C compiler (`gcc` or `clang`)
* **SDL2** development headers and libraries

### Installing SDL2

* **Ubuntu / Debian:**
  ```bash
  sudo apt update && sudo apt install libsdl2-dev