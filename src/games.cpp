// Arcade: small retro-style games with saved high scores.
//   Snake         eat, grow, don't hit the walls or yourself
//   Bricks        bounce the ball with the paddle and clear the wall
//   Paddle Duel   first to 7 against the CPU
//   Meteor Storm  shoot falling rocks, don't get hit
//   Runner        jump over crates, duck under drones
//   Stack Tower   drop the sliding block on the tower; overhangs are cut off
//   Block Drop    falling-blocks puzzle: fill rows to clear them
//   Slide Puzzle  slide the tiles back into order 1-15
//   Sudoku        fill the grid so every row, column and box has 1-9
//   Minesweeper   open every cell that isn't a mine; numbers count mines around
//   Pool          8-ball against the CPU: pot your group, then the 8
// Common keys: LEFT+RIGHT together = exit to the Arcade (any time), hold OK = pause menu
// (Resume / Restart / Exit; Minesweeper uses hold OK for flags). On "game over": OK = play again, LEFT = exit.
#include <Arduino.h>
#include <math.h>
#include "app.h"
#include "screens.h"

namespace screens {
namespace {

using buttons::DOWN;
using buttons::LEFT;
using buttons::OK;
using buttons::RIGHT;
using buttons::UP;

float frand(float a, float b) { return a + (b - a) * (random(10001) / 10000.0f); }

// Menu order.
enum GameId : uint8_t {
  G_SNAKE, G_BRICKS, G_DUEL, G_METEOR, G_RUNNER, G_STACK, G_DROP, G_SLIDE, G_SUDOKU, G_MINES, G_POOL, G_COUNT
};
const char* const GAME_NAMES[G_COUNT] = {"Snake",       "Bricks",     "Paddle Duel",  "Meteor Storm",
                                         "Runner",      "Stack Tower", "Block Drop",  "Slide Puzzle",
                                         "Sudoku",      "Minesweeper", "Pool"};
// High scores are saved as "hs<n>" under these numbers, which never change, so
// removing or reordering games keeps everyone's scores. (6, 7 and 10 belonged to
// games that were removed: Echo, Cave Flyer and Maze Run.)
const uint8_t SAVE_ID[G_COUNT] = {0, 1, 2, 3, 4, 5, 8, 9, 12, 13, 11};

}  // namespace

// ===========================================================================
// Fixed-step game loop, pause menu, game-over box and high score.
class GameScreen : public Screen {
 public:
  explicit GameScreen(uint8_t gameId) : id(gameId) {}

  void enter() override { start(); }
  // Something (an alert) covered the game: come back paused.
  void resume() override {
    if (state == PLAYING) {
      state = PAUSED;
      menu = 0;
    }
  }
  uint16_t frameMs() const override { return 33; }  // ~30 fps

  void tick() override {
    uint32_t now = millis();
    // LEFT + RIGHT held together: leave the game straight away, from any state.
    if (buttons::isDown(LEFT) && buttons::isDown(RIGHT)) {
      if (!comboSinceMs) comboSinceMs = now;
      if (now - comboSinceMs >= 150) return exitGame();
    } else {
      comboSinceMs = 0;
    }
    if (state != PLAYING) {
      lastStepMs = now;
      return;
    }
    int steps = 0;
    while ((int32_t)(now - lastStepMs) >= (int32_t)stepMs() && steps < 5) {
      lastStepMs += stepMs();
      step();
      steps++;
      if (state != PLAYING) return;
    }
    if (steps == 5) lastStepMs = now;  // fell behind (e.g. a slow frame): don't try to catch up
  }

  void event(const buttons::Event& e) override {
    if (state == OVER) {
      if (e.type == buttons::REPEAT || millis() - overMs < 700) return;  // don't skip it by accident
      if (e.id == OK) start();
      else if (e.id == LEFT && !buttons::isDown(RIGHT)) exitGame();
      return;
    }
    if (state == PAUSED) {
      if (buttons::is(e, UP)) menu = (menu + 2) % 3;
      else if (buttons::is(e, DOWN)) menu = (menu + 1) % 3;
      else if (buttons::is(e, LEFT) && e.type == buttons::PRESS) unpause();
      else if (e.id == OK) {
        if (menu == 0) unpause();
        else if (menu == 1) start();
        else exitGame();
      }
      return;
    }
    if (buttons::isLong(e, OK) && longOkPauses()) {
      state = PAUSED;
      menu = 0;
      return;
    }
    if (e.type == buttons::PRESS) hintOff = true;  // playing: the start hint has done its job
    onEvent(e);
  }

  void draw() override {
    render();
    if (state == PLAYING && !hintOff && millis() - startedMs < 2500) {  // how to get out, shown at the start
      u8g2.setFont(FONT_S);
      const char* tip = hintText();
      int w = u8g2.getStrWidth(tip) + 4;
      int x = (gfx::W - w) / 2;
      u8g2.setDrawColor(0);
      int y = hintY();
      u8g2.drawBox(x - 1, y, w + 2, 10);
      u8g2.setDrawColor(1);
      u8g2.drawRFrame(x - 1, y, w + 2, 10, 2);
      u8g2.drawStr(x + 2, y + 8, tip);
    }
    if (state == PAUSED) {
      box(46);
      u8g2.setFont(FONT_M);
      gfx::centerText(22, "PAUSED");
      static const char* const items[3] = {"Resume", "Restart", "Exit"};
      for (int i = 0; i < 3; i++) {
        int y = 26 + i * 9;
        if (i == menu) {
          u8g2.drawBox(38, y, 52, 9);
          u8g2.setDrawColor(0);
        }
        u8g2.setFont(FONT_S);
        gfx::centerText(y + 7, items[i]);
        u8g2.setDrawColor(1);
      }
    } else if (state == OVER) {
      box(42);
      u8g2.setFont(FONT_M);
      gfx::centerText(24, overText);
      u8g2.setFont(FONT_S);
      char line[32];
      snprintf(line, sizeof(line), "Score %lu", (unsigned long)score);
      gfx::centerText(34, line);
      if (newBest)
        snprintf(line, sizeof(line), "NEW BEST!");
      else
        snprintf(line, sizeof(line), "Best %lu", (unsigned long)best);
      gfx::centerText(43, line);
      gfx::centerText(53, "OK=again  LEFT=exit");
    }
  }

 protected:
  enum { PLAYING, PAUSED, OVER } state = PLAYING;
  uint32_t score = 0;

  virtual void reset() = 0;
  virtual void step() = 0;
  virtual void render() = 0;
  virtual void onEvent(const buttons::Event&) {}
  virtual uint16_t stepMs() const { return 20; }
  virtual int hintY() const { return 54; }  // where the start hint box goes
  virtual const char* hintText() const { return "L+R: exit  hold OK: pause"; }
  virtual bool longOkPauses() const { return true; }  // false: the game gets hold OK itself

  static bool held(buttons::Id b) { return buttons::isDown(b); }

  void gameOver(const char* text) {
    state = OVER;
    overMs = millis();
    overText = text;
    best = app::highScore(SAVE_ID[id]);
    newBest = score > best;
    if (newBest) {
      best = score;
      app::setHighScore(SAVE_ID[id], score);
    }
  }

  // Score on the left, title in the middle of the top line (FONT_S).
  void hud(const char* right = nullptr) {
    u8g2.setFont(FONT_S);
    char s[16];
    snprintf(s, sizeof(s), "%lu", (unsigned long)score);
    u8g2.drawStr(0, 6, s);
    gfx::centerText(6, GAME_NAMES[id]);
    if (right) gfx::rightText(gfx::W, 6, right);
  }

 private:
  // Back to the Arcade; a score better than the best is still saved.
  uint32_t overMs = 0;
  bool hintOff = false;

  void exitGame() {
    if (state != OVER && score > app::highScore(SAVE_ID[id])) app::setHighScore(SAVE_ID[id], score);
    comboSinceMs = 0;
    ui::pop();
  }

  void start() {
    startedMs = millis();
    score = 0;
    state = PLAYING;
    newBest = false;
    hintOff = false;
    lastStepMs = millis();
    reset();
  }
  void unpause() {
    state = PLAYING;
    lastStepMs = millis();
  }
  static void box(int h) {
    int y = (gfx::H - h) / 2 + 2;
    u8g2.setDrawColor(0);
    u8g2.drawBox(12, y - 2, 104, h + 4);
    u8g2.setDrawColor(1);
    u8g2.drawRFrame(14, y, 100, h, 3);
  }

  uint8_t id;
  uint32_t lastStepMs = 0;
  uint32_t startedMs = 0;
  uint32_t comboSinceMs = 0;
  int menu = 0;
  uint32_t best = 0;
  bool newBest = false;
  const char* overText = "";
};

// ===========================================================================
class SnakeGame : public GameScreen {
 public:
  SnakeGame() : GameScreen(G_SNAKE) {}

 protected:
  static const int CELL = 4, COLS = 31, ROWS = 13, OX = 2, OY = 10;

  void reset() override {
    len = 4;
    for (int i = 0; i < len; i++) {
      xs[i] = COLS / 2 - i;
      ys[i] = ROWS / 2;
    }
    dx = 1;
    dy = 0;
    ndx = 1;
    ndy = 0;
    interval = 150;
    placeFood();
  }

  uint16_t stepMs() const override { return interval; }

  void onEvent(const buttons::Event& e) override {
    if (e.type == buttons::REPEAT) return;
    int8_t x = 0, y = 0;
    if (e.id == UP) y = -1;
    else if (e.id == DOWN) y = 1;
    else if (e.id == LEFT) x = -1;
    else if (e.id == RIGHT) x = 1;
    else return;
    if (x == -dx && y == -dy) return;  // no turning back into yourself
    ndx = x;
    ndy = y;
  }

  void step() override {
    dx = ndx;
    dy = ndy;
    int nx = xs[0] + dx, ny = ys[0] + dy;
    bool eat = nx == fx && ny == fy;
    if (nx < 0 || ny < 0 || nx >= COLS || ny >= ROWS) return gameOver("GAME OVER");
    int check = eat ? len : len - 1;  // the tail moves away unless we grow
    for (int i = 0; i < check; i++)
      if (xs[i] == nx && ys[i] == ny) return gameOver("GAME OVER");
    int moveCount = eat && len < MAX_LEN ? len : len - 1;
    memmove(xs + 1, xs, moveCount);
    memmove(ys + 1, ys, moveCount);
    xs[0] = nx;
    ys[0] = ny;
    if (eat) {
      if (len < MAX_LEN) len++;
      score++;
      interval = max(60, 150 - (int)score * 4);
      placeFood();
    }
  }

