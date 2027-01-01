#include "inicio.h"
#include "chips.h"
#include "agentes.h"
#include <esp_heap_caps.h>
#include <sys/time.h>
#include <time.h>
static bool hay;
static void pon(uint32_t t) { timeval v = {(time_t)t, 0}; settimeofday(&v, nullptr); hay = true; }
void inicioReloj() { uint32_t t; if (relojLee(t) && t > 1700000000) pon(t); }
void inicioAjusta(uint32_t t) {
  if (t < 1700000000) return;
  static uint32_t guardada; const long d = (long)(t - (uint32_t)time(nullptr));
  if (!hay || labs(d) > 1) pon(t);
  if (!guardada || labs(d) > 1 || t - guardada > 3600) { relojGuarda(t); guardada = t; }
}
static tm ahora() { time_t t = time(nullptr); tm h; gmtime_r(&t, &h); return h; }
bool inicioHora(char *s, size_t n) { tm h = ahora(); if (hay) snprintf(s, n, "%d:%02d", (h.tm_hour + 11) % 12 + 1, h.tm_min); else strlcpy(s, "--:--", n); return hay; }

constexpr float R = 160; static float CX0 = PAN / 2.f, CY0 = 424; int CORTE_I = 300;      // el planeta, sin inclinar
constexpr int MX = 20, MY = 14; static int ANC;   // el cielo se dibuja más grande para poder correrlo
static uint8_t *cielo, *cielos[2];                                    // mismo código que planeta.cpp: 0-159 resplandor, 160-223 interior, 224-255 orilla
void inicioOrienta() { CX0 = AP ? 312 : 184; CY0 = AP ? 350 : 424; CORTE_I = AP ? 232 : 300; ANC = AN + 2 * MX; cielo = cielos[AP]; }
static uint8_t *pintaCielo(int an, int al, float cx, float cy) {
  const int anc = an + 2 * MX; uint8_t *cielo = (uint8_t *)heap_caps_malloc(anc * (al + 2 * MY), MALLOC_CAP_SPIRAM); if (!cielo) return cielo;
  static const uint8_t B[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  static const float C[][3] = {{-110, -84, 17}, {114, -98, 12}, {128, -40, 20}, {-126, -16, 12}, {78, 0, 15}, {-56, 4, 9}};   // cráteres
  for (int y = -MY; y < al + MY; y++) for (int x = -MX; x < an + MX; x++) {
    const float dx = x + .5f - cx, dy = y + .5f - cy, d = sqrtf(dx * dx + dy * dy) - R, tr = (B[y & 3][x & 3] - 7.5f) / 16; float v;
    if (fabsf(d) < 3) v = 224 + constrain(3 - fabsf(d), 0.f, 1.f) * 31;
    else if (d > 0) v = constrain(d / 235 * 159 + tr * 14, 0.f, 159.f);
    else {
      v = 14 + constrain((d + 120) / 120, 0.f, 1.f) * 34 - (dx + dy) * .06f;
      for (auto &c : C) { const float ex = dx - c[0], ey = (dy - c[1]) * 1.25f, q2 = ex * ex + ey * ey; if (q2 >= c[2] * c[2]) continue; const float q = sqrtf(q2) / c[2]; v += q > .8f ? 14 : -9; }
      v = 160 + constrain(v + tr * 6, 0.f, 63.f);
    }
    cielo[(y + MY) * anc + x + MX] = v;
  }
  return cielo;
}
bool inicioInicia() { cielos[0] = pintaCielo(PAN, PAL, 184, 424); cielos[1] = pintaCielo(PAL, PAN, 312, 350); inicioOrienta(); return cielos[0] && cielos[1]; }
// Color del cielo según la hora: madrugada violeta, amanecer ámbar, día azul, atardecer rosa.
static void colorCielo(const tm &h, float *c) {
  static const float K[][4] = {{0, 128, 92, 214}, {5, 128, 92, 214}, {6.5f, 250, 128, 116}, {9, 112, 176, 236}, {16, 112, 176, 236}, {18.5f, 244, 116, 150}, {20.5f, 176, 92, 206}, {24, 128, 92, 214}};
  const float t = h.tm_hour + h.tm_min / 60.f; int i = 0; while (i < 6 && t >= K[i + 1][0]) i++;
  const float u = (t - K[i][0]) / (K[i + 1][0] - K[i][0]); for (int k = 0; k < 3; k++) c[k] = K[i][k + 1] + (K[i + 1][k + 1] - K[i][k + 1]) * u;
}
static uint16_t luz(const float *c, float a) { return rgb((uint32_t)min(255.f, c[0] * a) << 16 | (uint32_t)min(255.f, c[1] * a) << 8 | (uint32_t)min(255.f, c[2] * a)); }
static float parte(float a) { return a - floorf(a); }

// ---- inclinación: el giroscopio da la respuesta rápida y la gravedad corrige su error
// Ejes del QMI8658 en esta placa: x hacia arriba de la pantalla, y hacia la derecha, z hacia atrás.
static float lx, ly, fx, fy; static int px, py; static uint32_t falsa;      // lx, ly: -1..1, hacia dónde se inclinó
void inicioInclinacion(float &a, float &b) { a = lx; b = ly; }
void inicioSimula(float a, float b) { fx = a; fy = b; falsa = millis() + 3000; }
bool inicioInclina(float dt) {
  static float v[3], cero[3], bx, by; static bool puesto; static int giro; static uint32_t ultima; Movimiento m; float tx = 0, ty = 0;
  if (movimientoLee(m)) {                                // +0.12: esta placa marca -1.12 g boca arriba en vez de -1
    const float a[3] = {m.ax, m.ay, m.az + .12f}; float g[3] = {m.gx, m.gy, m.gz}; const float n = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    if (n > .3f) {
      if (!puesto || millis() - ultima > 1000) { for (int i = 0; i < 3; i++) v[i] = a[i] / n; lx = ly = 0; giro = -1; }
      if (!puesto) for (int i = 0; i < 3; i++) cero[i] = fabsf(g[i]) < 12 ? g[i] : 0;
      puesto = true; ultima = millis(); bool quieta = true;
      for (int i = 0; i < 3; i++) { g[i] -= cero[i]; if (fabsf(g[i]) > 2.5f) quieta = false; }
      if (quieta) for (int i = 0; i < 3; i++) cero[i] += g[i] * min(1.f, dt * .5f);      // en reposo aprende cuánto se equivoca
      for (float &q : g) q *= DEG_TO_RAD * dt;
      const float w[3] = {v[0] - (g[1] * v[2] - g[2] * v[1]), v[1] - (g[2] * v[0] - g[0] * v[2]), v[2] - (g[0] * v[1] - g[1] * v[0])};
      const float k = fabsf(n - 1) < .22f ? min(1.f, dt * 5) : 0;                        // si la sacudes, la gravedad no es de fiar
      for (int i = 0; i < 3; i++) v[i] = w[i] + (a[i] / n - w[i]) * k;
    }
    const float d = -v[1], b = v[0];                      // hacia dónde cae: derecha y abajo del cristal; luego, según cómo está girada
    tx = giroP == 0 ? d : giroP == 1 ? -b : giroP == 2 ? -d : b; ty = giroP == 0 ? b : giroP == 1 ? d : giroP == 2 ? -b : -d;
    if (giro != giroP) { giro = giroP; bx = tx; by = ty; lx = ly = 0; }
    const float q = min(1.f, dt / 3);                     // tu postura se vuelve el nuevo centro: poco a poco, o de inmediato si cambió mucho
    bx = constrain(bx + (tx - bx) * q, tx - .45f, tx + .45f); by = constrain(by + (ty - by) * q, ty - .45f, ty + .45f); tx -= bx; ty -= by;
  }
  if ((int32_t)(falsa - millis()) > 0) tx = fx, ty = fy;
  const float q = min(1.f, dt * 11); lx += (tanhf(tx * 2.6f) - lx) * q; ly += (tanhf(ty * 2.6f) - ly) * q;
  const int ax = lroundf(lx * MX), ay = lroundf(ly * MY); const bool cambio = ax != px || ay != py; px = ax; py = ay; return cambio;
}

void inicioDibuja(uint32_t ms, float dt, bool tocando, float bpm, const float *nivel, bool todo) {
  static const char *const DIA[] = {"Domingo", "Lunes", "Martes", "Miércoles", "Jueves", "Viernes", "Sábado"};
  static const char *const MES[] = {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio", "agosto", "septiembre", "octubre", "noviembre", "diciembre"};
  const float s = ms / 1000.f; const tm h = ahora(); timeval tv; gettimeofday(&tv, nullptr); const float seg = h.tm_sec + tv.tv_usec / 1e6f;
  // cada minuto lo fijo se corre un poco: una imagen quieta marcaría la pantalla AMOLED
  static const int8_t DX[] = {0, 3, 4, 3, 0, -3, -4, -3}, DY[] = {-3, -2, 0, 2, 3, 2, 0, -2}; const int k = hay ? h.tm_min % 8 : 0, x = DX[k], y = DY[k];

  const float CX = CX0 + px, CY = CY0 + py;               // lo de cerca cae hacia donde inclinas; lo lejano va al revés

  // ---- cielo y planeta
  float c[3]; colorCielo(h, c); uint16_t lut[256]; const float pulso = .46f + .03f * sinf(s * .7f) + (tocando ? min(.2f, nivel[2] * .25f) : 0);
  for (int i = 0; i < 160; i++) { float q = 1 - i / 159.f; lut[i] = luz(c, .035f + pulso * q * q); }
  for (int i = 0; i < 64; i++) lut[160 + i] = luz(c, .03f + .30f * i / 63);
  for (int i = 0; i < 32; i++) lut[224 + i] = mezcla(luz(c, .3f), CREMA, i * 32 / 31);
  pintaFondo(cielo + (MY - py) * ANC + MX - px, lut, 0, todo ? AL : CORTE_I, ANC);

  // ---- las estrellas giran alrededor del planeta; las más lejanas, más despacio
  static struct { float r, a, v; } E[64]; static bool lista;
  if (!lista) { lista = true; for (int i = 0; i < 64; i++) E[i] = {R + 14 + fmodf(i * 61.8f, 275), i * 2.399f, .012f + (i % 4) * .007f}; }
  for (int i = 0; i < 64; i++) {
    const float a = E[i].a + s * E[i].v - lx * .05f, z = 10 + i % 5 * 9, X = CX0 + cosf(a) * E[i].r - lx * z, Y = CY0 + sinf(a) * E[i].r - ly * z; const float qx = X - CX, qy = Y - CY;   // cada una a su distancia
    if (Y < CORTE_I - 3 && qx * qx + qy * qy > (R + 6) * (R + 6)) destello(X, Y, i % 5 == 0 ? 3 : i % 3 ? 2 : 1, i % 5 ? CREMA : luz(c, 1.1f), .5f + .5f * fabsf(sinf(s * (.6f + i % 3 * .3f) + i)));
  }
  // ---- estrella fugaz cada 7 segundos, siempre por otro lado
  const float ciclo = s / 7; const int cual = (int)ciclo; const float f = parte(ciclo) * 7 / .9f;
  if (f < 1) {
    const float sx = cual % 2 ? 1 : -1, x0 = AN / 2 - sx * (60 + cual * 47 % 110), y0 = 16 + cual * 53 % 90;
    for (int i = 0; i < 16; i++) { const float q = f - i * .016f; if (q > 0) punto(x0 + sx * q * 190, y0 + q * 84, 2.2f - i * .12f, CREMA, sinf(f * PI) * (1 - i / 16.f)); }
  }
  // ---- el cometa cruza el cielo en un minuto: es el segundero
  if (hay) {
    const float RO = AP ? 290 : 272, A0 = AP ? -1.02f : -.8f, A1 = AP ? .42f : .8f, a = A0 + (A1 - A0) * seg / 60;
    for (int i = 0; i <= 12; i++) { const float b = A0 + (A1 - A0) * i / 12; punto(CX0 - lx * 14 + sinf(b) * RO, CY0 - ly * 14 - cosf(b) * RO, i % 3 ? 1.1f : 2, luz(c, 1), b < a ? .75f : .3f); }
    for (int i = 26; i >= 0; i--) { const float b = a - i * .011f; punto(CX0 - lx * 14 + sinf(b) * RO, CY0 - ly * 14 - cosf(b) * RO + sinf(s * 9 + i) * i * .05f, 5.2f - i * .17f, i < 5 ? CREMA : i < 14 ? AMBAR : ACENTO, i ? .5f * (1 - i / 27.f) : 1); }
  }
  // ---- pasto: se mece con el viento, y con música es el ecualizador
  for (int i = 0; i < 40; i++) {
    const float a = -1.22f + i * .0626f; if (!todo && CY - cosf(a + .02f) * R > CORTE_I - 1) continue;
    const int b = abs(i - 20) * 19 / 20; const float al = tocando ? 5 + nivel[b] * 34 : 7 + i * 7 % 5 * 1.6f + 2 * sinf(s * 1.7f + i * .5f), v = tocando ? 0 : .02f * sinf(s * 1.7f + i * .4f);
    const float px[3] = {CX + sinf(a - .02f) * R, CX + sinf(a + v) * (R + al), CX + sinf(a + .02f) * R}, py[3] = {CY - cosf(a - .02f) * R, CY - cosf(a + v) * (R + al), CY - cosf(a + .02f) * R};
    poligono(px, py, 3, tocando && i % 3 == 0 ? ACENTO : tocando && i % 3 == 1 ? AMBAR : CREMA);
  }
  // ---- la rosa respira y se mece; suelta pétalos que se lleva el viento
  const float viento = 3.5f * sinf(s * 1.1f) + 1.5f * sinf(s * 2.3f) + lx * 16; const int rx = CX + sinf(.36f) * R - (AP ? 46 : 22), ry = CY - cosf(.36f) * R - 160;
  neon(ROSA, rx, ry, 34 + 8 * sinf(s * 1.6f), viento);
  for (int i = 0; i < 4; i++) {
    const float q = parte(s * .09f + i / 4.f), X = rx + 76 - q * (150 + i * 40) + 12 * sinf(s * 1.8f + i * 2), Y = ry + 50 + q * q * 120 - 40 * sinf(q * PI), g = s * 2 + i * 2;
    if (q < .97f) for (int j = -1; j <= 1; j++) punto(X + cosf(g) * j * 2.6f, Y + sinf(g) * j * 2.6f, 2.6f - abs(j) * .7f, rgb(0xFF3F78), .85f * sinf(q * PI));
  }
  // ---- tu capibara muestra cómo van tus agentes, y festeja cada minuto
  static uint32_t fiesta; static int minuto = -1; if (hay && h.tm_min != minuto) { if (minuto >= 0) fiesta = ms; minuto = h.tm_min; }
  const bool noche = hay && (h.tm_hour >= 23 || h.tm_hour < 6); const float cx = CX - sinf(.318f) * R, cy = CY - cosf(.318f) * R + 3; const Tira *t = &T_I_LISTA; float ve = 8;
  if (agentesCuenta('n')) t = &T_I_TE_NECESITA, ve = 10; else if (fiesta && ms - fiesta < 2400) t = &T_I_TERMINO, ve = 10; else if (agentesCuenta('t')) t = &T_I_TRABAJA, ve = 10;
  else if (tocando) ve = bpm / 10; else if (noche) t = &T_I_DUERME, ve = 5;
  tira(*t, (int)(t == &T_I_TERMINO ? (ms - fiesta) * .01f : s * ve) % 12, cx, cy, false);

  // ---- la hora flota sin gravedad: cada número va por su cuenta y, al cambiar, el viejo sale volando
  char n[8]; if (hay) snprintf(n, sizeof n, "%2d%02d", (h.tm_hour + 11) % 12 + 1, h.tm_min); else strcpy(n, " ---");
  static struct { char es, era; uint32_t cambio; float x, y; } D[4]; static bool puesto; constexpr int PUNTOS = 30;
  auto ancho = [](char q) { const char z[2] = {q, 0}; return q == ' ' ? 0 : anchoTexto(F104, z); };
  int total = PUNTOS; for (int i = 0; i < 4; i++) total += ancho(n[i]);
  float X = (AN - total) / 2.f - (hay ? 14 : 0) + x - lx * 9; const float hy = y - ly * 7;
  float finH = 0;
  for (int i = 0; i < 4; i++) {
    if (AP && i % 2 == 0) X = 30 + x - lx * 9;             // acostada: las horas arriba de los minutos
    auto &d = D[i]; if (d.es != n[i]) { d.era = puesto ? d.es : ' '; d.es = n[i]; d.cambio = ms + (3 - i) * 90; if (!puesto) d.x = X; }
    if (i == 2 && AP) { const float q = parte(seg), g = 6.2f + 2.6f * expf(-q * 5); for (int j = 0; j < 2; j++) punto(66 + j * 40 + x - lx * 9, 127 + hy + 2 * sinf(s * 1.3f + 2), g, ACENTO, 1); }
    else if (i == 2) {                                        // los dos puntos laten con cada segundo
      const float q = parte(seg), g = 6.2f + 2.6f * expf(-q * 5); for (int j = 0; j < 2; j++) punto(X + PUNTOS / 2.f, 54 + j * 32 + hy + 2 * sinf(s * 1.3f + 2), g, ACENTO, 1); X += PUNTOS;
    }
    d.x += (X - d.x) * min(1.f, dt * 14); const float yy = (AP ? i < 2 ? 14 : 124 : 8) + hy + 4 * sinf(s * 1.15f + i * 1.3f), q = constrain((int32_t)(ms - d.cambio) / 650.f, 0.f, 1.f), e = 1 - powf(1 - q, 3);
    const uint16_t sombra = luz(c, .42f); char z[2] = {d.es, 0}, w[2] = {d.era, 0};
    if (q < 1 && d.era > ' ') texto(F104, w, d.x, yy - e * 120, mezcla(sombra, CREMA, 32 * (1 - e)));
    if (d.es > ' ') { const int Y = yy + (1 - e) * 70; const uint16_t co = mezcla(luz(c, .1f), CREMA, 32 * e); if (q > 0) { texto(F104, z, d.x + 4, Y + 5, mezcla(luz(c, .1f), sombra, 32 * e)); texto(F104, z, d.x, Y, co); } }
    X += ancho(n[i]); if (i == 1) finH = X;
  }
  puesto = true;
  if (hay) texto(F28, h.tm_hour < 12 ? "am" : "pm", (AP ? finH : X) + 5, (AP ? 84 : 78) + hy, ACENTO);
  char fe[48]; if (AP) {                                   // acostada: el día y la fecha en dos renglones
    if (todo && hay) { snprintf(fe, sizeof fe, "%d de %.3s", h.tm_mday, MES[h.tm_mon]); texto(F22, DIA[h.tm_wday], 32 + x, 246 + y, CREMA); texto(F22, fe, 32 + x, 272 + y, luz(c, 1.2f)); }
    else if (todo) { texto(F22, "Conecta", 32 + x, 246 + y, CREMA); texto(F22, "tu Mac", 32 + x, 272 + y, CREMA); }
  } else {
  if (hay) snprintf(fe, sizeof fe, "%s %d de %s", DIA[h.tm_wday], h.tm_mday, MES[h.tm_mon]); else strcpy(fe, "Conecta tu Mac para la hora");
  texto(F22, fe, (AN - anchoTexto(F22, fe)) / 2 + x - (int)lroundf(lx * 5), 116 + y - (int)lroundf(ly * 4), CREMA);
  }

  if (!todo) return;
  // ---- los nombres viven en el planeta; un reflejo recorre el letrero de Gentle Shell
  texto(F30, "Gentlebara", CX0 - anchoTexto(F30, "Gentlebara") / 2 + x + px, CY0 - 106 + y + py, CREMA);
  neon(LETRERO_GS, CX0 - LETRERO_GS.w / 2 + x + px, CY0 - 60 + y + py, 30, 0, (int)(parte(s / 5) * 700) - 60);
}
