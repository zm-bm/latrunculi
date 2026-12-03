# Latrunculi

Latrunculi is a free and open-source UCI chess engine written in C++23. It uses
bitboards, multithreaded principal variation search, and HalfKP NNUE evaluation
with pretrained weights from Stockfish 12.

Version 2.0.0 is estimated at
[roughly 3,400 CCRL Blitz Elo](docs/releases/2.0.0.md#ccrl-blitz-estimate).

## Download and run

Linux binaries and source archives are available on the
[releases page](https://github.com/zm-bm/latrunculi/releases).
Add the downloaded executable as a UCI engine in your chess GUI.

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

## License

Latrunculi is licensed under the [GNU General Public License v3.0](LICENSE.txt).
The bundled [Stockfish 12 network](networks/README.md) is distributed under
[CC0](networks/LICENSE).