  void render() override {
    hud();
    u8g2.drawFrame(OX - 2, OY - 2, COLS * CELL + 3, ROWS * CELL + 3);
    for (int i = 0; i < len; i++) {
      int x = OX + xs[i] * CELL, y = OY + ys[i] * CELL;
      if (i == 0)
        u8g2.drawBox(x - 1, y - 1, CELL + 1, CELL + 1);
      else
        u8g2.drawBox(x, y, CELL - 1, CELL - 1);
    }
    int x = OX + fx * CELL, y = OY + fy * CELL;
    if ((millis() / 250) % 2)
      u8g2.drawFrame(x - 1, y - 1, CELL + 1, CELL + 1);
    else
      u8g2.drawBox(x, y, CELL - 1, CELL - 1);
  }

 private:
  static const int MAX_LEN = COLS * ROWS;

  void placeFood() {
    for (int tries = 0; tries < 1000; tries++) {
      fx = random(COLS);
      fy = random(ROWS);
      bool onSnake = false;
      for (int i = 0; i < len && !onSnake; i++) onSnake = xs[i] == fx && ys[i] == fy;
      if (!onSnake) return;
    }
  }

  uint8_t xs[MAX_LEN], ys[MAX_LEN];
  int len = 0;
  int8_t dx = 1, dy = 0, ndx = 1, ndy = 0;
  int fx = 0, fy = 0;
  uint16_t interval = 150;
};

// ===========================================================================
class BricksGame : public GameScreen {
 public:
  BricksGame() : GameScreen(G_BRICKS) {}

 protected:
  static const int BCOLS = 9, BROWS = 4, BW = 13, BH = 4, BX = 1, BY = 12;
  static const int PADDLE_Y = 59, PADDLE_W = 22;

  void reset() override {
    lives = 3;
    level = 1;
    newLevel();
  }

  void onEvent(const buttons::Event& e) override {
    if (stuck && (e.id == OK || e.id == UP) && e.type == buttons::PRESS) launch();
  }

  void step() override {
    if (held(LEFT)) px -= 2.4f;
    if (held(RIGHT)) px += 2.4f;
    px = constrain(px, 0.0f, (float)(gfx::W - PADDLE_W));
    if (stuck) {
      bx = px + PADDLE_W / 2.0f;
      by = PADDLE_Y - 3;
      return;
    }
    for (int sub = 0; sub < 2; sub++) {  // two small moves per step: no tunnelling through bricks
      bx += vx / 2;
      by += vy / 2;
      if (bx < 1) { bx = 1; vx = fabsf(vx); }
      if (bx > gfx::W - 3) { bx = gfx::W - 3; vx = -fabsf(vx); }
      if (by < 9) { by = 9; vy = fabsf(vy); }
      if (vy > 0 && by >= PADDLE_Y - 2 && by <= PADDLE_Y + 1 && bx + 2 >= px && bx <= px + PADDLE_W) {
        float hit = ((bx + 1) - (px + PADDLE_W / 2.0f)) / (PADDLE_W / 2.0f);  // -1 .. 1
        hit = constrain(hit, -1.0f, 1.0f);
        float a = hit * 1.05f;  // up to ~60 degrees
        vx = speed * sinf(a);
        vy = -speed * cosf(a);
      }
      if (by > gfx::H) {
        if (--lives <= 0) return gameOver("GAME OVER");
        stuck = true;
        return;
      }
      hitBricks();
      if (left == 0) {
        level++;
        score += 50;
        newLevel();
        return;
      }
    }
  }

  void render() override {
    char right[12];
    snprintf(right, sizeof(right), "L%d %c%c%c", level, lives > 0 ? 'o' : ' ', lives > 1 ? 'o' : ' ',
             lives > 2 ? 'o' : ' ');
    hud(right);
    u8g2.drawHLine(0, 8, gfx::W);
    for (int r = 0; r < BROWS; r++)
      for (int c = 0; c < BCOLS; c++)
        if (alive[r][c]) {
          int x = BX + c * (BW + 1), y = BY + r * (BH + 2);
          if (r % 2)
            u8g2.drawFrame(x, y, BW, BH);
          else
            u8g2.drawBox(x, y, BW, BH);
        }
    u8g2.drawRBox((int)px, PADDLE_Y, PADDLE_W, 3, 1);
    u8g2.drawBox((int)bx, (int)by, 2, 2);
    if (stuck && (millis() / 400) % 2) {
      u8g2.setFont(FONT_S);
      gfx::centerText(48, "OK: launch");
    }
  }

 private:
  void newLevel() {
    for (auto& row : alive)
      for (auto& b : row) b = true;
    left = BROWS * BCOLS;
    speed = 1.5f + 0.25f * (level - 1);
    px = (gfx::W - PADDLE_W) / 2.0f;
    stuck = true;
  }

  void launch() {
    stuck = false;
    float a = frand(-0.5f, 0.5f);
    vx = speed * sinf(a);
    vy = -speed * cosf(a);
  }

  void hitBricks() {
    int c = (int)((bx + 1 - BX) / (BW + 1));
    int r = (int)((by + 1 - BY) / (BH + 2));
    if (bx + 1 < BX || by + 1 < BY || c < 0 || c >= BCOLS || r < 0 || r >= BROWS || !alive[r][c]) return;
    int x = BX + c * (BW + 1), y = BY + r * (BH + 2);
    if (bx + 1 < x || bx + 1 > x + BW || by + 1 < y || by + 1 > y + BH) return;  // in a gap
    alive[r][c] = false;
    left--;
    score += 10;
    // Bounce sideways if we came in through the side, otherwise vertically.
    float fromSide = min(fabsf(bx + 1 - x), fabsf(bx + 1 - (x + BW)));
    float fromTop = min(fabsf(by + 1 - y), fabsf(by + 1 - (y + BH)));
    if (fromSide < fromTop) vx = -vx;
    else vy = -vy;
  }

  bool alive[BROWS][BCOLS];
  int left = 0, lives = 3, level = 1;
  float px = 0, bx = 0, by = 0, vx = 0, vy = 0, speed = 1.5f;
  bool stuck = true;
};

// ===========================================================================
class DuelGame : public GameScreen {
 public:
  DuelGame() : GameScreen(G_DUEL) {}

 protected:
  static const int TOP = 9, PH = 12, WIN = 7;

  void reset() override {
    you = cpu = 0;
    py = cy = TOP + (gfx::H - TOP - PH) / 2.0f;
    serve(random(2) ? 1 : -1);
  }

  void step() override {
    if (held(UP)) py -= 2.0f;
    if (held(DOWN)) py += 2.0f;
    py = constrain(py, (float)TOP, (float)(gfx::H - PH));

    // CPU: follows the ball when it's coming, with a speed limit that grows as you score.
    float target = vx > 0 ? by - PH / 2.0f : (gfx::H + TOP - PH) / 2.0f;
    float cpuSpeed = 1.1f + 0.12f * you;
    cy += constrain(target - cy, -cpuSpeed, cpuSpeed);
    cy = constrain(cy, (float)TOP, (float)(gfx::H - PH));

    if (wait > 0) {
      wait--;
      return;
    }
    bx += vx;
    by += vy;
    if (by < TOP) { by = TOP; vy = fabsf(vy); }
    if (by > gfx::H - 2) { by = gfx::H - 2; vy = -fabsf(vy); }
    if (vx < 0 && bx <= 5 && bx >= 1 && by + 2 >= py && by <= py + PH) bounce(py, 1);
    if (vx > 0 && bx >= gfx::W - 7 && bx <= gfx::W - 3 && by + 2 >= cy && by <= cy + PH) bounce(cy, -1);
    if (bx < -3) point(false);
    else if (bx > gfx::W + 1) point(true);
  }

  void render() override {
    u8g2.setFont(FONT_M);
    char s[8];
    snprintf(s, sizeof(s), "%d", you);
    gfx::rightText(gfx::W / 2 - 6, 8, s);
    snprintf(s, sizeof(s), "%d", cpu);
    u8g2.drawStr(gfx::W / 2 + 7, 8, s);
    u8g2.setFont(FONT_S);
    u8g2.drawStr(0, 6, "YOU");
    gfx::rightText(gfx::W, 6, "CPU");
    for (int y = TOP; y < gfx::H; y += 4) u8g2.drawVLine(gfx::W / 2, y, 2);
    u8g2.drawBox(2, (int)py, 2, PH);
    u8g2.drawBox(gfx::W - 4, (int)cy, 2, PH);
    if (wait == 0 || (millis() / 150) % 2) u8g2.drawBox((int)bx, (int)by, 2, 2);
  }

 private:
  void serve(int dir) {
    bx = gfx::W / 2 - 1;
    by = TOP + (gfx::H - TOP) / 2;
    speed = 1.6f;
    float a = frand(-0.6f, 0.6f);
    vx = dir * speed * cosf(a);
    vy = speed * sinf(a);
    wait = 40;
  }

  void bounce(float paddleY, int dir) {
    float hit = ((by + 1) - (paddleY + PH / 2.0f)) / (PH / 2.0f);
    hit = constrain(hit, -1.0f, 1.0f);
    speed = min(speed * 1.06f, 3.4f);
    float a = hit * 0.9f;
    vx = dir * speed * cosf(a);
    vy = speed * sinf(a);
  }

  void point(bool forYou) {
    if (forYou) {
      you++;
      score = you;
    } else {
      cpu++;
    }
    if (you >= WIN) return gameOver("YOU WIN!");
    if (cpu >= WIN) return gameOver("CPU WINS");
    serve(forYou ? -1 : 1);  // serve toward whoever lost the point
  }

  int you = 0, cpu = 0, wait = 0;
  float py = 0, cy = 0, bx = 0, by = 0, vx = 0, vy = 0, speed = 1.6f;
};

// ===========================================================================
class MeteorGame : public GameScreen {
 public:
  MeteorGame() : GameScreen(G_METEOR) {}

 protected:
  static const int SHIP_Y = 57, MAX_ROCKS = 10, MAX_SHOTS = 6, STARS = 14;

  void reset() override {
    lives = 3;
    sx = gfx::W / 2;
    spawnEvery = 45;
    spawnTimer = 20;
    cooldown = 0;
    invulnerable = 0;
    ticks = 0;
    for (auto& r : rocks) r.on = false;
    for (auto& s : shots) s.on = false;
    for (auto& s : stars) {
      s.x = random(gfx::W);
      s.y = frand(8, gfx::H);
      s.v = frand(0.2f, 0.7f);
    }
  }

  void onEvent(const buttons::Event& e) override {
    if (e.id == UP || (e.id == OK && e.type == buttons::PRESS)) fire();
  }

