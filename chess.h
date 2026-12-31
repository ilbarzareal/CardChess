#pragma once
#include <stdint.h>

// Chess engine (0x88 board), no Arduino dependencies.
enum { EMPTY = 0, PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING };
const int BLACK_BIT = 8;
enum { F_EP = 1, F_CASTLE = 2, F_DOUBLE = 4 };

struct Move {
  uint8_t from, to, promo, flags;
};

struct Position {
  uint8_t b[128];
  uint8_t side;      // 0 = white, 1 = black
  uint8_t castle;    // 1=K 2=Q 4=k 8=q
  int8_t ep;         // en passant square, -1 if none
  uint8_t king[2];
  uint16_t halfmove;
  uint32_t hash;
};

enum Result { PLAYING, MATE, STALEMATE, DRAW50, DRAW_REP, DRAW_MATERIAL };

typedef uint32_t (*ClockFn)();

void chessInit(Position &p);
int legalMoves(Position &p, Move *out);                 // out: at least 256 elements
void makeMove(Position &p, const Move &m);
bool inCheck(const Position &p, int side);
Result gameResult(Position &p, const uint32_t *history, int nHist);
// history: hashes of previous positions (current one excluded)
Move findBestMove(const Position &p, int maxDepth, uint32_t maxMs, ClockFn clock,
                  const uint32_t *history, int nHist, int noise, uint32_t seed);
