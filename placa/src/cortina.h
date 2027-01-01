// Cortina de controles: congela la pantalla abierta, la difumina y baja encima como un vidrio.
#pragma once
#include "pantalla.h"
bool cortinaInicia();
void cortinaToma();                 // guarda lo que se ve ahora y lo difumina
void cortinaFondo(int y0, int y1);  // pinta esas filas difuminadas, listas para dibujarles piezas encima
void cortinaGuarda(int y0, int y1); // ya dibujadas, esas filas quedan armadas
void cortinaMuestra(int h);         // muestra la cortina armada, h filas abajo; lo demás, la pantalla como estaba
void vidrio(int x, int y, int w, int h, float r, bool prendido);   // una pieza: deja ver lo de atrás o se llena de color