  void step() override {
    ticks++;
    if (held(LEFT)) sx -= 2.2f;
    if (held(RIGHT)) sx += 2.2f;
    sx = constrain(sx, 4.0f, gfx::W - 5.0f);
    if (held(UP)) fire();  // hold to keep firing
    if (cooldown) cooldown--;
    if (invulnerable) invulnerable--;

    for (auto& s : stars) {
      s.y += s.v;
      if (s.y >= gfx::H) {
        s.y = 8;
        s.x = random(gfx::W);
      }
    }
    for (auto& s : shots) {
      if (!s.on) continue;
      s.y -= 3.2f;
      if (s.y < 8) s.on = false;
    }
    if (--spawnTimer <= 0) {
      spawn();
      spawnEvery = max(12, 45 - (int)(ticks / 250) * 3);  // gets busier every 5 s
      spawnTimer = spawnEvery;
    }
    for (auto& r : rocks) {
      if (!r.on) continue;
      r.y += r.v;
      if (r.y - r.r > gfx::H) r.on = false;
      for (auto& s : shots) {
        if (!s.on) continue;
        float dx = s.x - r.x, dy = s.y - r.y;
        if (dx * dx + dy * dy <= (r.r + 1) * (r.r + 1)) {
          s.on = false;
          if (--r.hp <= 0) {
            r.on = false;
            score += 7 - r.r;  // small rocks are worth more
          }
        }
      }
      if (r.on && !invulnerable && fabsf(r.x - sx) < r.r + 3 && fabsf(r.y - (SHIP_Y + 2)) < r.r + 3) {
        r.on = false;
        if (--lives <= 0) return gameOver("GAME OVER");
        invulnerable = 90;
      }
    }
  }

  void render() override {
    char right[8];
    snprintf(right, sizeof(right), "%c%c%c", lives > 0 ? 'A' : ' ', lives > 1 ? 'A' : ' ', lives > 2 ? 'A' : ' ');
    hud(right);
    u8g2.drawHLine(0, 7, gfx::W);
    for (auto& s : stars) u8g2.drawPixel((int)s.x, (int)s.y);
    for (auto& s : shots)
      if (s.on) u8g2.drawVLine((int)s.x, (int)s.y, 3);
    for (auto& r : rocks) {
      if (!r.on) continue;
      u8g2.drawCircle((int)r.x, (int)r.y, r.r);
      if (r.r >= 3) u8g2.drawPixel((int)r.x - 1, (int)r.y - 1);  // a crater
      if (r.hp > 1) u8g2.drawPixel((int)r.x + 1, (int)r.y + 1);
    }
    if (!invulnerable || (millis() / 100) % 2) {
      int x = (int)sx;
      u8g2.drawTriangle(x, SHIP_Y, x - 4, SHIP_Y + 6, x + 4, SHIP_Y + 6);
    }
  }

 private:
  struct Rock {
    bool on;
    float x, y, v;
    int r, hp;
  };
  struct Shot {
    bool on;
    float x, y;
  };
  struct Star {
    float x, y, v;
  };

  void fire() {
    if (cooldown) return;
    for (auto& s : shots) {
      if (s.on) continue;
      s = {true, sx, (float)SHIP_Y - 3};
      cooldown = 7;
      return;
    }
  }

  void spawn() {
    for (auto& r : rocks) {
      if (r.on) continue;
      r.on = true;
      r.r = 2 + random(4);  // 2..5
      r.hp = r.r >= 5 ? 2 : 1;
      r.x = frand(r.r + 1, gfx::W - r.r - 2);
      r.y = 8 - r.r;
      r.v = frand(0.35f, 0.8f) + ticks / 6000.0f;
      return;
    }
  }

  Rock rocks[MAX_ROCKS];
  Shot shots[MAX_SHOTS];
  Star stars[STARS];
  float sx = 64;
  int lives = 3, spawnEvery = 45, spawnTimer = 20, cooldown = 0, invulnerable = 0;
  uint32_t ticks = 0;
};


// ===========================================================================
class RunnerGame : public GameScreen {
 public:
  RunnerGame() : GameScreen(G_RUNNER) {}

 protected:
  static const int GROUND = 58, PX = 14, MAX_OBS = 4;
  int hintY() const override { return 12; }

  void reset() override {
    y = 0;
    vy = 0;
    speed = 1.8f;
    dist = 0;
    nextGap = 60;
    for (auto& o : obs) o.on = false;
  }

  void onEvent(const buttons::Event& e) override {
    if ((e.id == UP || (e.id == OK && e.type == buttons::PRESS)) && e.type != buttons::REPEAT) jump();
  }

  void step() override {
    ducking = held(DOWN) && y == 0;
    if (y < 0 || vy < 0) {  // in the air (y is the height above ground, negative = up)
      vy += held(DOWN) ? 0.7f : 0.32f;  // DOWN in the air drops faster
      y += vy;
      if (y >= 0) {
        y = 0;
        vy = 0;
      }
    }
    dist += speed;
    score = (uint32_t)(dist / 10);
    speed = min(4.2f, 1.8f + dist / 3000.0f);

    nextGap -= speed;
    if (nextGap <= 0) spawn();
    int top, bottom, left = PX, right;
    box(top, bottom, right);
    for (auto& o : obs) {
      if (!o.on) continue;
      o.x -= speed;
      if (o.x + o.w < 0) o.on = false;
      // overlap with a 1 px forgiveness margin
      if (o.x + 1 < right && o.x + o.w - 1 > left && o.y + 1 < bottom && o.y + o.h - 1 > top)
        return gameOver("CRASH!");
    }
  }

  void render() override {
    hud();
    u8g2.drawHLine(0, GROUND, gfx::W);
    int off = (int)dist % 12;
    for (int x = -off; x < gfx::W; x += 12) u8g2.drawPixel(x + 3, GROUND + 3);  // moving ground
    for (int x = -((int)(dist / 2) % 20); x < gfx::W; x += 20) u8g2.drawPixel(x + 9, GROUND + 5);
    for (auto& o : obs) {
      if (!o.on) continue;
      int x = (int)o.x;
      if (o.drone) {  // flying: body with spinning rotors
        u8g2.drawBox(x + 2, o.y + 1, o.w - 4, 3);
        bool f = (millis() / 80) % 2;
        u8g2.drawHLine(f ? x : x + 1, o.y, 3);
        u8g2.drawHLine(f ? x + o.w - 3 : x + o.w - 4, o.y, 3);
      } else {  // crate
        u8g2.drawFrame(x, o.y, o.w, o.h);
        u8g2.drawLine(x, o.y, x + o.w - 1, o.y + o.h - 1);
      }
    }
    int gy = GROUND + (int)y;
    bool stride = ((int)(dist / 6)) % 2;
    if (ducking) {
      u8g2.drawBox(PX, gy - 5, 7, 3);
      u8g2.drawBox(PX + 6, gy - 6, 3, 3);
      u8g2.drawLine(PX + 1, gy - 2, PX + (stride ? 0 : 2), gy - 1);
      u8g2.drawLine(PX + 5, gy - 2, PX + (stride ? 6 : 4), gy - 1);
    } else {
      u8g2.drawBox(PX + 1, gy - 10, 4, 3);  // head
      u8g2.drawBox(PX + 2, gy - 7, 2, 4);   // body
      u8g2.drawLine(PX + 2, gy - 6, PX + (stride ? 0 : 5), gy - 5);  // arms
      if (y < 0) {
        u8g2.drawLine(PX + 2, gy - 3, PX + 1, gy - 1);
        u8g2.drawLine(PX + 3, gy - 3, PX + 5, gy - 2);
      } else {
        u8g2.drawLine(PX + 2, gy - 3, PX + (stride ? 1 : 3), gy - 1);
        u8g2.drawLine(PX + 3, gy - 3, PX + (stride ? 4 : 2), gy - 1);
      }
    }
  }

 private:
  struct Obstacle {
    bool on, drone;
    float x;
    int y, w, h;
  };

  void jump() {
    if (y == 0 && vy == 0) vy = -4.3f;
  }

  void box(int& top, int& bottom, int& right) const {
    int gy = GROUND + (int)y;
    bottom = gy;
    if (ducking) {
      top = gy - 6;
      right = PX + 9;
    } else {
      top = gy - 10;
      right = PX + 6;
    }
  }

  void spawn() {
    for (auto& o : obs) {
      if (o.on) continue;
      o.on = true;
      o.x = gfx::W;
      o.drone = dist > 600 && random(3) == 0;  // drones appear after a while
      if (o.drone) {
        o.w = 10;
        o.h = 4;
        o.y = GROUND - 13;
      } else {
        o.w = 5 + random(5);
        o.h = 6 + random(6);
        o.y = GROUND - o.h;
      }
      break;
    }
    nextGap = frand(55, 115) + speed * 10;
  }

  Obstacle obs[MAX_OBS];
  float y = 0, vy = 0, speed = 1.8f, dist = 0, nextGap = 60;
  bool ducking = false;
};

// ===========================================================================
class StackGame : public GameScreen {
 public:
  StackGame() : GameScreen(G_STACK) {}

 protected:
  static const int BH = 4, BASE_Y = 60, MAX_LAYERS = 64, VISIBLE = 11;
  int hintY() const override { return 12; }

  void reset() override {
    n = 1;
    lx[0] = 44;
    lw[0] = 40;
    perfectMsg = 0;
    newBlock();
  }

  void onEvent(const buttons::Event& e) override {
    if (e.type == buttons::REPEAT || e.type == buttons::LONG) return;
    if (e.id == OK || e.id == UP || e.id == DOWN) drop();
  }

  void step() override {
    if (perfectMsg) perfectMsg--;
    x += dir * speed;
    if (x <= 0) {
      x = 0;
      dir = 1;
    }
    if (x + w >= gfx::W) {
      x = gfx::W - w;
      dir = -1;
    }
  }

  void render() override {
    hud();
    int first = n > VISIBLE ? n - VISIBLE : 0;  // the camera follows the top of the tower
    for (int i = first; i < n; i++) {
      int y = BASE_Y - (i - first + 1) * BH;
      if (i % 2)
        u8g2.drawFrame(lx[i], y, lw[i], BH);
      else
        u8g2.drawBox(lx[i], y, lw[i], BH - 1);
    }
    int y = BASE_Y - (n - first + 1) * BH;
    u8g2.drawBox((int)x, y, w, BH - 1);
    u8g2.drawHLine(0, BASE_Y, gfx::W);
    if (perfectMsg) {
      u8g2.setFont(FONT_S);
      gfx::centerText(y - 3, "PERFECT!");
    }
  }

