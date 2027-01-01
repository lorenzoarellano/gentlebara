#include "chips.h"
#include <Wire.h>
#include <ESP_I2S.h>
#include <time.h>
static I2SClass i2s;
// Varios procesos usan estos cables: cada lectura completa espera su turno.
static SemaphoreHandle_t turno = xSemaphoreCreateMutex(); struct Turno { Turno() { xSemaphoreTake(turno, portMAX_DELAY); } ~Turno() { xSemaphoreGive(turno); } };
static bool escribe(uint8_t d, uint8_t r, uint8_t v) { Turno t; Wire.beginTransmission(d); Wire.write(r); Wire.write(v); return Wire.endTransmission() == 0; }
static bool lee(uint8_t d, uint8_t r, uint8_t *b, int n) {
  Turno t;
  Wire.beginTransmission(d); Wire.write(r);
  if (Wire.endTransmission(false)) return false;
  if (Wire.requestFrom(d, (uint8_t)n) != n) return false;
  while (n--) *b++ = Wire.read();
  return true;
}
void chipsInicia() {
  Wire.begin(15, 14, 400000);
  uint8_t dir = 0xFF, sal = 0xFF;
  lee(0x20, 3, &dir, 1); lee(0x20, 1, &sal, 1);
  escribe(0x20, 1, sal & ~7); escribe(0x20, 3, dir & ~7);   // pines 0-2: pantalla, toque y panel
  delay(20);
  escribe(0x20, 1, sal | 7);
  delay(120);
  escribe(0x15, 0xFE, 1);                                   // el toque no se duerme solo
}
bool toqueLee(int &x, int &y) {
  uint8_t b[5];
  if (!lee(0x15, 2, b, 5) || (b[0] & 15) == 0 || (b[0] & 15) > 2) return false;
  x = (b[1] & 15) << 8 | b[2]; y = (b[3] & 15) << 8 | b[4];
  x = min(x, 367); y = min(y, 447);                         // en la orilla puede pasarse un poco
  return true;
}
// QMI8658: acelerómetro ±4 g y giroscopio ±512 °/s, a unas 120 lecturas por segundo
bool movimientoInicia() {
  uint8_t id = 0; if (!lee(0x6B, 0x00, &id, 1) || id != 5) return false;
  return escribe(0x6B, 0x02, 0x40) && escribe(0x6B, 0x03, 0x16) && escribe(0x6B, 0x04, 0x56) && escribe(0x6B, 0x06, 0x11) && escribe(0x6B, 0x08, 0x03);
}
bool movimientoLee(Movimiento &m) {
  int16_t v[6]; if (!lee(0x6B, 0x35, (uint8_t *)v, 12)) return false;
  m = {v[0] / 8192.f, v[1] / 8192.f, v[2] / 8192.f, v[3] / 64.f, v[4] / 64.f, v[5] / 64.f}; return true;
}
// PCF85063: sigue contando aunque el programa se reinicie. La marca dice que la hora la pusimos nosotros.
constexpr uint8_t MARCA = 0x67;
static uint8_t bcd(int v) { return v / 10 << 4 | v % 10; } static int dec(uint8_t v) { return (v >> 4) * 10 + (v & 15); }
bool relojLee(uint32_t &t) {
  uint8_t m = 0, b[7]; if (!lee(0x51, 3, &m, 1) || m != MARCA || !lee(0x51, 4, b, 7) || b[0] & 0x80) return false;
  tm h = {}; h.tm_sec = dec(b[0]); h.tm_min = dec(b[1] & 0x7F); h.tm_hour = dec(b[2] & 0x3F); h.tm_mday = dec(b[3] & 0x3F); h.tm_mon = dec(b[5] & 0x1F) - 1; h.tm_year = dec(b[6]) + 100;
  t = mktime(&h); return true;                             // la placa trabaja sin zona horaria: ya es hora local
}
void relojGuarda(uint32_t t) {
  time_t q = t; tm h; gmtime_r(&q, &h);
  const uint8_t b[7] = {bcd(h.tm_sec), bcd(h.tm_min), bcd(h.tm_hour), bcd(h.tm_mday), (uint8_t)h.tm_wday, bcd(h.tm_mon + 1), bcd(h.tm_year % 100)};
  escribe(0x51, 0, 0x20);                                 // detenido mientras se ajusta
  for (int i = 0; i < 7; i++) escribe(0x51, 4 + i, b[i]);
  escribe(0x51, 3, MARCA); escribe(0x51, 0, 0);
}
// AXP2101: guarda en su registro 0x49 si hubo un toque corto de PWR (bit 3). Solo se activa ese aviso; no se cambia nada de la energía.
bool encendidoInicia() {
  uint8_t id = 0, v = 0; if (!lee(0x34, 0x03, &id, 1) || !lee(0x34, 0x41, &v, 1)) return false;
  return escribe(0x34, 0x41, v | 8) && escribe(0x34, 0x49, 8);
}
bool encendidoToque() { uint8_t v = 0; return lee(0x34, 0x49, &v, 1) && (v & 8) && escribe(0x34, 0x49, 8); }
// ES8311: reloj de 4.096 MHz (16 kHz x 256), 16 bits, micrófono y bocina. Secuencia del controlador de Espressif.
bool microInicia() {
  i2s.setPins(9, 45, 8, 10, 16);
  if (!i2s.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) return false;
  static const uint8_t R[][2] = {{0x00, 0x1F}, {0x00, 0x00}, {0x00, 0x80}, {0x01, 0x3F}, {0x02, 0x00}, {0x03, 0x10}, {0x04, 0x10}, {0x05, 0x00},
    {0x06, 0x03}, {0x07, 0x00}, {0x08, 0xFF}, {0x09, 0x0C}, {0x0A, 0x0C}, {0x0D, 0x01}, {0x0E, 0x02}, {0x12, 0x00}, {0x13, 0x10},
    {0x1C, 0x6A}, {0x37, 0x08}, {0x17, 0xD8}, {0x14, 0x1A}, {0x16, 0x07}};
  bocina(false);
  for (auto &r : R) { if (!escribe(0x18, r[0], r[1])) return false; if (r[0] == 0) delay(20); }
  bocinaVolumen(90); return true;
}
constexpr int AMPLIFICADOR = 46;
void bocina(bool si) { pinMode(AMPLIFICADOR, OUTPUT); digitalWrite(AMPLIFICADOR, si); }
void bocinaVolumen(int v) { escribe(0x18, 0x32, v <= 0 ? 0 : 0x80 + constrain(v, 1, 100) * 0x3F / 100); }      // 0xBF: tal como llega, sin subirle
void bocinaToca(const int16_t *m, int n) {
  static int16_t e[320]; while (n > 0) { const int q = min(n, 160); for (int i = 0; i < q; i++) e[i * 2] = e[i * 2 + 1] = m[i]; i2s.write((const uint8_t *)e, q * 4); m += q; n -= q; }
}
void microSensible(bool si) { escribe(0x18, 0x14, si ? 0x1A : 0x10); escribe(0x18, 0x16, si ? 7 : 1); }
int microLee(int16_t *mono, int n) {
  static int16_t est[640]; int hechas = 0;
  while (hechas < n) {
    int q = min(n - hechas, 320), b = i2s.readBytes((char *)est, q * 4) / 4;
    if (b <= 0) break;
    for (int i = 0; i < b; i++) mono[hechas++] = est[i * 2];
  }
  return hechas;
}
