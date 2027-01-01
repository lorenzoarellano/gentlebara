#pragma GCC optimize("O3")
#include "voz.h"
#include "agentes.h"
#include "planeta.h"
Agente ag[8]; int nAg = -1, sel; Radio radio; char dicho[400], para[64];
int usoMax = -1; char gastoHoy[24], tokensHoy[32];
static Agente nuevo[8]; static uint32_t desdeRadio; static float pos;
static struct { char usd[24], tok[32], fuera[56]; } per[3]; static int cual; static uint8_t v7[7], v30[30]; static char dias[8];
static struct { int pct; char n[24], cuando[24]; } lim[2]; static int nLim; static float alza;
constexpr uint16_t ROJO = rgb(0xF27A7A), MENTA = rgb(0xB4E7C7), TARJETA = rgb(0x2C1B10), OSCURO = rgb(0x24303A);
static const Tira *const G[] = {&T_G_LISTA, &T_G_TRABAJA, &T_G_TE_NECESITA, &T_G_TERMINO, &T_G_FALLO, &T_G_DUERME};
static const Tira *const M[] = {&T_M_LISTA, &T_M_TRABAJA, &T_M_TE_NECESITA, &T_M_TERMINO, &T_M_FALLO, &T_M_DUERME};
static const Tira *const C[] = {&T_C_LISTA, &T_C_TRABAJA, &T_C_LISTA, &T_C_TERMINO, &T_C_FALLO, &T_C_LISTA};
static int est(char c) { static const char E[] = "ltnfxd"; auto p = strchr(E, c); return c && p ? p - E : 0; }
static uint16_t color(char c) { const uint16_t K[] = {SUAVE, AMBAR, ACENTO, MENTA, ROJO, SUAVE}; return K[est(c)]; }

static char *parte(char *&r) { char *a = r, *t = strchr(r, '\t'); if (t) { *t = 0; r = t + 1; } else r += strlen(r); return a; }
static void hexa(const char *s, uint8_t *d, int n) { for (int i = 0; i < n && s[0] && s[1]; i++, s += 2) { char h[3] = {s[0], s[1], 0}; d[i] = strtol(h, nullptr, 16); } }
bool agentesMensaje(char tipo, char *r) {
  int i, k = 0;
  if (tipo == 'g') {                                    // g i estado crías id nombre<tab>línea<tab>detalle
    char e, c[8], d[24]; if (sscanf(r, "%d %c %7s %23s %n", &i, &e, c, d, &k) < 4 || !k || i < 0 || i > 7) return true;
    Agente &a = nuevo[i]; r += k; a.est = e; strlcpy(a.id, d, sizeof a.id); strlcpy(a.crias, c[0] == '-' ? "" : c, sizeof a.crias);
    strlcpy(a.nombre, parte(r), sizeof a.nombre); strlcpy(a.linea, parte(r), sizeof a.linea); strlcpy(a.detalle, parte(r), sizeof a.detalle);
  } else if (tipo == 'G') {                             // G cuántos: ya están todos, se muestran de una vez
    char id[24] = ""; if (nAg > 0) strlcpy(id, ag[sel].id, sizeof id);
    nAg = constrain(atoi(r), -1, 8); memcpy(ag, nuevo, sizeof ag); int s = min(sel, max(0, nAg - 1));
    for (int j = 0; j < nAg; j++) if (!strcmp(id, ag[j].id)) s = j;
    if (s != sel) { pos += s - sel; sel = s; }
  } else if (tipo == 'B') {                             // B estado texto: avance del walkie-talkie
    if (sscanf(r, "%d %n", &i, &k) < 1 || i < 0 || i > 3) return true;
    radio = i == 0 ? R_LISTO : i == 1 ? R_CONFIRMA : i == 2 ? R_ESPERA : R_RESPONDE; desdeRadio = millis(); strlcpy(dicho, k ? r + k : "", sizeof dicho);
  } else if (tipo == 'U') {                             // U periodo costo<tab>tokens<tab>nota
    if (sscanf(r, "%d %n", &i, &k) < 1 || !k || i < 0 || i > 2) return true;
    r += k; strlcpy(per[i].usd, parte(r), 24); strlcpy(per[i].tok, parte(r), 32); strlcpy(per[i].fuera, parte(r), 56);
    if (!i) { strlcpy(gastoHoy, per[0].usd, sizeof gastoHoy); strlcpy(tokensHoy, per[0].tok, sizeof tokensHoy); }
  } else if (tipo == 'V') { if (r[0] == '0') { hexa(r + 2, v7, 7); if (strlen(r) >= 24) strlcpy(dias, r + 17, 8); } else hexa(r + 2, v30, 30); }
  else if (tipo == 'W') {                               // W i porcentaje nombre<tab>cuándo   ·   W cuántos
    int p, q = sscanf(r, "%d %d %n", &i, &p, &k);
    if (q < 2) { nLim = constrain(atoi(r), 0, 2); usoMax = -1; for (int j = 0; j < nLim; j++) usoMax = max(usoMax, lim[j].pct); }
    else if (i >= 0 && i < 2) { r += k; lim[i].pct = p; strlcpy(lim[i].n, parte(r), 24); strlcpy(lim[i].cuando, parte(r), 24); }
  } else return false;
  return true;
}
void agentesEntra() { for (int i = nAg - 1; i >= 0; i--) if (ag[i].est == 'n') sel = i; pos = sel; alza = 0; }
int agentesCuenta(char e) { int n = 0; for (int i = 0; i < nAg; i++) n += ag[i].est == e; return n; }
bool manadaToca(int x, int y) {
  if (nAg <= 0) return false;
  if (y < 212 && x < AN / 2 - 62) { if (sel > 0) sel--; return false; }
  if (y < 212 && x > AN / 2 + 62) { if (sel < nAg - 1) sel++; return false; }
  return true;
}
void gastoToca(int x, int y) { cual = y < 60 ? constrain((x - AN / 2 + 160) * 3 / 320, 0, 2) : (cual + 1) % 3; alza = 0; }