 private:
  void newBlock() {
    w = lw[n - 1];
    dir = random(2) ? 1 : -1;
    x = dir > 0 ? 0 : gfx::W - w;
    speed = min(3.2f, 0.9f + n * 0.09f);
  }

  void drop() {
    int bx = (int)(x + 0.5f);
    int px = lx[n - 1], pw = lw[n - 1];
    if (abs(bx - px) <= 1) {  // perfect: snap and keep the full width
      bx = px;
      perfectMsg = 25;
      score += 2;
    }
    int left = max(bx, px), right = min(bx + w, px + pw);
    if (right - left <= 0) return gameOver("MISSED!");
    if (n >= MAX_LAYERS) {  // keep the array small: drop the bottom layer
      memmove(lx, lx + 1, sizeof(lx) - sizeof(lx[0]));
      memmove(lw, lw + 1, sizeof(lw) - sizeof(lw[0]));
      n--;
    }
    lx[n] = left;
    lw[n] = right - left;
    n++;
    score++;
    newBlock();
  }

  int lx[MAX_LAYERS], lw[MAX_LAYERS];
  int n = 1, w = 40, dir = 1, perfectMsg = 0;
  float x = 0, speed = 1;
};

// ===========================================================================
// Falling-blocks puzzle on a 10x20 board of 3 px cells.
class DropGame : public GameScreen {
 public:
  DropGame() : GameScreen(G_DROP) {}

 protected:
  static const int COLS = 10, ROWS = 20, CELL = 3, BX = 49, BY = 3;

  void reset() override {
    memset(board, 0, sizeof(board));
    lines = 0;
    bagLeft = 0;
    next = fromBag();
    spawn();
    fallMs = 0;
  }

  void onEvent(const buttons::Event& e) override {
    if (e.type == buttons::LONG) return;
    if (buttons::is(e, LEFT)) tryMove(-1, 0, rot);
    else if (buttons::is(e, RIGHT)) tryMove(1, 0, rot);
    else if (buttons::is(e, UP) && e.type == buttons::PRESS) rotate();
    else if (e.id == OK && e.type == buttons::PRESS) {  // hard drop
      int d = 0;
      while (fits(px, py + 1, rot)) {
        py++;
        d++;
      }
      score += 2 * d;
      lock();
    }
  }

  void step() override {
    fallMs += stepMs();
    uint32_t every = held(DOWN) ? 40 : gravityMs();
    if (fallMs < every) return;
    fallMs = 0;
    if (fits(px, py + 1, rot)) {
      py++;
      if (held(DOWN)) score++;
    } else {
      lock();
    }
  }

  void render() override {
    u8g2.drawFrame(BX - 2, BY - 2, COLS * CELL + 3, ROWS * CELL + 3);
    for (int r = 0; r < ROWS; r++)
      for (int c = 0; c < COLS; c++)
        if (board[r] & (1 << c)) cell(BX, BY, c, r);
    if (state != OVER) {
      int gy = py;  // ghost: where the piece would land
      while (fits(px, gy + 1, rot)) gy++;
      for (int i = 0; i < 16; i++) {
        if (!(SHAPES[piece][rot] & (0x8000 >> i))) continue;
        int c = px + i % 4, r = i / 4;
        if (gy + r >= 0 && gy != py) u8g2.drawPixel(BX + c * CELL, BY + (gy + r) * CELL);
        if (py + r >= 0) cell(BX, BY, c, py + r);
      }
    }
    u8g2.setFont(FONT_S);
    u8g2.drawStr(0, 7, "Block");
    u8g2.drawStr(0, 15, "Drop");
    char v[16];
    u8g2.drawStr(0, 30, "Score");
    snprintf(v, sizeof(v), "%lu", (unsigned long)score);
    u8g2.drawStr(0, 38, v);
    u8g2.drawStr(0, 50, "Lines");
    snprintf(v, sizeof(v), "%d", lines);
    u8g2.drawStr(0, 58, v);
    u8g2.drawStr(88, 7, "Next");
    for (int i = 0; i < 16; i++)
      if (SHAPES[next][0] & (0x8000 >> i)) u8g2.drawBox(90 + (i % 4) * 4, 11 + (i / 4) * 4, 3, 3);
    snprintf(v, sizeof(v), "Lv %d", lines / 10 + 1);
    u8g2.drawStr(88, 38, v);
    u8g2.drawStr(84, 52, "UP turn");
    u8g2.drawStr(84, 60, "OK drop");
  }

 private:
  // 7 pieces x 4 rotations, 4x4 bitmask (top-left = bit 15).
  static constexpr uint16_t SHAPES[7][4] = {
      {0x0F00, 0x2222, 0x00F0, 0x4444},  // I
      {0x8E00, 0x6440, 0x0E20, 0x44C0},  // J
      {0x2E00, 0x4460, 0x0E80, 0xC440},  // L
      {0x6600, 0x6600, 0x6600, 0x6600},  // O
      {0x6C00, 0x4620, 0x06C0, 0x8C40},  // S
      {0x4E00, 0x4640, 0x0E40, 0x4C40},  // T
      {0xC600, 0x2640, 0x0C60, 0x4C80},  // Z
  };

  static void cell(int bx, int by, int c, int r) { u8g2.drawBox(bx + c * CELL, by + r * CELL, CELL - 1, CELL - 1); }

  uint32_t gravityMs() const { return max(90, 750 - (lines / 10) * 65); }

  // Shuffled "bag" of all 7 pieces, so droughts stay short.
  int fromBag() {
    if (!bagLeft) {
      for (int i = 0; i < 7; i++) bag[i] = i;
      for (int i = 6; i > 0; i--) {
        int j = random(i + 1);
        int t = bag[i];
        bag[i] = bag[j];
        bag[j] = t;
      }
      bagLeft = 7;
    }
    return bag[--bagLeft];
  }

  bool fits(int x, int y, int r) const {
    uint16_t m = SHAPES[piece][r];
    for (int i = 0; i < 16; i++) {
      if (!(m & (0x8000 >> i))) continue;
      int c = x + i % 4, row = y + i / 4;
      if (c < 0 || c >= COLS || row >= ROWS) return false;
      if (row >= 0 && (board[row] & (1 << c))) return false;
    }
    return true;
  }

  void tryMove(int dx, int dy, int r) {
    if (fits(px + dx, py + dy, r)) {
      px += dx;
      py += dy;
      rot = r;
    }
  }

  void rotate() {
    int r = (rot + 1) % 4;
    static const int kicks[5] = {0, -1, 1, -2, 2};  // slide away from walls if needed
    for (int k : kicks) {
      if (fits(px + k, py, r)) {
        px += k;
        rot = r;
        return;
      }
    }
  }

  void spawn() {
    piece = next;
    next = fromBag();
    rot = 0;
    px = 3;
    py = piece == 0 ? -1 : 0;
    if (!fits(px, py, rot)) gameOver("TOPPED OUT");
  }

  void lock() {
    uint16_t m = SHAPES[piece][rot];
    for (int i = 0; i < 16; i++) {
      if (!(m & (0x8000 >> i))) continue;
      int row = py + i / 4;
      if (row < 0) return gameOver("TOPPED OUT");
      board[row] |= 1 << (px + i % 4);
    }
    int cleared = 0;
    for (int r = ROWS - 1; r >= 0; r--) {
      if (board[r] == (1 << COLS) - 1) {
        memmove(board + 1, board, sizeof(board[0]) * r);
        board[0] = 0;
        cleared++;
        r++;  // check the same row again
      }
    }
    static const int points[5] = {0, 100, 300, 500, 800};
    score += points[cleared] * (lines / 10 + 1);
    lines += cleared;
    fallMs = 0;
    spawn();
  }

  uint16_t board[ROWS];
  int piece = 0, next = 0, rot = 0, px = 3, py = 0, lines = 0;
  int bag[7], bagLeft = 0;
  uint32_t fallMs = 0;
};

constexpr uint16_t DropGame::SHAPES[7][4];

// ===========================================================================
// 15 tiles in a 4x4 frame: arrows slide a tile into the gap.
class SlideGame : public GameScreen {
 public:
  SlideGame() : GameScreen(G_SLIDE) {}

 protected:
  static const int N = 4, CELL = 13, BX = 38, BY = 10;

  void reset() override {
    for (int i = 0; i < N * N; i++) tiles[i] = (i + 1) % (N * N);  // solved, gap last
    gap = N * N - 1;
    int last = -1;
    for (int k = 0; k < 250; k++) {  // random legal moves: always solvable
      int dir;
      do dir = random(4);
      while (dir == (last ^ 1) || !slide(dir, false));
      last = dir;
    }
    if (solved()) slide(0, false), slide(1, false);
    moves = 0;
    ticks = 0;
  }

  void onEvent(const buttons::Event& e) override {
    if (e.type == buttons::LONG) return;
    int dir = buttons::is(e, UP) ? 0 : buttons::is(e, DOWN) ? 1 : buttons::is(e, LEFT) ? 2 : buttons::is(e, RIGHT) ? 3 : -1;
    if (dir < 0 || !slide(dir, true)) return;
    if (solved()) {
      uint32_t secs = ticks * stepMs() / 1000;
      int32_t pts = 1000 - (int32_t)moves * 3 - (int32_t)secs;
      score = pts < 10 ? 10 : pts;
      gameOver("SOLVED!");
    }
  }

  void step() override {
    if (moves) ticks++;  // the clock starts with the first move
  }

