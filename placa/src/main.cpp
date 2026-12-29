// Gentlebara: tu capibara controla la música de la Mac desde la pantalla.
// La Mac (puente/) manda el estado y el espectro por USB; la placa manda toques y voz.
#include <Arduino.h>
#include <Preferences.h>
#include <mbedtls/base64.h>
#include "chips.h"
#include "pantalla.h"
#include "planeta.h"
#include "agentes.h"
#include "pregunta.h"

enum Modo { REPRODUCTOR, ESCUCHA, COMPONE, LISTA, CALIBRA, PLANETA, PRONTO, MANADA, RADIO, GASTO, PREGUNTA };
static const Modo PUERTA[LUGARES] = {REPRODUCTOR, MANADA, RADIO, GASTO, PRONTO};   // adónde lleva cada lugar
static Modo modo = PLANETA;
static bool conectado, tocando, sucio = true; static int oprimido = -1;
static int volumen = 35; static float bpm = 90;
static char titulo[128] = "Gentlebara", info[96] = "", oido[256] = "", aviso[96] = "", alerta[96] = "";
static float meta[20], nivel[20];
static uint32_t ultimoMac, inicioModo, inicioAnim, volHasta, avisoHasta, alertaHasta, ultimoUso;
static volatile bool grabando; static volatile float nivelVoz;
static SemaphoreHandle_t puerto;

static void manda(const char *f, ...) {
  char b[160]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
  xSemaphoreTake(puerto, portMAX_DELAY); Serial.println(b); xSemaphoreGive(puerto);
}
static void cambia(Modo m) { if (m != modo) { if (m == MANADA) agentesEntra(); if (m == GASTO) gastoToca(24, 0); if (m == PREGUNTA) preguntaAbre(); if (modo == PREGUNTA) manda("deja"); modo = m; oprimido = -1; inicioModo = inicioAnim = millis(); } sucio = true; }

// ---- viaje entre el planeta y las herramientas: el iris se cierra sobre una y se abre en la otra
static int destino = -1, cual_ = 0; static float cierre = 1; static uint16_t tinteViaje = ACENTO;
static void viaja(Modo m) { if (destino < 0 && m != modo) { destino = m; cierre = 1; tinteViaje = TINTE[cual_]; } }
static void pasoViaje(float dt) {
  if (destino < 0) return;
  float antes = cierre; cierre -= min(dt, .05f) * 3.4f; sucio = true;
  if (antes > 0 && cierre <= 0) cambia((Modo)destino);
  if (cierre <= -1) { destino = -1; iris(0, 0, -1, 0); return; }
  bool p = modo == PLANETA; iris(p ? 246 : 184, p ? 230 : 224, powf(fabsf(cierre), 1.6f) * 400, tinteViaje);
}

static bool hayPantalla, hayMicro;
static int pruebaX, pruebaY, pruebaX2, pruebaY2, pruebaMs; static volatile uint32_t pruebaIni;   // toque simulado, para probar sin dedo
static void captura() {                                // diagnóstico: manda la imagen por USB
  static uint8_t b[1000]; size_t t;
  xSemaphoreTake(puerto, portMAX_DELAY);
  for (int y = 0; y < AL; y++) { mbedtls_base64_encode(b, sizeof b, &t, (const uint8_t *)fila(y), AN * 2); Serial.printf("I %d ", y); Serial.write(b, t); Serial.print('\n'); }
  xSemaphoreGive(puerto);
}

// ---- canciones pedidas (las manda la Mac)
struct Cancion { char n[80], i[48]; };
static Cancion *lista; static int nLista, actual = -1; constexpr int MAXL = 40, FILA = 84, CAB = 74;
static float rollo, impulso, entra;

// ---- calibración: el sensor reporta el dedo recorrido; con 4 puntos se corrige para siempre
static Preferences memo; static float calX = 1 / 1.22f, calX0 = 184 - 184 / 1.22f, calY = 1 / 1.28f, calY0 = 220 - 224 / 1.28f;
static const int16_t PUNTO[4][2] = {{84, 100}, {284, 100}, {284, 348}, {84, 348}};
static int paso; static float mx[4], my[4];
static void calibra(int x, int y) {
  mx[paso] = x; my[paso] = y; manda("calibra %d: %d %d", paso, x, y); sucio = true;
  if (++paso < 4) return;
  float iz = (mx[0] + mx[3]) / 2, de = (mx[1] + mx[2]) / 2, ar = (my[0] + my[1]) / 2, ab = (my[2] + my[3]) / 2;
  float a = 200 / (de - iz), b = 248 / (ab - ar);
  bool bien = a > .6f && a < 1.4f && b > .6f && b < 1.4f && fabsf(mx[0] - mx[3]) < 45 && fabsf(mx[1] - mx[2]) < 45 && fabsf(my[0] - my[1]) < 45 && fabsf(my[2] - my[3]) < 45;
  manda("calibracion %s %.3f %.3f", bien ? "lista" : "repetir", a, b);
  paso = 0; if (!bien) return;
  calX = a; calX0 = 84 - iz * a; calY = b; calY0 = 100 - ar * b;
  float v[4] = {calX, calX0, calY, calY0}; memo.putBytes("toque", v, sizeof v);
  cambia(PLANETA);
}

