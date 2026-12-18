// A built-in typing tutor in the spirit of the DOS shareware TT: a blue full screen,
// pixel type, a lesson you type through a character at a time, and a falling-letters
// drill. It runs on the ESP32 itself: no guest PC, no disk, no SD card needed.
// Included once, after settings_ui.h (it uses that display, fonts and kbd_char()).
#pragma once
#include <lvgl.h>
#include <algorithm>

static void tt_open();
static void tt_close();
static void tt_toggle();
static void tt_poll();
static void tt_key(KbdKey k);

static constexpr uint32_t TT_NAVY = 0x00005a, TT_BLUE = 0x10108c, TT_CYAN = 0x00d0d0,
                          TT_WHITE = 0xf0f0f0, TT_YELLOW = 0xfff35c, TT_GREEN = 0x50ff70, TT_RED = 0xff7070,
                          TT_DIM = 0x9090c8;

struct TTLesson { const char* title; const char* lines[3]; int n; };
// Short lines: px_font_32 is 24 logical pixels per cell, 44 cells fit inside the frame.
static const TTLesson TT_LESSONS[] = {
  {"HOME ROW", {"asdf jkl; asdf jkl;", "fff jjj ddd kkk sss lll", "aaa ;;; asdf jkl; asdf jkl;"}, 3},
  {"TOP ROW",  {"qwer tyui qwer tyui", "qqq www eee rrr ttt yyy", "type with the top row today"}, 3},
  {"BOTTOM",   {"zxcv bnm, zxcv bnm,", "zzz xxx ccc vvv bbb nnn", "six big cats ran across it"}, 3},
  {"WORDS",    {"the quick brown fox", "jumps over the lazy dog", "practice every single day"}, 3},
  {"SENTENCE", {"now is the time for", "all good men to come to", "the aid of their party"}, 3},
  {"NUMBERS",  {"12345 67890 12345", "the year is 2026 now", "call 555 1234 at 9 30"}, 3},
};
static constexpr int TT_NLESSONS = (int)(sizeof(TT_LESSONS) / sizeof(TT_LESSONS[0]));

static lv_obj_t* tt_scr = nullptr;
static lv_obj_t* tt_prev_scr = nullptr;
static lv_obj_t *tt_title, *tt_stat, *tt_hint, *tt_msg, *tt_next_line;
static lv_obj_t *tt_done, *tt_cur, *tt_rest, *tt_lesson_box, *tt_fall_box, *tt_over;
static lv_obj_t* tt_mode_btn[2];
static int tt_mode = 0, tt_lesson = 0, tt_line = 0, tt_pos = 0;
static int tt_correct = 0, tt_wrong = 0, tt_score = 0, tt_missed = 0;
static uint32_t tt_start_ms = 0, tt_last_stat_ms = 0, tt_flash_ms = 0, tt_last_tick_ms = 0, tt_spawn_ms = 0;
static bool tt_over_shown = false;

struct TTFall { char c; int col; float y, speed; bool on; lv_obj_t* lbl; };
static TTFall tt_fall[16];
static constexpr int TT_COLS = 16, TT_GROUND = 440, TT_LIVES = 5;

static int tt_wpm() {
  if (!tt_start_ms || tt_correct < 5) return 0;
  const uint32_t ms = millis() - tt_start_ms;
  return ms < 1000 ? 0 : (int)((tt_correct / 5.0f) * 60000.0f / ms);
}

static int tt_accuracy() {
  const int n = tt_correct + tt_wrong;
  return n ? tt_correct * 100 / n : 100;
}

static lv_obj_t* tt_box(lv_obj_t* parent, int x, int y, int w, int h, uint32_t color) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  return o;
}

static lv_obj_t* tt_label(lv_obj_t* parent, int x, int y, const lv_font_t* font, uint32_t color, const char* text) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_remove_style_all(l);
  lv_label_set_text(l, text);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  lv_obj_set_pos(l, x, y);
  lv_obj_remove_flag(l, LV_OBJ_FLAG_SCROLLABLE);
  return l;
}