  void render() override {
    u8g2.setFont(FONT_S);
    gfx::centerText(6, GAME_NAMES[G_SLIDE]);
    char v[16];
    snprintf(v, sizeof(v), "%d", moves);
    u8g2.drawStr(0, 24, "Moves");
    u8g2.drawStr(0, 32, v);
    uint32_t secs = ticks * stepMs() / 1000;
    snprintf(v, sizeof(v), "%lu:%02lu", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
    u8g2.drawStr(0, 46, "Time");
    u8g2.drawStr(0, 54, v);
    u8g2.drawStr(96, 24, "Arrows");
    u8g2.drawStr(96, 32, "slide");
    u8g2.drawStr(96, 40, "tiles");
    u8g2.drawFrame(BX - 2, BY - 2, N * CELL + 3, N * CELL + 3);
    for (int i = 0; i < N * N; i++) {
      if (!tiles[i]) continue;
      int x = BX + (i % N) * CELL, y = BY + (i / N) * CELL;
      bool home = tiles[i] == i + 1;  // already in place: shown filled
      if (home)
        u8g2.drawRBox(x, y, CELL - 1, CELL - 1, 2);
      else
        u8g2.drawRFrame(x, y, CELL - 1, CELL - 1, 2);
      snprintf(v, sizeof(v), "%d", tiles[i]);
      u8g2.setDrawColor(home ? 0 : 1);
      u8g2.drawStr(x + (CELL - 1 - u8g2.getStrWidth(v)) / 2 + 1, y + 9, v);
      u8g2.setDrawColor(1);
    }
  }

 private:
  // dir: 0 = the tile below the gap moves up, 1 = above moves down, 2 = right moves left, 3 = left moves right
  bool slide(int dir, bool count) {
    int gr = gap / N, gc = gap % N;
    int r = gr + (dir == 0) - (dir == 1), c = gc + (dir == 2) - (dir == 3);
    if (r < 0 || r >= N || c < 0 || c >= N) return false;
    int from = r * N + c;
    tiles[gap] = tiles[from];
    tiles[from] = 0;
    gap = from;
    if (count) moves++;
    return true;
  }

  bool solved() const {
    for (int i = 0; i < N * N - 1; i++)
      if (tiles[i] != i + 1) return false;
    return true;
  }

  uint8_t tiles[N * N];
  int gap = N * N - 1, moves = 0;
  uint32_t ticks = 0;
};

// ===========================================================================
// Sudoku: a new puzzle every game with exactly one solution. A wrong number is
// not placed and counts as a mistake; 3 mistakes end the game.
class SudokuGame : public GameScreen {
 public:
  SudokuGame() : GameScreen(G_SUDOKU) {}

 protected:
  static const int CELL = 7;  // 9 x 7 + 1 = 64 px: the grid fills the height
  static const int CLUES = 34;

  uint16_t stepMs() const override { return 100; }
  int hintY() const override { return 27; }

  void reset() override {
    generate();
    cx = cy = 4;
    picking = false;
    digit = 1;
    mistakes = 0;
    ticks = 0;
    doneSteps = 0;
    wrongCell = -1;
  }

  void onEvent(const buttons::Event& e) override {
    if (doneSteps) return;
    if (picking) {
      if (buttons::is(e, UP)) digit = (digit + 1) % 10;
      else if (buttons::is(e, DOWN)) digit = (digit + 9) % 10;
      else if (buttons::is(e, LEFT) && e.type == buttons::PRESS) picking = false;
      else if (buttons::is(e, OK)) place();
      return;
    }
    if (buttons::is(e, UP)) cy = (cy + 8) % 9;
    else if (buttons::is(e, DOWN)) cy = (cy + 1) % 9;
    else if (buttons::is(e, LEFT)) cx = (cx + 8) % 9;
    else if (buttons::is(e, RIGHT)) cx = (cx + 1) % 9;
    else if (buttons::is(e, OK) && !given[cy * 9 + cx]) {
      picking = true;
      if (board[cy * 9 + cx]) digit = board[cy * 9 + cx];
    }
  }

  void step() override {
    if (doneSteps && ++doneSteps > 12) {  // show the finished grid for a moment
      uint32_t secs = ticks / 10;
      int32_t pts = 3000 - (int32_t)secs * 2 - mistakes * 300;
      score = pts < 100 ? 100 : pts;
      gameOver("SOLVED!");
      return;
    }
    if (!doneSteps) ticks++;
    if (wrongSteps && --wrongSteps == 0) wrongCell = -1;
  }

  void render() override {
    // Grid: dotted lines between cells, solid lines around the 3x3 boxes.
    for (int i = 0; i <= 9; i++) {
      int p = i * CELL;
      if (i % 3 == 0) {
        u8g2.drawHLine(0, p, 9 * CELL + 1);
        u8g2.drawVLine(p, 0, 9 * CELL + 1);
      } else {
        for (int k = 0; k <= 9 * CELL; k += 2) {
          u8g2.drawPixel(k, p);
          u8g2.drawPixel(p, k);
        }
      }
    }
    u8g2.setFont(u8g2_font_4x6_tn);
    int sel = board[cy * 9 + cx];
    bool blink = (millis() / 250) % 2;
    for (int i = 0; i < 81; i++) {
      int x = (i % 9) * CELL, y = (i / 9) * CELL;
      bool cursor = i == cy * 9 + cx;
      int v = board[i];
      if (i == wrongCell && blink) v = wrongDigit;  // the rejected number flashes
      if (cursor) {
        u8g2.drawBox(x + 1, y + 1, CELL - 1, CELL - 1);
        u8g2.setDrawColor(0);
      } else if (sel && v == sel && !picking) {  // same number as the cursor: corners marked
        u8g2.drawPixel(x + 1, y + 1);
        u8g2.drawPixel(x + CELL - 1, y + CELL - 1);
      }
      if (v) {
        char s[2] = {(char)('0' + v), 0};
        u8g2.drawStr(x + 2, y + 6, s);
        if (!given[i] && i != wrongCell) u8g2.drawHLine(x + 2, y + 6, 3);  // yours: underlined
      }
      u8g2.setDrawColor(1);
    }

    // Side panel
    const int px = 66;
    u8g2.setFont(FONT_S);
    u8g2.drawStr(px, 7, "SUDOKU");
    char t[16];
    uint32_t secs = ticks / 10;
    snprintf(t, sizeof(t), "%lu:%02lu", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
    gfx::rightText(gfx::W, 7, t);
    snprintf(t, sizeof(t), "Mistakes %d/3", mistakes);
    u8g2.drawStr(px, 17, t);
    if (picking) {
      u8g2.drawRFrame(px + 18, 25, 24, 22, 3);
      u8g2.setFont(FONT_L);
      if (digit) {
        char s[2] = {(char)('0' + digit), 0};
        u8g2.drawStr(px + 27, 42, s);
      } else {
        u8g2.setFont(FONT_S);
        u8g2.drawStr(px + 23, 39, "clr");
      }
      u8g2.drawTriangle(px + 30, 20, px + 27, 23, px + 33, 23);  // up/down arrows
      u8g2.drawTriangle(px + 30, 52, px + 27, 49, px + 33, 49);
      u8g2.setFont(FONT_S);
      u8g2.drawStr(px, 61, "OK set L back");
    } else {
      int left = 0;
      for (int i = 0; i < 81; i++) left += board[i] == 0;
      snprintf(t, sizeof(t), "%d to fill", left);
      u8g2.drawStr(px, 27, t);
      u8g2.drawStr(px, 44, "Arrows move");
      u8g2.drawStr(px, 53, given[cy * 9 + cx] ? "(given)" : "OK: number");
    }
  }

 private:
  // Backtracking with bit masks, always trying the cell with the fewest options.
  struct Solver {
    uint8_t g[81];
    uint16_t row[9], col[9], box[9];
    int found, limit;
    bool shuffle;
    void init(const uint8_t* src) {
      memset(row, 0, sizeof(row));
      memset(col, 0, sizeof(col));
      memset(box, 0, sizeof(box));
      memcpy(g, src, 81);
      for (int i = 0; i < 81; i++)
        if (g[i]) set(i, g[i], true);
    }
    void set(int i, int v, bool on) {
      uint16_t b = 1 << v;
      int r = i / 9, c = i % 9, k = (r / 3) * 3 + c / 3;
      if (on) row[r] |= b, col[c] |= b, box[k] |= b;
      else row[r] &= ~b, col[c] &= ~b, box[k] &= ~b;
    }
    void search() {
      int best = -1, bestN = 10;
      uint16_t bestFree = 0;
      for (int i = 0; i < 81 && bestN > 1; i++) {
        if (g[i]) continue;
        int r = i / 9, c = i % 9;
        uint16_t free = ~(row[r] | col[c] | box[(r / 3) * 3 + c / 3]) & 0x3FE;
        int n = __builtin_popcount(free);
        if (n < bestN) best = i, bestN = n, bestFree = free;
      }
      if (best < 0) {
        found++;
        return;
      }
      uint8_t order[9];
      int n = 0;
      for (int v = 1; v <= 9; v++)
        if (bestFree & (1 << v)) order[n++] = v;
      if (shuffle)
        for (int k = n - 1; k > 0; k--) std::swap(order[k], order[random(k + 1)]);
      for (int k = 0; k < n && found < limit; k++) {
        g[best] = order[k];
        set(best, order[k], true);
        search();
        if (found >= limit) return;  // keep the solved grid in g
        set(best, order[k], false);
        g[best] = 0;
      }
    }
  };

  void generate() {
    static Solver s;  // ~200 bytes, kept off the stack
    uint8_t empty[81] = {};
    s.init(empty);
    s.shuffle = true;
    s.found = 0;
    s.limit = 1;
    s.search();
    memcpy(solution, s.g, 81);
    memcpy(board, solution, 81);
    // Take numbers away in random order while the solution stays unique.
    uint8_t order[81];
    for (int i = 0; i < 81; i++) order[i] = i;
    for (int k = 80; k > 0; k--) std::swap(order[k], order[random(k + 1)]);
    int clues = 81;
    for (int k = 0; k < 81 && clues > CLUES; k++) {
      int i = order[k];
      uint8_t keep = board[i];
      board[i] = 0;
      s.init(board);
      s.shuffle = false;
      s.found = 0;
      s.limit = 2;
      s.search();
      if (s.found != 1) board[i] = keep;
      else clues--;
    }
    for (int i = 0; i < 81; i++) given[i] = board[i] != 0;
  }

  void place() {
    int i = cy * 9 + cx;
    picking = false;
    if (digit == 0) {
      board[i] = 0;
      return;
    }
    if (digit != solution[i]) {
      wrongCell = i;
      wrongDigit = digit;
      wrongSteps = 12;
      if (++mistakes >= 3) gameOver("3 MISTAKES");
      return;
    }
    board[i] = digit;
    if (!memcmp(board, solution, 81)) doneSteps = 1;
  }

  uint8_t solution[81], board[81];
  bool given[81];
  int cx = 4, cy = 4, digit = 1, mistakes = 0, wrongCell = -1, wrongDigit = 0, wrongSteps = 0, doneSteps = 0;
  bool picking = false;
  uint32_t ticks = 0;
};

// ===========================================================================
// Minesweeper on an 18 x 8 field. The first cell you open is never a mine.
// OK opens a cell (on a number with all its flags placed: opens the neighbours),
// hold OK places or removes a flag.
class MinesGame : public GameScreen {
 public:
  MinesGame() : GameScreen(G_MINES) {}

 protected:
  static const int COLS = 18, ROWS = 8, CELL = 7, OX = 1, OY = 8, MINES = 22;
  enum : uint8_t { MINE = 0x10, OPEN = 0x20, FLAG = 0x40, COUNT_MASK = 0x0F };

