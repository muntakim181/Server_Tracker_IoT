#pragma once
#include <functional>
#include <stddef.h>
#include "buttons.h"
#include "gfx.h"
#include "ui.h"

// Scrolling selection for menus and lists.
struct ListView {
  int sel = 0;
  int top = 0;
  int visible = gfx::ROWS;

  void fix(int count) {
    if (count <= 0) {
      sel = top = 0;
      return;
    }
    if (sel >= count) sel = count - 1;
    if (sel < 0) sel = 0;
    if (sel < top) top = sel;
    if (sel >= top + visible) top = sel - visible + 1;
    int maxTop = count > visible ? count - visible : 0;
    if (top > maxTop) top = maxTop;
  }

  // UP/DOWN move the selection; a single press wraps around, a held key stops at the end.
  bool nav(const buttons::Event& e, int count) {
    if (count <= 0) return false;
    if (buttons::is(e, buttons::UP)) {
      if (sel > 0)
        sel--;
      else if (e.type == buttons::PRESS)
        sel = count - 1;
    } else if (buttons::is(e, buttons::DOWN)) {
      if (sel < count - 1)
        sel++;
      else if (e.type == buttons::PRESS)
        sel = 0;
    } else {
      return false;
    }
    fix(count);
    return true;
  }
};

namespace screens {

Screen* home();
void homeSelect(int index);      // select server `index` in the list
void homeSelectSite(int index);  // select website `index`
void openDashboard(uint32_t uid);
void openEditor(int index);  // -1 = new server
void openServerMenu(int index);
void openSettings();
void openGames();
void openWifiSetup();
void openKeyboard(const char* title, const char* initial, size_t maxLen, std::function<void(const char*)> done);
void openMessage(const char* title, const char* body, std::function<void()> onClose = nullptr);
void openConfirm(const char* question, std::function<void()> onYes);
// Scrolling list to choose one option; label(i, buf, len) fills option i.
void openPicker(const char* title, int count, int current, std::function<void(int, char*, size_t)> label,
                std::function<void(int)> chosen);

// Monitoring screens
void openOverview();
void openAlertLog();
void openAddMenu();
void openSite(uint32_t uid);
void openSiteEditor(int index);  // -1 = new website
void openSiteMenu(int index);
void openAlertSettings();
void openNotifySettings();
void openOtaSettings();
void checkAlerts();      // call from loop(): shows new alerts
void setupScreensaver(); // registers the clock screensaver with ui

// Word-wraps `s` (honours '\n') into lines of at most `width` characters.
int wrap(const char* s, int width, char lines[][26], int maxLines);

}  // namespace screens
