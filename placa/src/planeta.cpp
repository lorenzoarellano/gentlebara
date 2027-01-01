#pragma GCC optimize("O3")
#include "planeta.h"
#include <esp_heap_caps.h>
int LETRERO = 338, SUELO = 292; static float CX = PAN / 2.f, CY = 592; static uint8_t *fondos[2];
constexpr float R = 300, CUARTO = TWO_PI / LUGARES;
const char *const NOMBRE[LUGARES] = {"Reproductor", "La manada", "Walkie-talkie", "Tu consumo", "Algo está creciendo"};
static const uint8_t RGB[LUGARES][3] = {{240, 149, 200}, {242, 184, 109}, {180, 231, 199}, {143, 199, 242}, {195, 155, 232}};
const uint16_t TINTE[LUGARES] = {rgb(0xF095C8), rgb(0xF2B86D), rgb(0xB4E7C7), rgb(0x8FC7F2), rgb(0xC39BE8)};
static uint8_t *fondo; static float pos, meta, vel, brinco; static bool agarrado; static int x0, xAnt, mira = 1; static float p0; static uint32_t tAnt;

// Fondo precalculado: 0-159 distancia al resplandor, 160-223 interior del planeta, 224-255 su orilla.
static uint8_t *planetaFondo(int an, int al, int suelo) {
  uint8_t *f = (uint8_t *)heap_caps_malloc(an * al, MALLOC_CAP_SPIRAM); if (!f) return f; const float cy = suelo + R;
  static const uint8_t B[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  for (int y = 0; y < al; y++) for (int x = 0; x < an; x++) {
    float dx = x + .5f - an / 2.f, d = sqrtf(dx * dx + (y + .5f - cy) * (y + .5f - cy)) - R, tr = (B[y & 3][x & 3] - 7.5f) / 16; int v;   // tramado: evita franjas
    if (fabsf(d) < 3.5f) { float a = constrain(3.5f - fabsf(d), 0.f, 1.f); v = 224 + a * 31; }
    else if (d > 0) v = constrain((sqrtf(dx * dx + (y + .5f - suelo - 8) * (y + .5f - suelo - 8)) - 20) / 290 * 159 + tr * 16, 0.f, 159.f);
    else v = 160 + constrain((d + 150) / 150 * 63 + tr * 9, 0.f, 63.f);
    f[y * an + x] = v;
  }
  return f;
}
void planetaOrienta() { SUELO = AP ? 222 : 292; LETRERO = AP ? 268 : 338; CX = AN / 2.f; CY = SUELO + R; fondo = fondos[AP]; }
bool planetaInicia() { for (int k = 1; k >= 0; k--) if (!(fondos[k] = planetaFondo(k ? PAL : PAN, k ? PAN : PAL, k ? 222 : 292))) return false; planetaOrienta(); return true; }
static float mod(float a, float n) { return a - floorf(a / n) * n; }
int planetaActual() { return (int)mod(roundf(pos), LUGARES) % LUGARES; }
void planetaAgarra(int x) { agarrado = false; x0 = xAnt = x; p0 = pos; tAnt = millis(); }
void planetaArrastra(int x) {
  agarrado = true; pos = p0 - (x - x0) / 210.f; uint32_t t = millis();
  if (t > tAnt) { vel = constrain(vel * .6f - .4f * (x - xAnt) / 210.f * 1000 / max<uint32_t>(8, t - tAnt), -3.f, 3.f); xAnt = x; tAnt = t; }
}
void planetaSuelta() {
  if (!agarrado) return;
  agarrado = false; float r = roundf(p0); meta = constrain(roundf(pos + constrain(vel * .22f, -.6f, .6f)), r - 1, r + 1);
}
bool planetaPaso(float dt) {
  if (!agarrado) for (int i = 0; i < 4; i++) { float h = dt / 4; vel += ((meta - pos) * 62 - vel * 11) * h; pos += vel * h; }
  if (!agarrado && fabsf(vel) < .01f && fabsf(meta - pos) < .002f) { vel = 0; pos = meta = mod(meta, LUGARES); mira = 1; return false; }
  brinco += fabsf(vel) * dt * 9; if (fabsf(vel) > .15f) mira = vel > 0 ? 1 : -1;
  return true;
}
static uint16_t tinte(const float *c, float a) { return rgb((uint32_t)(c[0] * a) << 16 | (uint32_t)(c[1] * a) << 8 | (uint32_t)(c[2] * a)); }
// ---- lugares: x, y es el suelo; ang inclina todo junto
void lugar(int i, float x, float y, float ang, float e, const Mundo &m, uint32_t ms) {
  const float c = cosf(ang), s = sinf(ang), t = ms / 1000.f; const uint16_t co = TINTE[i];
  auto X = [&](float a, float b) { return x + (a * c - b * s) * e; }; auto Y = [&](float a, float b) { return y + (a * s + b * c) * e; };
  auto palo = [&](float a, float b, float a2, float b2, float w, uint16_t k) { capsula(X(a, b), Y(a, b), X(a2, b2), Y(a2, b2), w * e, k); };
  if (i == 0) for (int k = 0; k < 7; k++) palo(-44 + k * 15, -8, -44 + k * 15, -20 - m.nivel[k * 2 + 1] * 100, 10, k % 3 == 1 ? CREMA : co);
  else if (i == 1) {
    int q = ms / 100;
    tira(T_CRIA_DUERME, (q + 2) % 12, X(12, 3), Y(12, 3), false); tira(T_CRIA_TRABAJA, (q + 5) % 12, X(-52, 3), Y(-52, 3), false);
    palo(40, -4, 40, -100, 5, CREMA); float px[12], py[12];
    for (int k = 0; k < 6; k++) { float u = k / 5.f, on = sinf(u * PI - t * 4) * 4 * u; px[k] = X(42 + u * 33, -101 + on); py[k] = Y(42 + u * 33, -101 + on); px[11 - k] = X(42 + u * 33, -74 + on); py[11 - k] = Y(42 + u * 33, -74 + on); }
    poligono(px, py, 12, co);
    if (m.alerta) { float b = -118 - 5 * fabsf(sinf(t * 4)); palo(-22, b, -22, b - .1f, 32, AMBAR); palo(-22, b - 8, -22, b + 1, 4, CIRUELA); palo(-22, b + 8, -22, b + 8.1f, 4, CIRUELA); }
  } else if (i == 3) {                                  // carátula: la aguja marca cuánto llevas de tu plan
    float u = m.uso < 0 ? .5f + .4f * sinf(t) : constrain(m.uso / 100.f, 0.f, 1.f) + .015f * sinf(t * 5);
    palo(-18, -3, 0, -40, 6, CREMA); palo(18, -3, 0, -40, 6, CREMA);
    for (int k = 0; k < 9; k++) { float a = PI + k * PI / 9 + .05f, a2 = a + PI / 9 - .1f; palo(cosf(a) * 46, -52 + sinf(a) * 46, cosf(a2) * 46, -52 + sinf(a2) * 46, 11, k / 9.f < u ? co : rgb(0x3E5568)); }
    float a = PI + u * PI; palo(0, -52, cosf(a) * 32, -52 + sinf(a) * 32, 5, CREMA); palo(0, -52, 0, -52.1f, 14, CREMA);
  } else if (i == 2) {
    palo(-26, -3, 0, -104, 6, CREMA); palo(26, -3, 0, -104, 6, CREMA); palo(-17, -34, 13, -52, 5, CREMA); palo(17, -34, -13, -52, 5, CREMA);
    palo(0, -108, 0, -108.1f, 18, co); ondas(X(0, -108), Y(0, -108), ang, e, t * .7f, co);
  } else {
    float o = sinf(t * 2) * 4, k = 1 + .05f * sinf(t * 3); palo(0, -3, o * .4f, -32, 6, CREMA); palo(o * .4f, -32, o, -62 * k, 6, CREMA);
    for (int l = -1; l <= 1; l += 2) {
      float px[16], py[16];
      for (int n = 0; n < 8; n++) {
        float u = n / 7.f, v = 1 - u; auto B = [&](float a, float b, float d) { return v * v * a + 2 * u * v * b + u * u * d; };
        float a = B(0, 10, 44) * l + o, b = B(-60, -100, -92) * k, a2 = B(44, 40, 0) * l + o, b2 = B(-92, -58, -60) * k;
        px[n] = X(a, b); py[n] = Y(a, b); px[8 + n] = X(a2, b2); py[8 + n] = Y(a2, b2);
      }
      poligono(px, py, 16, co);
    }
    for (int n = 0; n < 4; n++) { float f = mod(t * .35f + n / 4.f, 1), a = sinf(n * 9 + f * 3) * 42, b = -34 - f * 100; punto(X(a, b), Y(a, b), 3.2f * e, co, sinf(f * PI)); }
  }
}
void planetaDibuja(const Mundo &m, uint32_t ms, bool todo) {
  const float t = ms / 1000.f, f = mod(pos, LUGARES), u = f - floorf(f); const int i = (int)f % LUGARES, j = (i + 1) % LUGARES; float c[3];
  for (int k = 0; k < 3; k++) c[k] = RGB[i][k] + (RGB[j][k] - RGB[i][k]) * u;
  // colores del fondo para este instante
  uint16_t lut[256]; float e = m.tocando ? min(.18f, m.nivel[2] * .22f) : 0;
  for (int k = 0; k < 160; k++) { float q = k / 159.f; lut[k] = tinte(c, q < .5f ? (.40f + e) + (.13f - .40f - e) * q * 2 : .13f * (2 - q * 2)); }
  for (int k = 0; k < 64; k++) lut[160 + k] = tinte(c, .2f * k / 63);
  for (int k = 0; k < 32; k++) lut[224 + k] = mezcla(tinte(c, .22f), CREMA, k * 32 / 31);
  pintaFondo(fondo, lut, 0, todo ? AL : LETRERO);
  static struct { float x, y, r; } E[40]; static bool lista;
  if (!lista) { lista = true; for (int k = 0; k < 40; k++) E[k] = {mod(k * 137.5f, LADO), mod(k * 71.3f, 262), .7f + (k % 4) * .5f}; }
  for (int k = 0; k < 40; k++) if (E[k].y < SUELO - 28) destello(mod(E[k].x - pos * 46 * E[k].r, LADO), E[k].y, k % 4, CREMA, .4f + .6f * fabsf(sinf(t * .8f + k)));
  const float giro = -pos * CUARTO; auto vuelta = [](float a) { return a - roundf(a / TWO_PI) * TWO_PI; };
  for (int k = 0; k < 72; k++) {                        // pasto con los picos del logo: deja ver el giro
    if (k % 6 > 3) continue;
    float s = vuelta(giro + k * TWO_PI / 72); if (fabsf(s) > (AP ? .9f : .72f)) continue;
    float h = 6 + (k * 7 % 5) * 2.6f, sn = sinf(s), cn = cosf(s), px[3], py[3]; const float A[3] = {-4, 5.f + k % 3 * 2, 5}, B[3] = {-R, -R - h, -R};
    for (int q = 0; q < 3; q++) { px[q] = CX + A[q] * cn - B[q] * sn; py[q] = CY + A[q] * sn + B[q] * cn; }
    poligono(px, py, 3, CREMA);
  }
  for (int k = 0; k < LUGARES; k++) { float a = vuelta(giro + k * CUARTO) + .235f; if (fabsf(a) < (AP ? 1.1f : .95f)) lugar(k, CX + sinf(a) * R, CY - cosf(a) * R, a, 1, m, ms); }
  const float mv = min(1.f, fabsf(vel) * 1.6f); auto b = [&](float q) { return -fabsf(sinf(brinco + q)) * 22 * mv; };
  const bool anda = mv > .1f, izq = mira < 0; const int q = (int)(t * (m.tocando ? m.bpm / 10 : 9)) % 12;
  if (anda) tira(T_CRIA_SIGUE, 0, CX - sinf(.52f) * R + 6, CY - cosf(.52f) * R + 2 + b(-.9f), izq);
  else tira(T_CRIA_LISTA, q, CX - sinf(.52f) * R + 6, CY - cosf(.52f) * R + 2, false);
  static uint32_t activa; if (anda || m.tocando || !activa) activa = ms;      // se duerme a los 6 s sin música
  tira(ms - activa > 6000 ? T_DUERME : T_LISTA, ms - activa > 6000 ? (int)(t * 5) % 12 : q, CX - sinf(.225f) * R, CY - cosf(.225f) * R + 3 + b(0), izq);
  if (!todo) return;
  const int n = planetaActual(); float d = fabsf(pos - roundf(pos)), k = max(0.f, 1 - d * 2.6f); const int baja = d * 24;
  textoCentrado(F30, NOMBRE[n], LETRERO - (AP ? 2 : 4) + baja, mezcla(rgb(0x140C11), CREMA, k * 32)); textoCentrado(F22, m.estado[n], LETRERO + 32 + baja, mezcla(rgb(0x140C11), TINTE[n], k * 32), AN - 78);
  for (int l = 0; l < LUGARES; l++) {
    float z = fabsf(mod(pos - l + LUGARES / 2.f, LUGARES) - LUGARES / 2.f), w = 8 + max(0.f, 1 - z) * 18;
    rectangulo(CX - LUGARES * 14 + 14 + l * 28 - w / 2, AL - 36, w, 7, 4, z < .5f ? TINTE[l] : l == 1 && m.alerta ? AMBAR : rgb(0x5A4652));
  }
}
