#pragma GCC optimize("O3")
#include "pantalla.h"
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <math.h>

// Los pixeles se guardan con los bytes ya volteados, como los pide la pantalla: así se envían sin copiarlos.
// La escena (filas 0-249) vive en memoria interna, que es rápida; los textos y botones, en PSRAM.
constexpr int COL0 = 16;   // la V2 (CO5300) empieza en la columna 16; sin esto sale una franja verde a la derecha
constexpr int CORTE = 250, CS = 12, TROZO = 32000;
static uint16_t *arriba, *abajo, *puente;
static uint16_t gris[16];
static spi_device_handle_t spi;
static inline uint16_t vol(uint16_t c) { return __builtin_bswap16(c); }
static inline uint16_t *fil(int y) { return y < CORTE ? arriba + y * AN : abajo + (y - CORTE) * AN; }

static void orden(uint8_t c, const uint8_t *d = nullptr, int n = 0) {
  spi_transaction_ext_t t = {};
  t.base.flags = n ? SPI_TRANS_USE_TXDATA : 0; t.base.cmd = 0x02; t.base.addr = (uint32_t)c << 8; t.base.length = n * 8;
  if (n) memcpy(t.base.tx_data, d, n);
  digitalWrite(CS, LOW); spi_device_polling_transmit(spi, &t.base); digitalWrite(CS, HIGH);
}
static void orden1(uint8_t c, uint8_t v) { orden(c, &v, 1); }

