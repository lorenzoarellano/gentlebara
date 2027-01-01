#include "voz.h"
#include "chips.h"
#include <freertos/idf_additions.h>
#include <freertos/stream_buffer.h>
#include <mbedtls/base64.h>
constexpr size_t CABE = 16000 * 2 * 20, ARRANCA = 16000 * 2 / 4;      // hasta 20 s en espera; empieza con un cuarto de segundo juntado, por si la red tarda
static StreamBufferHandle_t cola; static volatile bool fin, calla, suena, abierta; volatile float nivelHabla;
static uint8_t *b; static int16_t *o;      // en la memoria grande: la rápida la necesitan la pantalla y el WiFi
static volatile bool termino; static CuentaVoz va, fue;
bool vozTermino(CuentaVoz &c) { if (!termino) return false; termino = false; c = fue; return true; }
bool vozSuena() { return suena; }
bool vozAbierta() { return suena || abierta; }
void vozAbre() { for (int i = 0; calla && i < 150; i++) delay(1); abierta = true; }      // si la acaban de callar, espera a que termine
void vozFin() { fin = true; abierta = false; }
void vozCalla() { abierta = false; calla = true; }      // lo que aún venga en camino ya no suena
static const int16_t PASO[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t CAMBIO[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
void vozLlega(const char *l) {                            // 4 bytes de inicio (valor, paso) y luego 4 bits por muestra
  size_t n; if (!cola || !abierta) return;
  if (!mbedtls_base64_decode(b, 700, &n, (const uint8_t *)l, strlen(l))) {
    if (n < 5 || b[2] > 88) { va.malos++; return; }
    int v = (int16_t)(b[0] | b[1] << 8), p = b[2], k = 0;
    for (size_t i = 4; i < n; i++) for (int j = 0; j < 8; j += 4) {
      const int q = b[i] >> j & 15, s = PASO[p]; int d = s >> 3; if (q & 4) d += s; if (q & 2) d += s >> 1; if (q & 1) d += s >> 2;
      v = constrain(q & 8 ? v - d : v + d, -32768, 32767); p = constrain(p + CAMBIO[q & 7], 0, 88); o[k++] = v;
    }
    fin = false; va.bytes += k * 2; if (xStreamBufferSend(cola, o, k * 2, 0) < (size_t)k * 2) va.llenos++;
  } else va.malos++;
}
static void tareaVoz(void *) {
  static int16_t m[160]; uint32_t ultimo = 0;
  for (;;) {
    const size_t hay = xStreamBufferBytesAvailable(cola);
    if (calla) { xStreamBufferReset(cola); if (suena) { bocina(false); suena = false; } va = {}; nivelHabla = 0; fin = calla = false; continue; }
    if (!suena) {
      if (hay < ARRANCA && !(fin && hay)) { if (!hay) fin = false; vTaskDelay(pdMS_TO_TICKS(15)); continue; }
      memset(m, 0, sizeof m); for (int i = 0; i < 4; i++) bocinaToca(m, 160); bocina(true); suena = true; ultimo = millis();      // entra en silencio, para que no truene
    }
    size_t n = xStreamBufferReceive(cola, m, sizeof m, 0) / 2;
    if (n) {
      ultimo = millis(); float s = 0; for (size_t i = 0; i < n; i++) s += fabsf(m[i]); nivelHabla += (min(1.f, s / n / 6000) - nivelHabla) * .5f;
    } else if (fin || millis() - ultimo > 1500) {          // terminó, o la Mac dejó de mandar
      memset(m, 0, sizeof m); for (int i = 0; i < 12; i++) bocinaToca(m, 160);
      bocina(false); suena = fin = false; nivelHabla = 0; fue = va; va = {}; termino = true; continue;
    } else { memset(m, 0, sizeof m); n = 160; va.huecos++; }            // se atrasó la red: silencio, no ruido
    bocinaToca(m, n);
  }
}
bool vozInicia() { b = (uint8_t *)ps_malloc(700); o = (int16_t *)ps_malloc(2800); if (!b || !o) return false; cola = xStreamBufferCreateWithCaps(CABE, 1, MALLOC_CAP_SPIRAM); return cola && xTaskCreatePinnedToCore(tareaVoz, "voz", 3072, nullptr, 3, nullptr, 0) == pdPASS; }
