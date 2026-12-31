// CardChess - scacchi per M5Stack Cardputer: contro il bot o 1 contro 1
// Libreria richiesta: M5Cardputer (con M5Unified e M5GFX)
#include <M5Cardputer.h>
#include <Preferences.h>
#include "chess.h"

SET_LOOP_TASK_STACK_SIZE(24 * 1024);

static const int SQ = 16, BX = 2, BY = 3;
static const int MAX_HIST = 600;

// Senza schermo nel costruttore: l'ordine di inizializzazione degli oggetti globali
// non e' garantito, quindi lo schermo viene indicato solo al momento del disegno.
M5Canvas canvas;
Preferences prefs;

static const char *LEVEL_NAME[3] = {"Facile", "Medio", "Difficile"};
static const int LEVEL_DEPTH[3] = {2, 4, 20};
static const uint32_t LEVEL_MS[3] = {1000, 3000, 6000};
static const int LEVEL_NOISE[3] = {180, 30, 0};
static const char *COLOR_NAME[3] = {"Bianco", "Nero", "Casuale"};

// Tempi di gioco: minuti a testa + secondi di incremento per mossa (0 = senza tempo)
static const int N_TIMES = 10;
static const int TIME_MIN[N_TIMES] = {0, 1, 3, 3, 5, 5, 10, 10, 15, 30};
static const int TIME_INC[N_TIMES] = {0, 0, 0, 2, 0, 3, 0, 5, 10, 0};

static const int N_VOL = 6;
static const char *VOL_NAME[N_VOL] = {"Muto", "1", "2", "3", "4", "5"};
static const uint8_t VOL_VALUE[N_VOL] = {0, 40, 80, 130, 190, 255};

// impostazioni scelte nel menu
static int setMode = 0, setLevel = 1, setColor = 0, setTime = 0, volume = 2, rotation = 1;

// partita in corso
static Position pos;
static Move moves[MAX_HIST];
static uint32_t hashes[MAX_HIST];
static int nMoves = 0;
static Move legal[256];
static int nLegal = 0;
static Result result = PLAYING;
static bool started = false;
static bool twoPlayers = false;
static int human = 0;          // 0 = bianco, 1 = nero
static int level = 1;
static int timeMode = 0;
static int32_t remain[2];      // millisecondi
static uint32_t lastTick = 0;
static int flagged = -1;       // colore che ha esaurito il tempo

static int cur = 0x14, sel = -1, fileTyped = -1, menuRow = 4;
static Move pendingPromo;
static bool choosingPromo = false;
static bool inMenu = true;
static bool thinking = false;
static int32_t shownClock = -1;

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

static void beep(int f, int ms) {
  if (volume) M5Cardputer.Speaker.tone(f, ms);
}

static bool flipped() { return !twoPlayers && human == 1; }
static bool portrait() { return canvas.width() < canvas.height(); }
static bool timed() { return TIME_MIN[timeMode] > 0; }
static bool gameOver() { return result != PLAYING || flagged >= 0; }
static int screenX(int sq) { int f = sq & 7; return BX + SQ * (flipped() ? 7 - f : f); }
static int screenY(int sq) { int r = sq >> 4; return BY + SQ * (flipped() ? r : 7 - r); }

static String squareName(int sq) {
  String s;
  s += char('a' + (sq & 7));
  s += char('1' + (sq >> 4));
  return s;
}

static String timeText(int32_t ms) {
  char b[12];
  if (ms < 10000) snprintf(b, sizeof(b), "0:0%d.%d", (int)(ms / 1000), (int)(ms % 1000 / 100));
  else {
    int s = (ms + 999) / 1000;
    snprintf(b, sizeof(b), "%d:%02d", s / 60, s % 60);
  }
  return String(b);
}

static String timeName(int i) {
  if (!TIME_MIN[i]) return String("Senza tempo");
  char b[20];
  snprintf(b, sizeof(b), "%d min + %d s", TIME_MIN[i], TIME_INC[i]);
  return String(b);
}

// valore che cambia solo quando cambia il testo dell'orologio attivo
static int32_t clockKey() {
  int32_t ms = remain[pos.side];
  return ms < 10000 ? ms / 100 : 100000 + (ms + 999) / 1000;
}