// ---- mensajes de la Mac
static void copia(char *d, size_t n, const char *s) {
  if (strncmp(d, s, n - 1)) { strlcpy(d, s, n); sucio = true; }
}
static void mensaje(char *l) {
  char *r = l[1] == ' ' ? l + 2 : l + 1;
  if (!conectado) { conectado = true; sucio = true; inicioAnim = millis(); }
  ultimoMac = millis();
  if (l[0] == 'P') { captura(); return; }
  if (l[0] == 'Z') { pruebaX2 = pruebaY2 = 0; pruebaMs = 300; sscanf(l + 1, "%d %d %d %d %d", &pruebaX, &pruebaY, &pruebaX2, &pruebaMs, &pruebaY2); pruebaIni = millis(); return; }
  if (l[0] == '?') { manda("hola gentlebara pantalla=%d micro=%d interna=%d psram=%u", hayPantalla, hayMicro, escenaInterna(), (unsigned)ESP.getFreePsram() / 1024); return; }
  if (l[0] == 'S') {                                   // S tocando volumen bpm espectro(20 x 2 hex)
    int t, v, b, k = 0;
    if (sscanf(r, "%d %d %d %n", &t, &v, &b, &k) < 3 || !k) return;
    if (t != tocando) { tocando = t; sucio = true; inicioAnim = millis(); }
    if ((int32_t)(millis() - volHasta) > 0) volumen = constrain(v, 0, 100);
    bpm = constrain(b, 40, 220); r += k;
    for (int i = 0; i < 20 && r[0] && r[1]; i++, r += 2) { char h[3] = {r[0], r[1], 0}; meta[i] = strtol(h, nullptr, 16) / 255.f; }
  } else if (l[0] == 'T') {
    char *tab = strchr(r, '\t'); if (!tab) return;
    *tab = 0; copia(titulo, sizeof titulo, r); copia(info, sizeof info, tab + 1);
  } else if (agentesMensaje(l[0], r) || preguntaMensaje(l[0], r)) sucio = true;
  else if (l[0] == 'X') { strlcpy(alerta, r, sizeof alerta); alertaHasta = millis() + 6000; ultimoUso = millis(); }   // aviso breve arriba
  else if (l[0] == 'N') { nLista = 0; actual = -1; sucio = true; }
  else if (l[0] == 'L') {                              // L i esActual nombre<tab>detalle
    int i, a, k = 0; if (sscanf(r, "%d %d %n", &i, &a, &k) < 2 || i < 0 || i >= MAXL) return;
    char *tab = strchr(r + k, '\t'); if (!tab) return;
    *tab = 0; strlcpy(lista[i].n, r + k, 80); strlcpy(lista[i].i, tab + 1, 48); nLista = max(nLista, i + 1); if (a) actual = i; sucio = true;
  } else if (l[0] == 'K') { paso = 0; cambia(CALIBRA); }
  else if (l[0] == 'H') copia(oido, sizeof oido, r);
  else if (l[0] == 'F') grabando = false;              // la Mac ya oyó el final de la frase
  else if (l[0] == 'C') { copia(oido, sizeof oido, r); grabando = false; cambia(COMPONE); }
  else if (l[0] == 'D') { grabando = false; if (modo == ESCUCHA || modo == COMPONE) cambia(REPRODUCTOR); }
  else if (l[0] == 'E') { copia(aviso, sizeof aviso, r); avisoHasta = millis() + 4500; grabando = false; if (modo == RADIO) radio = R_LISTO; preguntaFalla(); if (modo == ESCUCHA || modo == COMPONE || modo == LISTA) cambia(REPRODUCTOR); sucio = true; }
}
static void leeMac() {
  static char l[4000]; static int n;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') { l[n] = 0; if (n) mensaje(l); n = 0; } else if (c != '\r' && n < (int)sizeof l - 1) l[n++] = c;
  }
  if (conectado && millis() - ultimoMac > 2500) { conectado = tocando = grabando = false; memset(meta, 0, sizeof meta); nAg = -1; radio = R_LISTO; if (modo == ESCUCHA || modo == COMPONE) cambia(REPRODUCTOR); sucio = true; }
}

// ---- micrófono: 40 ms por mensaje, en base64
static void tareaMicro(void *) {
  static int16_t m[640]; static uint8_t b[1800];
  for (;;) {
    if (!grabando) { vTaskDelay(pdMS_TO_TICKS(20)); nivelVoz = 0; continue; }
    int n = microLee(m, 640); if (n <= 0) { vTaskDelay(1); continue; }
    float s = 0; for (int i = 0; i < n; i++) s += (float)m[i] * m[i];
    nivelVoz = constrain((log10f(sqrtf(s / n) + 1) - 1.8f) / 1.8f, 0.f, 1.f);
    size_t t; mbedtls_base64_encode(b, sizeof b, &t, (uint8_t *)m, n * 2);
    if (!grabando) continue;
    xSemaphoreTake(puerto, portMAX_DELAY); Serial.print("A "); Serial.write(b, t); Serial.print('\n'); xSemaphoreGive(puerto);
  }
}

