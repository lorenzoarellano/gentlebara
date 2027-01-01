// Dibujo en memoria (PSRAM) y envío a la pantalla.
#pragma once
#include <Arduino.h>
#include "arte.h"
constexpr int PAN = 368, PAL = 448, LADO = 448;       // el cristal; LADO: su lado más largo
extern int AN, AL, giroP; extern bool AP;              // la pantalla como la ves: cambia al girar la placa. giroP 0-3; AP: apaisada (acostada)
void pantallaOrienta(int giro);                       // 0 de pie, 1 orilla derecha abajo, 2 de cabeza, 3 orilla izquierda abajo
void recorteTexto(int x0 = 0, int x1 = 9999);         // las letras solo se pintan entre esas columnas
void columna(int cx = -1);                             // los textos centrados usan esta columna; -1: toda la pantalla
constexpr uint16_t rgb(uint32_t c) { return ((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x1F); }
constexpr uint16_t NEGRO = 0, ACENTO = rgb(0xF095C8), CREMA = rgb(0xF6EFF3), SUAVE = rgb(0xC3AAB7), AMBAR = rgb(0xF2B86D),
                   VINO = rgb(0x3A2230), CIRUELA = rgb(0x1A0D15), BORDE = rgb(0x563040), BLANCO = rgb(0xF8F8F8);

constexpr int FILAS_TODAS = 250, FILAS_RED = 160;      // cuántas filas viven en memoria rápida; el WiFi necesita parte de ella
bool pantallaInicia(int filas);
void pantallaMemoria(int filas);                       // cambia el reparto; hay que volver a dibujar todo
void pantallaBrillo(uint8_t b);
void pantallaPrende(bool si);
void envia(int y0, int y1, bool orilla = false);   // manda esas filas desde el otro núcleo; orilla: también el marco de abajo
const uint16_t *fila(int y);
bool escenaInterna();
void limpia(int y0, int y1);
void borde(float giro, float brillo, int hasta = AL);   // marco degradado que gira, hasta esa fila
void enviaBordeAbajo();                                // manda solo las orillas de la parte de abajo
void pixel(int x, int y, uint16_t c, float alfa); void esperaFila(int y);      // esperaFila: que ya se haya mandado, para poder pintarle encima
void rectangulo(int x, int y, int w, int h, float radio, uint16_t c, float alfa = 1);
void barra(int x, int w, int base, int alto, uint16_t c);
void capibara(int cuadro, int x, int y);
void adorno(const Masc &m, float cx, float cy, float escala, float grados, uint16_t c, float alfa);
void pintaFondo(const uint8_t *indices, const uint16_t *colores, int y0, int y1, int ancho = AN);   // ancho: del dibujo, si es más grande que la pantalla
void tira(const Tira &t, int cuadro, int x, int y, bool espejo);        // x, y: donde pisa
void capsula(float x0, float y0, float x1, float y1, float ancho, uint16_t c);
void poligono(const float *x, const float *y, int n, uint16_t c);
void destello(int x, int y, int tam, uint16_t c, float alfa);
void punto(float x, float y, float r, uint16_t c, float alfa);
void ondas(float x, float y, float ang, float esc, float fase, uint16_t c);
void iris(float x, float y, float r, uint16_t c);                       // r < 0: sin iris
void boton(const Masc &m, int x, int y, bool oprimido);
void neon(const Masc &m, int x, int y, int brillo, float mece = 0, int reflejo = -999);   // suma su luz a lo que hay detrás; mece: la punta se ladea; reflejo: columna que brilla
void sinBorde();                                        // esta pantalla no lleva marco
int anchoTexto(const Fuente &f, const char *s, int n = -1);
void texto(const Fuente &f, const char *s, int x, int y, uint16_t c, int n = -1);
void textoCentrado(const Fuente &f, const char *s, int y, uint16_t c, int maximo = 0);   // corta con …; 0: casi todo el ancho
void textoCorto(const Fuente &f, const char *s, int x, int y, uint16_t c, int maximo);   // a la izquierda, con …
int textoLineas(const Fuente &f, const char *s, int y, int salto, uint16_t c, int maximo, int lineas, bool dibuja);   // cuántas ocupa
void textoDosLineas(const Fuente &f, const char *s, int y, int salto, uint16_t c, int maximo = 0);
uint16_t mezcla(uint16_t fondo, uint16_t c, int a);   // a: 0..32
