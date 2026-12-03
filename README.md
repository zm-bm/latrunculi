# Latrunculi

Latrunculi is a free and open-source UCI chess engine written in C++23. It uses
bitboards, multithreaded principal variation search, and HalfKP NNUE evaluation
with [pretrained weights from Stockfish 12](networks/README.md).

Version 1.2.0 has an unofficial strength estimate of roughly 2,950 CCRL Blitz Elo,
based on [12,032 games against six reference engines](docs/releases/1.2.0.md#ccrl-blitz-estimate).

## Download and run

Linux binaries and source archives are available on the
[releases page](https://github.com/zm-bm/latrunculi/releases).
Add the downloaded executable as a UCI engine in your chess GUI.

## Build

To build on Linux x86-64, install CMake 3.23+, Git, and GCC 13+ or Clang 18+
with a C++23 standard library:

```bash
git clone --recurse-submodules https://github.com/zm-bm/latrunculi.git
cd latrunculi
cmake --preset release
cmake --build --preset release
```

The NNUE network is included in the executable; no separate download is needed.

Linux is the primary development platform. [CI](.github/workflows/ci.yml) also
defines macOS and Windows builds. MSVC and clang-cl are unsupported.

The build produces `build/release/latrunculi`.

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
The bundled network is distributed under [CC0](networks/LICENSE).
