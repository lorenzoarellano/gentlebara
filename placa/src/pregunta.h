// Contestar la pregunta de un agente: leerla completa, elegir y confirmar.
#pragma once
#include "pantalla.h"
extern char claveQ[12]; extern int elegida;        // qué pregunta y qué opción
void preguntaAbre();
void preguntaMide();                                // después de girar la pantalla: vuelve a acomodar los renglones
bool preguntaMensaje(char tipo, char *r);
bool preguntaPide(uint32_t ms);                     // true: hay que pedírsela (otra vez) a la Mac
bool preguntaToca(int x, int y);                    // true: confirmaste, manda la respuesta
void preguntaFalla();
bool preguntaTermino(uint32_t ms);                  // true: ya se puede volver a La manada
float preguntaRollo(); void preguntaRueda(float r); void preguntaSuelta(float v); bool preguntaLista();
void preguntaDibuja(uint32_t ms, float dt, bool dedo);