  uint16_t stepMs() const override { return 100; }
  bool longOkPauses() const override { return false; }  // hold OK = flag here
  const char* hintText() const override { return "hold OK: flag  L+R: exit"; }

  void reset() override {
    memset(f, 0, sizeof(f));
    cx = COLS / 2;
    cy = ROWS / 2;
    placed = false;
    flags = 0;
    ticks = 0;
    endSteps = 0;
    won = false;
  }

  void onEvent(const buttons::Event& e) override {
    if (endSteps) return;
    if (buttons::is(e, UP)) cy = (cy + ROWS - 1) % ROWS;
    else if (buttons::is(e, DOWN)) cy = (cy + 1) % ROWS;
    else if (buttons::is(e, LEFT)) cx = (cx + COLS - 1) % COLS;
    else if (buttons::is(e, RIGHT)) cx = (cx + 1) % COLS;
    else if (buttons::isLong(e, OK)) {
      uint8_t& c = f[cy][cx];
      if (!(c & OPEN)) {
        c ^= FLAG;
        flags += (c & FLAG) ? 1 : -1;
      }
    } else if (buttons::is(e, OK)) {
      uint8_t c = f[cy][cx];
      if (c & FLAG) return;
      if (!placed) placeMines(cx, cy);
      if (!(c & OPEN)) open(cx, cy);
      else if ((c & COUNT_MASK) && flagsAround(cx, cy) == (c & COUNT_MASK))
        for (int dy = -1; dy <= 1; dy++)
          for (int dx = -1; dx <= 1; dx++) open(cx + dx, cy + dy);
      checkWin();
    }
  }

  void step() override {
    if (endSteps) {
      if (++endSteps > 15) {  // let the field be seen before the box
        if (won) {
          uint32_t secs = ticks / 10;
          int32_t pts = 1000 - (int32_t)secs * 3;
          score = pts < 100 ? 100 : pts;
        }
        gameOver(won ? "CLEARED!" : "BOOM!");
      }
      return;
    }
    if (placed) ticks++;
  }

  void render() override {
    u8g2.setFont(FONT_S);
    char t[16];
    snprintf(t, sizeof(t), "*%d", MINES - flags);
    u8g2.drawStr(0, 6, t);
    gfx::centerText(6, "MINESWEEPER");
    uint32_t secs = ticks / 10;
    snprintf(t, sizeof(t), "%lu:%02lu", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
    gfx::rightText(gfx::W, 6, t);

    u8g2.setFont(u8g2_font_4x6_tn);
    for (int y = 0; y < ROWS; y++) {
      for (int x = 0; x < COLS; x++) {
        uint8_t c = f[y][x];
        int px = OX + x * CELL, py = OY + y * CELL;
        bool showMine = endSteps && !won && (c & MINE);
        if (c & OPEN || showMine) {
          if (c & MINE) {
            u8g2.drawDisc(px + 3, py + 3, 2);
            if (x == boomX && y == boomY) u8g2.drawFrame(px, py, CELL, CELL);
          } else if (c & COUNT_MASK) {
            char s[2] = {(char)('0' + (c & COUNT_MASK)), 0};
            u8g2.drawStr(px + 2, py + 6, s);
          } else {
            u8g2.drawPixel(px + 3, py + 3);  // opened, empty
          }
        } else {
          u8g2.drawRBox(px, py, CELL - 1, CELL - 1, 1);  // closed
          if (c & FLAG) {
            u8g2.setDrawColor(0);
            u8g2.drawVLine(px + 2, py + 1, 4);
            u8g2.drawBox(px + 3, py + 1, 2, 2);
            u8g2.setDrawColor(1);
          }
        }
      }
    }
    if (!endSteps && (millis() / 300) % 2 == 0) {  // blinking cursor frame
      int px = OX + cx * CELL, py = OY + cy * CELL;
      u8g2.setDrawColor(2);
      u8g2.drawFrame(px - 1, py - 1, CELL + 1, CELL + 1);
      u8g2.setDrawColor(1);
    }
  }

 private:
  void placeMines(int sx, int sy) {
    int n = 0;
    while (n < MINES) {
      int x = random(COLS), y = random(ROWS);
      if ((f[y][x] & MINE) || (abs(x - sx) <= 1 && abs(y - sy) <= 1)) continue;  // keep the start clear
      f[y][x] |= MINE;
      n++;
    }
    for (int y = 0; y < ROWS; y++)
      for (int x = 0; x < COLS; x++) {
        int k = 0;
        for (int dy = -1; dy <= 1; dy++)
          for (int dx = -1; dx <= 1; dx++) {
            int nx = x + dx, ny = y + dy;
            if (nx >= 0 && nx < COLS && ny >= 0 && ny < ROWS && (f[ny][nx] & MINE)) k++;
          }
        f[y][x] |= k;
      }
    placed = true;
  }

  int flagsAround(int x, int y) const {
    int k = 0;
    for (int dy = -1; dy <= 1; dy++)
      for (int dx = -1; dx <= 1; dx++) {
        int nx = x + dx, ny = y + dy;
        if (nx >= 0 && nx < COLS && ny >= 0 && ny < ROWS && (f[ny][nx] & FLAG)) k++;
      }
    return k;
  }

  // Opens a cell; empty areas spread to their neighbours (no recursion).
  void open(int x, int y) {
    if (x < 0 || x >= COLS || y < 0 || y >= ROWS) return;
    if (f[y][x] & (OPEN | FLAG)) return;
    if (f[y][x] & MINE) {
      f[y][x] |= OPEN;
      boomX = x;
      boomY = y;
      won = false;
      endSteps = 1;
      return;
    }
    static uint8_t stack[COLS * ROWS];
    int sp = 0;
    f[y][x] |= OPEN;
    stack[sp++] = y * COLS + x;
    while (sp) {
      int i = stack[--sp], px = i % COLS, py = i / COLS;
      if (f[py][px] & COUNT_MASK) continue;
      for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
          int nx = px + dx, ny = py + dy;
          if (nx < 0 || nx >= COLS || ny < 0 || ny >= ROWS) continue;
          uint8_t& c = f[ny][nx];
          if (c & (OPEN | FLAG | MINE)) continue;
          c |= OPEN;
          stack[sp++] = ny * COLS + nx;
        }
    }
  }

  void checkWin() {
    if (endSteps) return;
    for (int y = 0; y < ROWS; y++)
      for (int x = 0; x < COLS; x++)
        if (!(f[y][x] & (MINE | OPEN))) return;
    won = true;
    endSteps = 1;
  }

  uint8_t f[ROWS][COLS];
  int cx = 0, cy = 0, flags = 0, endSteps = 0, boomX = -1, boomY = -1;
  bool placed = false, won = false;
  uint32_t ticks = 0;
};

// ===========================================================================
// 8-ball pool against the CPU. Ball 0 = cue (plain ring), 1-7 solids (filled),
// 8 = eight (filled with a hole), 9-15 stripes (ring with a bar through it).
class PoolGame : public GameScreen {
 public:
  PoolGame() : GameScreen(G_POOL) {}

 protected:
  static constexpr float R = 2.2f;                          // ball radius (physics)
  static constexpr float X0 = 5, X1 = 122, Y0 = 13, Y1 = 60;  // cushion lines
  static constexpr float PR = 4.2f;                         // pocket catch radius
  static const int NB = 16, SUB = 4;
  static const int YOU = 0, CPU = 1;
  enum { OPEN, SOLIDS, STRIPES };
  enum Phase { AIM, POWER, PLACE, ROLLING, CPU_AIM, WAIT };

  int hintY() const override { return 54; }

  void reset() override {
    rack();
    group[YOU] = group[CPU] = OPEN;
    turn = YOU;
    breakShot = true;
    ballInHand = false;
    angle = 0;
    phase = AIM;
    say("YOUR BREAK", 80);
  }

  void onEvent(const buttons::Event& e) override {
    if (turn != YOU || e.type == buttons::LONG) return;
    switch (phase) {
      case AIM:
        if (buttons::is(e, LEFT)) angle -= 0.0175f;  // 1 degree
        else if (buttons::is(e, RIGHT)) angle += 0.0175f;
        else if (buttons::is(e, UP)) angle -= 0.004f;  // fine
        else if (buttons::is(e, DOWN)) angle += 0.004f;
        else if (e.id == OK && e.type == buttons::PRESS) {
          phase = POWER;
          powerT = 0;
        }
        break;
      case POWER:
        if (e.id == OK && e.type == buttons::PRESS) shoot(power());
        else if (buttons::is(e, LEFT) && e.type == buttons::PRESS) phase = AIM;
        break;
      case PLACE: {
        float dx = buttons::is(e, LEFT) ? -1 : buttons::is(e, RIGHT) ? 1 : 0;
        float dy = buttons::is(e, UP) ? -1 : buttons::is(e, DOWN) ? 1 : 0;
        if (dx || dy) {
          b[0].x = constrain(b[0].x + dx, X0 + R, X1 - R);
          b[0].y = constrain(b[0].y + dy, Y0 + R, Y1 - R);
        } else if (e.id == OK && e.type == buttons::PRESS) {
          if (freeSpot(b[0].x, b[0].y)) {
            phase = AIM;
            say("YOUR SHOT", 50);
          } else {
            say("NOT HERE", 40);
          }
        }
        break;
      }
      default: break;
    }
  }

  void step() override {
    if (msgSteps) msgSteps--;
    switch (phase) {
      case POWER: powerT += 1.0f / 60; break;
      case ROLLING:
        if (simulate()) endShot();
        break;
      case CPU_AIM: cpuStep(); break;
      case WAIT:
        if (--waitSteps <= 0) beginTurn();
        break;
      default: break;
    }
  }

  void render() override {
    drawHud();
    // table
    u8g2.drawFrame((int)X0 - 3, (int)Y0 - 3, (int)(X1 - X0) + 7, (int)(Y1 - Y0) + 7);
    u8g2.drawFrame((int)X0 - 1, (int)Y0 - 1, (int)(X1 - X0) + 3, (int)(Y1 - Y0) + 3);
    for (int i = 0; i < 6; i++) {
      u8g2.setDrawColor(0);
      u8g2.drawDisc((int)PX[i], (int)PY[i], 3);
      u8g2.setDrawColor(1);
      u8g2.drawCircle((int)PX[i], (int)PY[i], 3);
    }
    u8g2.drawPixel((int)HEAD_X, (int)MID_Y);
    // aim guide + cue stick
    bool aiming = (turn == YOU && (phase == AIM || phase == POWER)) || phase == CPU_AIM;
    if (aiming && b[0].on) drawGuide(phase == POWER || (phase == CPU_AIM && cpuReady) ? shownPower() : 0);
    // balls
    for (int i = NB - 1; i >= 0; i--) {
      if (!b[i].on) continue;
      int x = (int)lroundf(b[i].x), y = (int)lroundf(b[i].y);
      if (i == 0) {
        if (phase == PLACE && (millis() / 200) % 2) continue;  // blinking while you place it
        u8g2.drawCircle(x, y, 2);
      } else if (i == 8) {
        u8g2.drawDisc(x, y, 2);
        u8g2.setDrawColor(0);
        u8g2.drawPixel(x, y);
        u8g2.setDrawColor(1);
      } else if (i < 8) {
        u8g2.drawDisc(x, y, 2);
      } else {
        u8g2.drawCircle(x, y, 2);
        u8g2.drawHLine(x - 1, y, 3);  // the stripe
      }
    }
  }

