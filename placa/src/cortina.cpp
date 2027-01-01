#pragma GCC optimize("O3")
#include "cortina.h"
#include <esp_heap_caps.h>
constexpr int C = 8, MW = LADO / C, MH = LADO / C;       // el difuminado se hace en chico: un punto por cada 8 x 8
static uint16_t *nitida, *turbia, *armada; static uint8_t mini[MH][MW][3];
static inline uint16_t vol(uint16_t c) { return __builtin_bswap16(c); }
bool cortinaInicia() {
  nitida = (uint16_t *)heap_caps_malloc(PAN * PAL * 2, MALLOC_CAP_SPIRAM); turbia = (uint16_t *)heap_caps_malloc(PAN * PAL * 2, MALLOC_CAP_SPIRAM); armada = (uint16_t *)heap_caps_malloc(PAN * PAL * 2, MALLOC_CAP_SPIRAM); return nitida && turbia && armada;
}
static void suaviza(uint8_t *p, int n, int salto) {      // promedio de 5 vecinos, en su lugar
  uint8_t l[MH]; for (int c = 0; c < 3; c++) {
    for (int i = 0; i < n; i++) l[i] = p[i * salto + c];
    for (int i = 0; i < n; i++) { int s = 0; for (int k = -2; k <= 2; k++) s += l[constrain(i + k, 0, n - 1)]; p[i * salto + c] = s / 5; }
  }
}
static void turba(int y) {                                // amplía una fila; el tramado evita las franjas
  static const uint8_t B[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  const int w = AN / C, h = AL / C, v = max(0, y * 2 - C + 1), j = min(v / (C * 2), h - 1), j2 = min(j + 1, h - 1), f = v % (C * 2); uint16_t *d = turbia + y * AN;
  int l[MW + 1][3]; for (int i = 0; i <= w; i++) for (int k = 0; k < 3; k++) { const int i2 = min(i, w - 1); l[i][k] = mini[j][i2][k] * (C * 2 - f) + mini[j2][i2][k] * f; }
  auto pon = [&](int x, const int *q) { const int t = B[y / 2 & 3][x & 3]; d[x] = vol(min((q[0] + t * 128) >> 11, 31) << 11 | min((q[1] + t * 64) >> 10, 63) << 5 | min((q[2] + t * 128) >> 11, 31)); };
  for (int i = -1, x = 0; i < w; i++) {                  // de punto a punto del chico, sumando siempre lo mismo
    const int *a = l[max(i, 0)], *b = l[i + 1]; int q[3], p[3]; for (int k = 0; k < 3; k++) { q[k] = a[k] * 16 + (b[k] - a[k]); p[k] = (b[k] - a[k]) * 2; }
    for (int n = i < 0 ? 4 : 0; n < C && x < AN; n++, x++) { pon(x, q); q[0] += p[0]; q[1] += p[1]; q[2] += p[2]; }
  }
}
void cortinaToma() {
  const int w = AN / C, h = AL / C;
  for (int j = 0; j < h; j++) {
    uint32_t s[MW][3] = {};
    for (int y = j * C; y < j * C + C; y++) {
      uint16_t *n = nitida + y * AN; memcpy(n, fila(y), AN * 2);
      for (int x = 0; x < w * C; x++) { const uint16_t c = vol(n[x]); uint32_t *q = s[x / C]; q[0] += c >> 11 << 3; q[1] += (c >> 5 & 63) << 2; q[2] += (c & 31) << 3; }
    }
    for (int i = 0; i < w; i++) for (int k = 0; k < 3; k++) mini[j][i][k] = s[i][k] / (C * C);
  }
  for (int v = 0; v < 2; v++) { for (int j = 0; j < h; j++) suaviza(mini[j][0], w, 3); for (int i = 0; i < w; i++) suaviza(mini[0][i], h, MW * 3); }
  for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {     // más color y menos luz, para que los controles se lean
    uint8_t *q = mini[j][i]; const int g = (q[0] * 3 + q[1] * 6 + q[2]) / 10; static const int F[3] = {15, 9, 18};
    for (int k = 0; k < 3; k++) q[k] = constrain((g + (q[k] - g) * 3 / 2) * 5 / 8, 0, 150) + F[k];
  }
  for (int y = 0; y < AL; y += 2) { turba(y); memcpy(turbia + (y + 1) * AN, turbia + y * AN, AN * 2); }      // de dos en dos: borroso, no se nota
}
void cortinaFondo(int y0, int y1) { for (int y = y0; y < y1; y++) { esperaFila(y); memcpy(const_cast<uint16_t *>(fila(y)), turbia + y * AN, AN * 2); } }
void cortinaGuarda(int y0, int y1) { for (int y = y0; y < y1; y++) memcpy(armada + y * AN, fila(y), AN * 2); }
void cortinaMuestra(int h) {
  constexpr int RB = 40; h = constrain(h, 0, AL); const bool toda = h >= AL;
  for (int y = 0; y < AL; y++) {
    esperaFila(y); uint16_t *p = const_cast<uint16_t *>(fila(y)); const uint16_t *n = nitida + y * AN;
    if (y >= h) { memcpy(p, n, AN * 2); continue; }
    const int dy = toda ? 0 : y - (h - RB), m = dy > 0 ? RB - (int)sqrtf(RB * RB - dy * dy) : 0;
    memcpy(p, armada + (y + AL - h) * AN, AN * 2);
    if (m) { memcpy(p, n, m * 2); memcpy(p + AN - m, n + AN - m, m * 2); }
    if (!toda && y >= h - 2) for (int x = m + 4; x < AN - m - 4; x++) p[x] = vol(mezcla(vol(p[x]), 0xFFFF, 11));      // canto de vidrio
  }
}
void vidrio(int x, int y, int w, int h, float r, bool prendido) {
  r = min(r, min(w, h) / 2.f); const uint16_t lleno = vol(ACENTO); const float s = r - (prendido ? .5f : 1.3f);
  for (int j = max(0, -y); j < h && y + j < AL; j++) {
    const float dy = max(max(r - j - .5f, j + .5f - (h - r)), 0.f), filo = .42f - .28f * j / h;      // filo: el canto brilla más arriba, como si le diera la luz
    const float q = s * s - dy * dy; const int m = q > 0 ? max(0, (int)ceilf(r - .5f - sqrtf(q))) : (int)ceilf(r);      // hasta aquí hay curva; lo demás es parejo
    uint16_t *p = const_cast<uint16_t *>(fila(y + j)) + x;
    for (int i = 0; i < m; i++) {
      const float dx = max(r - i - .5f, 0.f), d = sqrtf(dx * dx + dy * dy), c = constrain(r - d + .5f, 0.f, 1.f); if (c <= 0) continue;
      const uint16_t t = prendido ? ACENTO : 0xFFFF; const float a = prendido ? c : c * (r - d < 1.3f ? filo : .125f); pixel(x + i, y + j, t, a); pixel(x + w - 1 - i, y + j, t, a);
    }
    if (prendido) for (int i = m; i < w - m; i++) p[i] = lleno;
    else if (q <= 0) for (int i = m; i < w - m; i++) pixel(x + i, y + j, 0xFFFF, filo);
    else for (int i = m; i < w - m; i++) { const uint16_t c = vol(p[i]); p[i] = vol(c - (c >> 3 & 0x18E3) + 0x18E3); }      // un octavo de blanco
  }
}