// testo nel pannello: a destra della scacchiera, o sotto se lo schermo e' verticale
static void panel(int y, const String &text, uint16_t color = TFT_WHITE, int size = 1) {
  canvas.setTextSize(size);
  canvas.setTextColor(color);
  canvas.drawString(text, portrait() ? 4 : 136, portrait() ? y + 131 : y);
  canvas.setTextSize(1);
}

static void drawClock(int y, int side) {
  bool active = pos.side == side && !gameOver();
  uint16_t c = active ? TFT_GREEN : TFT_DARKGREY;
  if (remain[side] < 10000) c = TFT_RED;
  panel(y + 4, side ? "N" : "B", c);
  canvas.setTextSize(2);
  canvas.setTextColor(c);
  canvas.drawString(timeText(remain[side]), portrait() ? 16 : 148, portrait() ? y + 131 : y);
  canvas.setTextSize(1);
}

static void drawGame() {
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

  panel(2, twoPlayers ? String("1 contro 1") : String("Bot ") + LEVEL_NAME[level], TFT_YELLOW);
  if (timed()) {
    int top = flipped() ? 0 : 1;  // l'orologio in alto e' di chi sta in alto
    drawClock(14, top);
    drawClock(34, top ^ 1);
  } else {
    if (!twoPlayers) panel(18, String("Tu: ") + COLOR_NAME[human]);
    panel(34, "Senza tempo", TFT_DARKGREY);
  }
  if (nMoves) panel(54, "Ultima: " + squareName(last.from) + "-" + squareName(last.to));

  if (choosingPromo) {
    panel(66, "q donna r torre", TFT_GREEN);
    panel(77, "b alf.  n cav.", TFT_GREEN);
  } else if (flagged >= 0) {
    panel(66, "Tempo scaduto!", TFT_RED);
    if (result == DRAW_MATERIAL) panel(77, "Patta", TFT_GREEN);
    else panel(77, flagged ? "Vince il Bianco" : "Vince il Nero", TFT_GREEN);
  } else if (result != PLAYING) {
    const char *msg = "Patta";
    if (result == MATE) msg = pos.side ? "Vince il Bianco" : "Vince il Nero";
    panel(66, msg, TFT_GREEN);
    if (result == MATE) panel(77, "Scacco matto");
    if (result == STALEMATE) panel(77, "Stallo");
    if (result == DRAW50) panel(77, "Regola 50 mosse");
    if (result == DRAW_REP) panel(77, "Ripetizione");
    if (result == DRAW_MATERIAL) panel(77, "Poco materiale");
  } else if (thinking) {
    panel(66, "Sto pensando...", TFT_ORANGE);
  } else {
    const char *turn = twoPlayers ? (pos.side ? "Muove il Nero" : "Muove il Bianco") : "Tocca a te";
    panel(66, inCheck(pos, pos.side) ? "Scacco!" : turn, TFT_GREEN);
    if (fileTyped >= 0) panel(77, String("Casa: ") + char('a' + fileTyped) + "_");
  }

  panel(91, "m menu  r ruota", TFT_DARKGREY);
  if (!timed()) panel(101, "u annulla", TFT_DARKGREY);
  canvas.pushSprite(&M5Cardputer.Display, 0, 0);
}

static void drawMenu() {
  canvas.fillScreen(TFT_BLACK);
  canvas.setTextColor(TFT_YELLOW);
  canvas.drawString("CardChess", 4, 5);
  bool duo = setMode == 1;
  String items[7] = {
      String("Modo: ") + (duo ? "1 contro 1" : "contro bot"),
      String("Livello: ") + (duo ? "-" : LEVEL_NAME[setLevel]),
      String("Colore: ") + (duo ? "-" : COLOR_NAME[setColor]),
      String("Tempo: ") + timeName(setTime),
      String("Volume: ") + VOL_NAME[volume],
      String("NUOVA PARTITA"),
      String("Continua")};
  int count = started ? 7 : 6;
  for (int i = 0; i < count; i++) {
    canvas.setTextColor(i == menuRow ? TFT_GREEN : TFT_WHITE);
    canvas.drawString(String(i == menuRow ? "> " : "  ") + items[i], 2, 20 + i * 14);
  }
  canvas.setTextColor(TFT_DARKGREY);
  canvas.drawString("; . scorri  , / cambia", 2, 122);
  canvas.pushSprite(&M5Cardputer.Display, 0, 0);
}

