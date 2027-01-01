#pragma GCC optimize("O3")
#include "pantalla.h"
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <math.h>

// Los pixeles se guardan con los bytes ya volteados, como los pide la pantalla: así se envían sin copiarlos.
// La escena (filas 0-249) vive en memoria interna, que es rápida; los textos y botones, en PSRAM.
constexpr int COL0 = 16;   // la V2 (CO5300) empieza en la columna 16; sin esto sale una franja verde a la derecha
constexpr int CS = 12, TROZO = PAN * 2 * 12;
static int filas_ = FILAS_TODAS;
int AN = PAN, AL = PAL, giroP; bool AP; static int CORTE = 250, ESQ = PAL - 60;   // CORTE: hasta aquí vive en memoria rápida; ESQ: donde empiezan las esquinas de abajo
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

static TaskHandle_t cartero; static SemaphoreHandle_t libre; static void tareaEnvio(void *);
static void reparte() { CORTE = AP ? filas_ * PAN / PAL & ~3 : filas_; }
static void aparta(int filas) {
  for (filas_ = filas;; filas_ = max(filas_ - 10, FILAS_RED)) { arriba = (uint16_t *)heap_caps_aligned_calloc(4, filas_ * PAN, 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA); if (arriba || filas_ <= FILAS_RED) break; }
  if (!arriba) arriba = (uint16_t *)heap_caps_calloc(filas_ * PAN, 2, MALLOC_CAP_SPIRAM);
  reparte();
}
bool pantallaInicia(int filas) {
  aparta(filas);
  abajo = (uint16_t *)heap_caps_calloc(PAN * (PAL - FILAS_RED) + LADO * 4, 2, MALLOC_CAP_SPIRAM);
  puente = (uint16_t *)heap_caps_malloc(PAN * 2 * 10, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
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
  libre = xSemaphoreCreateBinary(); xSemaphoreGive(libre);
  xTaskCreatePinnedToCore(tareaEnvio, "envio", 4096, nullptr, 2, &cartero, 0);
  return true;
}
static void esperaEnvio();
void pantallaBrillo(uint8_t b) { esperaEnvio(); orden1(0x51, b); }
void pantallaPrende(bool si) { esperaEnvio(); orden(si ? 0x29 : 0x28); }
static void ventana(uint8_t c, int a, int b) { uint8_t d[4] = {(uint8_t)(a >> 8), (uint8_t)a, (uint8_t)(b >> 8), (uint8_t)b}; orden(c, d, 4); }
static bool primero;
static volatile int salieron = PAL, deY, aY; static volatile bool orillas;
static inline void espera(int y) { while (y >= salieron) delayMicroseconds(5); }
static void esperaEnvio() { if (cartero) { xSemaphoreTake(libre, portMAX_DELAY); xSemaphoreGive(libre); } }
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
static float irisX, irisY, irisR = -1; static uint16_t irisC; static float ultGiro, ultBrillo; static bool conBorde = true;
void sinBorde() { conBorde = false; }
void iris(float x, float y, float r, uint16_t c) { irisX = x; irisY = y; irisR = r; irisC = vol(c); }
static void recorta(int y0, int y1) {                  // tapa lo que queda fuera del círculo
  for (int y = y0; y < y1; y++) {
    float d = y + .5f - irisY, e = irisR + 6, o = e * e - d * d, n = irisR * irisR - d * d; uint16_t *p = fil(y);
    if (o <= 0) { memset(p, 0, AN * 2); continue; }
    o = sqrtf(o); n = n > 0 ? sqrtf(n) : 0;
    int a = constrain((int)(irisX - o), 0, AN), b = constrain((int)(irisX - n), 0, AN), c = constrain((int)(irisX + n), 0, AN), f = constrain((int)(irisX + o), 0, AN);
    memset(p, 0, a * 2); memset(p + f, 0, (AN - f) * 2);
    for (int x = a; x < b; x++) p[x] = irisC; for (int x = c; x < f; x++) p[x] = irisC;
  }
  if (conBorde) borde(ultGiro, ultBrillo, AL);
}
// Con la placa girada se manda por franjas de 8 filas, acomodadas a como el cristal las pide.
static void entregaGirada(int y0, int y1) {
  for (int y = y0; y < y1; y += 8) {
    const int n = min(8, y1 - y); uint16_t *d = puente; const uint16_t *f[8]; for (int j = 0; j < n; j++) f[j] = fil(giroP == 1 ? y + j : y + n - 1 - j);
    if (giroP == 2) { zona(0, PAN, PAL - y - n, PAL - y); for (int j = 0; j < n; j++) for (int x = PAN - 1; x >= 0; x--) *d++ = f[j][x]; }
    else {
      if (giroP == 1) zona(y, y + n, 0, PAL); else zona(PAN - y - n, PAN - y, 0, PAL);
      for (int p = 0; p < PAL; p++) { const int x = giroP == 1 ? PAL - 1 - p : p; for (int j = 0; j < n; j++) *d++ = f[j][x]; }
    }
    pixeles(puente, n * AN * 2); digitalWrite(CS, HIGH); salieron = y + n;
  }
}
static void entrega(int y0, int y1) {
  if (giroP) return entregaGirada(y0, y1);
  zona(0, AN, y0, y1);
  if (y0 < CORTE) {
    int f = min(y1, CORTE);
    if (esp_ptr_internal(arriba)) for (int y = y0; y < f; y += 12) { int n = min(12, f - y); pixeles(fil(y), n * AN * 2); salieron = y + n; }
    else for (int y = y0; y < f; y += 10) { int n = min(10, f - y) * AN * 2; memcpy(puente, fil(y), n); pixeles(puente, n); }
    y0 = f;
  }
  for (int y = y0; y < y1; y += 10) { int n = min(10, y1 - y) * AN * 2; memcpy(puente, fil(y), n); pixeles(puente, n); salieron = min(y + 10, y1); }
  digitalWrite(CS, HIGH);
}
static void entregaOrillas();
static void tareaEnvio(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (aY > deY) entrega(deY, aY);
    if (orillas) entregaOrillas();
    salieron = AL; xSemaphoreGive(libre);
  }
}
void envia(int y0, int y1, bool orilla) {
  if (!cartero) { entrega(y0, y1); salieron = AL; return; }
  xSemaphoreTake(libre, portMAX_DELAY);                 // que termine el envío anterior
  if (irisR >= 0) recorta(y0, y1);
  deY = y0; aY = y1; orillas = orilla; salieron = y0; xTaskNotifyGive(cartero);
}
const uint16_t *fila(int y) { return fil(y); }
bool escenaInterna() { return esp_ptr_internal(arriba); }
void limpia(int y0, int y1) { for (int y = y0; y < y1; y++) { espera(y); memset(fil(y), 0, AN * 2); } }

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
static Orilla *orilla; static int nOrilla, desdeFila[LADO + 1];
constexpr int GROSOR = 6, RADIO = 58, FAJA = 8;
static void preparaBorde() {
  nOrilla = 0; if (!orilla) orilla = (Orilla *)heap_caps_malloc(sizeof(Orilla) * 12000, MALLOC_CAP_SPIRAM);
  for (int y = 0; y < AL; y++) {
    desdeFila[y] = nOrilla;
    for (int x = 0; x < AN; x++) {
      if (x == FAJA + 1 && y > RADIO && y < AL - RADIO) x = AN - FAJA - 1;
      float qx = fabsf(x + .5f - AN / 2.f) - (AN / 2.f - RADIO), qy = fabsf(y + .5f - AL / 2.f) - (AL / 2.f - RADIO);
      float d = hypotf(max(qx, 0.f), max(qy, 0.f)) + min(max(qx, qy), 0.f) - RADIO;      // <0 adentro
      float a = min(constrain(.5f - d, 0.f, 1.f), constrain(d + GROSOR + .5f, 0.f, 1.f));
      if (a <= 0 || nOrilla >= 12000) continue;
      orilla[nOrilla++] = {(uint16_t)x, (uint16_t)y, (uint8_t)((atan2f(y - AL / 2.f, x - AN / 2.f) / TWO_PI + 1) * 256), (uint8_t)(a * 32)};
    }
  }
  desdeFila[AL] = nOrilla;
}
void borde(float giro, float brillo, int hasta) {
  if (!nOrilla) preparaBorde();
  ultGiro = giro; ultBrillo = brillo; conBorde = true;
  // rosa -> ámbar -> menta -> violeta -> rosa
  static const uint8_t P[5][3] = {{240, 149, 200}, {242, 184, 109}, {180, 231, 199}, {150, 92, 190}, {240, 149, 200}};
  uint16_t col[256];
  for (int i = 0; i < 256; i++) {
    float f = i / 256.f + giro; f = (f - floorf(f)) * 4; int k = f; f -= k; f = f * f * (3 - 2 * f); int c[3];
    for (int j = 0; j < 3; j++) c[j] = (P[k][j] + (P[k + 1][j] - P[k][j]) * f) * brillo;
    col[i] = rgb(c[0] << 16 | c[1] << 8 | c[2]);
  }
  for (int i = 0, n = desdeFila[hasta]; i < n; i++) {
    const Orilla &o = orilla[i]; fil(o.y)[o.x] = vol(o.a >= 32 ? col[o.ang] : mezcla(NEGRO, col[o.ang], o.a));
  }
}
void enviaBordeAbajo() { envia(250, 250, true); }
void pantallaOrienta(int g) {
  esperaEnvio(); giroP = g; AP = g & 1; AN = AP ? PAL : PAN; AL = AP ? PAN : PAL; reparte(); ESQ = AL - 60; nOrilla = 0; irisR = -1; salieron = LADO; limpia(0, AL);      // salieron: nada por esperar
}
void pantallaMemoria(int filas) { if (filas == filas_) return; esperaEnvio(); salieron = LADO; heap_caps_free(arriba); aparta(filas); limpia(0, AL); }
static void entregaOrillas() {
  if (giroP) return entrega(max(250, (int)aY), AL);
  const int desde = max(CORTE, (int)aY);                // solo lo que no se acaba de mandar: arriba de ahí ya se pinta el cuadro siguiente
  for (int x : {0, AN - FAJA}) {
    zona(x, x + FAJA, desde, ESQ);
    for (int y = desde; y < ESQ; y++) memcpy(puente + (y - desde) * FAJA, fil(y) + x, FAJA * 2);
    pixeles(puente, (ESQ - desde) * FAJA * 2); digitalWrite(CS, HIGH);
  }
  entrega(ESQ, AL);
}

