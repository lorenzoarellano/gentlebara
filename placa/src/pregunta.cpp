#pragma GCC optimize("O3")
#include "pregunta.h"
#include "agentes.h"
enum Fase { CARGA, LEE, CONFIRMA, ENVIA, HECHO, NO_ESTA };
constexpr int MAXO = 12, CABEZA = 56, LETRA = 28; constexpr uint16_t MENTA = rgb(0xB4E7C7), FONDO = rgb(0x2A1523);
char claveQ[12]; int elegida;
static Fase fase; static uint32_t desde, pedida; static bool botones; static int nO; static float rollo, impulso;
static char quien[64], cuerpo[3000], op[MAXO][420]; static int lineasC, altoO[MAXO];
static char cClave[12], cQuien[64], cCuerpo[3000]; static int cN, cHay; static bool cBotones;     // la que va llegando

static void pasa(Fase f) { fase = f; desde = millis(); }
void preguntaAbre() { pasa(CARGA); claveQ[0] = 0; pedida = 0; rollo = impulso = 0; }
float preguntaRollo() { return rollo; }
bool preguntaLista() { return fase == LEE; }
static void completa() {
  strcpy(claveQ, cClave); strcpy(quien, cQuien); strcpy(cuerpo, cCuerpo); nO = cN; botones = cBotones; rollo = impulso = 0;
  lineasC = textoLineas(F22, cuerpo, 0, LETRA, 0, 304, 200, false);
  for (int i = 0; i < nO; i++) altoO[i] = textoLineas(F22, op[i], 0, LETRA, 0, 276, 20, false) * LETRA + 30;
  pasa(LEE);
}
bool preguntaMensaje(char tipo, char *r) {
  int k = 0;
  if (tipo == 'Q') {                                    // Q - ya no está   ·   Q = recibida   ·   Q clave botones cuántas quién<tab>texto
    if (r[0] == '-') { if (fase < HECHO) pasa(NO_ESTA); return true; }
    if (r[0] == '=') { if (fase == ENVIA) pasa(HECHO); return true; }
    char c[12]; int b, n; if (sscanf(r, "%11s %d %d %n", c, &b, &n, &k) < 3 || !k || n < 0 || n > MAXO) return true;
    if (fase != CARGA && !strcmp(c, claveQ)) return true;                    // es la que ya se ve
    if (fase >= HECHO) return true;
    char *t = strchr(r + k, '\t'); if (!t) return true;
    *t = 0; pasa(CARGA); strcpy(cClave, c); cBotones = b; cN = n; cHay = 0; strlcpy(cQuien, r + k, sizeof cQuien); strlcpy(cCuerpo, t + 1, sizeof cCuerpo);
    if (!n) completa();
  } else if (tipo == 'O') {                             // O clave i texto: en orden, o no se muestra nada
    char c[12]; int i; if (sscanf(r, "%11s %d %n", c, &i, &k) < 2 || !k || fase != CARGA || strcmp(c, cClave) || i != cHay || i >= cN) return true;
    strlcpy(op[i], r + k, sizeof op[i]); if (++cHay == cN) completa();
  } else return false;
  return true;
}
bool preguntaPide(uint32_t ms) { if (fase != CARGA || (pedida && ms - pedida < 3000)) return false; pedida = ms; return true; }
void preguntaFalla() { if (fase == ENVIA) { preguntaAbre(); } }
bool preguntaTermino(uint32_t ms) {
  if (fase == ENVIA && ms - desde > 14000) preguntaAbre();                   // sin noticias: vuelve a preguntar cómo está
  return (fase == HECHO && ms - desde > 1700) || (fase == NO_ESTA && ms - desde > 2200);
}
static int opcionY(int i) { int y = CABEZA + 116 + lineasC * LETRA + 18 - (int)rollo; for (int j = 0; j < i; j++) y += altoO[j] + 12; return y; }
static float fondo() { return max(0.f, opcionY(nO) + rollo + (botones ? 0 : 74) - (AL - 26)); }
void preguntaRueda(float r) { float m = fondo(); rollo = r < 0 ? r / 3 : r > m ? m + (r - m) / 3 : r; impulso = 0; }
void preguntaSuelta(float v) { impulso = v; }
bool preguntaToca(int x, int y) {
  if (fase == LEE && botones && y >= CABEZA) { for (int i = 0; i < nO; i++) { int o = opcionY(i); if (y >= o && y < o + altoO[i]) { elegida = i; pasa(CONFIRMA); break; } } }
  else if (fase == CONFIRMA && millis() - desde > 700 && y > 320) {          // la espera evita confirmar con un doble toque
    if (x < 184) { pasa(LEE); return false; }
    pasa(ENVIA); return true;
  }
  return false;
}
static void centro(uint32_t ms, const Tira &t, const char *a, const char *b, uint16_t c) {
  tira(t, ms / 95 % 12, 180, 226, false); rectangulo(64, 224, 240, 6, 3, CREMA); textoCentrado(F28, a, 250, c); textoDosLineas(F22, b, 292, LETRA, SUAVE, 300);
}
void preguntaDibuja(uint32_t ms, float dt, bool dedo) {
  limpia(0, AL);
  if (fase == CARGA) return centro(ms, T_G_TE_NECESITA, "Un momento", nAg < 0 ? "Espero a Gentle Shell" : "Traigo la pregunta", CREMA);
  if (fase == ENVIA) return centro(ms, T_G_LISTA, "Enviando", quien, CREMA);
  if (fase == HECHO) return centro(ms, T_G_TERMINO, "Respuesta enviada", quien, MENTA);
  if (fase == NO_ESTA) return centro(ms, T_G_LISTA, "Ya no hace falta", "Esa pregunta ya se contestó o cambió", CREMA);
  if (fase == CONFIRMA) {
    const int n = textoLineas(F22, op[elegida], 0, LETRA, 0, 300, 20, false); textoCentrado(F28, "¿Contesto esto?", 22, CREMA);
    if (n <= 3) { tira(T_G_TE_NECESITA, ms / 95 % 12, 180, 214, false); rectangulo(64, 212, 240, 6, 3, CREMA); }
    textoLineas(F22, op[elegida], n <= 3 ? 232 + (3 - n) * 14 : 66, LETRA, ACENTO, 300, n <= 3 ? 3 : 9, true);
    const bool ya = ms - desde > 700; boton(B_NO, 72, 334, false); boton(B_SI, 196, 334, !ya); return;
  }
  if (!dedo) {                                          // inercia y rebote, como en Tus canciones
    if (fabsf(impulso) > 8) { rollo += impulso * dt; impulso *= expf(-4 * dt); }
    float q = constrain(rollo, 0.f, fondo()); if (fabsf(q - rollo) > .5f) { rollo += (q - rollo) * min(1.f, dt * 12); impulso *= .8f; } else rollo = q;
  }
  const int y0 = CABEZA - (int)rollo;
  if (y0 + 110 > 0) { tira(T_M_TE_NECESITA, ms / 190 % 6, 182, y0 + 106, false); rectangulo(104, y0 + 104, 160, 5, 2, CREMA); }
  textoLineas(F22, cuerpo, y0 + 122, LETRA, CREMA, 304, 200, true);
  if (botones) for (int i = 0; i < nO; i++) {
    int y = opcionY(i); if (y > AL || y + altoO[i] < 0) continue;
    rectangulo(30, y, 308, altoO[i], 26, FONDO); textoLineas(F22, op[i], y + 14, LETRA, ACENTO, 276, 20, true);
  } else textoDosLineas(F22, "Contéstala en Gentle Shell", opcionY(0) + 8, LETRA, AMBAR, 300);
  limpia(0, CABEZA - 4); char t[90]; snprintf(t, sizeof t, "%s", quien); textoCentrado(F22, t, 22, ACENTO, 290);
  const float m = fondo(); if (m > 0) { int h = max(30, (int)(330 * 330 / (330 + m))); rectangulo(354, 64 + (int)(constrain(rollo / m, 0.f, 1.f) * (320 - h)), 4, h, 2, BORDE); }
}