bool pantallaInicia() {
  arriba = (uint16_t *)heap_caps_aligned_calloc(4, CORTE * AN, 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  if (!arriba) arriba = (uint16_t *)heap_caps_calloc(CORTE * AN, 2, MALLOC_CAP_SPIRAM);
  abajo = (uint16_t *)heap_caps_calloc((AL - CORTE) * AN, 2, MALLOC_CAP_SPIRAM);
  puente = (uint16_t *)heap_caps_malloc(AN * 2 * 10, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  if (!arriba || !abajo || !puente) return false;
  for (int i = 1; i < 16; i++) { int v = (i - 1) * 248 / 14; gris[i] = vol(rgb(v << 16 | v << 8 | v)); }
  pinMode(CS, OUTPUT); digitalWrite(CS, HIGH);
  spi_bus_config_t b = {}; b.data0_io_num = 4; b.data1_io_num = 5; b.data2_io_num = 6; b.data3_io_num = 7; b.sclk_io_num = 11;
  b.data4_io_num = b.data5_io_num = b.data6_io_num = b.data7_io_num = -1; b.max_transfer_sz = TROZO + 8; b.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_GPIO_PINS;
  if (spi_bus_initialize(SPI2_HOST, &b, SPI_DMA_CH_AUTO)) return false;
  spi_device_interface_config_t d = {}; d.command_bits = 8; d.address_bits = 24; d.clock_speed_hz = 40000000; d.spics_io_num = -1; d.queue_size = 1; d.flags = SPI_DEVICE_HALFDUPLEX;
  if (spi_bus_add_device(SPI2_HOST, &d, &spi)) return false;
  spi_device_acquire_bus(spi, portMAX_DELAY);
  // Arranque del CO5300, en el orden de la biblioteca de Waveshare
  orden(0x01); delay(200); orden(0x11); delay(120);
  orden1(0xFE, 0x00); orden1(0xC4, 0x80); orden1(0x3A, 0x55); orden1(0x53, 0x20); orden1(0x63, 0xFF);
  orden1(0x36, 0x00); orden(0x20);
  envia(0, AL);
  orden(0x29); orden1(0x51, 0xD0); orden1(0x58, 0x00); delay(10);
  return true;
}
void pantallaBrillo(uint8_t b) { orden1(0x51, b); }
static void ventana(uint8_t c, int a, int b) { uint8_t d[4] = {(uint8_t)(a >> 8), (uint8_t)a, (uint8_t)(b >> 8), (uint8_t)b}; orden(c, d, 4); }
static bool primero;
static void pixeles(const uint16_t *p, int bytes) {
  while (bytes > 0) {
    int n = min(bytes, TROZO); spi_transaction_ext_t t = {};
    t.base.flags = SPI_TRANS_MODE_QIO;
    if (primero) { t.base.cmd = 0x32; t.base.addr = 0x003C00; primero = false; }
    else t.base.flags |= SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_ADDR | SPI_TRANS_VARIABLE_DUMMY;
    t.base.tx_buffer = p; t.base.length = n * 8;
    spi_device_polling_transmit(spi, &t.base);
    p += n / 2; bytes -= n;
  }
}
static void zona(int x0, int x1, int y0, int y1) {
  ventana(0x2A, COL0 + x0, COL0 + x1 - 1); ventana(0x2B, y0, y1 - 1); orden(0x2C);
  digitalWrite(CS, LOW); primero = true;
}
void envia(int y0, int y1) {
  zona(0, AN, y0, y1);
  if (y0 < CORTE) {
    int f = min(y1, CORTE);
    if (esp_ptr_internal(arriba)) pixeles(fil(y0), (f - y0) * AN * 2);
    else for (int y = y0; y < f; y += 10) { int n = min(10, f - y) * AN * 2; memcpy(puente, fil(y), n); pixeles(puente, n); }
    y0 = f;
  }
  for (int y = y0; y < y1; y += 10) { int n = min(10, y1 - y) * AN * 2; memcpy(puente, fil(y), n); pixeles(puente, n); }
  digitalWrite(CS, HIGH);
}
const uint16_t *fila(int y) { return fil(y); }
bool escenaInterna() { return esp_ptr_internal(arriba); }
void limpia(int y0, int y1) {
  if (y0 < CORTE) memset(fil(y0), 0, (min(y1, CORTE) - y0) * AN * 2);
  if (y1 > CORTE) { y0 = max(y0, CORTE); memset(fil(y0), 0, (y1 - y0) * AN * 2); }
}

uint16_t mezcla(uint16_t f, uint16_t c, int a) {
  uint32_t F = (f | (uint32_t)f << 16) & 0x07E0F81F, C = (c | (uint32_t)c << 16) & 0x07E0F81F;
  uint32_t r = (F + (((C - F) * a) >> 5)) & 0x07E0F81F;
  return r | r >> 16;
}
static inline void pix(int x, int y, uint16_t c, float a) {
  if (x < 0 || y < 0 || x >= AN || y >= AL || a <= 0) return;
  uint16_t *p = fil(y) + x;
  *p = vol(a >= 1 ? c : mezcla(vol(*p), c, (int)(a * 32 + .5f)));
}

// ---- marco degradado: se calcula una vez qué pixeles toca, y en cada cuadro solo se les cambia el color
struct Orilla { uint16_t x, y; uint8_t ang, a; };
static Orilla *orilla; static int nOrilla, nArriba;
constexpr int GROSOR = 6, RADIO = 58, FAJA = 8, ESQ = 388;
static void preparaBorde() {
  orilla = (Orilla *)heap_caps_malloc(sizeof(Orilla) * 12000, MALLOC_CAP_SPIRAM);
  for (int y = 0; y < AL; y++) {
    if (y == CORTE) nArriba = nOrilla;
    for (int x = 0; x < AN; x++) {
      if (x == FAJA + 1 && y > RADIO && y < AL - RADIO) x = AN - FAJA - 1;
      float qx = fabsf(x + .5f - AN / 2.f) - (AN / 2.f - RADIO), qy = fabsf(y + .5f - AL / 2.f) - (AL / 2.f - RADIO);
      float d = hypotf(max(qx, 0.f), max(qy, 0.f)) + min(max(qx, qy), 0.f) - RADIO;      // <0 adentro
      float a = min(constrain(.5f - d, 0.f, 1.f), constrain(d + GROSOR + .5f, 0.f, 1.f));
      if (a <= 0 || nOrilla >= 12000) continue;
      orilla[nOrilla++] = {(uint16_t)x, (uint16_t)y, (uint8_t)((atan2f(y - AL / 2.f, x - AN / 2.f) / TWO_PI + 1) * 256), (uint8_t)(a * 32)};
    }
  }
}
void borde(float giro, float brillo, bool completo) {
  if (!orilla) preparaBorde();
  // rosa -> ámbar -> menta -> violeta -> rosa
  static const uint8_t P[5][3] = {{240, 149, 200}, {242, 184, 109}, {180, 231, 199}, {150, 92, 190}, {240, 149, 200}};
  uint16_t col[256];
  for (int i = 0; i < 256; i++) {
    float f = i / 256.f + giro; f = (f - floorf(f)) * 4; int k = f; f -= k; f = f * f * (3 - 2 * f); int c[3];
    for (int j = 0; j < 3; j++) c[j] = (P[k][j] + (P[k + 1][j] - P[k][j]) * f) * brillo;
    col[i] = rgb(c[0] << 16 | c[1] << 8 | c[2]);
  }
  for (int i = 0, n = completo ? nOrilla : nArriba; i < n; i++) {
    const Orilla &o = orilla[i]; fil(o.y)[o.x] = vol(o.a >= 32 ? col[o.ang] : mezcla(NEGRO, col[o.ang], o.a));
  }
}
void enviaBordeAbajo() {
  for (int x : {0, AN - FAJA}) {
    zona(x, x + FAJA, CORTE, ESQ);
    for (int y = CORTE; y < ESQ; y++) memcpy(puente + (y - CORTE) * FAJA, fil(y) + x, FAJA * 2);
    pixeles(puente, (ESQ - CORTE) * FAJA * 2); digitalWrite(CS, HIGH);
  }
  envia(ESQ, AL);
}

void rectangulo(int x, int y, int w, int h, float r, uint16_t c, float alfa) {
  r = min(r, min(w, h) / 2.f);
  for (int j = 0; j < h; j++) {
    float dy = max(max(r - j - .5f, j + .5f - (h - r)), 0.f);
    for (int i = 0; i < w; i++) {
      float dx = max(max(r - i - .5f, i + .5f - (w - r)), 0.f), a = 1;
      if (dx > 0 && dy > 0) a = constrain(r - sqrtf(dx * dx + dy * dy) + .5f, 0.f, 1.f);
      pix(x + i, y + j, c, a * alfa);
    }
  }
}
void barra(int x, int w, int base, int alto, uint16_t c) {
  float r = w / 2.f;
  for (int j = 0; j < alto; j++) {
    uint16_t *p = fil(base - alto + j) + x;
    if (j < r) {
      float dy = r - j - .5f;
      for (int i = 0; i < w; i++) { float dx = fabsf(i + .5f - r); pix(x + i, base - alto + j, c, constrain(r - sqrtf(dx * dx + dy * dy) + .5f, 0.f, 1.f)); }
    } else for (int i = 0; i < w; i++) p[i] = vol(c);
  }
}
void capibara(int cuadro, int x, int y) {
  const uint8_t *s = ARTE + CAPI_POS[cuadro];
  for (int j = 0; j < CAPI_H; j++) {
    uint16_t *p = fil(y + j) + x, *fin = p + CAPI_W;
    while (p < fin) {
      uint8_t v = *s++, n = *s++;
      if (v == 0) p += n;
      else if (v < 16) { uint16_t c = gris[v]; while (n--) *p++ = c; }
      else { int a = (v - 16) * 32 / 15; while (n--) { *p = vol(mezcla(vol(*p), BLANCO, a)); p++; } }
    }
  }
}
void adorno(const Masc &m, float cx, float cy, float esc, float grados, uint16_t c, float alfa) {
  if (esc < .05f || alfa <= .02f) return;
  const uint8_t *d = ARTE + m.pos;
  float t = grados * DEG_TO_RAD, R = hypotf(m.w, m.h) * esc / 2 + 1;
  const int32_t co = cosf(t) / esc * 65536, se = sinf(t) / esc * 65536, W = m.w, H = m.h;
  const uint32_t al = min(1.f, alfa) * 256, cr = c >> 11, cg = c >> 5 & 63, cb = c & 31;
  int x0 = max(0, (int)(cx - R)), x1 = min(AN - 1, (int)(cx + R)), y1 = min(AL - 1, (int)(cy + R));
  for (int y = max(0, (int)(cy - R)); y <= y1; y++) {
    float dx = x0 + .5f - cx, dy = y + .5f - cy;
    int32_t u = dx * co + dy * se + (W * 32768 - 32768), v = -dx * se + dy * co + (H * 32768 - 32768);
    uint16_t *p = fil(y) + x0;
    for (int x = x0; x <= x1; x++, p++, u += co, v -= se) {
      int iu = u >> 16, iv = v >> 16;
      if (iu < 0 || iv < 0 || iu >= W - 1 || iv >= H - 1) continue;   // los dibujos traen margen vacío
      const uint8_t *e = d + (iv * W + iu) * 2, *g = e + W * 2;
      if (!(e[0] | e[2] | g[0] | g[2])) continue;
      uint32_t fu = u >> 8 & 255, fv = v >> 8 & 255, q3 = fu * fv >> 8, q2 = fv - q3, q1 = fu - q3, q0 = 256 - fu - fv + q3;
      uint32_t A = (e[0] * q0 + e[2] * q1 + g[0] * q2 + g[2] * q3) * al >> 16, L = (e[1] * q0 + e[3] * q1 + g[1] * q2 + g[3] * q3) * al >> 16;
      if (A < 2) continue;
      uint32_t f = vol(*p), na = 255 - A;
      *p = vol(((f >> 11) * na + cr * L + 127) / 255 << 11 | ((f >> 5 & 63) * na + cg * L + 127) / 255 << 5 | ((f & 31) * na + cb * L + 127) / 255);
    }
  }
}
void boton(const Masc &m, int x, int y, bool op) {
  const uint16_t *s = (const uint16_t *)(ARTE + m.pos);
  for (int j = 0; j < m.h; j++) for (int i = 0; i < m.w; i++) {
    uint16_t c = *s++; fil(y + j)[x + i] = vol(op ? mezcla(NEGRO, c, 20) : c);
  }
}

// ---- texto UTF-8
static const Letra *letra(const Fuente &f, const char *&s, const char *fin) {
  uint32_t c = (uint8_t)*s++;
  int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
  if (n) { c &= 0x3F >> n; while (n-- && s < fin) c = c << 6 | (*s++ & 0x3F); }
  int a = 0, b = f.n - 1;
  while (a <= b) { int m = (a + b) / 2; if (f.l[m].u == c) return f.l + m; if (f.l[m].u < c) a = m + 1; else b = m - 1; }
  return c == '?' ? nullptr : [&] { const char *q = "?"; return letra(f, q, q + 1); }();
}
int anchoTexto(const Fuente &f, const char *s, int n) {
  const char *fin = s + (n < 0 ? strlen(s) : n); int w = 0;
  while (s < fin) if (auto l = letra(f, s, fin)) w += l->av;
  return w;
}
void texto(const Fuente &f, const char *s, int x, int y, uint16_t c, int n) {
  const char *fin = s + (n < 0 ? strlen(s) : n);
  while (s < fin) {
    auto l = letra(f, s, fin); if (!l) continue;
    const uint8_t *d = ARTE + l->pos; int paso = (l->w + 1) / 2;
    for (int j = 0; j < l->h; j++) for (int i = 0; i < l->w; i++) {
      int a = d[j * paso + i / 2] >> (i & 1 ? 4 : 0) & 15;
      if (a) pix(x + l->x + i, y + l->y + j, c, a / 15.f);
    }
    x += l->av;
  }
}
static int cabe(const Fuente &f, const char *s, int n, int maximo) {   // bytes que caben, sin partir una letra
  while (n > 0 && anchoTexto(f, s, n) > maximo) { n--; while (n > 0 && (s[n] & 0xC0) == 0x80) n--; }
  return n;
}
static void linea(const Fuente &f, const char *s, int n, int y, uint16_t c, int maximo, bool puntos) {
  String t; if (puntos) { n = cabe(f, s, n, maximo - anchoTexto(f, "…")); t = String(s).substring(0, n); t.trim(); t += "…"; } else t = String(s).substring(0, n);
  texto(f, t.c_str(), (AN - anchoTexto(f, t.c_str())) / 2, y, c);
}
void textoCentrado(const Fuente &f, const char *s, int y, uint16_t c, int maximo) {
  linea(f, s, strlen(s), y, c, maximo, anchoTexto(f, s) > maximo);
}
void textoDosLineas(const Fuente &f, const char *s, int y, int salto, uint16_t c, int maximo) {
  int n = strlen(s), k = cabe(f, s, n, maximo);
  if (k == n) { linea(f, s, n, y, c, maximo, false); return; }
  int e = k; while (e > 0 && s[e] != ' ') e--; if (!e) e = k;
  linea(f, s, e, y, c, maximo, false);
  while (s[e] == ' ') e++;
  textoCentrado(f, s + e, y + salto, c, maximo);
}
void textoCorto(const Fuente &f, const char *s, int x, int y, uint16_t c, int maximo) {
  if (anchoTexto(f, s) <= maximo) { texto(f, s, x, y, c); return; }
  String t = String(s).substring(0, cabe(f, s, strlen(s), maximo - anchoTexto(f, "…"))); t.trim(); t += "…"; texto(f, t.c_str(), x, y, c);
}
