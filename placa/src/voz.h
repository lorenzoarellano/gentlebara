// La bocina: la Mac manda la voz ya hecha y aquí solo se junta un poco y se toca.
#pragma once
#include <Arduino.h>
bool vozInicia();
void vozAbre();                     // empieza una frase: sin esto, lo que llegue se ignora
void vozLlega(const char *b64);     // un pedazo: 16 kHz, un canal, comprimido (IMA ADPCM) y en base64. Cada uno se entiende solo: si uno falta, los demás suenan bien
void vozFin();                      // ya llegó todo: al terminar de sonar, se apaga la bocina
void vozCalla();                    // silencio inmediato
bool vozSuena(), vozAbierta();      // sonando; o por sonar
struct CuentaVoz { uint32_t bytes, huecos, malos, llenos; };
bool vozTermino(CuentaVoz &c);      // true una vez, al acabar de sonar: cómo le fue
extern volatile float nivelHabla;   // 0-1, qué tan fuerte va: para mover a la capibara
