#include "chips.h"
#include <Wire.h>
#include <ESP_I2S.h>
static I2SClass i2s;
static bool escribe(uint8_t d, uint8_t r, uint8_t v) { Wire.beginTransmission(d); Wire.write(r); Wire.write(v); return Wire.endTransmission() == 0; }
static bool lee(uint8_t d, uint8_t r, uint8_t *b, int n) {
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
// ES8311: reloj de 4.096 MHz (16 kHz x 256), 16 bits, solo micrófono. Secuencia del controlador de Espressif.
bool microInicia() {
  i2s.setPins(9, 45, 8, 10, 16);
  if (!i2s.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) return false;
  static const uint8_t R[][2] = {{0x00, 0x1F}, {0x00, 0x00}, {0x00, 0x80}, {0x01, 0x3F}, {0x02, 0x00}, {0x03, 0x10}, {0x04, 0x10}, {0x05, 0x00},
    {0x06, 0x03}, {0x07, 0x00}, {0x08, 0xFF}, {0x09, 0x0C}, {0x0A, 0x0C}, {0x0D, 0x01}, {0x0E, 0x02}, {0x12, 0x00}, {0x13, 0x10},
    {0x1C, 0x6A}, {0x37, 0x08}, {0x17, 0xD8}, {0x14, 0x1A}, {0x16, 0x07}};
  for (auto &r : R) { if (!escribe(0x18, r[0], r[1])) return false; if (r[0] == 0) delay(20); }
  return true;
}
int microLee(int16_t *mono, int n) {
  static int16_t est[640]; int hechas = 0;
  while (hechas < n) {
    int q = min(n - hechas, 320), b = i2s.readBytes((char *)est, q * 4) / 4;
    if (b <= 0) break;
    for (int i = 0; i < b; i++) mono[hechas++] = est[i * 2];
  }
  return hechas;
}
