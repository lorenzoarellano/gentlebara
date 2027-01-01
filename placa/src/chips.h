// Toque, encendido del panel y micrófono.
#pragma once
#include <Arduino.h>
void chipsInicia();                 // I2C y encendido del panel: antes de la pantalla
bool toqueLee(int &x, int &y);      // true mientras hay un dedo
struct Movimiento { float ax, ay, az, gx, gy, gz; };   // en g y en grados por segundo
bool movimientoInicia();
bool movimientoLee(Movimiento &m);
bool relojLee(uint32_t &t);          // hora local guardada en la placa; false si nunca se ajustó
void relojGuarda(uint32_t t);
bool encendidoInicia();              // botón PWR: lo atiende el chip de energía
bool encendidoToque();               // true una vez por cada toque corto
bool microInicia();
void bocina(bool si);                // prende o apaga el amplificador
void bocinaVolumen(int v);           // 0-100
void bocinaToca(const int16_t *mono, int n);   // 16 kHz; espera a que haya lugar
void microSensible(bool si);         // false: para medir la bocina, que está pegada al micrófono
int microLee(int16_t *mono, int n); // muestras de 16 kHz; bloquea hasta tenerlas