static lv_obj_t* tt_button(lv_obj_t* parent, int x, int y, int w, int h, const char* text, lv_event_cb_t cb) {
  lv_obj_t* b = lv_obj_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(TT_NAVY), 0);
  lv_obj_set_style_border_width(b, 2, 0);
  lv_obj_set_style_border_color(b, lv_color_hex(TT_CYAN), 0);
  lv_obj_set_style_radius(b, 0, 0);
  lv_obj_set_style_pad_all(b, 0, 0);
  lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* l = tt_label(b, 0, 0, &px_font_24, TT_WHITE, text);
  lv_obj_center(l);
  lv_obj_set_style_text_color(l, lv_color_hex(TT_NAVY), LV_STATE_PRESSED);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
  return b;
}

static void tt_stats_render() {
  lv_label_set_text_fmt(tt_stat, "WPM %3d   ACC %3d%%   SCORE %4d   MISS %d", tt_wpm(), tt_accuracy(), tt_score,
                        tt_missed);
}

static void tt_lesson_render() {
  const TTLesson& L = TT_LESSONS[tt_lesson];
  lv_label_set_text_fmt(tt_title, "LESSON %d - %s", tt_lesson + 1, L.title);
  if (tt_line >= L.n) {
    lv_label_set_text(tt_done, "");
    lv_label_set_text(tt_cur, "");
    lv_label_set_text(tt_rest, "");
    lv_label_set_text(tt_next_line, "");
    lv_label_set_text_fmt(tt_msg, "LESSON COMPLETE - %d WPM - press ENTER for the next lesson", tt_wpm());
    return;
  }
  const char* line = L.lines[tt_line];
  const String s(line);
  const int len = s.length();
  if (tt_pos > len) tt_pos = len;
  const char cur[2] = {tt_pos < len ? line[tt_pos] : ' ', 0};
  lv_label_set_text(tt_done, s.substring(0, tt_pos).c_str());
  lv_label_set_text(tt_cur, cur);
  lv_label_set_text(tt_rest, tt_pos + 1 < len ? line + tt_pos + 1 : "");
  lv_obj_set_pos(tt_cur, 80 + 24 * tt_pos, 96);
  lv_obj_set_pos(tt_rest, 80 + 24 * (tt_pos + 1), 96);
  lv_obj_set_style_text_color(tt_cur, lv_color_hex(millis() < tt_flash_ms ? TT_RED : TT_YELLOW), 0);
  if (tt_line + 1 < L.n)
    lv_label_set_text_fmt(tt_next_line, "NEXT: %s", L.lines[tt_line + 1]);
  else
    lv_label_set_text(tt_next_line, "");
  lv_label_set_text_fmt(tt_msg, "Type the yellow character     right %d     wrong %d", tt_correct, tt_wrong);
}

static void tt_restart() {
  tt_correct = tt_wrong = tt_score = tt_missed = 0;
  tt_line = tt_pos = 0;
  tt_start_ms = tt_last_stat_ms = tt_flash_ms = 0;
  tt_last_tick_ms = tt_spawn_ms = millis();
  tt_over_shown = false;
  if (tt_over) lv_obj_add_flag(tt_over, LV_OBJ_FLAG_HIDDEN);
  for (auto& f : tt_fall) {
    f.on = false;
    if (f.lbl) lv_obj_add_flag(f.lbl, LV_OBJ_FLAG_HIDDEN);
  }
  if (tt_scr) {
    tt_stats_render();
    if (tt_mode == 0) tt_lesson_render();
  }
}

