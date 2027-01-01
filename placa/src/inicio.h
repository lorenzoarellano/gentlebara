// Portada: un planeta chico con tu capibara y la rosa de Gentle Shell; el cielo gira y un cometa marca los segundos.
#pragma once
#include "pantalla.h"
void inicioReloj();                     // al encender: recupera la hora guardada en la placa
void inicioAjusta(uint32_t local);      // la Mac manda su hora local
bool inicioHora(char *s, size_t n);     // "8:05"; false si aún no hay hora
bool inicioInicia();
void inicioOrienta();                   // después de girar la pantalla
bool inicioInclina(float dt);           // lee el sensor de movimiento; true si el planeta cambió de lugar
void inicioInclinacion(float &derecha, float &abajo);   // la que se está usando, de -1 a 1
void inicioSimula(float derecha, float abajo);   // prueba: inclinación falsa durante 3 s
void inicioDibuja(uint32_t ms, float dt, bool tocando, float bpm, const float *nivel, bool todo);   // todo: también de CORTE_I para abajo
extern int CORTE_I;                     // debajo casi nada se mueve: se manda uno de cada tres cuadros
