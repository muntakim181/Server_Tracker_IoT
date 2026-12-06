#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
using std::max;
using std::min;
extern uint32_t g_millis;
inline uint32_t millis() { return g_millis; }
inline void delay(uint32_t ms) { g_millis += ms; }
#ifndef strlcpy
inline size_t strlcpy_impl(char* d, const char* s, size_t n) { size_t l = strlen(s); if (n) { size_t c = l < n - 1 ? l : n - 1; memcpy(d, s, c); d[c] = 0; } return l; }
#define strlcpy strlcpy_impl
#endif
class String {
 public:
  String(const char* s = "") : v(s ? s : "") {}
  String(const std::string& s) : v(s) {}
  const char* c_str() const { return v.c_str(); }
  size_t length() const { return v.size(); }
  bool operator==(const char* o) const { return v == o; }
  bool operator==(const String& o) const { return v == o.v; }
  String& operator+=(const char* o) { v += o; return *this; }
  std::string v;
};
inline long random(long n) { return n > 0 ? rand() % n : 0; }
inline long random(long a, long b) { return a + random(b - a); }
inline void randomSeed(unsigned long s) { srand(s); }
inline uint32_t esp_random() { return 12345; }
#define constrain(amt, low, high) ((amt) < (low) ? (low) : ((amt) > (high) ? (high) : (amt)))
struct EspClass { uint32_t getFreeHeap() { return 182345; } void restart() { exit(0); } };
extern EspClass ESP;
#define OUTPUT 1
#define LOW 0
#define HIGH 1
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
inline void tone(int, unsigned, unsigned long = 0) {}
inline void noTone(int) {}
