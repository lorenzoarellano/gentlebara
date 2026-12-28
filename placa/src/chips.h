// Toque, encendido del panel y micrófono.
#pragma once
#include <Arduino.h>
void chipsInicia();                 // I2C y encendido del panel: antes de la pantalla
bool toqueLee(int &x, int &y);      // true mientras hay un dedo
bool microInicia();
int microLee(int16_t *mono, int n); // muestras de 16 kHz; bloquea hasta tenerlas
