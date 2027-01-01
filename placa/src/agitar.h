// Reconoce una sacudida fuerte: varios jalones de ida y vuelta seguidos. Un golpe, una caída en la mesa o inclinarla no cuentan.
#pragma once
#include <stdint.h>
struct Agitar {
  float base[3] = {}, jalon[3] = {}; int vueltas = 0; uint32_t ultimo = 0, reposo = 0; bool puesto = false;
  bool paso(float x, float y, float z, uint32_t ms) {     // aceleración en g, cada 16 ms; true una vez por sacudida
    const float a[3] = {x, y, z}; float d[3], f = 0, p = 0;
    if (!puesto) { puesto = true; for (int i = 0; i < 3; i++) base[i] = a[i]; }
    for (int i = 0; i < 3; i++) { d[i] = a[i] - base[i]; base[i] += d[i] * .03f; f += d[i] * d[i]; p += d[i] * jalon[i]; }
    if (vueltas && ms - ultimo > 270) vueltas = 0;
    const float g2 = x * x + y * y + z * z;               // al girarla, la gravedad solo cambia de lado; al agitarla, el total cambia
    if (f < FUERZA * FUERZA || (g2 > .5f && g2 < 1.7f) || (int32_t)(ms - reposo) < 0) return false;
    if (vueltas && p > 0) { ultimo = ms; return false; }  // sigue el mismo jalón
    if (vueltas && ms - ultimo < 30) return false;        // rebote de un golpe
    for (int i = 0; i < 3; i++) jalon[i] = d[i];
    ultimo = ms; if (++vueltas < JALONES) return false;
    vueltas = 0; reposo = ms + 1500; return true;
  }
  static constexpr float FUERZA = .9f; static constexpr int JALONES = 4;
};
