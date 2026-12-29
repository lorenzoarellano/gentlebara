// La manada, el walkie-talkie y tu consumo: lo que manda la Mac sobre Gentle Shell y sus tres pantallas.
#pragma once
#include "pantalla.h"
struct Agente { char id[24], nombre[64], linea[48], detalle[160], crias[4], est; };   // est: l t n f x d (ESTADOS)
enum Radio { R_LISTO, R_HABLA, R_PROCESA, R_CONFIRMA, R_ESPERA, R_RESPONDE };
extern Agente ag[8]; extern int nAg, sel; extern Radio radio; extern char dicho[400], para[64];   // nAg < 0: sin Gentle Shell
extern int usoMax; extern char gastoHoy[24], tokensHoy[32];
bool agentesMensaje(char tipo, char *r);        // true si el mensaje era de aquí
void agentesEntra();                            // al abrir La manada: enfoca a quien te necesita
int agentesCuenta(char est);
bool manadaToca(int x, int y);                  // cambia de agente; true si tocaste al del centro
void gastoToca(int x, int y);
void manadaDibuja(uint32_t ms, float dt);
void radioDibuja(uint32_t ms, float voz, const char *oido, const char *aviso);
void gastoDibuja(uint32_t ms, float dt);
