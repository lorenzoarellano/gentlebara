// WiFi: la placa llama a tu Mac por la red de la casa, con TLS y una clave que solo conocen las dos.
// La red, su contraseña y la clave llegan únicamente por el cable (ver herramientas/wifi.py).
#pragma once
#include <Arduino.h>
enum Enlace { SIN_RED, RED_APAGADA, BUSCA_RED, BUSCA_MAC, UNIDA, EN_ESPERA };   // EN_ESPERA: hay cable, el radio descansa
void enlaceInicia();
Enlace enlaceEstado();
const char *enlaceFalla();                     // por qué no se ha podido, para mostrarlo; "" si todo va bien
bool enlaceQuiere();                           // necesita memoria para el radio
bool enlaceQuieto();                           // el radio ya está apagado: su memoria quedó libre
void enlacePermiso(bool si);                   // ya se le hizo lugar
void enlacePrende(bool si);
void enlaceCable(bool hay);                    // hay una Mac atendiendo por USB
void enlaceDescansa(bool si);                  // pantalla apagada: gasta menos y contesta un poco más tarde
void enlaceOrden(char *l);                     // órdenes "$…", solo desde el cable
size_t enlaceLee(uint8_t *b, size_t n);
bool enlaceManda(const void *a, size_t na, const void *b = nullptr, size_t nb = 0);   // completo o nada
