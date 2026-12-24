// arduino_sim2.h: the Level 2 Arduino Uno stand-in, so your sketch also runs on a laptop, in Codespaces or in Colab
// (CareerByteCode). fw2_data.py compiles your .ino with this file in front: g++ -x c++ -include arduino_sim2.h sketch.ino
// It fakes the board: virtual time (millis, delay), pins, analogRead and the D2/D3 inputs from data/sensor.csv, interrupts
// on D2/D3, PWM (analogWrite), Serial in both directions (what you "type" comes from data/uart.txt), an I2C bus (Wire) with
// a temperature + humidity sensor at address 0x44, EEPROM (kept in data/eeprom.bin) and a watchdog (wdt_enable/wdt_reset).
// The SAME sketch runs unchanged on https://wokwi.com and on a real board.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <deque>
#include <cmath>
#include <csetjmp>

typedef uint8_t byte;
typedef bool boolean;
#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define LED_BUILTIN 13
#define A0 14
#define A1 15
#define DEC 10
#define HEX 16
#define RISING 3
#define FALLING 2
#define CHANGE 1
#define WDRF 3
#define PORF 0
#define WDTO_1S 1000
#define WDTO_2S 2000
#define WDTO_4S 4000
#define WDTO_8S 8000
#define _BV(b) (1 << (b))
#define bitRead(v, b) (((v) >> (b)) & 1)
#define bitSet(v, b) ((v) |= (1UL << (b)))
#define bitClear(v, b) ((v) &= ~(1UL << (b)))
#define digitalPinToInterrupt(p) ((p) == 2 ? 0 : ((p) == 3 ? 1 : -1))
#define noInterrupts() ((void)0)
#define interrupts() ((void)0)

uint8_t PORTB = 0, DDRB = 0, MCUSR = 1;                             // after power-on MCUSR says PORF
static unsigned long sim_now = 0, sim_end = 60000;
static int sim_pin[20], sim_mode[20], sim_pwm[20];
static std::vector<std::vector<int>> sim_rows;                     // t_ms, A0, A1, D2, D3 every 10 ms
static std::vector<std::vector<int>> sim_i2c;                      // t_ms, raw_t, raw_h, bad (one row a second)
static std::deque<std::pair<unsigned long, int>> sim_rx;           // (time the byte arrives, byte)
static void (*sim_isr[2])() = {nullptr, nullptr};
static int sim_isr_mode[2], sim_last_level[2] = {HIGH, HIGH};
static long sim_wdt_ms = 0; static unsigned long sim_wdt_kick = 0; static int sim_resets = 0;
static uint8_t sim_ee[1024]; static long sim_ee_writes = 0;

static void sim_load_csv(const char* path, std::vector<std::vector<int>>& rows, size_t need) {
  FILE* f = fopen(path, "r"); if (!f) return;
  char line[256]; if (!fgets(line, sizeof line, f)) { fclose(f); return; }
  while (fgets(line, sizeof line, f)) { std::vector<int> r; char* p = strtok(line, ","); while (p) { r.push_back(atoi(p)); p = strtok(nullptr, ","); } if (r.size() >= need) rows.push_back(r); }
  fclose(f);
}
static void sim_load_uart(const char* path) {                     // lines "t_ms text": the text + newline arrives 1 byte a ms
  FILE* f = fopen(path, "r"); if (!f) return;
  char line[512];
  while (fgets(line, sizeof line, f)) {
    char* sp = strchr(line, ' '); if (!sp) continue;
    unsigned long t = strtoul(line, nullptr, 10); std::string s(sp + 1);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    s += '\n';
    for (size_t i = 0; i < s.size(); i++) sim_rx.push_back({t + i, (unsigned char)s[i]});
  }
  fclose(f);
}
static const std::vector<int>* sim_row() {
  if (sim_rows.empty()) return nullptr;
  size_t i = sim_now / 10; if (i >= sim_rows.size()) i = sim_rows.size() - 1; return &sim_rows[i];
}
static int sim_level(int pin) {                                   // D2 and D3 are wired to ground: data 1 = LOW
  const std::vector<int>* r = sim_row();
  if (r && (pin == 2 || pin == 3)) return (*r)[pin + 1] ? LOW : HIGH;
  return sim_pin[pin];
}
static void sim_edges() {                                         // run interrupt routines on D2/D3 edges
  for (int n = 0; n < 2; n++) {
    int lv = sim_level(n + 2), was = sim_last_level[n];
    if (lv != was && sim_isr[n]) {
      int m = sim_isr_mode[n];
      if (m == CHANGE || (m == RISING && lv == HIGH) || (m == FALLING && lv == LOW)) sim_isr[n]();
    }
    sim_last_level[n] = lv;
  }
}
static jmp_buf sim_jb;                                             // where the board "restarts" from
static void sim_watchdog() { if (sim_wdt_ms && sim_now - sim_wdt_kick > (unsigned long)sim_wdt_ms) longjmp(sim_jb, 1); }
static void sim_step(unsigned long ms) { for (unsigned long i = 0; i < ms; i++) { sim_now++; sim_edges(); sim_watchdog(); } }