 private:
  struct Ball {
    float x, y, vx, vy;
    bool on;
  };
  static constexpr float MID_Y = (Y0 + Y1) / 2;
  static constexpr float HEAD_X = X0 + (X1 - X0) * 0.25f;
  static constexpr float FOOT_X = X0 + (X1 - X0) * 0.72f;
  static constexpr float PX[6] = {X0, (X0 + X1) / 2, X1, X0, (X0 + X1) / 2, X1};
  static constexpr float PY[6] = {Y0, Y0 - 1.5f, Y0, Y1, Y1 + 1.5f, Y1};

  static int groupOf(int id) { return id == 0 || id == 8 ? OPEN : id < 8 ? SOLIDS : STRIPES; }

  int left(int g) const {
    int n = 0;
    for (int i = 1; i < NB; i++)
      if (b[i].on && groupOf(i) == g) n++;
    return n;
  }
  bool cleared(int who) const { return group[who] != OPEN && left(group[who]) == 0; }

  void say(const char* t, int steps) {
    msg = t;
    msgSteps = steps;
  }

  float power() const {  // 0..1..0 sweep
    float p = fmodf(powerT, 2.0f);
    return p < 1 ? p : 2 - p;
  }
  float shownPower() const { return phase == CPU_AIM ? cpuPower : power(); }

  void rack() {
    for (auto& x : b) x = {0, 0, 0, 0, false};
    int ids[15];
    int solids[7] = {1, 2, 3, 4, 5, 6, 7}, stripes[7] = {9, 10, 11, 12, 13, 14, 15};
    // back corners: one of each; the 8 in the middle; the rest shuffled
    int rest[13], n = 0;
    for (int i = 1; i < 7; i++) rest[n++] = solids[i];
    for (int i = 1; i < 7; i++) rest[n++] = stripes[i];
    for (int i = n - 1; i > 0; i--) {
      int j = random(i + 1), t = rest[i];
      rest[i] = rest[j];
      rest[j] = t;
    }
    int k = 0;
    for (int pos = 0; pos < 15; pos++) {
      if (pos == 4) ids[pos] = 8;
      else if (pos == 10) ids[pos] = solids[0];
      else if (pos == 14) ids[pos] = stripes[0];
      else ids[pos] = rest[k++];
    }
    float d = 2 * R + 0.15f;
    int pos = 0;
    for (int r = 0; r < 5; r++) {
      for (int c = 0; c <= r; c++, pos++) {
        Ball& x = b[ids[pos]];
        x.x = FOOT_X + r * d * 0.87f;
        x.y = MID_Y + (c - r / 2.0f) * d;
        x.on = true;
      }
    }
    b[0] = {HEAD_X, MID_Y, 0, 0, true};
  }

  bool freeSpot(float x, float y, int except = 0) const {
    if (x < X0 + R || x > X1 - R || y < Y0 + R || y > Y1 - R) return false;
    for (int i = 1; i < NB; i++) {
      if (i == except || !b[i].on) continue;
      float dx = b[i].x - x, dy = b[i].y - y;
      if (dx * dx + dy * dy < (2 * R + 0.5f) * (2 * R + 0.5f)) return false;
    }
    return true;
  }

  void respawnCue() {
    b[0] = {HEAD_X, MID_Y, 0, 0, true};
    for (int k = 0; k < 40 && !freeSpot(b[0].x, b[0].y); k++) b[0].y = MID_Y + ((k % 2) ? 1 : -1) * (k / 2 + 1) * 2.0f;
  }

  void shoot(float p) {
    float v = 0.8f + p * 5.2f;  // px per step
    b[0].vx = cosf(angle) * v;
    b[0].vy = sinf(angle) * v;
    firstHit = -1;
    firstPotted = -1;
    potted = 0;
    cuePotted = false;
    clearedAtStart = cleared(turn);
    phase = ROLLING;
  }

  // One step of physics; true when everything has stopped.
  bool simulate() {
    for (int s = 0; s < SUB; s++) {
      for (auto& x : b) {
        if (!x.on) continue;
        x.x += x.vx / SUB;
        x.y += x.vy / SUB;
      }
      for (int i = 0; i < NB; i++) {
        Ball& x = b[i];
        if (!x.on) continue;
        for (int p = 0; p < 6; p++) {  // pockets first, so balls can drop at the cushion
          float dx = x.x - PX[p], dy = x.y - PY[p];
          if (dx * dx + dy * dy < PR * PR) {
            x.on = false;
            x.vx = x.vy = 0;
            if (i == 0) cuePotted = true;
            else {
              potted |= 1u << i;
              if (firstPotted < 0) firstPotted = i;
            }
            break;
          }
        }
        if (!x.on) continue;
        if (x.x < X0 + R) { x.x = X0 + R; x.vx = -x.vx * 0.75f; }
        if (x.x > X1 - R) { x.x = X1 - R; x.vx = -x.vx * 0.75f; }
        if (x.y < Y0 + R) { x.y = Y0 + R; x.vy = -x.vy * 0.75f; }
        if (x.y > Y1 - R) { x.y = Y1 - R; x.vy = -x.vy * 0.75f; }
      }
      for (int i = 0; i < NB; i++) {
        if (!b[i].on) continue;
        for (int j = i + 1; j < NB; j++) {
          if (!b[j].on) continue;
          float dx = b[j].x - b[i].x, dy = b[j].y - b[i].y, d2 = dx * dx + dy * dy;
          if (d2 >= 4 * R * R || d2 < 1e-6f) continue;
          float d = sqrtf(d2), nx = dx / d, ny = dy / d, push = (2 * R - d) / 2;
          b[i].x -= nx * push;
          b[i].y -= ny * push;
          b[j].x += nx * push;
          b[j].y += ny * push;
          float rel = (b[i].vx - b[j].vx) * nx + (b[i].vy - b[j].vy) * ny;
          if (rel <= 0) continue;
          float imp = rel * 0.97f;  // nearly elastic, equal masses
          b[i].vx -= imp * nx;
          b[i].vy -= imp * ny;
          b[j].vx += imp * nx;
          b[j].vy += imp * ny;
          if (firstHit < 0 && (i == 0 || j == 0)) firstHit = i == 0 ? j : i;
        }
      }
    }
    bool moving = false;
    for (auto& x : b) {  // cloth friction
      if (!x.on) continue;
      float sp = sqrtf(x.vx * x.vx + x.vy * x.vy);
      if (sp < 0.03f) {
        x.vx = x.vy = 0;
        continue;
      }
      float k = max(0.0f, sp * 0.986f - 0.004f) / sp;
      x.vx *= k;
      x.vy *= k;
      moving = true;
    }
    return !moving;
  }

  // 8-ball rules for the shot that just ended.
  void endShot() {
    int me = turn, other = 1 - turn;
    bool assigned = group[me] != OPEN;
    bool foul = cuePotted || firstHit < 0;
    if (!foul) {
      if (assigned) foul = clearedAtStart ? firstHit != 8 : groupOf(firstHit) != group[me];
      else foul = firstHit == 8;
    }
    if (potted & (1u << 8)) {
      if (breakShot) {  // 8 on the break: put it back on the foot spot
        b[8] = {FOOT_X, MID_Y, 0, 0, true};
        for (int k = 0; k < 20 && !freeSpot(b[8].x, b[8].y, 8); k++) b[8].x += 2;
      } else {
        return finish(clearedAtStart && !foul ? me : other, foul || !clearedAtStart);
      }
    }
    if (!assigned && !foul && !breakShot && firstPotted > 0 && firstPotted != 8) {
      group[me] = groupOf(firstPotted);
      group[other] = group[me] == SOLIDS ? STRIPES : SOLIDS;
    }
    bool own = false;
    for (int i = 1; i < NB; i++) {
      if (!(potted & (1u << i)) || i == 8) continue;
      if (group[me] == OPEN || groupOf(i) == group[me]) own = true;
    }
    breakShot = false;
    if (cuePotted) respawnCue();
    if (foul) {
      turn = other;
      ballInHand = true;
      say(cuePotted ? "SCRATCH! FOUL" : firstHit < 0 ? "MISS! FOUL" : "FOUL!", 60);
    } else if (!own) {
      turn = other;
      say(turn == YOU ? "YOUR TURN" : "CPU'S TURN", 45);
    } else {
      say(turn == YOU ? "NICE! AGAIN" : "CPU AGAIN", 45);
    }
    phase = WAIT;
    waitSteps = 45;
  }

  void finish(int winner, bool byFoul) {
    if (winner == YOU) {
      int opp = group[CPU] != OPEN ? left(group[CPU]) : 7;
      score = 100 + 10 * opp;
      gameOver("YOU WIN!");
    } else {
      score = group[YOU] != OPEN ? 5 * (7 - left(group[YOU])) : 0;
      gameOver(byFoul && turn == YOU ? "8 BALL: LOST" : "CPU WINS");
    }
  }

  void beginTurn() {
    if (turn == YOU) {
      if (ballInHand) {
        phase = PLACE;
        ballInHand = false;
        say("BALL IN HAND", 70);
      } else {
        phase = AIM;
      }
      return;
    }
    if (ballInHand) {
      cpuPlace();
      ballInHand = false;
    }
    Shot s = plan();
    cpuAngle = s.angle + frand(-0.02f, 0.02f);  // not perfect
    cpuPower = s.power;
    cpuReady = false;
    cpuWait = 0;
    phase = CPU_AIM;
    say("CPU THINKING", 60);
  }

  struct Shot {
    float angle, power, score;
  };

  bool legalTarget(int who, int id) const {
    if (!b[id].on || id == 0) return false;
    if (group[who] == OPEN) return id != 8;
    if (cleared(who)) return id == 8;
    return groupOf(id) == group[who];
  }