// ---- botones y volumen
struct Boton { int x, y, d; const char *orden; };
static const Boton JUGAR[] = {{64, 326, 104, "rec"}, {192, 322, 112, "toggle"}};
static const Boton DICTA[] = {{72, 334, 100, "cancel"}, {196, 334, 100, "send"}};
// El dedo se lee en su propia tarea, cada 8 ms: si dependiera del dibujo, se perderían los toques cortos.
struct Dedo { bool baja; int16_t x, y; uint16_t ms; };
static QueueHandle_t dedos; static volatile int dedoX, dedoY; static volatile bool dedoAbajo;
static void tareaToque(void *) {
  bool abajo = false; int fallas = 0; uint32_t ini = 0; TickType_t reloj = xTaskGetTickCount();
  for (;;) {
    int x, y; bool hay = toqueLee(x, y);
    static uint32_t simulado; if (pruebaIni) simulado = millis(); if (hay && simulado && millis() - simulado < 3000) hay = false;   // en pruebas manda el simulado
    if (hay && modo != CALIBRA) { x = constrain((int)(x * calX + calX0), 0, AN - 1); y = constrain((int)(y * calY + calY0), 0, AL - 1); }
    if (pruebaIni) {
      int dt = millis() - pruebaIni; hay = dt < pruebaMs; x = pruebaX + (pruebaX2 ? (pruebaX2 - pruebaX) * dt / pruebaMs : 0); y = pruebaY + (pruebaY2 ? (pruebaY2 - pruebaY) * dt / pruebaMs : 0);
      if (!hay) pruebaIni = 0;
    }
    if (hay) {
      fallas = 0; dedoX = x; dedoY = y;
      dedoAbajo = true;
      if (!abajo) { abajo = true; ini = millis(); Dedo d{true, (int16_t)x, (int16_t)y, 0}; xQueueSend(dedos, &d, 0); }
    } else if (abajo && ++fallas >= 3) {                 // tolera lecturas perdidas
      abajo = dedoAbajo = false; Dedo d{false, (int16_t)dedoX, (int16_t)dedoY, (uint16_t)min<uint32_t>(millis() - ini, 65535)}; xQueueSend(dedos, &d, 0);
    }
    vTaskDelayUntil(&reloj, pdMS_TO_TICKS(8));
  }
}
static int cual(int x, int y) {                          // franja de abajo, por mitades
  if (!conectado || (modo != REPRODUCTOR && modo != ESCUCHA) || y < 305) return -1;
  return x < 180 ? 0 : 1;
}
static void ejecuta(const char *o) {
  if (!strcmp(o, "rec") || (!strcmp(o, "send") && !grabando && !oido[0])) { oido[0] = 0; aviso[0] = 0; grabando = true; cambia(ESCUCHA); manda("rec"); }
  else if (!strcmp(o, "cancel")) { grabando = false; cambia(REPRODUCTOR); manda("cancel"); }
  else if (!strcmp(o, "send")) { grabando = false; manda("send"); }
  else manda("%s", o);
}
static float fondoLista() { return max(0, nLista * FILA - (AL - CAB - 24)); }
static char quienQ[24];                                 // de quién es la pregunta abierta
static bool porManada;                                  // entraste al walkie-talkie desde La manada
static void toque() {
  enum Gesto { NADA, VOLUMEN, LADO, RUEDA };    // VOLUMEN sirve igual en el planeta
  static bool abajo, vale; static Gesto g; static int x0, y0, v0, yAnt; static float r0; static uint32_t marca, tAnt; Dedo d;
  auto mueve = [&](int x, int y) {
    int dx = x - x0, dy = y - y0;
    if (modo == RADIO && radio == R_HABLA) {             // hablando: solo un movimiento amplio cancela
      if (max(abs(dx), abs(dy)) > 90) { radio = R_LISTO; grabando = false; vale = abajo = false; manda("anula"); strlcpy(aviso, "Cancelado", sizeof aviso); avisoHasta = millis() + 1500; }
      return;
    }
    if (g == NADA && max(abs(dx), abs(dy)) > 18) {       // ya no es un toque: es un gesto
      if (oprimido >= 0) { oprimido = -1; sucio = true; }
      if (abs(dx) > abs(dy)) g = LADO;
      else { g = modo == LISTA || modo == PREGUNTA ? RUEDA : VOLUMEN; y0 = y; }
      dy = y - y0;
    }
    if (g == VOLUMEN && conectado && (modo == REPRODUCTOR || modo == PLANETA)) {
      int v = constrain(v0 - dy * 100 / 240, 0, 100); volHasta = millis() + 1200;
      if (v != volumen) { volumen = v; manda("vol %d", v); }
    } else if (g == RUEDA && modo == PREGUNTA && preguntaLista()) {
      static float v; uint32_t h = millis(); preguntaRueda(r0 - dy);
      if (h > tAnt) { v = .6f * v + .4f * (yAnt - y) * 1000.f / (h - tAnt); tAnt = h; yAnt = y; } impulso = v;
    } else if (g == RUEDA && modo == LISTA) {
      rollo = r0 - dy; float m = fondoLista(); if (rollo < 0) rollo /= 3; else if (rollo > m) rollo = m + (rollo - m) / 3;
      uint32_t h = millis(); if (h > tAnt) { impulso = .6f * impulso + .4f * (yAnt - y) * 1000.f / (h - tAnt); tAnt = h; yAnt = y; }
      sucio = true;
    } else if (g == LADO && modo == PLANETA) { if (vale) planetaArrastra(x); }
    else if (g == LADO && vale && abs(dx) > 55) {
      if (dx < 0 && modo == REPRODUCTOR && conectado) { vale = false; rollo = impulso = 0; entra = 1; cambia(LISTA); manda("lista"); }
      else if (dx < 0 && modo == MANADA && nAg > 1) { vale = false; sel = (sel + 1) % nAg; }   // el siguiente, en círculo
      else if (dx > 0 && modo == LISTA) { vale = false; cambia(REPRODUCTOR); }
      else if (dx > 0 && (modo == REPRODUCTOR || modo >= PRONTO)) { vale = false; viaja(modo == PREGUNTA || (modo == RADIO && porManada) ? MANADA : PLANETA); }
    }
  };
  while (xQueueReceive(dedos, &d, 0)) {
    ultimoUso = millis();
    if (d.baja) {
      abajo = vale = destino < 0 && millis() - inicioModo > 250; if (abajo && modo == PLANETA) planetaAgarra(d.x); g = NADA; x0 = d.x; y0 = yAnt = d.y; v0 = volumen; r0 = modo == PREGUNTA ? preguntaRollo() : rollo; impulso = 0; tAnt = millis();
      if (abajo && (oprimido = cual(d.x, d.y)) >= 0) { marca = millis(); sucio = true; }
    } else {
      if (modo == CALIBRA) calibra(d.x, d.y);
      else if (abajo && modo == RADIO && radio == R_HABLA) {
        grabando = false; abajo = false;
        if (d.ms < 750) { radio = R_LISTO; manda("anula"); strlcpy(aviso, "Mantén el dedo mientras hablas", sizeof aviso); avisoHasta = millis() + 2500; }   // fue un toque
        else { radio = R_PROCESA; manda("suelta"); }
      }
      else if (abajo) {
        mueve(d.x, d.y);
        if (modo == PLANETA) {
          if (g == LADO) planetaSuelta(); else if (!vale) {} else if (g == NADA) { cual_ = planetaActual(); manda("lugar %d", cual_); porManada = false; viaja(PUERTA[cual_]); }
        } else if (g == NADA && modo == MANADA) { if (!manadaToca(d.x, d.y)) {} else if (ag[sel].est == 'n') { cual_ = 1; strlcpy(quienQ, ag[sel].id, sizeof quienQ); viaja(PREGUNTA); } else { cual_ = 2; porManada = true; if (radio == R_RESPONDE) radio = R_LISTO; viaja(RADIO); } }
        else if (g == NADA && modo == GASTO) gastoToca(d.x, d.y);
        else if (modo == PREGUNTA) { if (g == NADA && preguntaToca(d.x, d.y)) manda("contesta %s %d", claveQ, elegida); else if (g == RUEDA) preguntaSuelta(impulso); impulso = 0; }
        else if (g == NADA && modo == RADIO) {
          if (radio == R_CONFIRMA) { manda("anula"); radio = R_LISTO; strlcpy(aviso, "Cancelado, no se envió", sizeof aviso); avisoHasta = millis() + 2000; }
          else if (radio == R_RESPONDE) radio = R_LISTO;
          else if (radio == R_LISTO && d.y < 70 && nAg > 1) sel = (sel + 1) % nAg;
        }
        else if (g == NADA && oprimido >= 0) ejecuta((modo == ESCUCHA ? DICTA : JUGAR)[oprimido].orden);
        else if (g == NADA && modo == LISTA && d.y >= CAB) {
          int i = (d.y - CAB + rollo) / FILA;
          if (i >= 0 && i < nLista) { actual = i; manda("pon %d", i); strlcpy(aviso, "Cambiando…", sizeof aviso); avisoHasta = millis() + 1500; cambia(REPRODUCTOR); }
        } else if (g == NADA && modo == LISTA) cambia(REPRODUCTOR);     // tocar el encabezado regresa
      }
      abajo = false; manda("toque %d %d %d ms", d.x, d.y, d.ms);
    }
  }
  if (oprimido >= 0 && !abajo && millis() - marca > 110) { oprimido = -1; sucio = true; }
  if (abajo) { ultimoUso = millis(); mueve(dedoX, dedoY); }
  if (abajo && modo == RADIO && g == NADA && (radio == R_LISTO || radio == R_RESPONDE) && y0 >= 70 && conectado && nAg > 0 && millis() - tAnt > 260) {   // dedo quieto: a hablar
    radio = R_HABLA; oido[0] = aviso[0] = 0; strlcpy(para, ag[sel].nombre, sizeof para); grabando = true; manda("habla %s", ag[sel].id);
  }
}

