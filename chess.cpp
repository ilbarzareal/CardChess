#include "chess.h"
#include <string.h>

static const int N_DIR[8] = {-33, -31, -18, -14, 14, 18, 31, 33};
static const int K_DIR[8] = {-17, -16, -15, -1, 1, 15, 16, 17};
static const int B_DIR[4] = {-17, -15, 15, 17};
static const int R_DIR[4] = {-16, -1, 1, 16};

static uint32_t mix(uint32_t x) {
  x ^= x >> 16; x *= 0x7feb352dU;
  x ^= x >> 15; x *= 0x846ca68bU;
  return x ^ (x >> 16);
}

static uint32_t computeHash(const Position &p) {
  uint32_t h = 0;
  for (int s = 0; s < 128; s++)
    if (!(s & 0x88) && p.b[s]) h ^= mix(p.b[s] * 128 + s + 1);
  h ^= mix(5000 + p.castle) ^ mix(6000 + p.ep);
  if (p.side) h ^= mix(7000);
  return h;
}

void chessInit(Position &p) {
  memset(&p, 0, sizeof(p));
  const int back[8] = {ROOK, KNIGHT, BISHOP, QUEEN, KING, BISHOP, KNIGHT, ROOK};
  // riga 0 = traversa 1
  for (int f = 0; f < 8; f++) {
    p.b[f] = back[f];
    p.b[16 + f] = PAWN;
    p.b[96 + f] = PAWN | BLACK_BIT;
    p.b[112 + f] = back[f] | BLACK_BIT;
  }
  p.king[0] = 4;
  p.king[1] = 116;
  p.castle = 15;
  p.ep = -1;
  p.hash = computeHash(p);
}

static bool attacked(const Position &p, int sq, int by) {
  int col = by ? BLACK_BIT : 0;
  int pd = by ? 16 : -16;  // da sq verso il pedone attaccante
  for (int d = -1; d <= 1; d += 2) {
    int s = sq + pd + d;
    if (!(s & 0x88) && p.b[s] == (PAWN | col)) return true;
  }
  for (int i = 0; i < 8; i++) {
    int s = sq + N_DIR[i];
    if (!(s & 0x88) && p.b[s] == (KNIGHT | col)) return true;
    s = sq + K_DIR[i];
    if (!(s & 0x88) && p.b[s] == (KING | col)) return true;
  }
  for (int i = 0; i < 4; i++) {
    for (int s = sq + B_DIR[i]; !(s & 0x88); s += B_DIR[i]) {
      if (p.b[s]) {
        if (p.b[s] == (BISHOP | col) || p.b[s] == (QUEEN | col)) return true;
        break;
      }
    }
    for (int s = sq + R_DIR[i]; !(s & 0x88); s += R_DIR[i]) {
      if (p.b[s]) {
        if (p.b[s] == (ROOK | col) || p.b[s] == (QUEEN | col)) return true;
        break;
      }
    }
  }
  return false;
}

bool inCheck(const Position &p, int side) { return attacked(p, p.king[side], side ^ 1); }

static void add(Move *m, int &n, int from, int to, int flags = 0, int promo = 0) {
  m[n].from = from; m[n].to = to; m[n].flags = flags; m[n].promo = promo;
  n++;
}

static void addPawn(Move *m, int &n, int from, int to) {
  if ((to >> 4) == 0 || (to >> 4) == 7)
    for (int pr = QUEEN; pr >= KNIGHT; pr--) add(m, n, from, to, 0, pr);
  else
    add(m, n, from, to);
}