static void tt_set_mode(int m) {
  tt_mode = m ? 1 : 0;
  if (!tt_scr) return;
  lv_obj_set_style_bg_color(tt_mode_btn[0], lv_color_hex(tt_mode == 0 ? TT_CYAN : TT_NAVY), 0);
  lv_obj_set_style_bg_color(tt_mode_btn[1], lv_color_hex(tt_mode == 1 ? TT_CYAN : TT_NAVY), 0);
  lv_obj_set_style_text_color(lv_obj_get_child(tt_mode_btn[0], 0), lv_color_hex(tt_mode == 0 ? TT_NAVY : TT_WHITE), 0);
  lv_obj_set_style_text_color(lv_obj_get_child(tt_mode_btn[1], 0), lv_color_hex(tt_mode == 1 ? TT_NAVY : TT_WHITE), 0);
  if (tt_mode == 0) {
    lv_obj_remove_flag(tt_lesson_box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(tt_fall_box, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(tt_hint, "Type the highlighted letter - Esc leaves the tutor - Enter starts the next lesson");
  } else {
    lv_obj_add_flag(tt_lesson_box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(tt_fall_box, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(tt_hint, "Type a falling letter to destroy it - five hits and the game is over - Esc leaves");
  }
  tt_restart();
}

static void tt_next_lesson() {
  tt_lesson = (tt_lesson + 1) % TT_NLESSONS;
  tt_restart();
}

static void tt_fall_spawn() {
  int col = rand() % TT_COLS;
  for (auto& f : tt_fall)
    if (f.on && f.col == col && f.y < 90) return;   // that column is still full at the top
  int slot = -1;
  for (int i = 0; i < 16; ++i)
    if (!tt_fall[i].on) { slot = i; break; }
  if (slot < 0) return;
  TTFall& f = tt_fall[slot];
  f.c = "abcdefghijklmnopqrstuvwxyz"[rand() % 26];
  f.col = col;
  f.y = 0;
  f.speed = 48 + (float)std::min(110, tt_score * 2) + (float)(rand() % 20);
  f.on = true;
  char buf[2] = {f.c, 0};
  lv_label_set_text(f.lbl, buf);
  lv_obj_set_pos(f.lbl, 80 + col * 72, 0);
  lv_obj_remove_flag(f.lbl, LV_OBJ_FLAG_HIDDEN);
}

static void tt_build() {
  tt_scr = lv_obj_create(nullptr);
  lv_obj_remove_style_all(tt_scr);
  lv_obj_set_style_bg_opa(tt_scr, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(tt_scr, lv_color_hex(TT_BLUE), 0);
  lv_obj_remove_flag(tt_scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(tt_scr, LV_OBJ_FLAG_CLICKABLE);

  lv_obj_t* bar = tt_box(tt_scr, 0, 0, 1280, 60, TT_NAVY);
  tt_label(bar, 40, 12, &px_font_32, TT_CYAN, "NANO386 TYPING TUTOR");
  tt_stat = tt_label(bar, 700, 18, &px_font_24, TT_YELLOW, "");

  tt_mode_btn[0] = tt_button(tt_scr, 60, 72, 160, 44, "LESSON", [](lv_event_t*) { tt_set_mode(0); });
  tt_mode_btn[1] = tt_button(tt_scr, 230, 72, 180, 44, "FALLING", [](lv_event_t*) { tt_set_mode(1); });
  tt_button(tt_scr, 420, 72, 120, 44, "PREV", [](lv_event_t*) { tt_lesson = (tt_lesson + TT_NLESSONS - 1) % TT_NLESSONS; tt_restart(); });
  tt_button(tt_scr, 550, 72, 120, 44, "NEXT", [](lv_event_t*) { tt_next_lesson(); });
  tt_button(tt_scr, 680, 72, 160, 44, "RESTART", [](lv_event_t*) { tt_restart(); });
  tt_button(tt_scr, 1060, 72, 160, 44, "EXIT", [](lv_event_t*) { tt_close(); });

  tt_lesson_box = tt_box(tt_scr, 0, 140, 1280, 490, TT_BLUE);
  tt_title = tt_label(tt_lesson_box, 80, 16, &px_font_24, TT_CYAN, "");
  tt_done = tt_label(tt_lesson_box, 80, 96, &px_font_32, TT_GREEN, "");
  tt_cur = tt_label(tt_lesson_box, 80, 96, &px_font_32, TT_YELLOW, " ");
  tt_rest = tt_label(tt_lesson_box, 80, 96, &px_font_32, TT_WHITE, "");
  tt_next_line = tt_label(tt_lesson_box, 80, 170, &px_font_24, TT_DIM, "");
  tt_msg = tt_label(tt_lesson_box, 80, 280, &px_font_24, TT_YELLOW, "");

  tt_fall_box = tt_box(tt_scr, 0, 140, 1280, 490, TT_BLUE);
  tt_box(tt_fall_box, 50, TT_GROUND, 1180, 6, TT_CYAN);
  for (int i = 0; i < 16; ++i) {
    TTFall& f = tt_fall[i];
    f.lbl = tt_label(tt_fall_box, 80 + i * 72, 0, &px_font_32, TT_GREEN, "a");
    lv_obj_add_flag(f.lbl, LV_OBJ_FLAG_HIDDEN);
  }
  tt_over = tt_label(tt_fall_box, 400, 180, &px_font_32, TT_RED, "GAME OVER - ENTER TO PLAY AGAIN");
  lv_obj_add_flag(tt_over, LV_OBJ_FLAG_HIDDEN);

  tt_hint = tt_label(tt_scr, 40, 656, &px_font_24, TT_CYAN, "");
}

static void tt_open() {
  if (g_tt_open) return;
  if (g_panel_open) panel_close();
  tt_prev_scr = lv_screen_active();
  g_tt_open = true;
  side_cancel();
  kbd_release_all();
  usb_kbd_release_all();
  if (!tt_scr) tt_build();
  lv_screen_load(tt_scr);
  tt_set_mode(tt_mode);
  lv_refr_now(g_disp);
  g_redraw_pc = true;
  Serial.println("typing tutor open");
}

static void tt_close() {
  if (!g_tt_open) return;
  g_tt_open = false;
  if (tt_prev_scr) lv_screen_load(tt_prev_scr);
  kbd_release_all();
  usb_kbd_release_all();
  g_redraw_pc = true;
  Serial.println("typing tutor closed");
}

static void tt_toggle() {
  if (g_tt_open) tt_close();
  else tt_open();
}

static void tt_lesson_key(char c) {
  const TTLesson& L = TT_LESSONS[tt_lesson];
  if (tt_line >= L.n) return;
  const String s(L.lines[tt_line]);
  if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
  if (!tt_start_ms) tt_start_ms = millis();
  if (tt_pos < s.length() && c == s[tt_pos]) {
    ++tt_correct;
    if (++tt_pos >= s.length()) {
      tt_pos = 0;
      if (++tt_line >= L.n) tt_stats_render();
    }
  } else {
    ++tt_wrong;
    tt_flash_ms = millis() + 200;
  }
  tt_lesson_render();
}

static void tt_fall_key(char c) {
  if (tt_over_shown) return;
  if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
  if (!tt_start_ms) tt_start_ms = millis();
  int best = -1;
  for (int i = 0; i < 16; ++i)
    if (tt_fall[i].on && tt_fall[i].c == c && (best < 0 || tt_fall[i].y > tt_fall[best].y)) best = i;
  if (best < 0) {
    ++tt_wrong;
    return;
  }
  TTFall& f = tt_fall[best];
  f.on = false;
  lv_obj_add_flag(f.lbl, LV_OBJ_FLAG_HIDDEN);
  ++tt_correct;
  tt_score += 10;
}

static void tt_key(KbdKey k) {
  if (!g_tt_open) return;
  if (k.code == 0x29) { tt_close(); return; }   // Esc
  const char c = kbd_char(k);
  if (!c) return;
  if (c == '\n') {   // Enter: next lesson, or start over
    if (tt_mode == 0 && tt_line >= TT_LESSONS[tt_lesson].n) tt_next_lesson();
    else tt_restart();
    return;
  }
  if (c == '\b' || c == '\x1b' || c == '\t') return;
  if (tt_mode == 0) tt_lesson_key(c);
  else tt_fall_key(c);
}

static void tt_poll() {
  if (!g_tt_open || !tt_scr) return;
  const uint32_t now = millis();
  if (tt_mode == 1 && !tt_over_shown) {
    uint32_t dt = now - tt_last_tick_ms;
    if (dt > 100) dt = 100;
    tt_last_tick_ms = now;
    for (auto& f : tt_fall) {
      if (!f.on) continue;
      f.y += f.speed * dt / 1000.0f;
      if (f.y >= TT_GROUND) {
        f.on = false;
        lv_obj_add_flag(f.lbl, LV_OBJ_FLAG_HIDDEN);
        if (++tt_missed >= TT_LIVES) {
          tt_over_shown = true;
          lv_obj_remove_flag(tt_over, LV_OBJ_FLAG_HIDDEN);
        }
      } else {
        lv_obj_set_pos(f.lbl, 80 + f.col * 72, (int)f.y);
      }
    }
    if (!tt_over_shown && now >= tt_spawn_ms) {
      tt_fall_spawn();
      tt_spawn_ms = now + (uint32_t)std::max(400, 1400 - tt_score * 12);
    }
  }
  if (now - tt_last_stat_ms >= 400) {
    tt_last_stat_ms = now;
    tt_stats_render();
  }
  lv_timer_handler();
}