// ---- secuencias de la capibara (cuadro, milisegundos)
struct Paso { uint8_t c; uint16_t ms; };
static Paso sEsc[80], sCom[60], sDue[110]; static int nEsc, nCom, nDue; static uint32_t tEsc, tCom, tDue;
static void sube(Paso *s, int &n, int a, int b, int ms) { for (int k = a; k != b; k += a < b ? 1 : -1) s[n++] = {(uint8_t)k, (uint16_t)ms}; }
static void secuencias() {
  auto uno = [](Paso *s, int &n, int c, int ms) { s[n++] = {(uint8_t)c, (uint16_t)ms}; };
  int e = C_ESCUCHA - 108, c = C_COMPONE - 9, d = C_DUERME - 72;
  uno(sEsc, nEsc, e + 108, 350); sube(sEsc, nEsc, e + 109, e + 118, 45); sube(sEsc, nEsc, e + 118, e + 130, 50); sube(sEsc, nEsc, e + 118, e + 134, 50);
  sube(sEsc, nEsc, e + 122, e + 130, 50); uno(sEsc, nEsc, e + 118, 50); sube(sEsc, nEsc, e + 117, e + 108, 45);
  sube(sCom, nCom, c + 9, c + 33, 55); uno(sCom, nCom, c + 33, 120); sube(sCom, nCom, c + 32, c + 9, 55);
  uno(sDue, nDue, d + 84, 500); sube(sDue, nDue, d + 83, d + 72, 110); uno(sDue, nDue, d + 72, 350); sube(sDue, nDue, d + 73, d + 84, 110);
  uno(sDue, nDue, d + 84, 600); sube(sDue, nDue, d + 83, d + 72, 110); uno(sDue, nDue, d + 72, 350); sube(sDue, nDue, d + 73, d + 88, 110);
  sube(sDue, nDue, d + 88, d + 93, 70); uno(sDue, nDue, d + 93, 700); sube(sDue, nDue, d + 92, d + 84, 80);
  for (int i = 0; i < nEsc; i++) tEsc += sEsc[i].ms;
  for (int i = 0; i < nCom; i++) tCom += sCom[i].ms;
  for (int i = 0; i < nDue; i++) tDue += sDue[i].ms;
}
static int cuadro(const Paso *s, int n, uint32_t tot, uint32_t t) {
  t %= tot; for (int i = 0; i < n; i++) { if (t < s[i].ms) return s[i].c; t -= s[i].ms; } return s[0].c;
}

