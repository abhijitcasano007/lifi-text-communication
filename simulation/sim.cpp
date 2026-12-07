// Host-side simulator: runs lifi_transceiver.ino on two virtual Arduinos
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <random>
#include <cstdlib>

// ---------- channel / LDR model params (set from argv) ----------
double TAU_RISE = 5, TAU_FALL = 15;   // ms, LDR response
double AMBIENT = 300, SWING = 400;    // ADC counts
double NOISE = 5;                     // ADC noise sd
std::mt19937 rng(42);

// ---------- virtual time + per-node state ----------
double vt = 0; int cur = 0;
struct Seg { double t; int v; };
std::vector<Seg> ledLog[2] = {{{0,0}},{{0,0}}};
double lvl[2] = {0,0}, lvlT[2] = {0,0}; size_t idx[2] = {0,0};
std::string serialIn[2], oledText[2], lastOled[2];
bool verbose = false;

double lightAt(int rx, double t) {
  auto &log = ledLog[1-rx];
  while (lvlT[rx] < t) {
    // led state at lvlT
    while (idx[rx]+1 < log.size() && log[idx[rx]+1].t <= lvlT[rx]) idx[rx]++;
    int v = log[idx[rx]].v;
    double segEnd = (idx[rx]+1 < log.size()) ? log[idx[rx]+1].t : 1e18;
    double tEnd = std::min(segEnd, t);
    double dt = tEnd - lvlT[rx];
    double tau = v ? TAU_RISE : TAU_FALL;
    lvl[rx] = v + (lvl[rx] - v) * std::exp(-dt / tau);
    lvlT[rx] = tEnd;
  }
  return lvl[rx];
}

// ---------- Arduino API mocks ----------
typedef bool boolean;
const uint8_t A0 = 14; const int OUTPUT = 1, LOW = 0, HIGH = 1;
#define F(x) (x)
unsigned long millis() { return (unsigned long)vt; }
void delay(unsigned long ms) { vt += ms; }
void pinMode(uint8_t, int) {}
void digitalWrite(uint8_t, int v) { v = v ? 1 : 0; if (ledLog[cur].back().v != v) ledLog[cur].push_back({vt, v}); }
int analogRead(uint8_t) {
  vt += 0.112;
  std::normal_distribution<double> n(0, NOISE);
  double r = AMBIENT + SWING * lightAt(cur, vt) + n(rng);
  if (r < 0) r = 0; if (r > 1023) r = 1023;
  return (int)r;
}
struct SerialMock {
  void begin(long) {}
  int available() { return serialIn[cur].size(); }
  int read() { char c = serialIn[cur][0]; serialIn[cur].erase(0,1); return c; }
  template<class T> void print(T x) { if (verbose) { std::string s = std::to_string(x); printf("%s", s.c_str()); } }
  void print(const char *s) { if (verbose) printf("%s", s); }
  void print(char *s) { if (verbose) printf("%s", s); }
  template<class T> void println(T x) { print(x); if (verbose) printf("\n"); }
} Serial;
struct WireMock {} Wire;
const int SSD1306_SWITCHCAPVCC = 2, SSD1306_WHITE = 1;
struct Adafruit_SSD1306 {
  Adafruit_SSD1306(int, int, WireMock*, int) {}
  bool begin(int, int) { return true; }
  void clearDisplay() { oledText[cur].clear(); }
  void setTextSize(int) {} void setTextColor(int) {}
  void setCursor(int, int y) { if (!oledText[cur].empty()) oledText[cur] += " | "; }
  void drawLine(int,int,int,int,int) {}
  void print(const char *s) { oledText[cur] += s; }
  void println(const char *s) { oledText[cur] += s; }
  void display() { lastOled[cur] = oledText[cur]; }
};

namespace A {
#include "../lifi_transceiver/lifi_transceiver.ino"
}
namespace B {
#include "../lifi_transceiver/lifi_transceiver.ino"
}

// Run node `tx` sending msg, node `rx` receiving; returns received text
std::string transfer(int tx, int rx, double t0, const std::string &msg, double &tEndOut) {
  if (verbose) printf("[t=%.0f] inMessage A=%d B=%d thrA=%d thrB=%d ambA=%d ambB=%d\n", t0, A::inMessage, B::inMessage, A::threshold, B::threshold, A::ambient, B::ambient);
  cur = tx; vt = t0; serialIn[tx] = msg + "\n";
  if (tx == 0) A::loop(); else B::loop();
  double tEnd = vt;
  cur = rx; vt = t0;
  while (vt < tEnd + 300) { if (rx == 0) A::loop(); else B::loop(); vt += 0.05; }
  tEndOut = vt;
  return rx == 0 ? std::string(A::lastRx) : std::string(B::lastRx);
}

int main(int argc, char **argv) {
  if (argc > 1) TAU_RISE = atof(argv[1]);
  if (argc > 2) TAU_FALL = atof(argv[2]);
  if (argc > 3) SWING = atof(argv[3]);
  if (argc > 4) NOISE = atof(argv[4]);
  int trials = argc > 5 ? atoi(argv[5]) : 5;
  verbose = argc > 6;

  cur = 0; vt = 0; A::setup();
  cur = 1; vt = 0; B::setup();
  const char *msgs[] = {"Hello from A", "Li-Fi test 123", "Underwater message!", "abcdefghijklmnopqrstuvwxyz"};
  double t = 1000; int ok = 0, total = 0; long chars = 0, badChars = 0;
  for (int k = 0; k < trials; k++) {
    for (int dir = 0; dir < 2; dir++) {
      std::string m = msgs[(k*2+dir) % 4];
      double tEnd;
      std::string got = transfer(dir, 1-dir, t, m, tEnd);
      t = tEnd + 500;
      total++; if (got == m) ok++;
      for (size_t i = 0; i < m.size(); i++) { chars++; if (i >= got.size() || got[i] != m[i]) badChars++; }
      if (got != m || verbose) printf("  %s->%s sent \"%s\" got \"%s\"\n", dir?"B":"A", dir?"A":"B", m.c_str(), got.c_str());
    }
  }
  printf("tauRise=%.0f tauFall=%.0f swing=%.0f noise=%.0f : %d/%d messages exact, char errors %ld/%ld\n",
         TAU_RISE, TAU_FALL, SWING, NOISE, ok, total, badChars, chars);
  printf("OLED A: %s\nOLED B: %s\n", lastOled[0].c_str(), lastOled[1].c_str());
}
