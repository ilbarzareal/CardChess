// CardChess - scacchi contro il bot per M5Stack Cardputer / Cardputer ADV
// Libreria richiesta: M5Cardputer (con M5Unified e M5GFX)
#include <M5Cardputer.h>
#include "chess.h"

SET_LOOP_TASK_STACK_SIZE(24 * 1024);

static const int SQ = 16, BX = 2, BY = 3, PX = 136;
static const int MAX_HIST = 600;

// Senza schermo nel costruttore: l'ordine di inizializzazione degli oggetti globali
// non e' garantito, quindi lo schermo viene indicato solo al momento del disegno.
M5Canvas canvas;
RTC_NOINIT_ATTR static int lastStep;  // sopravvive al riavvio: ultimo passo raggiunto
static Position pos;
static Move moves[MAX_HIST];
static uint32_t hashes[MAX_HIST];
static int nMoves = 0;
static Move legal[256];
static int nLegal = 0;
static Result result = PLAYING;
static int human = 0;       // 0 = bianco, 1 = nero
static int level = 1;       // 0..2
static int cur = 0x14;      // casa del cursore (e2)
static int sel = -1;
static int fileTyped = -1;
static Move pendingPromo;
static bool choosingPromo = false;
static bool confirmNew = false;

static const char *LEVEL_NAME[3] = {"Facile", "Medio", "Difficile"};
static const int LEVEL_DEPTH[3] = {2, 4, 20};
static const uint32_t LEVEL_MS[3] = {1000, 3000, 6000};
static const int LEVEL_NOISE[3] = {180, 30, 0};

// Sagome 14x14 dei pezzi: pedone, cavallo, alfiere, torre, donna, re
static const char *ART[6][14] = {
  {"..............", "..............", "......##......", ".....####.....", ".....####.....",
   "......##......", ".....####.....", "......##......", "......##......", ".....####.....",
   "....######....", "...########...", "...########...", ".............."},
  {"..............", ".....#.#......", ".....####.....", "....######....", "...##.#####...",
   "..#########...", "..####.####...", "..##..#####...", "......####....", ".....#####....",
   "....######....", "...########...", "...########...", ".............."},
  {"..............", "......##......", "......##......", ".....##.#.....", "....##.###....",
   "....#.####....", "....######....", ".....####.....", "......##......", ".....####.....",
   "....######....", "..##########..", "..##########..", ".............."},
  {"..............", "..............", "..##..##..##..", "..##..##..##..", "..##########..",
   "...########...", "....######....", "....######....", "....######....", "....######....",
   "...########...", "..##########..", "..##########..", ".............."},
  {"..............", "......##......", ".#....##....#.", ".##..####..##.", ".##..####..##.",
   "..#.######.#..", "..##########..", "..##########..", "...########...", "...########...",
   "....######....", "..##########..", "..##########..", ".............."},
  {"......##......", "....######....", "......##......", "......##......", "..###.##.###..",
   ".############.", ".############.", ".############.", "..##########..", "...########...",
   "...########...", "..##########..", "..##########..", ".............."},
};

static uint32_t clockMs() { return millis(); }

static void beep(int f, int ms) { M5Cardputer.Speaker.tone(f, ms); }

static bool solid(int t, int x, int y) {
  return x >= 0 && y >= 0 && x < 14 && y < 14 && ART[t][y][x] == '#';
}

static void drawPiece(int piece, int x, int y) {
  int t = (piece & 7) - 1;
  bool black = piece & BLACK_BIT;
  uint16_t fill = black ? canvas.color565(25, 25, 25) : TFT_WHITE;
  uint16_t edge = black ? canvas.color565(235, 235, 235) : TFT_BLACK;
  for (int j = 0; j < 14; j++)
    for (int i = 0; i < 14; i++) {
      if (solid(t, i, j)) canvas.drawPixel(x + 1 + i, y + 1 + j, fill);
      else if (solid(t, i - 1, j) || solid(t, i + 1, j) || solid(t, i, j - 1) || solid(t, i, j + 1))
        canvas.drawPixel(x + 1 + i, y + 1 + j, edge);
    }
}

static int screenX(int sq) { int f = sq & 7; return BX + SQ * (human ? 7 - f : f); }
static int screenY(int sq) { int r = sq >> 4; return BY + SQ * (human ? r : 7 - r); }

static String squareName(int sq) {
  String s;
  s += char('a' + (sq & 7));
  s += char('1' + (sq >> 4));
  return s;
}