static int pseudoMoves(const Position &p, Move *m) {
  int n = 0, us = p.side, col = us ? BLACK_BIT : 0;
  for (int s = 0; s < 128; s++) {
    if (s & 0x88) { s += 7; continue; }
    int pc = p.b[s];
    if (!pc || (pc & BLACK_BIT) != col) continue;
    int t = pc & 7;
    if (t == PAWN) {
      int fwd = us ? -16 : 16, start = us ? 6 : 1;
      int to = s + fwd;
      if (!(to & 0x88) && !p.b[to]) {
        addPawn(m, n, s, to);
        if ((s >> 4) == start && !p.b[to + fwd]) add(m, n, s, to + fwd, F_DOUBLE);
      }
      for (int d = -1; d <= 1; d += 2) {
        to = s + fwd + d;
        if (to & 0x88) continue;
        if (p.b[to] && (p.b[to] & BLACK_BIT) != col) addPawn(m, n, s, to);
        else if (to == p.ep) add(m, n, s, to, F_EP);
      }
    } else if (t == KNIGHT || t == KING) {
      const int *dir = t == KNIGHT ? N_DIR : K_DIR;
      for (int i = 0; i < 8; i++) {
        int to = s + dir[i];
        if ((to & 0x88) || (p.b[to] && (p.b[to] & BLACK_BIT) == col)) continue;
        add(m, n, s, to);
      }
      if (t == KING) {
        int base = us ? 112 : 0, k = us ? 4 : 1, q = us ? 8 : 2;
        if (s == base + 4 && !attacked(p, s, us ^ 1)) {
          if ((p.castle & k) && !p.b[base + 5] && !p.b[base + 6] &&
              p.b[base + 7] == (ROOK | col) && !attacked(p, base + 5, us ^ 1))
            add(m, n, s, base + 6, F_CASTLE);
          if ((p.castle & q) && !p.b[base + 3] && !p.b[base + 2] && !p.b[base + 1] &&
              p.b[base] == (ROOK | col) && !attacked(p, base + 3, us ^ 1))
            add(m, n, s, base + 2, F_CASTLE);
        }
      }
    } else {
      for (int i = 0; i < 8; i++) {
        int d = K_DIR[i];
        bool diag = d == 15 || d == 17 || d == -15 || d == -17;
        if ((t == BISHOP && !diag) || (t == ROOK && diag)) continue;
        for (int to = s + d; !(to & 0x88); to += d) {
          if (p.b[to]) {
            if ((p.b[to] & BLACK_BIT) != col) add(m, n, s, to);
            break;
          }
          add(m, n, s, to);
        }
      }
    }
  }
  return n;
}

static uint8_t castleMask(int sq) {
  switch (sq) {
    case 0: return 15 & ~2;
    case 4: return 15 & ~3;
    case 7: return 15 & ~1;
    case 112: return 15 & ~8;
    case 116: return 15 & ~12;
    case 119: return 15 & ~4;
  }
  return 15;
}

void makeMove(Position &p, const Move &m) {
  int pc = p.b[m.from], us = p.side;
  bool capture = p.b[m.to] || (m.flags & F_EP);
  p.halfmove = (capture || (pc & 7) == PAWN) ? 0 : p.halfmove + 1;
  p.b[m.to] = m.promo ? (m.promo | (pc & BLACK_BIT)) : pc;
  p.b[m.from] = EMPTY;
  if (m.flags & F_EP) p.b[m.to + (us ? 16 : -16)] = EMPTY;
  if (m.flags & F_CASTLE) {
    bool kingSide = (m.to & 7) == 6;
    int rf = kingSide ? m.to + 1 : m.to - 2;
    int rt = kingSide ? m.to - 1 : m.to + 1;
    p.b[rt] = p.b[rf];
    p.b[rf] = EMPTY;
  }
  if ((pc & 7) == KING) p.king[us] = m.to;
  p.castle &= castleMask(m.from) & castleMask(m.to);
  p.ep = -1;
  if (m.flags & F_DOUBLE) {
    // registra l'en passant solo se un pedone avversario puo' davvero catturare
    int enemy = PAWN | (us ? 0 : BLACK_BIT);
    for (int d = -1; d <= 1; d += 2) {
      int s = m.to + d;
      if (!(s & 0x88) && p.b[s] == enemy) p.ep = (m.from + m.to) / 2;
    }
  }
  p.side ^= 1;
  p.hash = computeHash(p);
}

int legalMoves(Position &p, Move *out) {
  int n = pseudoMoves(p, out), k = 0;
  for (int i = 0; i < n; i++) {
    Position q = p;
    makeMove(q, out[i]);
    if (!inCheck(q, p.side)) out[k++] = out[i];
  }
  return k;
}

