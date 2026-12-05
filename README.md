# Latrunculi

Latrunculi is a free and open-source UCI chess engine written in C++23. It uses
bitboards, multithreaded principal variation search, and HalfKP NNUE evaluation
with pretrained weights from Stockfish 12.

Version 2.0.1 is estimated at
[roughly 3,400 CCRL Blitz Elo](docs/releases/2.0.0.md#ccrl-blitz-estimate).

## Download and run

Linux and Windows AVX2 binaries and source archives are available on the
[releases page](https://github.com/zm-bm/latrunculi/releases).
Add the downloaded executable as a UCI engine in your chess GUI.
Search uses one thread by default. Configure `Threads` and `Hash` through your
chess GUI.

## Build

Linux is the primary platform. macOS and Windows are also supported.
MSVC and clang-cl are unsupported.

To build on Linux x86-64, install CMake 3.23+, Git, and GCC 13+ or Clang 18+
with a C++23 standard library:

```bash
git clone --recurse-submodules https://github.com/zm-bm/latrunculi.git
cd latrunculi
cmake --preset release
cmake --build --preset release
```

The build produces `build/release/latrunculi` with the NNUE network embedded.

## Development

Latrunculi includes code written by hand and with assistance from OpenAI Codex.
I review, revise, and test all code.

Build and run the C++ unit, integration, and randomized stress tests:

```bash
cmake --preset release-dev
cmake --build --preset release-dev
ctest --preset release-dev
```

Additional presets in [CMakePresets.json](CMakePresets.json) include `profile`,
`asan-ubsan`, and `tsan`.

- [Architecture](docs/architecture.md)
- [Roadmap](docs/roadmap.md)

## Acknowledgements

- [Stockfish](https://github.com/official-stockfish/Stockfish), for the pretrained
  Stockfish 12 NNUE network and evaluation reference implementation.
- [Weiss](https://github.com/TerjeKir/weiss) and
  [Ethereal](https://github.com/AndyGrant/Ethereal), for references during search
  development.
- [Pradyumna Kannan](https://pradu.us/old/Nov27_2008/Buzz/research/magic/Bitboards.pdf),
  for the magic-bitboard constants.
- [Chess Programming Wiki](https://chessprogramming.org/), for reference material
  and move-generation test positions.
- [OpenBench](https://github.com/AndyGrant/OpenBench), for parameter tuning and
  strength testing.

## License

Latrunculi is licensed under the [GNU General Public License v3.0](LICENSE.txt).
The bundled [Stockfish 12 network](networks/README.md) is distributed under
[CC0](networks/LICENSE).
