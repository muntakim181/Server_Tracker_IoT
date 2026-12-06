// Generic screens: message box, yes/no confirmation, on-screen keyboard.
#include <Arduino.h>
#include "screens.h"

namespace screens {

int wrap(const char* s, int width, char lines[][26], int maxLines) {
  if (width > 25) width = 25;
  int n = 0;
  while (*s && n < maxLines) {
    // Take up to `width` chars, break at the last space if the line is too long.
    int len = 0, lastSpace = -1;
    while (s[len] && s[len] != '\n' && len < width) {
      if (s[len] == ' ') lastSpace = len;
      len++;
    }
    int take = len, skip = 0;
    if (s[len] && s[len] != '\n' && s[len] != ' ' && lastSpace > 0) {
      take = lastSpace;
      skip = 1;
    } else if (s[len] == '\n' || s[len] == ' ') {
      skip = 1;
    }
    memcpy(lines[n], s, take);
    lines[n][take] = '\0';
    n++;
    s += take + skip;
  }
  return n;
}

// ---------------------------------------------------------------------------
class MessageScreen : public Screen {
 public:
  void open(const char* t, const char* body, std::function<void()> cb) {
    strlcpy(title, t, sizeof(title));
    n = wrap(body, 21, lines, 5);
    onClose = cb;
    ui::push(this);
  }
  void event(const buttons::Event& e) override {
    if (buttons::is(e, buttons::OK) || buttons::is(e, buttons::LEFT)) {
      auto cb = onClose;
      ui::pop();
      if (cb) cb();
    }
  }
  void draw() override {
    gfx::header(title);
    u8g2.setFont(FONT_M);
    for (int i = 0; i < n; i++) u8g2.drawStr(1, gfx::rowBaseline(i), lines[i]);
  }

 private:
  char title[24];
  char lines[5][26];
  int n = 0;
  std::function<void()> onClose;
};

// ---------------------------------------------------------------------------
class ConfirmScreen : public Screen {
 public:
  void open(const char* question, std::function<void()> cb) {
    n = wrap(question, 21, lines, 3);
    onYes = cb;
    yes = false;  // default to the safe answer
    ui::push(this);
  }
  void event(const buttons::Event& e) override {
    if (e.type == buttons::LONG) return;
    if (e.id == buttons::OK) {
      auto cb = onYes;
      bool confirmed = yes;
      ui::pop();
      if (confirmed && cb) cb();
    } else {
      yes = !yes;
    }
  }
  void draw() override {
    gfx::header("Confirm");
    u8g2.setFont(FONT_M);
    for (int i = 0; i < n; i++) gfx::centerText(gfx::rowBaseline(i), lines[i]);
    button(12, "No", !yes);
    button(72, "Yes", yes);
  }

 private:
  void button(int x, const char* label, bool selected) {
    u8g2.setDrawColor(1);
    if (selected)
      u8g2.drawRBox(x, 47, 44, 15, 3);
    else
      u8g2.drawRFrame(x, 47, 44, 15, 3);
    u8g2.setDrawColor(selected ? 0 : 1);
    u8g2.drawStr(x + (44 - u8g2.getStrWidth(label)) / 2, 58, label);
    u8g2.setDrawColor(1);
  }
  char lines[3][26];
  int n = 0;
  bool yes = false;
  std::function<void()> onYes;
};

// ---------------------------------------------------------------------------
// 10x4 character grid + a row of control keys. Arrows move, OK types,
// hold OK to finish.
class KeyboardScreen : public Screen {
 public:
  void open(const char* t, const char* initial, size_t max, std::function<void(const char*)> cb) {
    strlcpy(title, t, sizeof(title));
    maxLen = max < sizeof(buf) - 1 ? max : sizeof(buf) - 1;
    strlcpy(buf, initial ? initial : "", maxLen + 1);
    len = strlen(buf);
    done = cb;
    page = 0;
    row = 0;
    col = 0;
    ui::push(this);
  }

  void event(const buttons::Event& e) override {
    if (buttons::isLong(e, buttons::OK)) return finish();
    if (buttons::is(e, buttons::RIGHT)) col = (col + 1) % cols();
    else if (buttons::is(e, buttons::LEFT)) col = (col + cols() - 1) % cols();
    else if (buttons::is(e, buttons::DOWN)) moveRow(+1);
    else if (buttons::is(e, buttons::UP)) moveRow(-1);
    else if (buttons::is(e, buttons::OK)) press();
  }