// ---- adornos: mismos recorridos que la maqueta {t, x, y, escala, grados, alfa}
struct Clave { float t, x, y, e, g, a; };
static const Clave RUTA[4][5] = {
  {{0, 0, 14, .3, 0, 0}, {.18, 16, 4, .8, -10, 1}, {.5, 44, -12, 1, 10, 1}, {.8, 74, -32, 1, -8, 1}, {1, 92, -46, 1, 6, 0}},
  {{0, 0, 14, .3, 0, 0}, {.18, 20, 14, .8, 8, 1}, {.5, 58, 14, 1, -10, 1}, {.8, 92, 4, 1, 8, 1}, {1, 108, -6, 1, -6, 0}},
  {{0, 0, 14, .3, 0, 0}, {.18, 10, -4, .8, -8, 1}, {.5, 20, -24, 1, 10, 1}, {.8, 38, -42, 1, -8, 1}, {1, 48, -52, 1, 4, 0}},
  {{0, 0, 22, .4, 0, 0}, {.15, 15, 14, .52, 3, 1}, {.45, 44, -2, .75, 8, 1}, {.8, 78, -26, 1, -1, 1}, {1, 98, -40, 1.15, -6, 0}}};
static void vuela(const Masc &m, const Clave *r, float t, float x, float y, uint16_t c) {
  t -= floorf(t); int i = 0; while (i < 3 && t > r[i + 1].t) i++;
  float k = (t - r[i].t) / (r[i + 1].t - r[i].t); auto L = [&](float a, float b) { return a + (b - a) * k; };
  adorno(m, x + L(r[i].x, r[i + 1].x), y + L(r[i].y, r[i + 1].y), L(r[i].e, r[i + 1].e), L(r[i].g, r[i + 1].g), c, L(r[i].a, r[i + 1].a));
}

