// Tutorial de la primera vez: la capibara pide un gesto y espera a que lo hagas.
#pragma once
#include "planeta.h"
enum Leccion { L_HOLA, L_BAJA, L_TOCA, L_HABLA, L_VUELVE, L_AGITA, L_FIN, LECCIONES };
struct Practica { int leccion; bool bien, dedo, mac, sensor; float sostiene; uint32_t ms; };      // sostiene: 0-1, cuánto lleva el dedo al hablar; sensor: puede sentir que la agitan
void tutorialDibuja(const Practica &p, const Mundo &m, float dt);
bool tutorialBoton(int x, int y);                       // Empezar o Listo
bool tutorialSaltar(int x, int y);
