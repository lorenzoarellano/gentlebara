#include "tutorial.h"
constexpr uint16_t MENTA = rgb(0xB4E7C7), AZUL = rgb(0x8FC8FF), VIOLETA = rgb(0xB98CF0), TINTA = rgb(0x1A0D15);
static const struct { const char *titulo, *detalle, *bien; uint16_t c; } DICE[LECCIONES] = {
  {"Hola, soy Gentlebara", "Te enseño en 30 segundos", "", ACENTO},
  {"Desliza hacia abajo", "Ahí están mis controles", "", ACENTO},      // el festejo sale sobre la cortina
  {"Toca para entrar", "A los lados hay más lugares", "¡Muy bien! Así se entra", AMBAR},
  {"Mantén el dedo y habla", "Es práctica, no envío nada", "¡Te escuché!", MENTA},
  {"Desliza a la derecha", "Así regresas de un lugar", "¡Así se regresa!", AZUL},
  {"¿Te perdiste? Agítame", "Siempre vuelves al reloj", "¡De vuelta a casa!", VIOLETA},
  {"¡Ya sabes usarme!", "", "", MENTA}};
static int botonY() { return AP ? 264 : 318; }
static int saltarY() { return AL - 42; }
bool tutorialBoton(int x, int y) { return abs(x - AN / 2) < 116 && y > botonY() - 12 && y < saltarY() - 4; }
bool tutorialSaltar(int x, int y) { return abs(x - AN / 2) < 90 && y >= saltarY() - 4; }

static void dedo(float x, float y, float alfa, float anillo, uint16_t c) { punto(x, y, 27 + anillo, c, alfa * .22f); punto(x, y, 26, CREMA, alfa * .85f); }
void tutorialDibuja(const Practica &p, const Mundo &m, float dt) {
  const auto &t = DICE[p.leccion]; const float s = p.ms / 1000.f; const int l = p.leccion, cx = AN / 2, piso = AP ? 312 : 380; const bool orilla = l == L_HOLA || l == L_FIN;
  auto parte = [](float a) { return a - floorf(a); };
  if (l == L_TOCA) { planetaPaso(dt); planetaDibuja(m, p.ms, true); rectangulo(cx - 86, AL - 40, 172, 28, 14, rgb(0x140C11)); }
  else {
    limpia(0, AL); const int k = (int)(s * 9) % 12, pie = orilla ? AP ? 246 : 292 : piso;
    float mueve = 0; if (l == L_AGITA && !p.bien) { const float q = parte(s / 1.8f); if (q < .45f) mueve = 13 * sinf(q * 62); }
    rectangulo(cx - 126 + mueve * .5f, pie, 252, 5, 2, CREMA);
    if (l == L_HABLA && p.sostiene > 0) rectangulo(cx - 126, pie, max(5, (int)(252 * p.sostiene)), 5, 2, MENTA);
    const Tira &c = l == L_FIN ? T_G_TERMINO : l == L_HOLA ? T_G_LISTA : l == L_HABLA ? T_R_TE_ESCUCHA : T_R_LISTA;
    tira(c, k, cx + mueve, pie + 1, false);
  }
  // ---- en qué paso va
  if (!orilla) {
    const int n = p.sensor ? 5 : 4, w = n * 17 + 19; int x = cx - w / 2;
    for (int i = 1; i <= n; i++) { const int a = i == l ? 28 : 9; rectangulo(x, AP && l == L_TOCA ? 16 : 22, a, 9, 4, i == l ? t.c : i < l ? SUAVE : rgb(0x4A3A43)); x += a + 8; }
  }
  // ---- el dedo enseña el gesto hasta que pones el tuyo
  if (!p.bien && !p.dedo) {
    const float q = parte(s / 2.2f), a = min(1.f, min(q * 6, (1 - q) * 5)), r = constrain((q - .12f) / .62f, 0.f, 1.f), e = r * r * (3 - 2 * r), y0 = AP ? 130 : 160;
    if (l == L_BAJA) dedo(cx, y0 + e * 150, a, 8, t.c);
    else if (l == L_VUELVE) dedo(70 + e * (AN - 140), AP ? 216 : 262, a, 8, t.c);
    else if (l == L_HABLA) dedo(cx, AP ? 240 : 300, a, 8 + e * 40, t.c);
    else if (l == L_TOCA) dedo(cx + 62, SUELO - 56, a * (q < .7f ? 1 : .5f), 8 + 14 * fabsf(sinf(q * PI)), t.c);
  }
  // ---- las palabras
  const int yt = orilla ? AP ? 30 : 50 : AP && l == L_TOCA ? 28 : 42;      // acostada, el planeta queda más alto
  if (!p.bien || l == L_BAJA) textoCentrado(F30, t.titulo, yt, CREMA, AN - 30);
  if (l == L_FIN) textoDosLineas(F22, p.mac ? "Tu Mac está lista" : AP ? "Falta conectar tu Mac: ve a GitHub" : "Falta conectar tu Mac: sigue los pasos en GitHub", yt + 40, 26, p.mac ? MENTA : AMBAR, AN - 60);
  else if (!p.bien) textoCentrado(F22, l == L_HABLA && p.sostiene >= 1 ? "Ahora suéltalo" : t.detalle, yt + (AP && l == L_TOCA ? 33 : 38), SUAVE, AN - 40);
  if (orilla) { const int y = botonY(); rectangulo(cx - 100, y, 200, 54, 27, t.c); textoCentrado(F28, l == L_HOLA ? "Empezar" : "Listo", y + 9, TINTA); }
  if (l != L_FIN) textoCentrado(F22, "Saltar", saltarY(), SUAVE);
  if (p.bien && t.bien[0]) { rectangulo(cx - 160, 22, 320, 58, 29, MENTA); rectangulo(cx - 158, 24, 316, 54, 27, rgb(0x10251A)); punto(cx - 132, 51, 7, MENTA, 1); columna(cx + 12); textoCentrado(F22, t.bien, 38, CREMA, 270); columna(); }
}