static uint32_t usEnvio, usCuadro, cuadroN;
static void marco(uint32_t ms, float dt, int hasta = AL) {
  static float giro, pulso; float n = 0; for (float v : nivel) n = max(n, v);
  if (modo == ESCUCHA || (modo == RADIO && radio == R_HABLA)) n = nivelVoz;
  pulso += ((tocando || modo != REPRODUCTOR ? .62f + .38f * n : .42f + .08f * sinf(ms * .0015f)) - pulso) * min(1.f, dt * 8);
  giro -= dt * (tocando ? bpm / 1500 : .02f); giro -= floorf(giro);
  borde(giro, pulso, hasta);
}
static void niveles(uint32_t ms, float dt) {
  for (int i = 0; i < 20; i++) {
    float m = meta[i];
    if (modo == ESCUCHA) m = nivelVoz * (.35f + .65f * fabsf(sinf(ms * .006f + i * 1.7f))) * (1 - fabsf(i - 9.5f) / 13);
    else if (modo == COMPONE) m = .25f + .22f * sinf(ms * .004f + i * .55f);
    else if (!tocando) m = .04f + .03f * sinf(ms * .0015f + i * .5f);
    nivel[i] += (m - nivel[i]) * min(1.f, dt * (m > nivel[i] ? 28 : 10));
  }
}
static void pastilla() {
  if (alerta[0] && (int32_t)(alertaHasta - millis()) > 0) {
    rectangulo(24, 22, 320, 58, 29, AMBAR); rectangulo(26, 24, 316, 54, 27, CIRUELA); punto(52, 51, 7 + 2 * sinf(millis() * .008f), AMBAR, 1); textoCorto(F22, alerta, 72, 38, CREMA, 254); return;
  }
  if ((int32_t)(volHasta - millis()) <= 0) return;
  char v[8]; snprintf(v, sizeof v, "%d %%", volumen);
  rectangulo(54, 24, 260, 64, 32, BORDE); rectangulo(55, 25, 258, 62, 31, CIRUELA);
  rectangulo(76, 50, 130, 12, 6, VINO); if (volumen) rectangulo(76, 50, max(12, 130 * volumen / 100), 12, 6, ACENTO);
  texto(F28, v, 292 - anchoTexto(F28, v), 38, CREMA);
}
static void escena(uint32_t ms, float dt) {
  static float compas; limpia(0, 250);
  for (int i = 0; i < 20; i++) {
    barra(27 + i * 16, 10, 240, 8 + nivel[i] * 165, mezcla(NEGRO, ACENTO, 19 + nivel[i] * 13));
  }
  rectangulo(24, 240, 320, 6, 3, BLANCO);
  uint32_t t = ms - inicioAnim; float s = ms / 1000.f;
  if (modo == ESCUCHA) {
    capibara(cuadro(sEsc, nEsc, tEsc, t), 62, 2);
    const Masc *o[] = {&ONDA0, &ONDA1, &ONDA2};
    for (int i = 0; i < 3; i++) { float f = fmodf(s / 1.2f + i * .167f, 1); adorno(*o[i], 250, 56, .9f, 0, CREMA, .15f + .85f * (f < .4f ? f / .4f : (1 - f) / .6f)); }
  } else if (modo == COMPONE) {
    capibara(cuadro(sCom, nCom, tCom, t), 62, 2);
    static const struct { float x, y, e, d; uint16_t c; } Q[] = {{253, 39, 1, 0, ACENTO}, {303, 21, .76, .33, CREMA}, {303, 69, .88, .67, AMBAR}, {72, 36, .82, .5, ACENTO}};
    for (auto &q : Q) { float f = .5f - .5f * cosf(TWO_PI * (s / 1.8f + q.d)); adorno(CHISPA, q.x, q.y, q.e * (.2f + .8f * f), 45 * f, q.c, f); }
  } else if (tocando) {
    compas += dt * bpm / 60; float f = fmodf(compas, 2);  // un vaivén por cada dos pulsos
    capibara(C_BAILA + (int)((f < 1 ? f : 2 - f) * (N_BAILA - 1) + .5f), 62, 2);
    vuela(NOTA2, RUTA[0], s / 2.7f, 234, 72, CREMA); vuela(NOTA1, RUTA[1], s / 2.7f + .333f, 234, 72, ACENTO); vuela(NOTA1, RUTA[2], s / 2.7f + .667f, 234, 72, AMBAR);
  } else {
    capibara(cuadro(sDue, nDue, tDue, t), 62, 2);
    for (int i = 0; i < 3; i++) vuela(ZETA, RUTA[3], s / 3.9f + i / 3.f, 224, 70, CREMA);
  }
  if (modo == REPRODUCTOR) pastilla();
  marco(ms, dt, cuadroN % 3 ? 250 : AL);
  uint32_t a = micros(); envia(0, 250); usEnvio += micros() - a;
}
static void panel(uint32_t ms) {
  static bool habiaAviso, espera; bool ha = aviso[0] && (int32_t)(avisoHasta - millis()) > 0;
  static uint32_t punto; bool anima = modo == COMPONE && ms - punto > 60;
  if (ha != habiaAviso) { habiaAviso = ha; sucio = true; }
  bool es = modo == ESCUCHA && !grabando; if (es != espera) { espera = es; sucio = true; }
  if (!sucio && !anima) { if (cuadroN % 3 == 0) enviaBordeAbajo(); return; }
  sucio = false; punto = ms; limpia(250, AL);
  if (modo == ESCUCHA) {
    textoCentrado(F22, grabando ? "Te escucho" : oido[0] ? "¿Creo esta música?" : "No te oí", 250, ACENTO);
    if (oido[0]) textoDosLineas(F28, oido, 276, 29, CREMA); else textoDosLineas(F28, grabando ? "Dime qué quieres oír" : "Toca el micrófono y prueba otra vez", 276, 29, SUAVE);
    boton(B_NO, DICTA[0].x, DICTA[0].y, oprimido == 0); boton(grabando || oido[0] ? B_SI : B_MIC2, DICTA[1].x, DICTA[1].y, oprimido == 1);
  } else if (modo == COMPONE) {
    String q = String("“") + oido + "”";
    textoCentrado(F30, "Componiendo", 264, CREMA); textoDosLineas(F22, q.c_str(), 306, 28, SUAVE);
    for (int i = 0; i < 3; i++) rectangulo(146 + i * 30, 384, 16, 16, 8, ACENTO, .65f + .35f * sinf(ms * .0045f - i * .9f));
  } else if (!conectado) {
    textoCentrado(F30, "Gentlebara", 262, CREMA);
    textoDosLineas(F22, "Conecta el USB y abre el puente en tu Mac", 306, 30, SUAVE);
  } else {
    textoCentrado(F30, titulo, 250, CREMA); textoCentrado(F22, ha ? aviso : info, 286, ha ? AMBAR : SUAVE);
    const Masc *m[] = {&B_MIC, tocando ? &B_PAUSA : &B_PLAY};
    for (int i = 0; i < 2; i++) boton(*m[i], JUGAR[i].x, JUGAR[i].y, oprimido == i);
  }
  marco(ms, 0); envia(250, AL);
}
static void pantallaPlaneta(uint32_t ms, float dt) {
  static char ant[300]; char a1[100], a3[64], junto[300]; const int nec = agentesCuenta('n'), tr = agentesCuenta('t'), fa = agentesCuenta('x');
  if (nAg < 0) strcpy(a1, "Abre Gentle Shell"); else if (!nAg) strcpy(a1, "Nadie por aquí");
  else if (nec) { int i = 0; while (ag[i].est != 'n') i++; snprintf(a1, sizeof a1, "%s te necesita", nec > 1 ? "Más de uno" : ag[i].nombre); }
  else if (fa) strcpy(a1, "Algo falló"); else if (tr) snprintf(a1, sizeof a1, "%d de %d trabajando", tr, nAg); else snprintf(a1, sizeof a1, nAg > 1 ? "%d agentes listos" : "1 agente listo", nAg);
  if (gastoHoy[0]) snprintf(a3, sizeof a3, "%s hoy · %s", gastoHoy, tokensHoy); else strcpy(a3, "Haciendo cuentas");
  Mundo m{tocando, bpm, nivel, {"", a1, radio == R_RESPONDE ? "Tienes una respuesta" : radio == R_ESPERA ? "Esperando respuesta" : "Háblales a tus agentes", a3, "Aquí va tu próxima idea"}, usoMax, nec > 0};
  m.estado[0] = !conectado ? "Esperando a tu Mac" : tocando ? titulo : "En pausa";
  snprintf(junto, sizeof junto, "%s|%s|%s|%s", m.estado[0], a1, m.estado[2], a3); bool todo = planetaPaso(dt) || sucio || strcmp(ant, junto); strcpy(ant, junto); sucio = false;
  const bool orilla = !todo && cuadroN % 3 == 0; planetaDibuja(m, ms, todo); pastilla(); marco(ms, dt, todo || orilla ? AL : LETRERO);
  uint32_t a = micros(); envia(0, todo ? AL : LETRERO, orilla); usEnvio += micros() - a;
}
static void pantallaPronto(uint32_t ms, float dt) {
  static const char *D = "Cada herramienta nueva nace como un lugar más";
  Mundo m{tocando, bpm, nivel, {}, -1, false}; limpia(0, AL); sucio = false;
  rectangulo(64, 236, 240, 6, 3, BLANCO); lugar(cual_, 184, 238, 0, 1.6f, m, ms);
  textoCentrado(F30, NOMBRE[cual_], 254, CREMA); textoDosLineas(F22, D, 296, 28, SUAVE, 300);
  textoCentrado(F22, "Desliza a la derecha", 378, TINTE[cual_]);
  marco(ms, dt); uint32_t a = micros(); envia(0, AL); usEnvio += micros() - a;
}
static void pantallaLista(uint32_t ms, float dt) {
  bool mueve = fabsf(impulso) > 8 || entra > .002f; float m = fondoLista();
  if (!dedoAbajo) {                                     // inercia y rebote
    if (fabsf(impulso) > 8) { rollo += impulso * dt; impulso *= expf(-4 * dt); }
    float q = rollo < 0 ? 0 : rollo > m ? m : rollo;
    if (fabsf(q - rollo) > .5f) { rollo += (q - rollo) * min(1.f, dt * 12); impulso *= .8f; mueve = true; } else rollo = q == rollo ? rollo : q;
  }
  entra *= expf(-12 * dt); int ex = entra * AN;
  if (!sucio && !mueve && !tocando) { marco(ms, dt); if (cuadroN % 3 == 0) envia(0, AL); return; }
  sucio = false; limpia(0, AL);
  for (int i = max(0, (int)(rollo / FILA)); i < nLista; i++) {
    int y = CAB + i * FILA - (int)rollo; if (y >= AL) break;
    bool es = i == actual;
    if (es) rectangulo(18 + ex, y + 3, 332, FILA - 6, 24, VINO);
    for (int k = 0; es && k < 3; k++) { int h = tocando ? 8 + 22 * fabsf(sinf(ms * .005f + k * 1.3f)) : 8; rectangulo(34 + k * 9 + ex, y + FILA / 2 + 15 - h, 6, h, 3, ACENTO); }
    int x = (es ? 70 : 34) + ex, w = 334 - x + ex;
    textoCorto(F28, lista[i].n, x, y + 8, es ? ACENTO : CREMA, w); textoCorto(F22, lista[i].i, x, y + 43, SUAVE, w);
  }
  limpia(0, CAB - 4);
  textoCentrado(F28, "Tus canciones", 24, CREMA);
  if (!nLista) textoDosLineas(F22, "Pide una con el micrófono y aparecerá aquí", 190, 30, SUAVE, 290);
  if (m > 0) { int h = 300 * 300 / (300 + m); rectangulo(354, 80 + (int)(constrain(rollo / m, 0.f, 1.f) * (280 - h)), 4, h, 2, BORDE); }
  marco(ms, dt); envia(0, AL);
}
static void pantallaAgentes(uint32_t ms, float dt) {
  sucio = false;
  if (modo == PREGUNTA) {
    if (destino < 0 && preguntaTermino(ms)) viaja(MANADA);
    if (conectado && preguntaPide(ms)) manda("mira %s", quienQ);
    preguntaDibuja(ms, dt, dedoAbajo);
  } else if (modo == MANADA) manadaDibuja(ms, dt); else if (modo == GASTO) gastoDibuja(ms, dt);
  else radioDibuja(ms, nivelVoz, oido, aviso[0] && (int32_t)(avisoHasta - millis()) > 0 ? aviso : nullptr);
  marco(ms, dt); uint32_t a = micros(); envia(0, AL); usEnvio += micros() - a;
}
static void pantallaCalibra(uint32_t ms) {
  limpia(0, AL);
  textoCentrado(F28, "Toca el centro", 186, CREMA); textoCentrado(F22, "de cada círculo", 222, SUAVE);
  char p[12]; snprintf(p, sizeof p, "%d de 4", paso + 1); textoCentrado(F22, p, 252, ACENTO);
  int x = PUNTO[paso][0], y = PUNTO[paso][1], g = 24 + 5 * sinf(ms * .006f);
  rectangulo(x - g, y - g, g * 2, g * 2, g, ACENTO, .35f); rectangulo(x - 9, y - 9, 18, 18, 9, CREMA);
  envia(0, AL);
}