unsigned long millis() { return sim_now; }
unsigned long micros() { return sim_now * 1000UL; }
void delay(unsigned long ms) { sim_step(ms); }
void delayMicroseconds(unsigned int) {}
void pinMode(int pin, int mode) { sim_mode[pin] = mode; if (mode == INPUT_PULLUP) sim_pin[pin] = HIGH; }
void digitalWrite(int pin, int v) {
  v = v ? HIGH : LOW;
  if (sim_pin[pin] != v) printf("#pin %d %s @%lu\n", pin, v ? "HIGH" : "LOW", sim_now);
  sim_pin[pin] = v;
}
int digitalRead(int pin) { return sim_level(pin); }
int analogRead(int pin) { const std::vector<int>* r = sim_row(); return r ? (*r)[pin == A1 ? 2 : 1] : 0; }
void analogWrite(int pin, int v) { v = v < 0 ? 0 : (v > 255 ? 255 : v); if (sim_pwm[pin] != v) printf("#pwm %d %d @%lu\n", pin, v, sim_now); sim_pwm[pin] = v; }
void tone(int pin, unsigned int f) { if (!sim_pin[pin]) printf("#pin %d TONE %u @%lu\n", pin, f, sim_now); sim_pin[pin] = 1; }
void noTone(int pin) { if (sim_pin[pin]) printf("#pin %d LOW @%lu\n", pin, sim_now); sim_pin[pin] = 0; }
void attachInterrupt(int n, void (*f)(), int mode) { if (n == 0 || n == 1) { sim_isr[n] = f; sim_isr_mode[n] = mode; sim_last_level[n] = sim_level(n + 2); } }
void detachInterrupt(int n) { if (n == 0 || n == 1) sim_isr[n] = nullptr; }
long map(long x, long a, long b, long c, long d) { return (x - a) * (d - c) / (b - a) + c; }
template <class T> T constrain(T x, T a, T b) { return x < a ? a : (x > b ? b : x); }

void wdt_enable(long ms) { sim_wdt_ms = ms; sim_wdt_kick = sim_now; }
void wdt_reset() { sim_wdt_kick = sim_now; }
void wdt_disable() { sim_wdt_ms = 0; }

struct SimSerial {
  void begin(long) {}
  int available() { int n = 0; for (auto& b : sim_rx) { if (b.first <= sim_now) n++; else break; } return n; }
  int read() { if (sim_rx.empty() || sim_rx.front().first > sim_now) return -1; int c = sim_rx.front().second; sim_rx.pop_front(); return c; }
  int peek() { if (sim_rx.empty() || sim_rx.front().first > sim_now) return -1; return sim_rx.front().second; }
  size_t write(uint8_t b) { printf("#tx %02X @%lu\n", b, sim_now); return 1; }
  size_t write(const uint8_t* b, size_t n) { for (size_t i = 0; i < n; i++) write(b[i]); return n; }
  void print(const char* s) { fputs(s, stdout); }
  void print(const std::string& s) { fputs(s.c_str(), stdout); }
  void print(char c) { fputc(c, stdout); }
  void print(long v, int base = DEC) { if (base == HEX) printf("%lX", v); else printf("%ld", v); }
  void print(int v, int base = DEC) { print((long)v, base); }
  void print(unsigned int v, int base = DEC) { print((long)v, base); }
  void print(unsigned long v, int base = DEC) { if (base == HEX) printf("%lX", v); else printf("%lu", v); }
  void print(double v, int d = 2) { printf("%.*f", d, v); }
  template <class T> void println(T v) { print(v); fputs("\n", stdout); }
  template <class T> void println(T v, int b) { print(v, b); fputs("\n", stdout); }
  void println() { fputs("\n", stdout); }
} Serial;