void pixel(int x, int y, uint16_t c, float a) { pix(x, y, c, a); }
void esperaFila(int y) { espera(y); }
void rectangulo(int x, int y, int w, int h, float r, uint16_t c, float alfa) {
  r = min(r, min(w, h) / 2.f);
  for (int j = 0; j < h; j++) {
    float dy = max(max(r - j - .5f, j + .5f - (h - r)), 0.f);
    const float q = (r - .5f) * (r - .5f) - dy * dy; const int m = dy <= 0 ? 0 : q > 0 ? max(0, (int)ceilf(r - .5f - sqrtf(q))) : (int)ceilf(r); const bool ve = alfa >= 1 && y + j >= 0 && y + j < AL && x >= 0 && x + w <= AN;
    for (int i = 0; i < w; i++) {
      if (ve && i == m && w - m > m) { uint16_t *f = fil(y + j) + x; const uint16_t v = vol(c); for (; i < w - m; i++) f[i] = v; if (i >= w) break; }   // el centro va de corrido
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
void pintaFondo(const uint8_t *s, const uint16_t *col, int y0, int y1, int ancho) {
  uint16_t l[256]; for (int i = 0; i < 256; i++) l[i] = vol(col[i]);
  s += y0 * ancho;
  for (int y = y0; y < y1; y++, s += ancho - AN) { espera(y); uint16_t *p = fil(y); for (int x = 0; x < AN; x += 4, p += 4, s += 4) { p[0] = l[s[0]]; p[1] = l[s[1]]; p[2] = l[s[2]]; p[3] = l[s[3]]; } }
}
void tira(const Tira &t, int k, int x, int y, bool esp) {
  static const uint16_t C[3] = {rgb(0xF095C8), rgb(0xF2B86D), rgb(0xB4E7C7)};
  const uint8_t *s = ARTE + t.pos[k]; x -= esp ? t.w - t.ax : t.ax; y -= t.ay;
  for (int j = 0; j < t.h; j++, y++) {
    const bool ve = y >= 0 && y < AL; uint16_t *f = ve ? fil(y) : nullptr;
    for (int i = 0; i < t.w;) {
      uint8_t v = *s++, n = *s++; int a = esp ? t.w - i - n : i; i += n;
      if (!v || !ve) continue;
      int b = min(AN, x + a + n); a = max(0, x + a);
      if (v < 16) { uint16_t c = gris[v]; while (a < b) f[a++] = c; }
      else { uint16_t c = v < 32 ? BLANCO : C[(v - 32) >> 3]; int al = v < 32 ? (v - 16) * 32 / 15 : (v & 7) * 32 / 7; for (; a < b; a++) f[a] = vol(mezcla(vol(f[a]), c, al)); }
    }
  }
}
void capsula(float x0, float y0, float x1, float y1, float w, uint16_t c) {
  const float r = w / 2, dx = x1 - x0, dy = y1 - y0, l = max(1e-4f, dx * dx + dy * dy), il = 1 / l, L = sqrtf(l), g = (r - .5f) * L; const uint16_t cv = vol(c);
  const int ya = max(0, (int)(min(y0, y1) - r - 1)), yb = min(AL - 1, (int)(max(y0, y1) + r + 1)); const float idy = fabsf(dy) > .5f ? 1 / dy : 0, idx = fabsf(dx) > .01f ? 1 / dx : 0;
  auto borda = [&](int a, int b, int y, float uy) {
    for (int x = a; x < b; x++) {
      float ux = x + .5f - x0, h = constrain((ux * dx + uy * dy) * il, 0.f, 1.f), ex = ux - h * dx, ey = uy - h * dy, d2 = ex * ex + ey * ey;
      if (d2 < (r + .5f) * (r + .5f)) pix(x, y, c, r + .5f - sqrtf(d2));
    }
  };
  for (int y = ya; y <= yb; y++) {
    const float uy = y + .5f - y0; float h0 = 0, h1 = 1;
    if (idy) { float a = (uy - r - 1) * idy, b = (uy + r + 1) * idy; h0 = constrain(min(a, b), 0.f, 1.f); h1 = constrain(max(a, b), 0.f, 1.f); }
    const float xa = x0 + dx * h0, xb = x0 + dx * h1; int a = max(0, (int)(min(xa, xb) - r - 1)), b = min(AN, (int)(max(xa, xb) + r + 2)), m = a, n = a;
    if (idy) {                                          // tramo totalmente adentro de esta fila
      float p = (uy * dx - g) * idy, q = (uy * dx + g) * idy; if (p > q) { float z = p; p = q; q = z; }
      if (idx) { float u = -uy * dy * idx, v = (l - uy * dy) * idx; if (u > v) { float z = u; u = v; v = z; } p = max(p, u); q = min(q, v); } else if (uy * dy < 0 || uy * dy > l) q = p - 1;
      if (q > p) { m = constrain((int)ceilf(p + x0 - .5f), a, b); n = constrain((int)floorf(q + x0 + .5f), m, b); }
    }
    borda(a, m, y, uy); uint16_t *f = fil(y); for (int x = m; x < n; x++) f[x] = cv; borda(max(n, m), b, y, uy);
  }
}
void poligono(const float *x, const float *y, int n, uint16_t c) {
  float ya = 1e9, yb = -1e9; for (int i = 0; i < n; i++) { ya = min(ya, y[i]); yb = max(yb, y[i]); }
  static float cob[LADO];
  for (int f = max(0, (int)ya); f <= min(AL - 1, (int)yb); f++) {
    int lo = AN, hi = -1;
    for (int s = 0; s < 2; s++) {
      float sy = f + (s + .5f) / 2, q[8]; int k = 0;
      for (int i = 0, j = n - 1; i < n && k < 8; j = i++) if ((y[i] > sy) != (y[j] > sy)) q[k++] = x[i] + (sy - y[i]) * (x[j] - x[i]) / (y[j] - y[i]);
      for (int i = 1; i < k; i++) for (int j = i; j && q[j] < q[j - 1]; j--) { float z = q[j]; q[j] = q[j - 1]; q[j - 1] = z; }
      for (int i = 0; i + 1 < k; i += 2) {
        float a = constrain(q[i], 0.f, (float)AN), b = constrain(q[i + 1], 0.f, (float)AN);
        for (int p = a; p < AN && p < b; p++) { if (p < lo || p > hi) { if (hi < 0) cob[p] = 0; else if (p > hi) for (int z = hi + 1; z <= p; z++) cob[z] = 0; else for (int z = p; z < lo; z++) cob[z] = 0; lo = min(lo, p); hi = max(hi, p); } cob[p] += min(b, p + 1.f) - max(a, (float)p); }
      }
    }
    for (int p = lo; p <= hi; p++) pix(p, f, c, cob[p] / 2);
  }
}
void destello(int x, int y, int tam, uint16_t c, float a) {
  pix(x, y, c, a); if (!tam) return;
  if (tam == 1) { pix(x + 1, y, c, a); return; }
  float b = a * (tam == 2 ? .3f : .75f); pix(x + 1, y, c, b); pix(x - 1, y, c, b); pix(x, y + 1, c, b); pix(x, y - 1, c, b);
}
void punto(float x, float y, float r, uint16_t c, float al) {
  const float r2 = (r + .5f) * (r + .5f), ri = r > .5f ? (r - .5f) * (r - .5f) : 0;
  for (int j = max(0, (int)(y - r - 1)); j <= min(AL - 1, (int)(y + r + 1)); j++) for (int i = max(0, (int)(x - r - 1)); i <= min(AN - 1, (int)(x + r + 1)); i++) {
    const float dx = i + .5f - x, dy = j + .5f - y, d = dx * dx + dy * dy; if (d < r2) pix(i, j, c, d <= ri ? al : al * min(1.f, r + .5f - sqrtf(d)));
  }
}
void ondas(float cx, float cy, float ang, float e, float fase, uint16_t c) {
  float r[3], al[3]; for (int i = 0; i < 3; i++) { float f = fase + i / 3.f; f -= floorf(f); r[i] = (16 + f * 36) * e; al[i] = 1 - f; }
  const float R = 55 * e, co = cosf(ang), se = sinf(ang), g = 2 * e;
  for (int y = max(0, (int)(cy - R)); y <= min(AL - 1, (int)(cy + R)); y++) for (int x = max(0, (int)(cx - R)); x <= min(AN - 1, (int)(cx + R)); x++) {
    float dx = x + .5f - cx, dy = y + .5f - cy, u = fabsf(dx * co + dy * se), v = fabsf(dy * co - dx * se);
    if (v > u * .76f || dx * dx + dy * dy > R * R) continue;
    float d = sqrtf(dx * dx + dy * dy);
    for (int i = 0; i < 3; i++) { float a = g + .5f - fabsf(d - r[i]); if (a > 0) pix(x, y, c, min(a, 1.f) * al[i]); }
  }
}
void boton(const Masc &m, int x, int y, bool op) {
  const uint16_t *s = (const uint16_t *)(ARTE + m.pos);
  for (int j = 0; j < m.h; j++) for (int i = 0; i < m.w; i++) {
    uint16_t c = *s++; fil(y + j)[x + i] = vol(op ? mezcla(NEGRO, c, 20) : c);
  }
}
void neon(const Masc &m, int x, int y, int brillo, float mece, int reflejo) {
  const uint16_t *s = (const uint16_t *)(ARTE + m.pos);
  for (int j = 0; j < m.h; j++) {
    const int Y = y + j; if (Y < 0 || Y >= AL) { s += m.w; continue; }
    const float q = 1 - (float)j / m.h; const int X = x + (int)lroundf(mece * q * q); uint16_t *p = fil(Y);
    for (int i = 0; i < m.w; i++) {
      if (!(i & 1) && i + 1 < m.w && !*(const uint32_t *)s) { s += 2; i++; continue; }      // dos vacíos de un golpe
      const uint32_t c = *s++; if (!c || X + i < 0 || X + i >= AN) continue;
      const int cerca = abs(i + j / 2 - reflejo), b = cerca < 24 ? brillo + (24 - cerca) : brillo; const uint32_t f = vol(p[X + i]);
      const uint32_t r = min<uint32_t>(31, (f >> 11) + ((c >> 11) * b >> 5)), g = min<uint32_t>(63, (f >> 5 & 63) + ((c >> 5 & 63) * b >> 5)), z = min<uint32_t>(31, (f & 31) + ((c & 31) * b >> 5));
      p[X + i] = vol(r << 11 | g << 5 | z);
    }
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
static int corteA, corteB = 9999; void recorteTexto(int a, int b) { corteA = a; corteB = b; }
void texto(const Fuente &f, const char *s, int x, int y, uint16_t c, int n) {
  const char *fin = s + (n < 0 ? strlen(s) : n);
  while (s < fin) {
    auto l = letra(f, s, fin); if (!l) continue;
    const uint8_t *d = ARTE + l->pos; int paso = (l->w + 1) / 2;
    for (int j = 0; j < l->h; j++) {
      const int Y = y + l->y + j, X = x + l->x; if (Y < 0 || Y >= AL) continue;
      uint16_t *p = fil(Y) + X; const uint8_t *q = d + j * paso;
      if (X >= corteA && X + l->w < min(AN, corteB)) {                    // de dos en dos: casi todo es vacío o lleno
        const uint16_t v = vol(c); uint16_t *r = p;
        for (int i = 0; i < paso; i++, r += 2) {
          const uint8_t b = q[i]; if (!b) continue; if (b == 0xFF) { r[0] = r[1] = v; continue; }
          if (int a = b & 15) r[0] = a == 15 ? v : vol(mezcla(vol(r[0]), c, a * 32 / 15)); if (int a = b >> 4) r[1] = a == 15 ? v : vol(mezcla(vol(r[1]), c, a * 32 / 15));
        }
        continue;
      }
      for (int i = 0; i < l->w; i++) { int a = q[i / 2] >> (i & 1 ? 4 : 0) & 15; if (a && X + i >= corteA && X + i < min(AN, corteB)) p[i] = vol(a == 15 ? c : mezcla(vol(p[i]), c, a * 32 / 15)); }
    }
    x += l->av;
  }
}
static int cabe(const Fuente &f, const char *s, int n, int maximo) {   // cuántos bytes caben, de izquierda a derecha
  const char *p = s, *fin = s + n; int w = 0;
  while (p < fin) { const char *a = p; if (auto l = letra(f, p, fin)) w += l->av; if (w > maximo) return a - s; }
  return n;
}
static int colX = -1; void columna(int cx) { colX = cx; }
static int maxi(int m) { return m > 0 ? m : AN - 48; }
static void linea(const Fuente &f, const char *s, int n, int y, uint16_t c, int maximo, bool puntos) {
  String t; if (puntos) { n = cabe(f, s, n, maximo - anchoTexto(f, "…")); t = String(s).substring(0, n); t.trim(); t += "…"; } else t = String(s).substring(0, n);
  texto(f, t.c_str(), (colX < 0 ? AN / 2 : colX) - anchoTexto(f, t.c_str()) / 2, y, c);
}
void textoCentrado(const Fuente &f, const char *s, int y, uint16_t c, int maximo) {
  maximo = maxi(maximo); linea(f, s, strlen(s), y, c, maximo, anchoTexto(f, s) > maximo);
}
void textoDosLineas(const Fuente &f, const char *s, int y, int salto, uint16_t c, int maximo) {
  maximo = maxi(maximo); int n = strlen(s), k = cabe(f, s, n, maximo);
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
int textoLineas(const Fuente &f, const char *s, int y, int salto, uint16_t c, int maximo, int lineas, bool dibuja) {
  int n = 0;
  while (*s && n < lineas) {                             // \1 marca un salto de línea del texto original
    int t = strcspn(s, "\1"); if (!t) { s++; n++; continue; }
    int k = cabe(f, s, t, maximo), e = k;
    if (k < t) { while (e > 0 && s[e] != ' ') e--; if (!e) e = k; }
    if (!e) break;
    if (dibuja && y + n * salto > -40 && y + n * salto < AL) { if (n == lineas - 1 && k < t) { textoCentrado(f, s, y + n * salto, c, maximo); return lineas; } linea(f, s, e, y + n * salto, c, maximo, false); }
    s += e; while (*s == ' ') s++; if (*s == 1) s++; n++;
  }
  return n;
}