  // Nothing (except `skipA`/`skipB`) within a ball's width of the segment?
  bool clear(float ax, float ay, float bx, float by, int skipA, int skipB) const {
    float dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
    if (len2 < 1e-4f) return true;
    for (int i = 0; i < NB; i++) {
      if (i == skipA || i == skipB || !b[i].on) continue;
      float t = ((b[i].x - ax) * dx + (b[i].y - ay) * dy) / len2;
      if (t < 0 || t > 1) continue;
      float px = ax + dx * t - b[i].x, py = ay + dy * t - b[i].y;
      if (px * px + py * py < 4 * R * R) return false;
    }
    return true;
  }

  // Best pot for the CPU from where the cue ball is.
  Shot plan() const {
    Shot best = {0, 0.6f, -1e9f};
    for (int t = 1; t < NB; t++) {
      if (!legalTarget(CPU, t)) continue;
      for (int p = 0; p < 6; p++) {
        float tx = PX[p] - b[t].x, ty = PY[p] - b[t].y, dtp = sqrtf(tx * tx + ty * ty);
        if (dtp < 1) continue;
        float ux = tx / dtp, uy = ty / dtp;
        float gx = b[t].x - ux * 2 * R, gy = b[t].y - uy * 2 * R;  // where the cue ball must be at contact
        float cx = gx - b[0].x, cy = gy - b[0].y, dcg = sqrtf(cx * cx + cy * cy);
        if (dcg < 1) continue;
        float cut = (cx * ux + cy * uy) / dcg;  // 1 = straight, 0 = 90 degrees
        if (cut < 0.35f) continue;
        if (!clear(b[0].x, b[0].y, gx, gy, 0, t) || !clear(b[t].x, b[t].y, PX[p], PY[p], t, -1)) continue;
        float sc = cut * 2 - (dcg + dtp) / 150;
        if (sc > best.score) {
          best.score = sc;
          best.angle = atan2f(cy, cx);
          best.power = constrain((dcg + dtp * 1.5f) / 120 + 0.2f, 0.3f, 1.0f);
        }
      }
    }
    if (best.score > -1e8f) return best;
    // No pot on: just hit a legal ball (a "safety").
    float bestD = 1e9f;
    for (int t = 1; t < NB; t++) {
      if (!legalTarget(CPU, t)) continue;
      float dx = b[t].x - b[0].x, dy = b[t].y - b[0].y, d = dx * dx + dy * dy;
      if (d < bestD && clear(b[0].x, b[0].y, b[t].x, b[t].y, 0, t)) {
        bestD = d;
        best.angle = atan2f(dy, dx);
      }
    }
    best.power = 0.55f;
    return best;
  }

  // Ball in hand for the CPU: try some spots, keep the one with the best pot.
  void cpuPlace() {
    float bx = HEAD_X, by = MID_Y, bestScore = -1e9f;
    for (int k = 0; k < 40; k++) {
      float x = frand(X0 + R, X1 - R), y = frand(Y0 + R, Y1 - R);
      if (!freeSpot(x, y)) continue;
      b[0] = {x, y, 0, 0, true};
      Shot s = plan();
      if (s.score > bestScore) {
        bestScore = s.score;
        bx = x;
        by = y;
      }
    }
    b[0] = {bx, by, 0, 0, true};
    if (!freeSpot(bx, by)) respawnCue();
  }

  void cpuStep() {
    float d = remainderf(cpuAngle - angle, 6.2831853f);
    if (!cpuReady) {
      if (fabsf(d) < 0.03f) {
        angle = cpuAngle;
        if (++cpuWait > 20) {
          cpuReady = true;
          cpuWait = 0;
        }
      } else {
        angle += constrain(d, -0.06f, 0.06f);
      }
    } else if (++cpuWait > 25) {
      shoot(cpuPower);
    }
  }

  // Dotted line to the first ball or cushion; ghost ball and the target's path.
  void drawGuide(float pw) {
    float dx = cosf(angle), dy = sinf(angle), cx = b[0].x, cy = b[0].y;
    float bestT = 1e9f;
    int hit = -1;
    for (int i = 1; i < NB; i++) {
      if (!b[i].on) continue;
      float fx = cx - b[i].x, fy = cy - b[i].y, bb = fx * dx + fy * dy, c = fx * fx + fy * fy - 4 * R * R;
      float disc = bb * bb - c;
      if (disc < 0) continue;
      float t = -bb - sqrtf(disc);
      if (t > 0 && t < bestT) {
        bestT = t;
        hit = i;
      }
    }
    float tx = dx > 0 ? (X1 - R - cx) / dx : dx < 0 ? (X0 + R - cx) / dx : 1e9f;
    float ty = dy > 0 ? (Y1 - R - cy) / dy : dy < 0 ? (Y0 + R - cy) / dy : 1e9f;
    float end = min(bestT, min(tx, ty));
    for (float t = 4; t < end; t += 3) u8g2.drawPixel((int)lroundf(cx + dx * t), (int)lroundf(cy + dy * t));
    if (hit >= 0 && bestT <= end) {
      float gx = cx + dx * bestT, gy = cy + dy * bestT;
      u8g2.drawCircle((int)lroundf(gx), (int)lroundf(gy), 2);
      float nx = b[hit].x - gx, ny = b[hit].y - gy, nl = sqrtf(nx * nx + ny * ny);
      if (nl > 0.01f)
        for (float t = 4; t < 14; t += 2)
          u8g2.drawPixel((int)lroundf(b[hit].x + nx / nl * t), (int)lroundf(b[hit].y + ny / nl * t));
    }
    // cue stick behind the ball, pulled back with the power
    float back = 4 + pw * 6;
    u8g2.drawLine((int)lroundf(cx - dx * back), (int)lroundf(cy - dy * back), (int)lroundf(cx - dx * (back + 14)),
                  (int)lroundf(cy - dy * (back + 14)));
  }

  void groupIcon(int x, int g) {
    if (g == SOLIDS) u8g2.drawDisc(x, 4, 2);
    else if (g == STRIPES) {
      u8g2.drawCircle(x, 4, 2);
      u8g2.drawHLine(x - 1, 4, 3);
    }
    else u8g2.drawHLine(x - 2, 4, 5);
  }

  void drawHud() {
    u8g2.setFont(FONT_S);
    char v[12];
    // You (left) and CPU (right); the side whose turn it is is boxed.
    if (turn == YOU) u8g2.drawFrame(0, 0, 30, 9);
    u8g2.drawStr(2, 7, "YOU");
    groupIcon(20, group[YOU]);
    if (group[YOU] != OPEN) {
      snprintf(v, sizeof(v), "%d", left(group[YOU]));
      u8g2.drawStr(24, 7, v);
    }
    if (turn == CPU) u8g2.drawFrame(98, 0, 30, 9);
    u8g2.drawStr(100, 7, "CPU");
    groupIcon(118, group[CPU]);
    if (group[CPU] != OPEN) {
      snprintf(v, sizeof(v), "%d", left(group[CPU]));
      u8g2.drawStr(122, 7, v);
    }
    // middle: power bar, message or hint
    if ((phase == POWER) || (phase == CPU_AIM && cpuReady)) {
      u8g2.drawFrame(34, 1, 60, 7);
      int w = (int)(58 * shownPower());
      if (w > 0) u8g2.drawBox(35, 2, w, 5);
      return;
    }
    const char* t = msgSteps ? msg
                    : phase == PLACE ? "MOVE, OK"
                    : phase == AIM   ? (group[YOU] != OPEN && cleared(YOU) ? "POT THE 8" : "AIM, OK")
                                     : "";
    int w = u8g2.getStrWidth(t);
    u8g2.drawStr(64 - w / 2, 7, t);
  }

  Ball b[NB];
  int group[2] = {OPEN, OPEN};
  int turn = YOU, firstHit = -1, firstPotted = -1, msgSteps = 0, waitSteps = 0, cpuWait = 0;
  uint32_t potted = 0;
  bool cuePotted = false, breakShot = true, ballInHand = false, clearedAtStart = false, cpuReady = false;
  float angle = 0, powerT = 0, cpuAngle = 0, cpuPower = 0.5f;
  Phase phase = AIM;
  const char* msg = "";
};

constexpr float PoolGame::PX[6];
constexpr float PoolGame::PY[6];

// ===========================================================================
class GamesMenuScreen : public Screen {
 public:
  void enter() override {
    randomSeed(esp_random());
    lv.visible = gfx::ROWS - 1;  // last line holds the hint
    loadScores();
  }
  void resume() override { loadScores(); }

  void event(const buttons::Event& e) override {
    if (lv.nav(e, G_COUNT)) return;
    if (buttons::is(e, LEFT)) {
      if (e.type == buttons::PRESS) ui::pop();
      return;
    }
    if ((buttons::is(e, OK) || buttons::is(e, RIGHT)) && e.type != buttons::REPEAT) ui::push(games[lv.sel]);
  }

  void draw() override {
    gfx::header("Arcade");
    lv.fix(G_COUNT);
    for (int r = 0; r < lv.visible && lv.top + r < G_COUNT; r++) {
      int k = lv.top + r;
      gfx::row(r, k == lv.sel);
      u8g2.setFont(FONT_M);
      u8g2.drawStr(3, gfx::rowBaseline(r), GAME_NAMES[k]);
      char best[16];
      snprintf(best, sizeof(best), "%lu", (unsigned long)scores[k]);
      u8g2.setFont(FONT_S);
      gfx::rightText(121, gfx::rowBaseline(r), best);
      gfx::rowEnd();
    }
    u8g2.setFont(FONT_S);
    gfx::centerText(61, "In game: L+R exit");
    if (G_COUNT > lv.visible) {
      int trackH = 40, thumbH = trackH * lv.visible / G_COUNT;
      int thumbY = gfx::ROW_TOP + (trackH - thumbH) * lv.top / (G_COUNT - lv.visible);
      u8g2.drawVLine(gfx::W - 1, thumbY, thumbH);
    }
  }

 private:
  void loadScores() {
    for (int i = 0; i < G_COUNT; i++) scores[i] = app::highScore(SAVE_ID[i]);
  }

  ListView lv;
  uint32_t scores[G_COUNT] = {};
  SnakeGame snake;
  BricksGame bricks;
  DuelGame duel;
  MeteorGame meteor;
  RunnerGame runner;
  StackGame stack;
  DropGame drop;
  SlideGame slide;
  SudokuGame sudoku;
  MinesGame mines;
  PoolGame pool;
  Screen* games[G_COUNT] = {&snake, &bricks, &duel, &meteor, &runner, &stack,
                            &drop,  &slide,  &sudoku, &mines, &pool};
};

static GamesMenuScreen gamesMenu;

void openGames() { ui::push(&gamesMenu); }

}  // namespace screens