static void redraw() {
  if (inMenu) drawMenu();
  else drawGame();
}

// scala il tempo di chi deve muovere
static void tick() {
  uint32_t now = millis();
  if (started && timed() && !inMenu && !gameOver()) {
    remain[pos.side] -= (int32_t)(now - lastTick);
    if (remain[pos.side] <= 0) {
      remain[pos.side] = 0;
      flagged = pos.side;
      choosingPromo = false;
      sel = -1;
      // se l'avversario ha solo il re la partita e' patta
      int other = 0;
      for (int s = 0; s < 128; s++)
        if (!(s & 0x88) && pos.b[s] && ((pos.b[s] & BLACK_BIT) != 0) != flagged) other++;
      if (other == 1) result = DRAW_MATERIAL;
      beep(300, 600);
    }
  }
  lastTick = now;
}

// aggiorna l'orologio a schermo quando cambia
static void updateClock() {
  tick();
  if (timed() && !inMenu && clockKey() != shownClock) {
    shownClock = clockKey();
    drawGame();
  }
}

// usata dal motore mentre pensa: cosi' l'orologio continua a scorrere
static uint32_t searchClock() {
  updateClock();
  return millis();
}

static void refresh() {
  nLegal = legalMoves(pos, legal);
  result = nMoves >= MAX_HIST ? DRAW50 : gameResult(pos, hashes, nMoves);
}

static void play(const Move &m) {
  tick();
  if (gameOver()) return;
  if (timed()) remain[pos.side] += TIME_INC[timeMode] * 1000;
  hashes[nMoves] = pos.hash;
  moves[nMoves++] = m;
  makeMove(pos, m);
  refresh();
  beep(inCheck(pos, pos.side) ? 1800 : 900, 50);
}

static void botTurn() {
  if (twoPlayers || inMenu || gameOver() || pos.side == human) return;
  thinking = true;
  drawGame();
  uint32_t budget = LEVEL_MS[level];
  if (timed()) {
    // il bot gestisce il suo tempo per non perdere sull'orologio
    uint32_t share = remain[pos.side] / 25 + TIME_INC[timeMode] * 700;
    if (share < budget) budget = share;
    if (budget < 50) budget = 50;
  }
  Move m = findBestMove(pos, LEVEL_DEPTH[level], budget, searchClock,
                        hashes, nMoves, LEVEL_NOISE[level], esp_random());
  thinking = false;
  play(m);
  cur = m.to;
}

static void newGame() {
  twoPlayers = setMode == 1;
  level = setLevel;
  timeMode = setTime;
  if (!twoPlayers) human = setColor == 2 ? (int)(esp_random() & 1) : setColor;
  chessInit(pos);
  nMoves = 0;
  sel = fileTyped = -1;
  choosingPromo = inMenu = false;
  started = true;
  flagged = -1;
  remain[0] = remain[1] = TIME_MIN[timeMode] * 60000;
  lastTick = millis();
  shownClock = -1;
  cur = flipped() ? 0x64 : 0x14;
  refresh();
  drawGame();
  botTurn();
}

static void undo() {
  if (timed()) return;  // con l'orologio non si annulla, come in una partita vera
  // contro il bot torna all'ultimo turno del giocatore, in due toglie una mossa
  int n = nMoves - 1;
  while (!twoPlayers && n >= 0 && (n & 1) != human) n--;
  if (n < 0) return;
  chessInit(pos);
  for (int i = 0; i < n; i++) makeMove(pos, moves[i]);
  nMoves = n;
  sel = fileTyped = -1;
  refresh();
}

static void selectSquare() {
  if (gameOver() || (!twoPlayers && pos.side != human)) return;
  if (sel >= 0) {
    for (int i = 0; i < nLegal; i++)
      if (legal[i].from == sel && legal[i].to == cur) {
        Move m = legal[i];
        sel = -1;
        if (m.promo) { pendingPromo = m; choosingPromo = true; return; }
        play(m);
        botTurn();
        return;
      }
  }
  int p = pos.b[cur];
  if (p && ((p & BLACK_BIT) != 0) == pos.side && cur != sel) sel = cur;
  else { if (cur != sel) beep(200, 80); sel = -1; }
}