  void draw() override {
    // Title and length
    u8g2.setFont(FONT_S);
    u8g2.drawStr(0, 6, title);
    char count[12];
    snprintf(count, sizeof(count), "%u/%u", (unsigned)len, (unsigned)maxLen);
    gfx::rightText(gfx::W, 6, count);

    // Text being edited: show the end of it, with a blinking cursor
    u8g2.setFont(FONT_M);
    const int visibleChars = 20;
    const char* shown = buf + (len > visibleChars ? len - visibleChars : 0);
    if (len > visibleChars) u8g2.drawStr(0, 16, "<");
    int x = len > visibleChars ? 6 : 0;
    u8g2.drawStr(x, 16, shown);
    if ((millis() / 400) % 2) u8g2.drawHLine(x + u8g2.getStrWidth(shown), 16, 5);
    u8g2.drawHLine(0, 18, gfx::W);

    // Character grid
    const char* chars = PAGES[page];
    int nChars = strlen(chars);
    for (int r = 0; r < 4; r++) {
      for (int c = 0; c < 10; c++) {
        int idx = r * 10 + c;
        int cx = 4 + c * 12, cy = 19 + r * 9;
        bool selected = row == r && col == c;
        if (selected) u8g2.drawBox(cx, cy, 12, 9);
        if (idx < nChars) {
          char s[2] = {chars[idx], 0};
          u8g2.setDrawColor(selected ? 0 : 1);
          u8g2.drawStr(cx + 3, cy + 7, s);
          u8g2.setDrawColor(1);
        }
      }
    }

    // Control keys
    u8g2.setFont(FONT_S);
    const char* labels[5] = {NEXT_PAGE_LABEL[page], "SPC", "DEL", "ESC", "OK"};
    for (int k = 0; k < 5; k++) {
      int kx = 1 + k * 25, ky = 55;
      bool selected = row == 4 && col == k;
      if (selected)
        u8g2.drawBox(kx, ky, 24, 9);
      else
        u8g2.drawFrame(kx, ky, 24, 9);
      u8g2.setDrawColor(selected ? 0 : 1);
      u8g2.drawStr(kx + (24 - u8g2.getStrWidth(labels[k])) / 2, ky + 8, labels[k]);
      u8g2.setDrawColor(1);
    }
  }

 private:
  static constexpr const char* PAGES[3] = {
      "abcdefghijklmnopqrstuvwxyz0123456789.-_@",
      "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_@",
      "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~",
  };
  static constexpr const char* NEXT_PAGE_LABEL[3] = {"ABC", "#+=", "abc"};

  int cols() const { return row == 4 ? 5 : 10; }

  void moveRow(int dir) {
    if (dir > 0) {
      if (row < 3) row++;
      else if (row == 3) { row = 4; col /= 2; }
      else { row = 0; col *= 2; }
    } else {
      if (row == 0) { row = 4; col /= 2; }
      else if (row == 4) { row = 3; col *= 2; }
      else row--;
    }
  }

  void press() {
    if (row < 4) {
      int idx = row * 10 + col;
      if (idx < (int)strlen(PAGES[page])) type(PAGES[page][idx]);
      return;
    }
    switch (col) {
      case 0: page = (page + 1) % 3; break;
      case 1: type(' '); break;
      case 2:
        if (len) buf[--len] = '\0';
        break;
      case 3: ui::pop(); break;
      case 4: finish(); break;
    }
  }

  void type(char ch) {
    if (len >= maxLen) {
      ui::toast("Max length");
      return;
    }
    buf[len++] = ch;
    buf[len] = '\0';
  }

  void finish() {
    static char result[100];
    strlcpy(result, buf, sizeof(result));
    auto cb = done;  // the callback may open the keyboard again
    ui::pop();
    if (cb) cb(result);
  }

  char title[24];
  char buf[100];
  size_t maxLen = 0;
  size_t len = 0;
  int page = 0, row = 0, col = 0;
  std::function<void(const char*)> done;
};

constexpr const char* KeyboardScreen::PAGES[3];
constexpr const char* KeyboardScreen::NEXT_PAGE_LABEL[3];

static MessageScreen messageScreen;
static ConfirmScreen confirmScreen;
static KeyboardScreen keyboardScreen;

void openMessage(const char* title, const char* body, std::function<void()> onClose) {
  messageScreen.open(title, body, onClose);
}
void openConfirm(const char* question, std::function<void()> onYes) { confirmScreen.open(question, onYes); }
void openKeyboard(const char* title, const char* initial, size_t maxLen, std::function<void(const char*)> done) {
  keyboardScreen.open(title, initial, maxLen, done);
}

}  // namespace screens