static bool insufficient(const Position &p) {
  int minors = 0;
  for (int s = 0; s < 128; s++) {
    if (s & 0x88) continue;
    int t = p.b[s] & 7;
    if (t == PAWN || t == ROOK || t == QUEEN) return false;
    if (t == KNIGHT || t == BISHOP) minors++;
  }
  return minors <= 1;
}

Result gameResult(Position &p, const uint32_t *history, int nHist) {
  static Move tmp[256];
  if (legalMoves(p, tmp) == 0) return inCheck(p, p.side) ? MATE : STALEMATE;
  if (p.halfmove >= 100) return DRAW50;
  int rep = 0;
  for (int i = 0; i < nHist; i++) rep += history[i] == p.hash;
  if (rep >= 2) return DRAW_REP;
  if (insufficient(p)) return DRAW_MATERIAL;
  return PLAYING;
}

// ---------------- Ricerca ----------------
static const int VAL[7] = {0, 100, 320, 330, 500, 900, 0};
static const int MATE_SCORE = 30000;
static const int MAX_PLY = 24;
static const int STACK_MOVES = 2048;

static Move moveStack[STACK_MOVES];
static int16_t scoreStack[STACK_MOVES];
static ClockFn gClock;
static uint32_t gStart, gMaxMs, gNodes;
static bool gStop;
static const uint32_t *gHist;
static int gNHist;
static uint32_t path[MAX_PLY + 1];

static int evaluate(const Position &p) {
  int score = 0, material = 0;
  for (int s = 0; s < 128; s++)
    if (!(s & 0x88)) {
      int t = p.b[s] & 7;
      if (t != PAWN) material += VAL[t];
    }
  bool endgame = material <= 2600;
  for (int s = 0; s < 128; s++) {
    if (s & 0x88) { s += 7; continue; }
    int pc = p.b[s];
    if (!pc) continue;
    int t = pc & 7, black = (pc & BLACK_BIT) != 0;
    int f = s & 7, r = black ? 7 - (s >> 4) : (s >> 4);
    int df = f < 4 ? 3 - f : f - 4, dr = r < 4 ? 3 - r : r - 4;
    int center = 6 - df - dr;  // 0 (angolo) .. 6 (centro)
    int v = VAL[t];
    switch (t) {
      case PAWN:
        v += (r - 1) * (endgame ? 14 : 5);
        if ((f == 3 || f == 4) && (r == 3 || r == 4)) v += 20;
        if ((f == 3 || f == 4) && r == 1) v -= 15;
        break;
      case KNIGHT: v += center * 9 - 25; if (r == 0) v -= 12; break;
      case BISHOP: v += center * 5 - 12; if (r == 0) v -= 12; break;
      case ROOK: if (r == 6) v += 20; v += (3 - df) * 3; break;
      case QUEEN: v += center * 2; break;
      case KING:
        if (endgame) v += center * 10;
        else {
          v -= r * 20;
          if (r == 0 && (f <= 2 || f >= 6)) v += 30;
        }
        break;
    }
    score += black ? -v : v;
  }
  return p.side ? -score : score;
}

static void checkTime() {
  if ((++gNodes & 511) == 0 && gClock() - gStart >= gMaxMs) gStop = true;
}

static bool isCapture(const Position &p, const Move &m) {
  return p.b[m.to] || (m.flags & F_EP);
}

static void scoreMoves(const Position &p, int base, int n) {
  for (int i = base; i < base + n; i++) {
    const Move &m = moveStack[i];
    int s = 0;
    if (isCapture(p, m)) {
      int victim = (m.flags & F_EP) ? PAWN : (p.b[m.to] & 7);
      s = 1000 + VAL[victim] * 10 - VAL[p.b[m.from] & 7] / 10;
    }
    if (m.promo) s += 900 + VAL[m.promo];
    scoreStack[i] = s;
  }
}