static void moveCursor(int df, int dr) {
  if (flipped()) { df = -df; dr = -dr; }
  int f = ((cur & 7) + df + 8) % 8, r = ((cur >> 4) + dr + 8) % 8;
  cur = r * 16 + f;
}

static void applyRotation() {
  M5Cardputer.Display.setRotation(rotation);
  M5Cardputer.Display.fillScreen(TFT_BLACK);
  canvas.deleteSprite();
  canvas.setColorDepth(16);
  canvas.createSprite(M5Cardputer.Display.width(), M5Cardputer.Display.height());
  canvas.setTextFont(1);
}

static void saveSettings() {
  prefs.putInt("mode", setMode);
  prefs.putInt("level", setLevel);
  prefs.putInt("color", setColor);
  prefs.putInt("time", setTime);
  prefs.putInt("vol", volume);
  prefs.putInt("rot", rotation);
}

static int loadSetting(const char *key, int def, int count) {
  int v = prefs.getInt(key, def);
  return v >= 0 && v < count ? v : def;
}

// cambia il valore della voce di menu selezionata
static void changeItem(int dir) {
  if (menuRow == 0) setMode ^= 1;
  if (menuRow == 1 && setMode == 0) setLevel = (setLevel + dir + 3) % 3;
  if (menuRow == 2 && setMode == 0) setColor = (setColor + dir + 3) % 3;
  if (menuRow == 3) setTime = (setTime + dir + N_TIMES) % N_TIMES;
  if (menuRow == 4) {
    volume = (volume + dir + N_VOL) % N_VOL;
    M5Cardputer.Speaker.setVolume(VOL_VALUE[volume]);
    beep(900, 80);  // prova del volume scelto
  }
  saveSettings();
}

static void menuEnter() {
  if (menuRow < 5) changeItem(1);
  else if (menuRow == 5) newGame();
  else {
    inMenu = false;
    lastTick = millis();
    shownClock = -1;
    drawGame();
    botTurn();
  }
}

static void handleKey(char c) {
  if (c >= 'A' && c <= 'Z') c += 32;
  if (c == 'r' && !choosingPromo) {
    rotation = (rotation + 1) % 4;
    saveSettings();
    applyRotation();
    return;
  }
  if (inMenu) {
    int count = started ? 7 : 6;
    if (c == ';') menuRow = (menuRow + count - 1) % count;
    if (c == '.') menuRow = (menuRow + 1) % count;
    if (c == ',') changeItem(-1);
    if (c == '/') changeItem(1);
    return;
  }
  if (choosingPromo) {
    int pr = c == 'q' ? QUEEN : c == 'r' ? ROOK : c == 'b' ? BISHOP : c == 'n' ? KNIGHT : 0;
    if (!pr) return;
    pendingPromo.promo = pr;
    choosingPromo = false;
    play(pendingPromo);
    botTurn();
    return;
  }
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
    case 'u': undo(); break;
    case 'm':
      tick();  // nel menu l'orologio e' in pausa
      inMenu = true;
      menuRow = 6;
      break;
  }
}

void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  M5Cardputer.Display.setBrightness(120);
  prefs.begin("cardchess", false);
  setMode = loadSetting("mode", 0, 2);
  setLevel = loadSetting("level", 1, 3);
  setColor = loadSetting("color", 0, 3);
  setTime = loadSetting("time", 0, N_TIMES);
  volume = loadSetting("vol", 2, N_VOL);
  rotation = loadSetting("rot", 1, 4);
  M5Cardputer.Speaker.setVolume(VOL_VALUE[volume]);
  applyRotation();
  menuRow = 5;
  drawMenu();
}

void loop() {
  M5Cardputer.update();
  updateClock();
  if (M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()) {
    auto st = M5Cardputer.Keyboard.keysState();
    if (st.enter) {
      fileTyped = -1;
      if (inMenu) menuEnter();
      else selectSquare();
    } else if (st.del || st.backspace) {
      sel = fileTyped = -1;
    } else
      for (char c : st.word) handleKey(c);
    redraw();
  }
  delay(10);
}