// I2C: one sensor at 0x44. Write 0x24 0x00 to measure; then requestFrom(0x44, 6) gives T(2) CRC H(2) CRC.
static uint8_t sim_crc8(const uint8_t* d, int n) {
  uint8_t c = 0xFF;
  for (int i = 0; i < n; i++) { c ^= d[i]; for (int b = 0; b < 8; b++) c = (c & 0x80) ? (uint8_t)((c << 1) ^ 0x31) : (uint8_t)(c << 1); }
  return c;
}
struct SimWire {
  int addr = 0; std::vector<uint8_t> out, in; size_t pos = 0; bool measure = false;
  void begin() {}
  void setClock(long) {}
  void beginTransmission(int a) { addr = a; out.clear(); }
  size_t write(uint8_t b) { out.push_back(b); return 1; }
  int endTransmission(bool = true) {
    if (addr != 0x44) return 2;                                   // 2 = no device answered (NACK on the address)
    measure = out.size() == 2 && out[0] == 0x24 && out[1] == 0x00; return 0;
  }
  int requestFrom(int a, int n) {
    in.clear(); pos = 0;
    if (a != 0x44 || !measure || sim_i2c.empty()) return 0;
    size_t i = sim_now / 1000; if (i >= sim_i2c.size()) i = sim_i2c.size() - 1;
    const std::vector<int>& r = sim_i2c[i];
    uint8_t t[2] = {(uint8_t)(r[1] >> 8), (uint8_t)(r[1] & 0xFF)}, h[2] = {(uint8_t)(r[2] >> 8), (uint8_t)(r[2] & 0xFF)};
    uint8_t ct = sim_crc8(t, 2), ch = sim_crc8(h, 2);
    if (r[3]) ct ^= 0x5A;                                          // a noisy wire: this frame's CRC does not match
    in = {t[0], t[1], ct, h[0], h[1], ch}; in.resize(n < 6 ? n : 6); measure = false;
    return (int)in.size();
  }
  int available() { return (int)(in.size() - pos); }
  int read() { return pos < in.size() ? in[pos++] : -1; }
} Wire;

struct SimEEPROM {
  uint8_t read(int i) { return (i >= 0 && i < 1024) ? sim_ee[i] : 0; }
  void write(int i, uint8_t v) { if (i >= 0 && i < 1024) { sim_ee[i] = v; sim_ee_writes++; } }
  void update(int i, uint8_t v) { if (read(i) != v) write(i, v); }
  int length() { return 1024; }
  template <class T> T& get(int i, T& t) { memcpy(&t, sim_ee + i, sizeof(T)); return t; }
  template <class T> const T& put(int i, const T& t) { const uint8_t* p = (const uint8_t*)&t; for (size_t k = 0; k < sizeof(T); k++) update(i + (int)k, p[k]); return t; }
} EEPROM;

void setup();
void loop();

int main(int argc, char** argv) {
  if (argc > 1) sim_end = strtoul(argv[1], nullptr, 10);
  sim_load_csv(argc > 2 ? argv[2] : "data/sensor.csv", sim_rows, 5);
  sim_load_csv("data/i2c.csv", sim_i2c, 4);
  sim_load_uart("data/uart.txt");
  memset(sim_ee, 0xFF, sizeof sim_ee);                             // a new chip reads 0xFF everywhere
  if (FILE* e = fopen("data/eeprom.bin", "rb")) { size_t got = fread(sim_ee, 1, sizeof sim_ee, e); (void)got; fclose(e); }
  setbuf(stdout, nullptr);
  if (setjmp(sim_jb)) {                                            // nobody called wdt_reset in time: restart the board
    printf("#reset watchdog @%lu\n", sim_now); sim_resets++;
    memset(sim_pin, 0, sizeof sim_pin); memset(sim_pwm, 0, sizeof sim_pwm); sim_isr[0] = sim_isr[1] = nullptr;
    sim_wdt_ms = 0; MCUSR = _BV(WDRF);
  }
  setup();
  while (sim_now < sim_end) {
    unsigned long t = sim_now; loop(); if (sim_now == t) sim_step(1);   // a loop with no delay still lets 1 ms pass
  }
  if (FILE* e = fopen("data/eeprom.bin", "wb")) { fwrite(sim_ee, 1, sizeof sim_ee, e); fclose(e); }
  printf("#eeprom_writes %ld\n", sim_ee_writes);
  return 0;
}