void setup() {
  Serial.setRxBufferSize(8192); Serial.setTxBufferSize(8192);
  Serial.begin(115200); Serial.setTxTimeoutMs(20);
  puerto = xSemaphoreCreateMutex();
  lista = (Cancion *)ps_calloc(MAXL, sizeof(Cancion));
  memo.begin("gentlebara"); float v[4];
  if (memo.getBytes("toque", v, sizeof v) == sizeof v) { calX = v[0]; calX0 = v[1]; calY = v[2]; calY0 = v[3]; }
  else modo = CALIBRA;
  chipsInicia();
  hayPantalla = pantallaInicia() && planetaInicia(); hayMicro = microInicia();
  secuencias();
  dedos = xQueueCreate(16, sizeof(Dedo));
  xTaskCreatePinnedToCore(tareaToque, "toque", 4096, nullptr, 4, nullptr, 0);
  xTaskCreatePinnedToCore(tareaMicro, "micro", 6144, nullptr, 3, nullptr, 0);
  ultimoUso = millis();
}
void loop() {
  static uint32_t ant = millis(), cuenta, desde; static uint8_t brillo;
  uint32_t ms = millis(); float dt = min(.1f, (ms - ant) / 1000.f); ant = ms;
  leeMac(); toque();
  if (tocando || modo == ESCUCHA || modo == COMPONE || grabando) ultimoUso = ms;
  uint8_t b = ms - ultimoUso > 120000 ? 60 : 208;         // descansa la pantalla tras 2 min dormida
  if (b != brillo) pantallaBrillo(brillo = b);
  uint32_t u0 = micros(); cuadroN++; niveles(ms, dt); pasoViaje(dt);
  if (modo == LISTA) pantallaLista(ms, dt); else if (modo == CALIBRA) pantallaCalibra(ms); else if (modo == PLANETA) pantallaPlaneta(ms, dt); else if (modo == PRONTO) pantallaPronto(ms, dt); else if (modo > PRONTO) pantallaAgentes(ms, dt); else { escena(ms, dt); panel(ms); } usCuadro += micros() - u0;
  cuenta++;
  if (ms - desde >= 5000) { if (conectado) manda("fps %u modo=%d dibujo=%u envio=%u us", (unsigned)(cuenta * 1000 / (ms - desde)), modo, (unsigned)((usCuadro - usEnvio) / cuenta), (unsigned)(usEnvio / cuenta)); cuenta = usCuadro = usEnvio = 0; desde = ms; }
  int falta = 25 - (int)(millis() - ms); if (falta > 0) delay(falta);
}
