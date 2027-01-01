// El menú principal: un planeta que gira; cada herramienta es un lugar.
#pragma once
#include "pantalla.h"
constexpr int LUGARES = 5;                              // para sumar otro: súbelo y agrega su dibujo en lugar()
struct Mundo { bool tocando; float bpm; const float *nivel; const char *estado[LUGARES]; int uso; bool alerta; };   // uso: % del plan, -1 sin dato
extern const char *const NOMBRE[LUGARES];
extern const uint16_t TINTE[LUGARES];
void planetaAgarra(int x);
void planetaArrastra(int x);
void planetaSuelta();
int planetaActual();                                    // qué lugar está al frente
bool planetaPaso(float dt);                             // avanza la física; true si se está moviendo
void planetaDibuja(const Mundo &m, uint32_t ms, bool completo);   // completo: también los letreros
bool planetaInicia();
void planetaOrienta();                                  // después de girar la pantalla
extern int LETRERO, SUELO;                              // SUELO: la punta del planeta;                            // debajo de esta fila solo hay letras
void lugar(int i, float x, float y, float ang, float esc, const Mundo &m, uint32_t ms);
