#include <gtest/gtest.h>

#include <sstream>
#include <string>

#include "board/board.hpp"
#include "board/notation.hpp"
#include "eval/evaluation.hpp"
#include "eval/network.hpp"

namespace {

// Raw scores from Stockfish c306d838697011da0a960758dde3f7ede6849060,
// using Eval::NNUE::compute_eval() without hybrid evaluation or score adaptation.
// Network SHA256: 82215d0fd0df3cde17fc47ac024c5b5736823ec390200abdd705c44660c69ee4
// Corpus SHA256: a398cabe32de067e6343d1eb46a69e79871b9d6a489d55f1feac42fed7a2b883
// From 10,000 generated histories (seed 98170) plus 33 explicit special cases:
// select zero-based indices 0, 625, ..., 9375 and all special cases (10000..10032).
// The complete 10,033-case corpus matched before these references were frozen.
struct ReferenceCase {
    int corpus_index;
    const char* start_fen;
    const char* moves;
    int raw;
};

constexpr ReferenceCase cases[] = {
    {0, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "a2a4", 41},
    {625,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "a2a3 c7c5 b2b3 h7h5 h2h3 a7a6 e2e4 h8h7 g2g4 b8c6 a1a2 c6a7 g4h5 h7h8 g1e2 a7c6 e4e5 "
     "d8c7 c2c4 e8d8 f2f3 a8b8 a2c2 d8e8 h1h2 g8h6 e1f2 d7d6 e2g1 c6b4 h2h1 d6e5 c2c3 b4d5 "
     "f2e2 b8a8 f1g2 d5b6 c3c2 h6g4 c2a2 c8d7 a2b2 d7c8 h3g4 f7f5 e2d3 h8g8 d1e1 c7b8 b1c3 "
     "g8h8 h1h2 h8h6 e1e5 b8a7 a3a4 a7b8 e5d5 b8g3 c3b5 g7g6 d3e2 g3c7 d5c5 g6g5 a4a5 h6h8 "
     "e2f1 b6c4 g4f5 c7g3 b2c2 h8h7 g1e2 c4e5 c2c4 e8d7 b5a3 f8h6 a3b1 d7e8 e2f4 e5f3 f1e2 "
     "f3e1 c1a3 a8b8 c4c2 e7e6 f4h3 e1g2 c5e5 g3e5 e2f3 e8d8 c2c1 h7e7 f3g4 e7g7 h3g5 e5g3 "
     "g4g3 g2h4 h2h1 g7c7 c1c5 h4f3 h1h3 d8d7 c5c1 e6f5 g5f3 h6e3",
     1048},
    {1250,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "b1a3 d7d6 g2g4 c7c6 h2h4 e7e6 f1h3 c8d7 f2f3 f7f5 d2d3 h7h5 b2b3 g8f6 h1h2 d6d5 a3c4 "
     "h8h6 e2e4 h6h7 c4b6 h7h8 e1f1 a7a6 c2c3 e6e5 d3d4 h5g4 c1b2 d8e7 e4d5 g4f3 c3c4 e7d6 "
     "g1f3 d6e6 a1b1 g7g6 h2c2 e6g8 b3b4 h8h7 d5c6 g8g7 d1d3 d7c8 f3e1 g7e7 b1c1 h7f7 b2a3 "
     "f7h7 c2c3 f6d7 h4h5 d7c5 c1b1 a6a5 d4e5 e7c7 b4b5 f8h6 d3e2 h7g7 e1c2 b8c6 e2e3 c6b4 "
     "e3f3 c7d7 b1b4 g7f7 f3f2 a8a7 b4b2 c5e6 a3d6 h6f4 f2g3 d7c6 c4c5 c6d5 b6d7 d5c5 g3g1 "
     "a5a4 g1f2 e6d8 f2d4 f7g7 h3g4 d8c6 d4d5 c5d5 d7f6 e8d8 f6h7 d5b5 f1g2 b5f1 g2f1",
     -1237},
    {1875,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "f2f4 a7a6 d2d4 g7g6 c2c4 f7f5 g1f3 g6g5 c1e3 a8a7 a2a3 b7b5 d1a4 c7c5 e3g1 a7b7 g2g3 "
     "d7d5 a1a2 b8d7 a4a6 e8f7 a6g6 h7g6 f4g5 d8b6 g1f2 f8g7 e2e4 b5b4 f3g1 g7e5 e1d1 b4b3 "
     "f1d3 b6a5 c4d5 b7b6 f2e1 a5a8 d1e2 h8h6 e1b4 h6h3 e2d2 d7f8 g3g4 a8a7 d3e2 e5c7 g4f5 "
     "a7a3 f5g6 f8g6 d2d1 a3a4 d1c1 f7g7 e2d1 h3h5 d1g4 c5c4 b4c3 b3a2 g4d7 c8d7 c3a5 d7g4 "
     "b1a3 c7f4 a5d2 g4c8 h2h3 h5h3 a3b1 b6b4 g1h3 a2b1q c1b1 f4c7 h1g1 c8g4 g1h1 g4h5 "
     "h1d1 c7d6 d1f1 d6c5 f1g1 g8f6 b1c1 a4b3 h3f2 h5f3 g1d1 f6g4 d5d6 c5b6 d6d7 b3c3 d2c3 "
     "b6d4 d7d8b b4b8 c3b4 g4h2 d1d3 d4b6 d3d4 b6c7 b4d6",
     644},
    {2500,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "g2g4 b7b5 g4g5 f7f5 h2h4 b8c6 b1c3 c6e5 g1h3 e5c6 a1b1 e8f7 b2b3 f7e6 c3b5 c6a5 c2c3 "
     "d7d6 f2f3 c7c5 f3f4 h7h5 c3c4 c8a6 b5c7 e6f7 a2a3 a5b3 d1c2 d8c8 a3a4 c8b8 c2d1 b3a5 "
     "e1f2 g7g6 f2g2 h8h6 g2h2 a5c4 e2e3 a6b7 b1b2 c4e3 d1c2 e7e5 g5h6 e3d1 b2b3 f7e7 b3b2 "
     "d1f2 f4e5 b7h1 b2a2 f8h6 e5e6 h1f3 c2b2 a7a5 c7a6 h6d2 b2g7 e7e8 a2a3 f3d5 g7e5 b8b2 "
     "a3g3 a8c8 e5h8 e8d8 g3g5 d5a8 f1c4 a8h1 h8h5 h1a8 h5h6 b2a2 c4d5 g8h6 d5e4 h6g8 h3g1 "
     "a2a4 e4h1 d2b4 h1d5 g8h6 d5b7 a4a2 b7a8 c8c6 a8b7 h6g4 h2g2 a5a4 g5g6 a2c4",
     -682},
    {3125,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "g1h3 g7g5 a2a4 h7h5 b2b4 a7a6 e2e3 a6a5 h3g1 b8c6 c1a3 h8h6 f1a6 h6h7 f2f3 a8b8 h2h3 "
     "d7d5 g2g3 c8f5 e1e2 a5b4 d1e1 g8f6 b1c3 f5c2 c3a2 c6d4 e2f1 d8d7 e1c1 d7f5 a6c4 f5f3 "
     "f1e1 b7b6 a3b4 f3f2 e1f2 g5g4 b4a3 c2g6 h3g4 b8a8 a3c5 f6d7 h1h3 a8a7 e3d4 a7a8 f2e2 "
     "f8h6 c5b4 a8a6 c1f1 d5c4 e2d1 a6a7 d1c1 d7c5 f1f2 a7b7 d4d5 e7e6 g1f3 b7b8 f3e1 g6e4 "
     "b4a5 h6e3 f2f7 e8d8 e1f3 c7c6 h3h5 e4d5 f7a7 h7f7 f3e1 d8e8 a5b4 f7f8 h5h3 c5d7 c1c2 "
     "d7c5 a2c3 e3g5 a7e7 g5e7 c3d5",
     -1145},
    {3750,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "b2b3 f7f5 f2f4 h7h6 e1f2 b8a6 b1a3 e7e6 d2d3 d8e7 e2e4 e7h4 f2e3 b7b6 g2g4 g8e7 e3f3 "
     "c7c6 f1e2 c6c5 d1e1 c8b7 e1f1 h6h5 a3c4 h4f2 f1f2 h5g4 f3e3 f5e4 h2h4 h8h4 c1b2 g7g5 "
     "d3d4 f8h6 e2f1 h4h3 h1h3 e7d5 e3e2 e8c8 f2g2 a6c7 c2c3 a7a6 a2a3 d8f8 e2f2 c7b5 f2g3 "
     "c8b8 h3h4 f8f7 h4h5 f7h7 h5h4 b8c7 g3f2 h7f7 f2e2 e6e5 a1e1 c5d4 f4f5 c7b8 g2h2 h6f8 "
     "e1c1 f7g7 c3d4 f8c5 d4e5 d5c3 b2c3 b5c7 c1a1 c5f2 c3a5 f2h4",
     2681},
    {4375, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "d2d4 d7d5 b2b3", 25},
    {5000,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "g1h3 h7h6 a2a4 b7b5 a1a3 c7c6 b2b4 c6c5 f2f4 f7f5 a4a5 c8a6 d2d3 c5b4 c2c3 e8f7 c3b4 "
     "g8f6 g2g3 d8c8 a3a2 c8d8 c1b2 e7e6 a2a3 f6e8 b2f6 h8h7 h3g5 h6g5 a3a4 h7h8 d1d2 d8a5 "
     "f6d8 f8c5 d2c2 a5b4 c2c3 e8d6 b1d2 f7g8 d3d4 h8h5 e1f2 d6c4 f1g2 b5a4 d8f6 h5h4 c3b3 "
     "c4b6 b3a4 g8f7 f2e3 b4a4 d2f3 f7g6 g3g4 a6b5 f6g7 b5e2 h1f1 g5f4 e3d2 h4h8 g4g5 c5f8 "
     "g2h1 g6g7 f1a1 a4b4 d2c1 b4c5 d4c5 e2f1 c1b2 d7d5 h2h3 h8h5 a1a2 f1c4 f3h4 h5h7 h4g6 "
     "f8d6 g6h8 g7h8 a2a3 h7h6 h1g2 d6e5 a3c3 b8d7 g5h6 b6a4 b2c2 c4a2 g2e4 e5b8 c3b3 a2b3 "
     "c2b1 a4b2 e4f3 d5d4 b1a1 b3d1 c5c6 d7f6 f3h5 d1b3 h5g4 b3c2 g4e2 c2d3 a1a2 f6h5 e2f3",
     2680},
    {5625,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "b1c3 a7a6 b2b4 g8h6 c3b1 g7g5 g1f3 e7e6 d2d3 f8d6 a2a3 a8a7 c2c4 b8c6 d3d4 b7b5 c4c5 "
     "h8g8 d4d5 d6g3 d1d3 c6d4 f2g3 g8g7 d5e6 a7a8 b1d2 f7f5 c1b2 a8a7 a1c1 f5f4 c1c3 g7g6 "
     "e1f2 a7b7 d3d4 d8f6 a3a4 a6a5 c3e3 f6e7 g3g4 d7d6 c5c6 h6g4 f2e1 f4e3 f3g1 e3d2 d4d2 "
     "e7e6 d2c2 e6f7 e2e3 g4f6 g1f3 c8g4 a4b5 a5b4 g2g3 f7a2 c2e4 e8f8 h2h3 h7h5 e1d1 a2f7 "
     "f1d3 f7d5 e4d5 f6e8 d1e1 g6f6 f3e5 f6g6 d5d4 g6g7 e1f2 g4f5 d3e4 h5h4 b2a3 f5h3 g3g4 "
     "g7h7 e5d3 h3g2 d4b4 h7h5 e4f5 h5h7 b4c4 b7b6 d3c1 g2h3 f2e1 e8g7 e1e2 b6a6 f5h7 a6a5 "
     "h7g8 a5a4 g8h7 a4a7 c4g8 f8e7 g8e8",
     -1228},
    {6250,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "d2d3 a7a5 c1d2 g7g6 g1f3 g8h6 d1c1 f7f6 b1a3 b7b6 b2b3 a8a6 g2g3 d7d5 f3h4 e8d7 d2e3 "
     "e7e5 h1g1 h6f5 f2f4 f8e7 e3c5 f5h6 c5f2 h8g8 a3b1 g8f8 h4g2 d7e6 f4e5 b8c6 b1c3 d8d7 "
     "e2e3 e7a3 d3d4 e6f5 c3b5 a6a7 g2h4 f5e6 e5f6 a3d6 c1d1 d7f7 b5d6 f7d7 d6f5 a7a8 d1d3 "
     "d7g7 a1b1 a5a4 f5h6 g7d7 d3e4 e6f6 f1b5 d5e4 g1h1 f8h8 b5a4 f6e7 c2c3 c6d4 b3b4 a8a4 "
     "b1a1 d7b5 h4f3 d4c6 a1b1 c6b8 h2h4 b5e8 b1c1 a4a7 f3d4 a7a4 e1d2 h8f8 c1c2 f8f7 d2e2 "
     "f7g7 h6f5 e7f6 h1h3 e8e6 f5h6 a4a2 f2e1 e6g8 b4b5 b8d7 e2f1 c8b7 e1f2 d7e5 f1e1 a2a3",
     -1629},
    {6875,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "c2c3 e7e5 g1h3 b7b5 g2g4 b8a6 f2f3 c8b7 d2d3 a6b4 g4g5 e8e7 f1g2 c7c6 b1d2 f7f6 h1g1 "
     "e7d6 g1f1 d8e7 a2a4 a8d8 d1b3 b4a2 b3b5 b7a6 d2b3 c6c5 b5c4 d6c7 a1b1 a6c8 e2e3 c7c6 "
     "e1d1 c6b6 c4b5 b6c7 f1g1 g7g6 b5a6 d8e8 b3a1 f8h6 g5f6 h6f4 c1d2 f4h2 g2f1 c5c4 a6d6 "
     "c7b7 d1e2 h7h6 g1g4 a7a5 d6e5 c4d3 e2d3 e7c5 e5d6 h2g1 d6e5 g8f6 e5h5 b7c6 g4g2 c5e7 "
     "b2b3 e7e3 d3c4 e3d2 b3b4 h8h7 h5g6 c6b7 f1d3 e8g8 g6g4 d2c3 c4b5 h7e7 g4g3 g8h8 a1c2 "
     "b7a8 b1b2 c3d4 g2d2 d4f4 g3h2 g1f2 d3e2",
     2270},
    {7500,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "f2f3 a7a6 b2b4 b8c6 f3f4 c6b4 h2h4 e7e6 c1b2 f7f5 h1h2 a8b8 e2e3 b4c6 b1c3 d8h4 g2g3 "
     "c6b4 d1g4 b4d5 e1d1 f8d6 g4e2 b7b6 a2a3 d6c5 g1f3 d5f6 h2g2 c5a3 c3b1 g7g5 e2b5 h4h3 "
     "b1a3 g5f4 b5b4 h3h5 d1e1 a6a5 c2c3 g8e7 b4b6 h5h2 a1b1 b8b7 b6c5 b7b2 c5f5 h7h6 e3f4 "
     "h2h3 f5g4 b2a2 f1c4 a5a4 b1c1 c8a6 f3h2 e7d5 d2d4 a6b5 a3b1 a2e2 e1d1 e2g2 b1d2 b5c4 "
     "c1b1 g2g1 d1c2 c4e2 g4g5 e2c4 b1b8 e8e7 f4f5 c4a2 d2b3 h3g4 b8h8 h6h5 h8h7",
     1780},
    {8125,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "c2c4 c7c5 f2f3 d7d6 h2h4 c8e6 d2d3 a7a6 c1d2 d8c8 d2e3 a6a5 b2b3 a5a4 e3c5 c8c5 g2g3 "
     "c5c4 e2e4 b8d7 d3c4 g7g5 b3a4 d6d5 h4g5 b7b6 c4c5 b6b5 f1g2 e6f5 e4f5 g8h6 a2a3 b5a4 "
     "e1d2 h6g8 f5f6 d7b8 d2c2 f8g7 c2c1 g7f6 d1a4 b8c6 a4f4 g8h6 f4f6 e8d8 f6e7 c6e7 b1c3 "
     "a8a4 g5h6 a4g4 g2h3 f7f5 c3a4 g4b4 h3f5 b4b7 a4c3 e7c8 f5e4 b7b6 e4c2 b6b7 c5c6 c8d6 "
     "c3b5 h8e8 c6c7 d8d7 h1h5 b7a7 a1a2 e8e1 c2d1 a7a6 c1b1 d7c8 a2b2 d6b5",
     644},
    {8750,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "g2g3 g7g6 b1a3 h7h5 d2d3 f7f5 d3d4 d7d5 f2f4 e8f7 e2e3 b8d7 f1h3 g8f6 g1e2 b7b5 a3c4 "
     "f8h6 c1d2 f6g4 e1g1 f7g7 d2b4 a7a5 h3g2 h8e8 f1e1 g7f6 b4c3 a8a6 g1f1 a6a8 c4d6 d7e5 "
     "d1b1 g4f2 d6c8 f6g7 b2b4 g7f7 c3d2 f2h3 b1c1 f7f8 c1d1 a5a4 d1b1 e5d7 e3e4 a4a3 g2h1 "
     "h3g1 g3g4 a8a6 c2c3 g1h3 e4e5 a6a7 g4g5 f8f7 e2g1 f7f8 b1e4 h3g1 e1b1 d7f6 b1d1 h6g5 "
     "a1c1 a7a5 d1e1 d8c8",
     -194},
    {9375,
     "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     "b1c3 h7h6 d2d3 d7d6 a1b1 b8d7 a2a3 a7a5 g2g3 f7f6 b2b4 a8b8 b1b3 a5a4 b3b1 e7e5 c3a4 "
     "d6d5 e1d2 f8b4 b1b4 g7g6 b4b6 d7b6 d2e3 c8f5 g1f3 h6h5 h2h3 h8h6 e3d2 f5c8 a4c5 e8e7 "
     "e2e4 d5e4 f3h2 b6d5 h3h4 d5b6 d2c3 b6d7 d1e1 f6f5 h1g1 d8f8 c3b2 d7c5 d3d4 f5f4 c1f4 "
     "f8f6 f1a6 g6g5 c2c4 h6h8 a3a4 c5a4 b2b1 b7a6 b1c1 e7f8 f4g5",
     1383},
    {10000, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "", -7},
    {10001, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR b KQkq - 0 1", "", 60},
    {10002, "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1g1 e8c8", 9},
    {10003, "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1c1 e8g8", 6},
    {10004, "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1", "e5d6", 0},
    {10005, "4k3/8/8/8/3Pp3/8/8/4K3 b - d3 0 1", "e4d3", 6},
    {10006, "4k3/8/8/8/8/8/8/4K3 w - - 0 1", "e1d2 e8d7 0000 0000", 5},
    {10007, "4k3/P7/8/8/8/8/8/4K3 w - - 0 1", "a7a8q", -851},
    {10008, "1r2k3/P7/8/8/8/8/8/4K3 w - - 0 1", "a7b8q", -829},
    {10009, "4k3/8/8/8/8/8/p7/4K3 b - - 0 1", "a2a1q", -870},
    {10010, "4k3/8/8/8/8/8/p7/1R2K3 b - - 0 1", "a2b1q", -781},
    {10011, "4k3/P7/8/8/8/8/8/4K3 w - - 0 1", "a7a8n", 19},
    {10012, "1r2k3/P7/8/8/8/8/8/4K3 w - - 0 1", "a7b8n", 9},
    {10013, "4k3/8/8/8/8/8/p7/4K3 b - - 0 1", "a2a1n", 18},
    {10014, "4k3/8/8/8/8/8/p7/1R2K3 b - - 0 1", "a2b1n", 16},
    {10015, "4k3/P7/8/8/8/8/8/4K3 w - - 0 1", "a7a8r", -250},
    {10016, "1r2k3/P7/8/8/8/8/8/4K3 w - - 0 1", "a7b8r", -484},
    {10017, "4k3/8/8/8/8/8/p7/4K3 b - - 0 1", "a2a1r", -429},
    {10018, "4k3/8/8/8/8/8/p7/1R2K3 b - - 0 1", "a2b1r", -531},
    {10019, "4k3/P7/8/8/8/8/8/4K3 w - - 0 1", "a7a8b", -9},
    {10020, "1r2k3/P7/8/8/8/8/8/4K3 w - - 0 1", "a7b8b", -27},
    {10021, "4k3/8/8/8/8/8/p7/4K3 b - - 0 1", "a2a1b", -15},
    {10022, "4k3/8/8/8/8/8/p7/1R2K3 b - - 0 1", "a2b1b", -25},
    {10023, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNB1KBNR w KQkq - 0 1", "", -571},
    {10024, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/1NBQKBNR w Kkq - 0 1", "", -521},
    {10025, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RN1QKBNR w KQkq - 0 1", "", -804},
    {10026, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/R1BQKBNR w KQkq - 0 1", "", -818},
    {10027, "rnbqkbnr/pppppppp/8/8/8/8/PPP1PPPP/RNBQKBNR w KQkq - 0 1", "", -303},
    {10028, "rnb1kbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "", 2254},
    {10029, "1nbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQk - 0 1", "", 1322},
    {10030, "rn1qkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "", 1120},
    {10031, "r1bqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "", 1006},
    {10032, "rnbqkbnr/ppp1pppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "", 331}};

void expect_accumulators_match(const Board& board) {
    const auto scalar = eval::refresh<eval::Backend::Scalar>(board);
    EXPECT_EQ(board.neural_state(), scalar);
#if defined(__AVX2__)
    EXPECT_EQ(eval::refresh<eval::Backend::Avx2>(board), scalar);
#endif
}

} // namespace

TEST(HalfKpTest, FrozenStockfishHistories) {
    for (const auto& fixture : cases) {
        SCOPED_TRACE(fixture.corpus_index);
        Board board(fixture.start_fen);
        const auto initial_state = board.neural_state();
        const auto initial_fen = board.to_fen();
        expect_accumulators_match(board);

        std::istringstream moves(fixture.moves);
        std::string token;
        while (moves >> token) {
            SCOPED_TRACE(token);
            if (token == "0000") {
                ASSERT_FALSE(board.is_check()) << "null move in check";
                board.make_null();
            } else {
                const Move move = parse_uci_move(board, token);
                ASSERT_FALSE(move.is_null()) << "illegal history move";
                board.make(move);
            }
            expect_accumulators_match(board);
        }

        EXPECT_EQ(eval::raw(board.neural_state(), board.side_to_move()), fixture.raw);
#if defined(__AVX2__)
        for (Color turn : {BLACK, WHITE}) {
            SCOPED_TRACE(turn);
            EXPECT_EQ(
                eval::trace<eval::Backend::Scalar>(eval::network(), board.neural_state(), turn),
                eval::trace<eval::Backend::Avx2>(eval::network(), board.neural_state(), turn));
        }
#endif
        const Board fresh(board.to_fen());
        const Board copy(board);
        EXPECT_EQ(fresh.neural_state(), board.neural_state());
        EXPECT_EQ(copy.neural_state(), board.neural_state());
        EXPECT_EQ(eval::raw(fresh.neural_state(), fresh.side_to_move()), fixture.raw);

        while (board.can_unmake()) {
            SCOPED_TRACE(board.previous_move().str());
            if (board.previous_move().is_null())
                board.unmake_null();
            else
                board.unmake();
            expect_accumulators_match(board);
        }
        EXPECT_EQ(board.neural_state(), initial_state);
        EXPECT_EQ(board.to_fen(), initial_fen);
    }
}