static void line(int y, const String &text, uint16_t color = TFT_WHITE) {
  canvas.setTextColor(color);
  canvas.drawString(text, PX, y);
}

static void draw(bool thinking = false) {
  canvas.fillScreen(TFT_BLACK);
  Move last = {255, 255, 0, 0};
  if (nMoves) last = moves[nMoves - 1];

  for (int r = 0; r < 8; r++)
    for (int f = 0; f < 8; f++) {
      int sq = r * 16 + f, x = screenX(sq), y = screenY(sq);
      uint16_t c = ((r + f) & 1) ? canvas.color565(235, 215, 180) : canvas.color565(160, 115, 80);
      if (sq == last.from || sq == last.to) c = canvas.color565(190, 190, 70);
      if (sq == sel) c = canvas.color565(70, 160, 80);
      int p = pos.b[sq];
      if ((p & 7) == KING && ((p & BLACK_BIT) != 0) == pos.side && inCheck(pos, pos.side))
        c = canvas.color565(210, 60, 50);
      canvas.fillRect(x, y, SQ, SQ, c);
      if (p) drawPiece(p, x, y);
    }

  if (sel >= 0)
    for (int i = 0; i < nLegal; i++)
      if (legal[i].from == sel)
        canvas.fillCircle(screenX(legal[i].to) + 8, screenY(legal[i].to) + 8, 3,
                          canvas.color565(30, 130, 40));
  canvas.drawRect(screenX(cur), screenY(cur), SQ, SQ, TFT_BLUE);
  canvas.drawRect(screenX(cur) + 1, screenY(cur) + 1, SQ - 2, SQ - 2, TFT_CYAN);

  line(3, "CardChess", TFT_YELLOW);
  line(15, String("Tu: ") + (human ? "Nero" : "Bianco"));
  line(26, String("Bot: ") + LEVEL_NAME[level]);
  if (nMoves) line(40, "Ultima: " + squareName(last.from) + "-" + squareName(last.to));

  if (choosingPromo) {
    line(56, "Promozione:", TFT_GREEN);
    line(68, "q donna r torre", TFT_GREEN);
    line(80, "b alf.  n cav.", TFT_GREEN);
  } else if (result != PLAYING) {
    const char *msg = "Patta";
    if (result == MATE) msg = pos.side == human ? "Hai perso!" : "Hai vinto!";
    line(56, msg, TFT_GREEN);
    if (result == MATE) line(68, "Scacco matto");
    if (result == STALEMATE) line(68, "Stallo");
    if (result == DRAW50) line(68, "Regola 50 mosse");
    if (result == DRAW_REP) line(68, "Ripetizione");
    if (result == DRAW_MATERIAL) line(68, "Poco materiale");
  } else if (thinking) {
    line(56, "Sto pensando...", TFT_ORANGE);
  } else {
    line(56, inCheck(pos, pos.side) ? "Scacco! Tocca te" : "Tocca a te", TFT_GREEN);
    if (fileTyped >= 0) line(68, String("Casa: ") + char('a' + fileTyped) + "_");
  }

  if (confirmNew) {
    line(96, "Ripremi per", TFT_RED);
    line(107, "nuova partita", TFT_RED);
  } else {
    line(96, "u annulla l liv.", TFT_DARKGREY);
    line(107, "n nuova", TFT_DARKGREY);
    line(118, "s cambia colore", TFT_DARKGREY);
  }
  canvas.pushSprite(&M5Cardputer.Display, 0, 0);
}

static void refresh() {
  nLegal = legalMoves(pos, legal);
  result = nMoves >= MAX_HIST ? DRAW50 : gameResult(pos, hashes, nMoves);
}

static void play(const Move &m) {
  hashes[nMoves] = pos.hash;
  moves[nMoves++] = m;
  makeMove(pos, m);
  refresh();
  beep(inCheck(pos, pos.side) ? 1800 : 900, 40);
}

static void botTurn() {
  if (result != PLAYING || pos.side == human) return;
  draw(true);
  uint32_t t0 = millis();
  Move m = findBestMove(pos, LEVEL_DEPTH[level], LEVEL_MS[level], clockMs,
                        hashes, nMoves, LEVEL_NOISE[level], esp_random());
  while (millis() - t0 < 400) delay(10);
  play(m);
  cur = m.to;
}

static void newGame() {
  chessInit(pos);
  nMoves = 0;
  sel = fileTyped = -1;
  choosingPromo = confirmNew = false;
  cur = human ? 0x64 : 0x14;
  refresh();
  lastStep = 3;
  draw();
  lastStep = 4;
  botTurn();
  draw();
}