static void pickBest(int i, int end) {
  int best = i;
  for (int j = i + 1; j < end; j++)
    if (scoreStack[j] > scoreStack[best]) best = j;
  if (best != i) {
    Move m = moveStack[i]; moveStack[i] = moveStack[best]; moveStack[best] = m;
    int16_t s = scoreStack[i]; scoreStack[i] = scoreStack[best]; scoreStack[best] = s;
  }
}

static int quiesce(const Position &p, int alpha, int beta, int ply, int sp) {
  checkTime();
  if (gStop) return 0;
  int stand = evaluate(p);
  if (stand >= beta) return beta;
  if (stand > alpha) alpha = stand;
  if (ply >= MAX_PLY || sp + 256 > STACK_MOVES) return alpha;
  int n = pseudoMoves(p, moveStack + sp);
  scoreMoves(p, sp, n);
  for (int i = sp; i < sp + n; i++) {
    pickBest(i, sp + n);
    if (scoreStack[i] <= 0) break;  // solo catture e promozioni
    Position q = p;
    makeMove(q, moveStack[i]);
    if (inCheck(q, p.side)) continue;
    int s = -quiesce(q, -beta, -alpha, ply + 1, sp + n);
    if (gStop) return 0;
    if (s >= beta) return beta;
    if (s > alpha) alpha = s;
  }
  return alpha;
}

static int search(const Position &p, int depth, int alpha, int beta, int ply, int sp) {
  checkTime();
  if (gStop) return 0;
  if (p.halfmove >= 100) return 0;
  for (int i = 0; i < ply; i++)
    if (path[i] == p.hash) return 0;
  for (int i = 0; i < gNHist; i++)
    if (gHist[i] == p.hash) return 0;
  bool check = inCheck(p, p.side);
  if (check && ply < 12) depth++;
  if (depth <= 0 || ply >= MAX_PLY || sp + 256 > STACK_MOVES)
    return quiesce(p, alpha, beta, ply, sp);
  path[ply] = p.hash;
  int n = pseudoMoves(p, moveStack + sp), legal = 0;
  scoreMoves(p, sp, n);
  for (int i = sp; i < sp + n; i++) {
    pickBest(i, sp + n);
    Position q = p;
    makeMove(q, moveStack[i]);
    if (inCheck(q, p.side)) continue;
    legal++;
    int s = -search(q, depth - 1, -beta, -alpha, ply + 1, sp + n);
    if (gStop) return 0;
    if (s >= beta) return beta;
    if (s > alpha) alpha = s;
  }
  if (!legal) return check ? -MATE_SCORE + ply : 0;
  return alpha;
}

Move findBestMove(const Position &pos, int maxDepth, uint32_t maxMs, ClockFn clock,
                  const uint32_t *history, int nHist, int noise, uint32_t seed) {
  static Move root[256];
  static int noiseOf[256];
  Position p = pos;
  int n = legalMoves(p, root);
  Move best = {0, 0, 0, 0};
  if (!n) return best;
  gClock = clock; gStart = clock(); gMaxMs = maxMs; gNodes = 0; gStop = false;
  gHist = history; gNHist = nHist;
  for (int i = 0; i < n; i++) {
    seed = mix(seed + i + 1);
    noiseOf[i] = noise ? (int)(seed % noise) : 0;
  }
  best = root[0];
  for (int depth = 1; depth <= maxDepth; depth++) {
    int alpha = -32000, bi = -1;
    path[0] = p.hash;
    for (int i = 0; i < n; i++) {
      Position q = p;
      makeMove(q, root[i]);
      int nz = noiseOf[i];
      int s = -search(q, depth - 1, -32000, -(alpha - nz), 1, 0) + nz;
      if (gStop) break;
      if (s > alpha) { alpha = s; bi = i; }
    }
    // anche un'iterazione interrotta e' valida: la prima mossa e' la migliore precedente
    if (bi >= 0) {
      best = root[bi];
      Move m = root[bi]; int z = noiseOf[bi];
      for (int i = bi; i > 0; i--) { root[i] = root[i - 1]; noiseOf[i] = noiseOf[i - 1]; }
      root[0] = m; noiseOf[0] = z;
    }
    if (gStop || alpha > MATE_SCORE - 100) break;
  }
  return best;
}