static void nadie(uint32_t ms, uint16_t c) {
  tira(T_G_DUERME, ms / 180 % 12, AN / 2 - 4, AP ? 196 : 216, false); rectangulo(AN / 2 - 120, AP ? 194 : 214, 240, 6, 3, CREMA);
  textoCentrado(F28, nAg < 0 ? "Sin Gentle Shell" : "Nadie por aquí", AP ? 212 : 240, CREMA);
  textoDosLineas(F22, nAg < 0 ? "Ábrelo en tu Mac y tu manada aparece sola" : "Abre un agente en Gentle Shell y aparece solo", AP ? 252 : 282, AP ? 27 : 30, SUAVE, AN - 78);
  textoCentrado(F22, "Desliza a la derecha", AP ? 314 : 382, c);
}
void manadaDibuja(uint32_t ms, float dt) {
  limpia(0, AL); char ti[24] = "La manada"; if (nAg > 1) snprintf(ti, sizeof ti, "Agente %d de %d", sel + 1, nAg);
  textoCentrado(F28, ti, 18, CREMA); if (nAg <= 0) return nadie(ms, TINTE[1]);
  pos += (sel - pos) * min(1.f, dt * 11); const int q = ms / 95;
  const int piso = AP ? 200 : 208;
  for (int lado = 1; lado >= 0; lado--) for (int i = 0; i < nAg; i++) {       // el del centro queda encima
    float d = i - pos; if (fabsf(d) > 2.3f || (fabsf(d) < .5f) == (lado == 1)) continue;
    int e = est(ag[i].est), x = AN / 2 - 4 + d * 119; if (lado) tira(*M[e], (q / 2 + i) % 6, x, piso, false); else tira(*G[e], (q + i * 4) % 12, x, piso, false);
  }
  rectangulo(20, piso - 2, AN - 40, 6, 3, CREMA);
  const Agente &a = ag[sel]; const uint16_t c = color(a.est);
  const int n = strlen(a.crias), cy = AP ? 218 : 224, cw = !AP ? 320 : n ? 270 : 400;      // acostada: las crías van a un lado de la tarjeta
  rectangulo(24, cy, cw, 122, 28, TARJETA); columna(24 + cw / 2); textoCentrado(F28, a.nombre, cy + 6, AMBAR, cw - 36); textoCentrado(F22, a.linea, cy + 39, c, cw - 30);
  textoDosLineas(F22, a.detalle, cy + 65, 25, CREMA, cw - 30); columna();
  for (int i = 0; i < n; i++) {
    int x = AP ? 364 + (i - (n - 1) / 2.f) * 40 : 180 + (i - (n - 1) / 2.f) * 92, e = est(a.crias[i]); tira(*C[e], (q / 2 + i * 2) % 6, x, AP ? 336 : 426, false);
    if (e == 2) punto(x + 26, (AP ? 268 : 358) + 3 * sinf(ms * .006f), 6, ACENTO, 1);
  }
  if (n) rectangulo(AP ? 304 : 60, AP ? 334 : 424, AP ? 120 : 248, 5, 3, CREMA); else if (!AP) textoDosLineas(F22, a.est == 'n' ? "Toca la tarjeta para contestarle" : nAg > 1 ? "Toca la tarjeta para hablarle o desliza para ver otro" : "Toca la tarjeta para hablarle", 366, 28, SUAVE, 290);
}
void radioDibuja(uint32_t ms, float voz, const char *oido, const char *aviso) {
  const uint16_t c = TINTE[2]; const float t = ms / 1000.f; const int q = ms / 90 % 12; const bool on = radio == R_HABLA; limpia(0, AL);
  static uint32_t otro; if (radio != R_PROCESA) otro = ms; else if (ms - otro > 20000) radio = R_LISTO;   // la Mac no contestó
  if (nAg <= 0) { textoCentrado(F28, "Walkie-talkie", 18, CREMA); return nadie(ms, c); }
  char p[90]; snprintf(p, sizeof p, "Para: %s", radio == R_LISTO ? ag[sel].nombre : para); textoCentrado(F22, p, 20, c, 300);
  // de pie: la capibara arriba y las letras abajo; acostada: la capibara a la izquierda y las letras a la derecha
  const int gx = AP ? 118 : 174, piso = AP ? 296 : 246, ox = gx + 10, oy = piso - 96, w = AP ? 206 : 312, cabe = AP ? 8 : 5;
  if (radio == R_RESPONDE && textoLineas(F22, dicho, 0, 28, 0, w, cabe + 1, false) > cabe) {      // respuestas largas: solo letras
    textoLineas(F22, dicho, 58, 28, CREMA, AN - 56, AP ? 9 : 12, true); textoCentrado(F22, "Toca para seguir", AL - 44, c); return;
  }
  for (int i = 0; i < 3; i++) {                         // círculos de puntos que salen de la capibara
    float f = t * (on ? .8f : .25f) + i / 3.f; f -= floorf(f);
    for (int k = 0; k < 26; k++) { float a = k * TWO_PI / 26 + i * .12f + t * .1f, x = ox + cosf(a) * (70 + f * 100); int y = oy + sinf(a) * (70 + f * 100); if (y < piso - 6 && y > 54 && x > 12 && (!AP || x < 236)) punto(x, y, on ? 2.4f + voz * 3 : 2, c, (1 - f) * (on ? .95f : .45f)); }
  }
  static int boca; static uint32_t tBoca; const bool dice = radio == R_RESPONDE && vozSuena();      // hablando en voz alta, la boca se mueve solo cuando suena
  if (!dice) boca = q; else if (ms - tBoca > 80) { tBoca = ms; if (nivelHabla > .1f) boca = (boca + 1) % 12; }
  tira(on ? T_R_TE_ESCUCHA : radio == R_RESPONDE ? T_R_HABLA : T_R_LISTA, boca, gx, piso, false); rectangulo(AP ? 24 : 64, piso - 2, AP ? 196 : 240, 6, 3, CREMA);
  columna(AP ? 329 : 184); struct Regresa { ~Regresa() { columna(); } } regresa;
  if (radio == R_RESPONDE) { const int n = textoLineas(F22, dicho, 0, 28, 0, w, cabe, false); textoLineas(F22, dicho, (AP ? 72 : 264) + (cabe - n) * 14, 28, CREMA, w, cabe, true); return; }
  const char *T[] = {"Mantén el dedo y habla", "Te escucho", "Un momento", "¿Lo envío?", "Mensaje entregado"};
  const int y1 = AP ? 84 : 262, e = AP && radio == R_ESPERA ? 16 : 0, y2 = AP ? 150 - e / 4 : 298, yb = AP ? 284 - e - 8 * (e > 0) : 372, yp = AP ? 308 - e : 402, lineas = AP ? e ? 3 : 4 : 2;
  if (radio == R_LISTO && aviso) textoLineas(F22, aviso, y1 + 8, 28, AMBAR, w, 4, true); else if (AP) textoDosLineas(F28, T[radio], y1, 32, on ? c : CREMA, w); else textoCentrado(F28, T[radio], y1, on ? c : CREMA, 330);
  if (radio != R_LISTO) textoLineas(F22, on || radio == R_PROCESA ? oido : dicho, y2, 27, on || radio == R_PROCESA ? CREMA : SUAVE, w, lineas, true);
  const int bx = AP ? 329 : 184, bw = AP ? 190 : 240;
  if (radio == R_CONFIRMA) { float f = constrain(1 - (ms - desdeRadio) / 4000.f, 0.f, 1.f); rectangulo(bx - bw / 2, yb - 2, bw, 10, 5, OSCURO); if (f > .05f) rectangulo(bx - bw / 2, yb - 2, bw * f, 10, 5, c); textoCentrado(F22, "Toca para cancelar", yp - 8, c, w); }
  else if (radio == R_ESPERA || radio == R_PROCESA) { for (int i = 0; i < 3; i++) rectangulo(bx - 38 + i * 30, yb - 4, 16, 16, 8, c, .6f + .4f * sinf(ms * .0045f - i * .9f)); if (radio == R_ESPERA) { if (AP) textoDosLineas(F22, "Te aviso cuando conteste", yp - 4, 26, SUAVE, w); else textoCentrado(F22, "Te aviso cuando conteste", yp - 6, SUAVE); } }
  else {
    const int paso = AP ? 8 : 10; for (int i = 0; i < 25; i++) { float h = on ? 6 + 44 * voz * fabsf(sinf(t * 9 + i * 1.7f)) * (.25f + sinf(i / 24.f * PI)) : 6; rectangulo(bx - 12 * paso - 2 + i * paso, yb - (AP ? 24 : 0) - h / 2, 5, max(5.f, h), 2, on ? c : rgb(0x46604F)); }
    const char *p = on ? "Suelta para enviar" : nAg > 1 ? "Toca el nombre y cambia" : "Se escucha solo en tu Mac"; if (AP) textoDosLineas(F22, p, yp - 20, 26, SUAVE, w); else textoCentrado(F22, p, yp, SUAVE);
  }
}
void gastoDibuja(uint32_t ms, float dt) {
  const uint16_t c = TINTE[3]; limpia(0, AL); alza += (1 - alza) * min(1.f, dt * 7);
  static const char *P[] = {"Hoy", "7 días", "30 días"};
  for (int i = 0; i < 3; i++) { int w = anchoTexto(F22, P[i]), x = AN / 2 - 100 + i * 100 - w / 2; if (i == cual) rectangulo(x - 14, 20, w + 28, 34, 17, OSCURO); texto(F22, P[i], x, 22, i == cual ? c : SUAVE); }
  if (!per[0].usd[0]) { textoCentrado(F28, "Haciendo cuentas", 200, CREMA); return; }
  // de pie: todo en una columna; acostada: el gasto a la izquierda, las barras a la derecha y los límites abajo
  if (AP) { columna(122); textoCentrado(F56, per[cual].usd, 56, CREMA, 206); textoCentrado(F22, per[cual].tok, 122, c, 200); textoDosLineas(F22, per[cual].fuera, 148, 25, SUAVE, 196); columna(); }
  else { textoCentrado(F56, per[cual].usd, 56, CREMA); textoCentrado(F22, per[cual].tok, 120, c); textoCentrado(F22, per[cual].fuera, 146, SUAVE, 330); }
  const int n = cual == 2 ? 30 : 7, base = AP ? 170 : 280, bx = AP ? 236 : 32, ancho = AP ? 188 : 208, paso = cual == 2 ? (AP ? 6 : 7) : AP ? 28 : 30, w = cual == 2 ? (AP ? 4 : 5) : 20; const uint8_t *v = cual == 2 ? v30 : v7;
  for (int i = 0; i < n; i++) {
    int h = max(4, (int)(v[i] / 255.f * 88 * alza)), x = bx + i * paso; bool hoy = i == n - 1;
    rectangulo(x, base - h, w, h, min(4, w / 2), cual == 0 && !hoy ? mezcla(NEGRO, c, 13) : c);
    if (cual != 2 && dias[i]) { char l[2] = {dias[i], 0}; texto(F22, l, x + (w - anchoTexto(F22, l)) / 2, base + 4, hoy ? CREMA : SUAVE); }
  }
  if (cual == 2) { texto(F22, "hace 30 días", bx, base + 4, SUAVE); int h = anchoTexto(F22, "hoy"); texto(F22, "hoy", bx + ancho - h, base + 4, CREMA); }
  const bool lleno = usoMax >= 90; if (!AP) tira(lleno ? T_M_TE_NECESITA : agentesCuenta('t') ? T_M_TRABAJA : T_M_LISTA, ms / 190 % 6, 290, base + 2, false);
  rectangulo(AP ? bx - 6 : 24, base, AP ? ancho + 12 : 320, 4, 2, CREMA); const int an = AN - 68;
  if (!nLim) textoDosLineas(F22, "Abre un agente para ver los límites de tu plan", AP ? 250 : 330, 28, SUAVE, AN - 68);
  for (int i = 0; i < nLim; i++) {
    const int y = (AP ? 216 : 314) + i * (AP ? 60 : 56), p = lim[i].pct; const uint16_t k = p >= 90 ? ROJO : p >= 70 ? AMBAR : MENTA; char b[48];
    snprintf(b, sizeof b, "%s %s", lim[i].n, lim[i].cuando); texto(F22, b, 34, y, SUAVE);
    if (p < 0) strcpy(b, "—"); else snprintf(b, sizeof b, "%d %%", p); texto(F22, b, 34 + an - anchoTexto(F22, b), y, p < 0 ? SUAVE : k);
    rectangulo(34, y + 31, an, 10, 5, OSCURO); if (p > 0) rectangulo(34, y + 31, max(10.f, an * min(p, 100) / 100.f * alza), 10, 5, k);
  }
}