static void undo() {
  // torna all'ultima posizione in cui toccava al giocatore
  int n = nMoves - 1;
  while (n >= 0 && (n & 1) != human) n--;
  if (n < 0) return;
  chessInit(pos);
  for (int i = 0; i < n; i++) makeMove(pos, moves[i]);
  nMoves = n;
  sel = fileTyped = -1;
  refresh();
}

static void selectSquare() {
  if (result != PLAYING || pos.side != human) return;
  if (sel >= 0) {
    for (int i = 0; i < nLegal; i++)
      if (legal[i].from == sel && legal[i].to == cur) {
        Move m = legal[i];
        sel = -1;
        if (m.promo) { pendingPromo = m; choosingPromo = true; return; }
        play(m);
        draw();
        botTurn();
        return;
      }
  }
  int p = pos.b[cur];
  if (p && ((p & BLACK_BIT) != 0) == human && cur != sel) sel = cur;
  else { if (cur != sel) beep(200, 80); sel = -1; }
}

static void moveCursor(int df, int dr) {
  if (human) { df = -df; dr = -dr; }
  int f = ((cur & 7) + df + 8) % 8, r = ((cur >> 4) + dr + 8) % 8;
  cur = r * 16 + f;
}

static void handleKey(char c) {
  if (c >= 'A' && c <= 'Z') c += 32;
  if (choosingPromo) {
    int pr = c == 'q' ? QUEEN : c == 'r' ? ROOK : c == 'b' ? BISHOP : c == 'n' ? KNIGHT : 0;
    if (!pr) return;
    pendingPromo.promo = pr;
    choosingPromo = false;
    play(pendingPromo);
    draw();
    botTurn();
    return;
  }
  if (c != 'n' && c != 's') confirmNew = false;
  if (c >= 'a' && c <= 'h') { fileTyped = c - 'a'; return; }
  if (c >= '1' && c <= '8' && fileTyped >= 0) {
    cur = (c - '1') * 16 + fileTyped;
    fileTyped = -1;
    selectSquare();
    return;
  }
  switch (c) {
    case ';': moveCursor(0, 1); break;
    case '.': moveCursor(0, -1); break;
    case ',': moveCursor(-1, 0); break;
    case '/': moveCursor(1, 0); break;
    case 'l': level = (level + 1) % 3; break;
    case 'u': undo(); break;
    case 'n':
    case 's': {
      static char asked = 0;
      if (nMoves && result == PLAYING && !(confirmNew && asked == c)) {
        confirmNew = true;
        asked = c;
        break;
      }
      if (c == 's') human ^= 1;
      newGame();
      break;
    }
  }
}

// Diagnostica: mostra il motivo dell'ultimo riavvio
static void showResetReason() {
  int r = (int)esp_reset_reason();
  const char *n = r == 1 ? "accensione" : r == 3 ? "software" : r == 4 ? "CRASH" :
                  (r >= 5 && r <= 7) ? "WATCHDOG" : r == 9 ? "BATTERIA/TENSIONE" : "altro";
  M5Cardputer.Display.fillScreen(TFT_BLACK);
  M5Cardputer.Display.setTextColor(TFT_WHITE);
  M5Cardputer.Display.setTextSize(2);
  M5Cardputer.Display.setCursor(8, 40);
  M5Cardputer.Display.printf("Reset: %d\n %s", r, n);
  if (r != 1) M5Cardputer.Display.printf("\n Passo: %d", lastStep);
  delay(r == 1 ? 500 : 5000);
  M5Cardputer.Display.setTextSize(1);
}

void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  M5Cardputer.Display.setRotation(1);
  M5Cardputer.Display.setBrightness(120);
  M5Cardputer.Speaker.setVolume(100);
  showResetReason();
  canvas.setColorDepth(16);
  lastStep = 1;
  canvas.createSprite(240, 135);
  canvas.setTextFont(1);
  lastStep = 2;
  newGame();
  lastStep = 5;
}

void loop() {
  M5Cardputer.update();
  if (M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()) {
    auto st = M5Cardputer.Keyboard.keysState();
    if (st.enter) { fileTyped = -1; confirmNew = false; selectSquare(); }
    else if (st.del || st.backspace) { sel = fileTyped = -1; confirmNew = false; }
    else
      for (char c : st.word) handleKey(c);
    draw();
  }
  delay(10);
}
