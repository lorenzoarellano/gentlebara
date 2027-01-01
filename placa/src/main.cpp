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
#include "cortina.h"
#include "inicio.h"
#include "enlace.h"
#include "agitar.h"
#include "tutorial.h"
#include "voz.h"

enum Modo { REPRODUCTOR, ESCUCHA, COMPONE, LISTA, CALIBRA, INICIO, PLANETA, PRONTO, MANADA, RADIO, GASTO, PREGUNTA, TUTOR };
static const Modo PUERTA[LUGARES] = {REPRODUCTOR, MANADA, RADIO, GASTO, PRONTO};   // adónde lleva cada lugar
static Modo modo = INICIO;
static bool conectado, tocando, sucio = true; static int oprimido = -1;
static int volumen = 35; static float bpm = 90;
static char titulo[128] = "Gentlebara", info[96] = "", oido[256] = "", aviso[96] = "", alerta[96] = "";
static float meta[20], nivel[20];
static uint32_t ultimoToque, ultimoMac, inicioModo, inicioAnim, volHasta, avisoHasta, alertaHasta, ultimoUso;
static volatile bool grabando, pruebaEco; static volatile float nivelVoz;
static SemaphoreHandle_t puerto;
static volatile bool pruebaBoot, pwrToque, bootAbajo; static volatile uint32_t bootIni, bootToques;
static volatile int giroPide; static int giroFijo = -1;  // hacia dónde está girada la placa
static volatile bool agitada, olvida;                    // agitada: hay que ir al reloj; olvida: soltar el dedo ya no cuenta

// ---- a la Mac: por el cable si alguien contesta ahí; si no, por WiFi
static volatile bool porRed; static uint32_t ultimoCable;
static bool escribe(const char *a, const void *b = nullptr, size_t n = 0) {      // una línea completa
  xSemaphoreTake(puerto, portMAX_DELAY);
  bool bien = true; if (porRed) bien = enlaceManda(a, strlen(a), b, n); else if (HWCDC::isPlugged()) { Serial.print(a); if (n) Serial.write((const uint8_t *)b, n); Serial.print('\n'); }
  xSemaphoreGive(puerto); return bien;
}
static void manda(const char *f, ...) { char b[160]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); escribe(b); }
void avisaCable(const char *f, ...) {
  char b[160]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
  xSemaphoreTake(puerto, portMAX_DELAY); if (HWCDC::isPlugged()) Serial.println(b); xSemaphoreGive(puerto);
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
  bool p = modo == PLANETA; iris(p ? AN / 2 + 62 : AN / 2, p ? SUELO - 62 : AL / 2, powf(fabsf(cierre), 1.6f) * 400, tinteViaje);
}

// ---- pantalla apagada con PWR: la placa sigue atenta
static bool apagada, porPrender; static uint32_t apagaEn;
static void despierta() { if (apagada) { apagada = false; porPrender = sucio = true; } ultimoUso = ultimoToque = millis(); apagaEn = 0; }
static void duerme() { apagada = true; porPrender = false; apagaEn = 0; pantallaPrende(false); }

static bool hayPantalla, hayMicro, hayMov, hayPwr;
static bool pruebaSola; static int leccion; static uint32_t logro, sostiene;    // logro: cuándo salió bien el gesto; sostiene: desde cuándo está el dedo practicando la voz
static void tutorEmpieza() { leccion = L_HOLA; pruebaSola = false; logro = sostiene = 0; cambia(TUTOR); }
static int pruebaX, pruebaY, pruebaX2, pruebaY2, pruebaMs; static volatile uint32_t pruebaIni;   // toque simulado, para probar sin dedo
static void captura() {                                // diagnóstico: manda la imagen por USB
  static uint8_t b[1300]; size_t t;
  manda("J %d %d", AN, AL); char c[8];
  for (int y = 0; y < AL; y++) { mbedtls_base64_encode(b, sizeof b, &t, (const uint8_t *)fila(y), AN * 2); snprintf(c, sizeof c, "I %d ", y); if (!escribe(c, b, t)) return; }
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
  if (memo.getBool("tutor", false)) cambia(INICIO); else tutorEmpieza();
}

// ---- mensajes de la Mac
static void copia(char *d, size_t n, const char *s) {
  if (strncmp(d, s, n - 1)) { strlcpy(d, s, n); sucio = true; }
}
// ---- cortina de controles: baja con el dedo desde cualquier pantalla
enum Pieza { VOLUMEN, BRILLO, VOZ, MUSICA, WIFI, AVISOS, GIRO, LINTERNA, PIEZAS };
static bool cortina, cortinaVe, cortinaNueva, linterna, avisos = true, vozSi = true; static float cortinaH, cortinaA; static int agarrada = -1;      // cortinaH: hasta dónde bajó; cortinaA: adónde va
static int brilloMax = 208, traba = -1, volAntes = 35; static uint32_t linternaIni;
static void silencia() { if (vozAbierta()) { vozCalla(); manda("silencio"); } }
static void cortinaQuita() { if (cortina) { cortina = false; agarrada = -1; sucio = true; inicioModo = millis(); } linterna = false; }

static void mensaje(char *l) {
  char *r = l[1] == ' ' ? l + 2 : l + 1;
  if (!conectado) { conectado = true; sucio = true; inicioAnim = millis(); }
  ultimoMac = millis();
  if (l[0] == 'P') { captura(); return; }
  if (l[0] == 'Z') { pruebaX2 = pruebaY2 = 0; pruebaMs = 300; sscanf(l + 1, "%d %d %d %d %d", &pruebaX, &pruebaY, &pruebaX2, &pruebaMs, &pruebaY2); pruebaIni = millis(); return; }
  if (l[0] == '?') { manda("hola gentlebara modo=%d pantalla=%d micro=%d mov=%d pwr=%d interna=%d voz=%d psram=%u minimo=%u", modo, hayPantalla, hayMicro, hayMov, hayPwr, escenaInterna(), vozSi, (unsigned)ESP.getFreePsram() / 1024, (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024); return; }
  if (l[0] == 'Y') { inicioAjusta(strtoul(r, nullptr, 10)); return; }
  if (l[0] == 'M' && r[0] == 'B') { pruebaBoot = r[1] == '1'; return; }      // prueba: BOOT abajo o arriba
  if (l[0] == 'M' && r[0] == 'R') { giroFijo = atoi(r + 1); return; }         // prueba: orientación 0-3; -1, según el sensor
  if (l[0] == 'M' && r[0] == 'P') { pwrToque = true; return; }                // prueba: toque de PWR
  if (l[0] == 'M' && r[0] == 'T') { cortinaQuita(); destino = -1; iris(0, 0, -1, 0); tutorEmpieza(); if (r[1]) { leccion = constrain(atoi(r + 1), 0, L_FIN); pruebaSola = true; } return; }      // prueba: el tutorial; con número, desde ese paso y como si no hubiera Mac
  if (l[0] == 'M' && r[0] == 'V') { pruebaEco = r[1] == '1'; microSensible(!pruebaEco); return; }      // prueba: oír su propia bocina
  if (l[0] == 'M' && r[0] == 'A') { agitada = true; return; }     // prueba: como si la agitaras
  if (l[0] == 'M') { float a, b; if (sscanf(l + 1, "%f %f", &a, &b) == 2) { inicioSimula(a, b); return; } Movimiento m; float a2, b2; inicioInclinacion(a2, b2); if (hayMov && movimientoLee(m)) manda("mov %.2f %.2f %.2f g  %.1f %.1f %.1f gps  incl %.2f %.2f", m.ax, m.ay, m.az, m.gx, m.gy, m.gz, a2, b2); else manda("mov sin sensor"); return; }
  if (l[0] == 'R') { if (l[1] == 'I') { if (vozSi && !apagada && !grabando) vozAbre(); else manda("silencio"); } else if (l[1] == 'F') vozFin(); else if (l[1] == 'X') vozCalla(); else if (l[1] == ' ') vozLlega(r); return; }      // RI empieza, R audio, RF se acabó, RX cállate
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
  else if (l[0] == 'X') { if (!avisos) return; strlcpy(alerta, r, sizeof alerta); alertaHasta = millis() + 6000; ultimoUso = millis(); if (apagada && !strncmp(r, "Te ", 3)) { despierta(); apagaEn = millis() + 30050; } }   // aviso breve arriba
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
struct Renglon { char l[4000]; int n; bool pon(char c) { if (c == '\n') { l[n] = 0; const bool hay = n; n = 0; return hay; } if (c != '\r' && n < (int)sizeof l - 1) l[n++] = c; return false; } };
static void leeMac() {
  static Renglon cable, red; static uint8_t b[512]; size_t n;
  while (Serial.available()) if (cable.pon(Serial.read())) {
    ultimoCable = millis() | 1; if (porRed) { porRed = false; conectado = false; }
    if (cable.l[0] == '$') enlaceOrden(cable.l); else mensaje(cable.l);      // la red y sus claves solo se reciben por aquí
  }
  const bool hay = ultimoCable && millis() - ultimoCable < 4000; enlaceCable(hay);
  while ((n = enlaceLee(b, sizeof b))) for (size_t i = 0; i < n; i++) if (red.pon(b[i]) && !hay && red.l[0] != '$') { porRed = true; mensaje(red.l); }
  if (porRed && enlaceEstado() != UNIDA) { porRed = false; red.n = 0; ultimoMac = millis() - 9000; }
  if (conectado && millis() - ultimoMac > (porRed ? 6000 : 2500)) { conectado = tocando = grabando = false; memset(meta, 0, sizeof meta); nAg = -1; radio = R_LISTO; if (modo == ESCUCHA || modo == COMPONE) cambia(REPRODUCTOR); sucio = true; }
}

// ---- micrófono: 40 ms por mensaje, en base64
static void tareaMicro(void *) {
  static int16_t m[640]; static uint8_t b[1800];
  for (;;) {
    static int tapa; if (grabando && vozAbierta()) { vozCalla(); tapa = 4; }      // la interrumpiste: se calla, y lo que aún se alcanza a oír de ella no entra en tu mensaje
    if (!grabando && !pruebaEco) { vTaskDelay(pdMS_TO_TICKS(20)); nivelVoz = 0; continue; }
    int n = microLee(m, 640); if (n <= 0) { vTaskDelay(1); continue; }
    if (tapa) { tapa--; memset(m, 0, sizeof m); }
    float s = 0; for (int i = 0; i < n; i++) s += (float)m[i] * m[i];
    nivelVoz = constrain((log10f(sqrtf(s / n) + 1) - 1.8f) / 1.8f, 0.f, 1.f);
    size_t t; mbedtls_base64_encode(b, sizeof b, &t, (uint8_t *)m, n * 2);
    if (!grabando && !pruebaEco) continue;
    escribe("A ", b, t);
  }
}

// ---- botones y volumen
struct Boton { int x, y, d; const char *orden; };
static const Boton JUGAR_[][2] = {{{64, 326, 104, "rec"}, {192, 322, 112, "toggle"}}, {{312, 140, 104, "rec"}, {308, 18, 112, "toggle"}}};      // de pie; acostada
static const Boton DICTA_[][2] = {{{72, 334, 100, "cancel"}, {196, 334, 100, "send"}}, {{314, 140, 100, "cancel"}, {314, 24, 100, "send"}}};
#define JUGAR JUGAR_[AP]
#define DICTA DICTA_[AP]
// El dedo se lee en su propia tarea, cada 8 ms: si dependiera del dibujo, se perderían los toques cortos.
struct Dedo { bool baja; int16_t x, y; uint16_t ms; };
static QueueHandle_t dedos; static volatile int dedoX, dedoY; static volatile bool dedoAbajo;
// Hacia dónde cae la gravedad dice cuál orilla está abajo. Plana en la mesa no se sabe: se queda como estaba.
static void orienta(const Movimiento &m) {
  static float d, a; static int va; static uint32_t desde; const uint32_t ms = millis();
  d += (-m.ay - d) * .12f; a += (m.ax - a) * .12f; const float D = fabsf(d), A = fabsf(a);
  const int r = max(D, A) < .45f || max(D, A) < 1.5f * min(D, A) ? giroPide : A > D ? (a > 0 ? 0 : 2) : (d > 0 ? 1 : 3);
  if (r != va) { va = r; desde = ms; } else if (r != giroPide && ms - desde > 350) giroPide = r;
}
static void tareaToque(void *) {
  bool abajo = false; int fallas = 0; uint32_t ini = 0; TickType_t reloj = xTaskGetTickCount();
  for (;;) {
    static Agitar ag_; static bool turno; Movimiento mv; if (hayMov && (turno = !turno) && movimientoLee(mv)) { if (ag_.paso(mv.ax, mv.ay, mv.az, millis())) agitada = true; orienta(mv); }
    static uint8_t vuelta, igual; static bool antes = true, listo;            // botones: BOOT sin rebotes; PWR, ocho veces por segundo
    const bool b = !digitalRead(0) || pruebaBoot; igual = b == antes ? min(igual + 1, 9) : 0; antes = b;
    if (igual == 3 && !b) listo = true;                    // tiene que soltarse una vez después de encender
    if (igual == 3 && listo && b != bootAbajo) { if (b) bootIni = millis(); else if (millis() - bootIni < 400) bootToques++; bootAbajo = b; }
    if (hayPwr && ++vuelta >= 16) { vuelta = 0; if (encendidoToque()) pwrToque = true; }
    int x, y; bool hay = toqueLee(x, y);
    static uint32_t simulado; if (pruebaIni) simulado = millis(); if (hay && simulado && millis() - simulado < 3000) hay = false;   // en pruebas manda el simulado
    if (hay && modo != CALIBRA) {
      const int p = constrain((int)(x * calX + calX0), 0, PAN - 1), q = constrain((int)(y * calY + calY0), 0, PAL - 1), g = giroP;       // del cristal a como la ves
      x = g == 0 ? p : g == 1 ? PAL - 1 - q : g == 2 ? PAN - 1 - p : q; y = g == 0 ? q : g == 1 ? p : g == 2 ? PAL - 1 - q : PAN - 1 - p;
    }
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
  if (!conectado || (modo != REPRODUCTOR && modo != ESCUCHA) ) return -1;
  if (AP) return x < 294 || y > 252 ? -1 : y < 135;       // acostada: a la derecha, uno sobre otro
  return y < 305 ? -1 : x < 180 ? 0 : 1;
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
static uint32_t hablaIni;
static void empiezaHabla() {
  radio = R_HABLA; hablaIni = millis(); oido[0] = aviso[0] = 0; strlcpy(para, ag[sel].nombre, sizeof para); grabando = true; manda("habla %s", ag[sel].id);
}
static void avisa(const char *s, int ms) { strlcpy(aviso, s, sizeof aviso); avisoHasta = millis() + ms; }
static bool cortinaPuede(int y) {                         // en las listas solo desde el encabezado: lo demás es para recorrerlas
  if (destino >= 0 || grabando || modo == ESCUCHA || modo == COMPONE || modo == CALIBRA) return false;
  return (modo != LISTA && modo != PREGUNTA) || y < 74;
}
static int cortinaDesde; static bool cortinaBaja;        // dónde empezó el dedo; si la está bajando
static void cortinaAbre(int y) { cortinaToma(); cortina = cortinaBaja = cortinaNueva = true; cortinaDesde = y; cortinaH = 1; cortinaA = 0; agarrada = -1; manda("cortina"); }
struct Lugar { int x, y, w, h; };
static Lugar pieza(int i) {                              // de pie: barras en renglones y 3 x 2 botones; acostada: las barras van lado a lado
  if (i < VOZ) return AP ? Lugar{i ? 229 : 24, 26, 195, 66} : Lugar{24, i ? 104 : 28, 320, 64};
  const int k = i - VOZ, c = k % 3, f = k / 3; return AP ? Lugar{24 + c * 137, 106 + f * 118, 126, 106} : Lugar{24 + c * 110, 182 + f * 116, 100, 104};
}
static void ponVolumen(int v) { volHasta = millis() + 1200; if (v != volumen) { volumen = v; manda("vol %d", v); } }
static void nota(const char *s) { strlcpy(alerta, s, sizeof alerta); alertaHasta = millis() + 2500; }
static void toca(int i) {
  if (i == VOZ) { vozSi = !vozSi; if (!vozSi) silencia(); memo.putBool("voz", vozSi); manda("voz %d", vozSi); }
  else if (i == MUSICA) { if (!conectado) return nota("Conecta tu Mac"); manda("toggle"); }
  else if (i == WIFI) {
    if (enlaceEstado() == SIN_RED) return nota("Únelo desde tu Mac");
    const bool si = enlaceEstado() == RED_APAGADA; enlacePrende(si); nota(!si ? "WiFi apagado" : ultimoCable && millis() - ultimoCable < 4000 ? "Listo: quita el cable" : "Buscando tu red");
  }
  else if (i == AVISOS) { avisos = !avisos; if (!avisos) alerta[0] = 0; memo.putBool("avisos", avisos); }
  else if (i == GIRO) { traba = traba < 0 ? giroP : -1; memo.putChar("traba", traba); }
  else if (i == LINTERNA) { linterna = true; linternaIni = millis(); }
}
static void toqueCortina() {
  static bool abajo, desliza; static int x0, y0, ultY; static float vel; static uint32_t tAnt; Dedo d; const uint32_t ms = millis();
  auto barra_ = [&](int x) {
    const Lugar p = pieza(agarrada); const float f = constrain((x - p.x - 8) / (p.w - 16.f), 0.f, 1.f);
    if (agarrada == VOLUMEN) { if (conectado) ponVolumen(lroundf(f * 100)); else nota("Conecta tu Mac"); } else { const int b = 24 + f * 231; brilloMax = b; }
  };
  auto mueve = [&](int x, int y) {
    if (ms > tAnt) { vel = .6f * vel + .4f * (y - ultY) * 1000.f / (ms - tAnt); tAnt = ms; ultY = y; }
    if (cortinaBaja) { cortinaH = constrain((y - cortinaDesde) * 1.25f, 1.f, (float)AL); cortinaA = cortinaH; cortinaVe = true; return; }
    const int dx = x - x0, dy = y - y0;
    if (!desliza && max(abs(dx), abs(dy)) > 14) { desliza = true; if (abs(dy) > abs(dx) || agarrada >= VOZ) agarrada = -1; }
    if (!desliza) return;
    if (agarrada >= 0) barra_(x); else { cortinaH = cortinaA = constrain(AL + dy * 1.1f, 1.f, (float)AL); cortinaVe = true; }
  };
  while (xQueueReceive(dedos, &d, 0)) {
    ultimoUso = ultimoToque = ms;
    if (d.baja) {
      abajo = true; desliza = false; x0 = d.x; y0 = ultY = d.y; vel = 0; tAnt = ms; agarrada = -1;
      if (cortinaH > AL * .9f) for (int i = 0; i < PIEZAS; i++) { const Lugar p = pieza(i); if (d.x >= p.x - 4 && d.x < p.x + p.w + 4 && d.y >= p.y - 5 && d.y < p.y + p.h + 5) agarrada = i; }
    } else {
      if (abajo || cortinaBaja) mueve(d.x, d.y);         // si no empezó aquí (p. ej. apagó la linterna), no cuenta
      if (cortinaBaja) { cortinaBaja = false; cortinaA = vel > 250 || (cortinaH > AL * .3f && vel > -250) ? AL : 0; }
      else if (abajo && desliza && agarrada < 0) cortinaA = vel < -250 || cortinaH < AL * .72f ? 0 : AL;
      else if (abajo && !desliza && agarrada < 0) { if (d.y > AL - 34) cortinaA = 0; }                 // tocar la rayita la cierra
      else if (abajo && !desliza && agarrada >= VOZ) toca(agarrada);
      else if (abajo && !desliza && agarrada == VOLUMEN && conectado && d.x < pieza(VOLUMEN).x + 62) { if (volumen) { volAntes = volumen; ponVolumen(0); } else ponVolumen(max(volAntes, 5)); }      // su bocinita: silencio
      else if (abajo && agarrada >= 0) barra_(d.x);
      if (agarrada == BRILLO) memo.putUChar("brillo", brilloMax);
      abajo = false; agarrada = -1; manda("toque %d %d %d ms", d.x, d.y, d.ms);
    }
  }
  if (dedoAbajo && (abajo || cortinaBaja)) { ultimoUso = ultimoToque = ms; mueve(dedoX, dedoY); }
  else if (ms - ultimoToque > 20000) cortinaA = 0;       // olvidada, se sube sola
}
// ---- tutorial: cada paso espera su gesto; el micrófono nunca se prende
static void tutorBien() { if (!logro) { logro = millis() | 1; manda("tutorial %d", leccion); } }
static void tutorFin() { memo.putBool("tutor", true); manda("tutorial listo"); viaja(INICIO); }
static void tutorSigue() {
  logro = sostiene = 0; if (++leccion == L_AGITA && !hayMov) leccion++;      // sin sensor no hay cómo sentir la sacudida
  if (leccion == L_FIN) memo.putBool("tutor", true); inicioModo = millis();
}
static void toqueTutor() {
  static bool abajo, lado; static int x0, y0; Dedo d; const uint32_t ms = millis();
  auto mueve = [&](int x, int y) {
    const int dx = x - x0, dy = y - y0;
    if (leccion == L_BAJA && dy > 18 && dy > abs(dx)) { abajo = false; cortinaAbre(y0); }
    else if (leccion == L_TOCA && (lado || abs(dx) > 18)) { lado = true; planetaArrastra(x); }
    else if (leccion == L_HABLA && max(abs(dx), abs(dy)) > 90) { abajo = false; sostiene = 0; }
    else if (leccion == L_VUELVE && dx > 55 && dx > abs(dy)) { abajo = false; tutorBien(); }
  };
  while (!cortina && xQueueReceive(dedos, &d, 0)) {
    ultimoUso = ultimoToque = ms;
    if (d.baja) {
      abajo = !logro && destino < 0 && ms - inicioModo > 250; lado = false; x0 = d.x; y0 = d.y;
      if (abajo && leccion == L_TOCA) planetaAgarra(d.x);
      if (abajo && leccion == L_HABLA && !tutorialSaltar(x0, y0)) sostiene = ms | 1;
    } else {
      if (abajo) mueve(d.x, d.y);
      if (abajo && leccion == L_TOCA && lado) planetaSuelta();
      else if (abajo && max(abs(d.x - x0), abs(d.y - y0)) <= 18) {
        if (leccion != L_FIN && tutorialSaltar(d.x, d.y)) tutorFin();
        else if (leccion == L_HOLA && tutorialBoton(d.x, d.y)) tutorSigue();
        else if (leccion == L_FIN && tutorialBoton(d.x, d.y)) tutorFin();
        else if (leccion == L_TOCA && d.y > 110) tutorBien();
      }
      if (abajo && leccion == L_HABLA && sostiene && d.ms >= 900) tutorBien();
      abajo = false; sostiene = 0; manda("toque %d %d %d ms", d.x, d.y, d.ms);
    }
  }
  if (abajo) { ultimoUso = ultimoToque = ms; mueve(dedoX, dedoY); }
}
static void tutorPaso() {                                // después de atender el dedo: festeja un momento y sigue
  if (modo != TUTOR || destino >= 0) return; const uint32_t ms = millis();
  if (leccion == L_BAJA && cortina && !cortinaBaja && cortinaH >= AL && !logro) { tutorBien(); nota("¡Eso! Tus controles"); }
  if (leccion == L_BAJA && logro && cortina) { if (ms - logro > 2200) cortinaA = 0; return; }
  if (logro && ms - logro > (leccion == L_BAJA ? 0 : 1400)) tutorSigue();
}
static void toque() {
  enum Gesto { NADA, CORTINA, LADO, RUEDA };
  static bool abajo, vale; static Gesto g; static int x0, y0, yAnt; static float r0; static uint32_t marca, tAnt; Dedo d;
  auto mueve = [&](int x, int y) {
    int dx = x - x0, dy = y - y0;
    if (modo == RADIO && radio == R_HABLA) {             // hablando: solo un movimiento amplio cancela
      if (max(abs(dx), abs(dy)) > 90) { radio = R_LISTO; grabando = false; vale = abajo = false; manda("anula"); strlcpy(aviso, "Cancelado", sizeof aviso); avisoHasta = millis() + 1500; }
      return;
    }
    if (g == NADA && max(abs(dx), abs(dy)) > 18) {       // ya no es un toque: es un gesto
      if (oprimido >= 0) { oprimido = -1; sucio = true; }
      if (abs(dx) > abs(dy)) g = LADO;
      else if (dy > 0 && vale && cortinaPuede(y0)) { abajo = vale = false; cortinaAbre(y0); return; }
      else { g = modo == LISTA || modo == PREGUNTA ? RUEDA : CORTINA; y0 = y; }
      dy = y - y0;
    }
    if (g == RUEDA && modo == PREGUNTA && preguntaLista()) {
      static float v; uint32_t h = millis(); preguntaRueda(r0 - dy);
      if (h > tAnt) { v = .6f * v + .4f * (yAnt - y) * 1000.f / (h - tAnt); tAnt = h; yAnt = y; } impulso = v;
    } else if (g == RUEDA && modo == LISTA) {
      rollo = r0 - dy; float m = fondoLista(); if (rollo < 0) rollo /= 3; else if (rollo > m) rollo = m + (rollo - m) / 3;
      uint32_t h = millis(); if (h > tAnt) { impulso = .6f * impulso + .4f * (yAnt - y) * 1000.f / (h - tAnt); tAnt = h; yAnt = y; }
      sucio = true;
    } else if (g == LADO && modo == PLANETA) { if (vale) planetaArrastra(x); }
    else if (g == LADO && vale && abs(dx) > 55) {
      if (modo == INICIO) { vale = false; viaja(PLANETA); }
      else if (dx < 0 && modo == REPRODUCTOR && conectado) { vale = false; rollo = impulso = 0; entra = 1; cambia(LISTA); manda("lista"); }
      else if (dx < 0 && modo == MANADA && nAg > 1) { vale = false; sel = (sel + 1) % nAg; }   // el siguiente, en círculo
      else if (dx > 0 && modo == LISTA) { vale = false; cambia(REPRODUCTOR); }
      else if (dx > 0 && (modo == REPRODUCTOR || modo >= PRONTO)) { vale = false; viaja(modo == PREGUNTA || (modo == RADIO && porManada) ? MANADA : PLANETA); }
    }
  };
  if (olvida) olvida = abajo = vale = false;
  if (apagada) { bool toco = false; while (xQueueReceive(dedos, &d, 0)) toco |= d.baja; if (toco) despierta(); return; }   // el primer toque solo la prende
  if (linterna) { bool toco = false; while (xQueueReceive(dedos, &d, 0)) toco |= d.baja; if (toco) { linterna = false; cortinaVe = sucio = true; olvida = true; } ultimoUso = ultimoToque = millis(); return; }
  if (cortina) { abajo = false; toqueCortina(); return; }
  if (modo == TUTOR) { abajo = false; toqueTutor(); return; }
  while (xQueueReceive(dedos, &d, 0)) {
    ultimoUso = ultimoToque = millis();
    if (d.baja) {
      abajo = vale = destino < 0 && millis() - inicioModo > 250; if (abajo && modo == PLANETA) planetaAgarra(d.x); g = NADA; x0 = d.x; y0 = yAnt = d.y; r0 = modo == PREGUNTA ? preguntaRollo() : rollo; impulso = 0; tAnt = millis();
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
        if (modo == INICIO) { if (g == NADA && vale) viaja(PLANETA); }
        else if (modo == PLANETA) {
          if (g == LADO) planetaSuelta(); else if (!vale) {} else if (g == NADA && d.y < 90) viaja(INICIO); else if (g == NADA) { cual_ = planetaActual(); manda("lugar %d", cual_); porManada = false; viaja(PUERTA[cual_]); }
        } else if (g == NADA && modo == MANADA) { if (!manadaToca(d.x, d.y)) {} else if (ag[sel].est == 'n') { cual_ = 1; strlcpy(quienQ, ag[sel].id, sizeof quienQ); viaja(PREGUNTA); } else { cual_ = 2; porManada = true; if (radio == R_RESPONDE) radio = R_LISTO; silencia(); viaja(RADIO); } }
        else if (g == NADA && modo == GASTO) gastoToca(d.x, d.y);
        else if (g == NADA && vale && modo == PRONTO && d.y > (AP ? 296 : 356) && abs(d.x - AN / 2) < 124) tutorEmpieza();
        else if (modo == PREGUNTA) { if (g == NADA && preguntaToca(d.x, d.y)) manda("contesta %s %d", claveQ, elegida); else if (g == RUEDA) preguntaSuelta(impulso); impulso = 0; }
        else if (g == NADA && modo == RADIO) {
          if (radio == R_CONFIRMA) { manda("anula"); radio = R_LISTO; strlcpy(aviso, "Cancelado, no se envió", sizeof aviso); avisoHasta = millis() + 2000; }
          else if (radio == R_RESPONDE) { radio = R_LISTO; silencia(); }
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
  if (abajo) { ultimoUso = ultimoToque = millis(); mueve(dedoX, dedoY); }
  if (abajo && modo == RADIO && g == NADA && (radio == R_LISTO || radio == R_RESPONDE) && y0 >= 70 && conectado && nAg > 0 && millis() - tAnt > 260) {   // dedo quieto: a hablar
    empiezaHabla();
  }
}

// ---- BOOT: un toque pausa o reanuda; mantenerlo es hablarle al agente elegido. PWR: prende o apaga la pantalla.
static void botones() {
  static uint32_t toques; static bool usado, hablando; const uint32_t ms = millis();
  if (pwrToque) { pwrToque = false; manda("pwr"); if (apagada) despierta(); else { cortinaQuita(); silencia(); duerme(); } }
  if (apagaEn && (int32_t)(ms - apagaEn) > 0) { if ((int32_t)(ultimoToque - (apagaEn - 30000)) > 0) apagaEn = 0; else duerme(); }   // se prendió por un aviso y nadie vino
  if (toques != bootToques) {
    const bool uno = (bootToques - toques) & 1; toques = bootToques;
    if (uno && modo != TUTOR && conectado && !grabando && modo != ESCUCHA && modo != COMPONE && modo != CALIBRA) {
      manda("toggle"); ultimoUso = ms; if (modo != REPRODUCTOR) { strlcpy(alerta, tocando ? "Música en pausa" : "Va la música", sizeof alerta); alertaHasta = ms + 1500; }
    }
  }
  if (!bootAbajo) usado = false;
  else if (!usado && ms - bootIni >= 400) {
    usado = true;
    if (modo != ESCUCHA && modo != COMPONE && modo != CALIBRA && modo != TUTOR && !grabando) {
      cortinaQuita(); despierta(); olvida = true; destino = -1; iris(0, 0, -1, 0); cual_ = 2; porManada = false; cambia(RADIO);
      if (conectado && nAg > 0 && (radio == R_LISTO || radio == R_RESPONDE)) { empiezaHabla(); hablando = true; }
    }
  }
  if (hablando) ultimoUso = ultimoToque = ms;
  if (hablando && !bootAbajo) {
    hablando = false; if (radio != R_HABLA) return;        // ya se canceló o se fue la Mac
    grabando = false;
    if (ms - hablaIni < 500) { radio = R_LISTO; manda("anula"); avisa("Mantén BOOT mientras hablas", 2500); } else { radio = R_PROCESA; manda("suelta"); }
  }
}

// ---- el radio del WiFi necesita memoria rápida: la pantalla le cede unas filas mientras esté prendido
static void memoria() {
  static int filas = enlaceQuiere() ? FILAS_RED : FILAS_TODAS; const int q = enlaceQuiere() ? FILAS_RED : enlaceQuieto() ? FILAS_TODAS : filas;
  if (q != filas && destino < 0 && !grabando) { if (q == FILAS_TODAS) enlacePermiso(false); pantallaMemoria(filas = q); sucio = true; inicioModo = millis(); cortinaNueva = cortina; }
  if (filas == FILAS_RED) enlacePermiso(true);
  enlaceDescansa(apagada);
  static const char *ant = ""; const char *f = enlaceFalla(); if (f != ant) { ant = f; if (f[0] && cortina) nota(f); }
}

// ---- agitar fuerte: al reloj desde donde sea; si estabas grabando, no se envía nada
static void sacudida() {
  if (agitada && modo == TUTOR && destino < 0) { agitada = false; if (leccion == L_AGITA) { despierta(); tutorBien(); } return; }
  if (!agitada || (destino >= 0 && destino != INICIO)) return;      // si va de camino a otra pantalla, espera a llegar
  cortinaQuita(); silencia(); despierta(); agitada = false; olvida = true; oprimido = -1; ultimoUso = ultimoToque = millis(); manda("agitada desde %d", modo);
  if (modo == ESCUCHA) { grabando = false; manda("cancel"); }
  else if (modo == RADIO && radio == R_HABLA) { grabando = false; radio = R_LISTO; manda("anula"); }
  paso = 0; viaja(INICIO);
}

// ---- girar: la imagen se apaga un instante, todo se reacomoda y vuelve a prenderse
static uint8_t brillo;
static void gira() {
  const int g = modo == CALIBRA ? 0 : giroFijo >= 0 ? giroFijo : traba >= 0 ? traba : giroPide;
  if (g == giroP || destino >= 0 || dedoAbajo || grabando) return;
  cortinaQuita(); if (!apagada) for (int b = brillo; b > 0; b -= 52) { pantallaBrillo(b); delay(12); }
  pantallaBrillo(brillo = 0); pantallaOrienta(g); planetaOrienta(); inicioOrienta(); preguntaMide();
  rollo = constrain(rollo, 0.f, fondoLista()); impulso = entra = 0; oprimido = -1; olvida = true; inicioModo = millis(); sucio = true;
  if (modo != CALIBRA) memo.putUChar("giro", g); manda("giro %d", g);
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

uint32_t usEnvio, cuadroN; static uint32_t usCuadro;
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
extern uint32_t usEnvio, cuadroN;
static void pastilla() {
  const int ox = (AN - PAN) / 2;
  if (alerta[0] && (int32_t)(alertaHasta - millis()) > 0) {
    rectangulo(24 + ox, 22, 320, 58, 29, AMBAR); rectangulo(26 + ox, 24, 316, 54, 27, CIRUELA); punto(52 + ox, 51, 7 + 2 * sinf(millis() * .008f), AMBAR, 1); textoCorto(F22, alerta, 72 + ox, 38, CREMA, 254); return;
  }
}
static bool prendida(int i) { return i == VOZ ? vozSi : i == MUSICA ? tocando : i == WIFI ? enlaceEstado() >= UNIDA : i == AVISOS ? avisos : i == GIRO && traba >= 0; }
static void pintaPieza(int i) {
  const Lugar p = pieza(i); const uint16_t TINTA = rgb(0x2A0F20);
  if (i < VOZ) {
    const float f = i ? (brilloMax - 24) / 231.f : volumen / 100.f; const int lleno = max((float)p.h, p.w * f); vidrio(p.x, p.y, p.w, p.h, p.h / 2.f, false);
    const bool hay = i || conectado; if (hay && f > 0) rectangulo(p.x, p.y, lleno, p.h, p.h / 2.f, i ? CREMA : ACENTO);
    adorno(i ? I_SOL : volumen ? I_ALTA : I_MUDO, p.x + 34, p.y + p.h / 2, 1, 0, hay && f > 0 ? TINTA : CREMA, hay ? 1 : .5f);
    char v[8]; snprintf(v, sizeof v, "%d %%", (int)lroundf(f * 100)); const int x = p.x + p.w - 22 - anchoTexto(F22, v), y = p.y + p.h / 2 - 14, orilla = f > 0 ? p.x + lleno : 0;
    if (hay) { recorteTexto(0, orilla); texto(F22, v, x, y, TINTA); recorteTexto(orilla); texto(F22, v, x, y, CREMA); recorteTexto(); }      // contrasta con lo que tiene detrás
    return;
  }
  static const char *const N[] = {"Voz", "Música", "WiFi", "Avisos", "Giro fijo", "Linterna"};
  const bool si = prendida(i), tenue = (i == WIFI && enlaceEstado() < BUSCA_RED) || (!conectado && i == MUSICA);
  const Masc &m = i == VOZ ? vozSi ? I_VOZ : I_SINVOZ : i == MUSICA ? tocando ? I_PAUSA : I_PLAY : i == WIFI ? I_WIFI : i == AVISOS ? avisos ? I_CAMPANA : I_CALLA : i == GIRO ? si ? I_CANDADO : I_GIRO : I_LUZ;
  const int s = agarrada == i ? 3 : 0; vidrio(p.x + s, p.y + s, p.w - 2 * s, p.h - 2 * s, 28, si);
  adorno(m, p.x + p.w / 2, p.y + 38, s ? .92f : 1, 0, si ? TINTA : CREMA, tenue ? .5f : 1); columna(p.x + p.w / 2); textoCentrado(F22, i == WIFI && !si && !tenue ? "Busca…" : N[i - VOZ], p.y + 66, si ? TINTA : tenue ? SUAVE : CREMA, p.w - 6); columna();
}
// La cortina se arma completa una vez; después solo se rehacen los renglones que cambiaron, y al deslizarla solo se copia.
static void pantallaCortina(float dt) {
  static int firma[PIEZAS]; static bool habia; int y0 = AL, y1 = 0;
  if (cortinaA != cortinaH) { cortinaH += (cortinaA - cortinaH) * min(1.f, dt * 15); if (fabsf(cortinaA - cortinaH) < 2) cortinaH = cortinaA; cortinaVe = true; }
  if (cortinaH <= 0 && !cortinaBaja) { cortinaQuita(); return; }
  for (int i = 0; i < PIEZAS; i++) {
    const int f = (i == VOLUMEN ? volumen : i == BRILLO ? brilloMax : i == WIFI ? enlaceEstado() : prendida(i)) * 4 + conectado * 2 + (i >= VOZ && agarrada == i);
    if (f != firma[i] || cortinaNueva) { firma[i] = f; const Lugar p = pieza(i); y0 = min(y0, p.y); y1 = max(y1, p.y + p.h); }
  }
  if (cortinaNueva) y0 = 0, y1 = AL;
  const bool aviso_ = alerta[0] && (int32_t)(alertaHasta - millis()) > 0, entera = cortinaVe || cortinaNueva || aviso_ || habia; habia = aviso_;
  if (y1 > y0) {
    y0 &= ~7; y1 = min(AL, (y1 + 7) & ~7); cortinaFondo(y0, y1);
    for (int i = 0; i < PIEZAS; i++) { const Lugar p = pieza(i); if (p.y < y1 && p.y + p.h > y0) pintaPieza(i); }
    if (cortinaNueva) rectangulo(AN / 2 - 32, AL - 16, 64, 5, 2, CREMA, .75f);
    cortinaGuarda(y0, y1);
  } else if (!entera) return;
  cortinaNueva = cortinaVe = false;
  if (entera || cortinaH < AL) { cortinaMuestra(cortinaH); if (aviso_) pastilla(); y0 = 0; y1 = AL; }
  uint32_t a = micros(); envia(y0, y1); usEnvio += micros() - a;
}
static void pantallaLinterna() { limpia(0, 0); rectangulo(0, 0, AN, AL, 0, 0xFFFF); envia(0, AL); if (millis() - linternaIni > 180000) { linterna = false; cortinaVe = sucio = true; } }      // a los 3 minutos se apaga: cuida la pantalla
static void dibujaBoton(int i) {
  if (modo == ESCUCHA) boton(i ? grabando || oido[0] ? B_SI : B_MIC2 : B_NO, DICTA[i].x, DICTA[i].y, oprimido == i);
  else boton(i ? tocando ? B_PAUSA : B_PLAY : B_MIC, JUGAR[i].x, JUGAR[i].y, oprimido == i);
}
static void escena(uint32_t ms, float dt) {
  const int ox = AP ? -28 : 0;                           // acostada: la capibara se corre y los botones van a su derecha
  static float compas; limpia(0, 250);
  for (int i = 0; i < 20; i++) {
    barra(27 + i * (AP ? 13 : 16), AP ? 8 : 10, 240, 8 + nivel[i] * 165, mezcla(NEGRO, ACENTO, 19 + nivel[i] * 13));
  }
  rectangulo(24, 240, AP ? 266 : 320, 6, 3, BLANCO);
  uint32_t t = ms - inicioAnim; float s = ms / 1000.f;
  if (modo == ESCUCHA) {
    capibara(cuadro(sEsc, nEsc, tEsc, t), 62 + ox, 2);
    const Masc *o[] = {&ONDA0, &ONDA1, &ONDA2};
    for (int i = 0; i < 3; i++) { float f = fmodf(s / 1.2f + i * .167f, 1); adorno(*o[i], 250 + ox, 56, .9f, 0, CREMA, .15f + .85f * (f < .4f ? f / .4f : (1 - f) / .6f)); }
  } else if (modo == COMPONE) {
    capibara(cuadro(sCom, nCom, tCom, t), 62 + ox, 2);
    static const struct { float x, y, e, d; uint16_t c; } Q[] = {{253, 39, 1, 0, ACENTO}, {303, 21, .76, .33, CREMA}, {303, 69, .88, .67, AMBAR}, {72, 36, .82, .5, ACENTO}};
    for (auto &q : Q) { float f = .5f - .5f * cosf(TWO_PI * (s / 1.8f + q.d)); adorno(CHISPA, q.x + ox, q.y, q.e * (.2f + .8f * f), 45 * f, q.c, f); }
  } else if (tocando) {
    compas += dt * bpm / 60; float f = fmodf(compas, 2);  // un vaivén por cada dos pulsos
    capibara(C_BAILA + (int)((f < 1 ? f : 2 - f) * (N_BAILA - 1) + .5f), 62 + ox, 2);
    vuela(NOTA2, RUTA[0], s / 2.7f, 234 + ox, 72, CREMA); vuela(NOTA1, RUTA[1], s / 2.7f + .333f, 234 + ox, 72, ACENTO); vuela(NOTA1, RUTA[2], s / 2.7f + .667f, 234 + ox, 72, AMBAR);
  } else {
    capibara(cuadro(sDue, nDue, tDue, t), 62 + ox, 2);
    for (int i = 0; i < 3; i++) vuela(ZETA, RUTA[3], s / 3.9f + i / 3.f, 224 + ox, 70, CREMA);
  }
  if (AP && conectado && modo != COMPONE) for (int i = 0; i < 2; i++) dibujaBoton(i);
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
    textoCentrado(F22, grabando ? "Te escucho" : oido[0] ? "¿Creo esta música?" : "No te oí", AP ? 256 : 250, ACENTO);
    const int yt = AP ? 284 : 276; if (oido[0]) textoDosLineas(F28, oido, yt, 29, CREMA); else textoDosLineas(F28, grabando ? "Dime qué quieres oír" : "Toca el micrófono y prueba otra vez", yt, 29, SUAVE);
    if (!AP) for (int i = 0; i < 2; i++) dibujaBoton(i);
  } else if (modo == COMPONE) {
    String q = String("“") + oido + "”";
    textoCentrado(F30, "Componiendo", AP ? 254 : 264, CREMA); if (AP) textoCentrado(F22, q.c_str(), 290, SUAVE); else textoDosLineas(F22, q.c_str(), 306, 28, SUAVE);
    for (int i = 0; i < 3; i++) rectangulo(AN / 2 - 38 + i * 30, AP ? 326 : 384, 16, 16, 8, ACENTO, .65f + .35f * sinf(ms * .0045f - i * .9f));
  } else if (!conectado) {
    textoCentrado(F30, "Gentlebara", 262, CREMA);
    textoDosLineas(F22, enlaceEstado() >= BUSCA_RED ? "Estoy buscando a tu Mac por WiFi" : "Conecta el USB y abre el puente en tu Mac", AP ? 302 : 306, 30, SUAVE);
  } else {
    textoCentrado(F30, titulo, AP ? 262 : 250, CREMA); textoCentrado(F22, ha ? aviso : info, AP ? 304 : 286, ha ? AMBAR : SUAVE);
    if (!AP) for (int i = 0; i < 2; i++) dibujaBoton(i);
  }
  marco(ms, 0); envia(250, AL);
}
static void pantallaPlaneta(uint32_t ms, float dt) {
  static char ant[300]; char a1[100], a3[64], junto[300]; const int nec = agentesCuenta('n'), tr = agentesCuenta('t'), fa = agentesCuenta('x');
  if (nAg < 0) strcpy(a1, "Abre Gentle Shell"); else if (!nAg) strcpy(a1, "Nadie por aquí");
  else if (nec) { int i = 0; while (ag[i].est != 'n') i++; snprintf(a1, sizeof a1, "%s te necesita", nec > 1 ? "Más de uno" : ag[i].nombre); }
  else if (fa) strcpy(a1, "Algo falló"); else if (tr) snprintf(a1, sizeof a1, "%d de %d trabajando", tr, nAg); else snprintf(a1, sizeof a1, nAg > 1 ? "%d agentes listos" : "1 agente listo", nAg);
  if (gastoHoy[0]) snprintf(a3, sizeof a3, "%s hoy · %s", gastoHoy, tokensHoy); else strcpy(a3, "Haciendo cuentas");
  Mundo m{tocando, bpm, nivel, {"", a1, radio == R_RESPONDE ? "Tienes una respuesta" : radio == R_ESPERA ? "Esperando respuesta" : "Háblales a tus agentes", a3, "Repasa aquí los gestos"}, usoMax, nec > 0};
  m.estado[0] = !conectado ? "Esperando a tu Mac" : tocando ? titulo : "En pausa";
  snprintf(junto, sizeof junto, "%s|%s|%s|%s", m.estado[0], a1, m.estado[2], a3); bool todo = planetaPaso(dt) || sucio || strcmp(ant, junto); strcpy(ant, junto); sucio = false;
  const bool orilla = !todo && cuadroN % 3 == 0; planetaDibuja(m, ms, todo); char hr[8]; if (inicioHora(hr, sizeof hr)) textoCentrado(F28, hr, 28, CREMA); pastilla(); marco(ms, dt, todo || orilla ? AL : LETRERO);
  uint32_t a = micros(); envia(0, todo ? AL : LETRERO, orilla); usEnvio += micros() - a;
}
static void pantallaInicioReloj(uint32_t ms, float dt) {
  const bool todo = inicioInclina(dt) || sucio || destino >= 0 || cuadroN % 3 == 0 || ms - inicioModo < 200; sucio = false;
  sinBorde(); inicioDibuja(ms, dt, tocando, bpm, nivel, todo); pastilla(); uint32_t a = micros(); envia(0, todo ? AL : CORTE_I); usEnvio += micros() - a;
}
static void pantallaPronto(uint32_t ms, float dt) {
  static const char *D = "Cada herramienta nueva nace como un lugar más";
  Mundo m{tocando, bpm, nivel, {}, -1, false}; limpia(0, AL); sucio = false;
  const int piso = AP ? 200 : 236; rectangulo(AN / 2 - 120, piso, 240, 6, 3, BLANCO); lugar(cual_, AN / 2, piso + 2, 0, AP ? 1.35f : 1.6f, m, ms);
  textoCentrado(F30, NOMBRE[cual_], piso + 18, CREMA); textoDosLineas(F22, D, piso + (AP ? 56 : 60), 28, SUAVE, AP ? 350 : 300);
  const int by = AP ? 306 : 368; rectangulo(AN / 2 - 110, by, 220, 46, 23, TINTE[cual_]); textoCentrado(F22, "Ver los gestos", by + 9, CIRUELA);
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
    if (es) rectangulo(18 + ex, y + 3, AN - 36, FILA - 6, 24, VINO);
    for (int k = 0; es && k < 3; k++) { int h = tocando ? 8 + 22 * fabsf(sinf(ms * .005f + k * 1.3f)) : 8; rectangulo(34 + k * 9 + ex, y + FILA / 2 + 15 - h, 6, h, 3, ACENTO); }
    int x = (es ? 70 : 34) + ex, w = AN - 34 - x + ex;
    textoCorto(F28, lista[i].n, x, y + 8, es ? ACENTO : CREMA, w); textoCorto(F22, lista[i].i, x, y + 43, SUAVE, w);
  }
  limpia(0, CAB - 4);
  textoCentrado(F28, "Tus canciones", 24, CREMA);
  if (!nLista) textoDosLineas(F22, "Pide una con el micrófono y aparecerá aquí", AL / 2 - 34, 30, SUAVE, AN - 78);
  if (m > 0) { const int v = AL - 168, h = v * v / (v + m); rectangulo(AN - 14, 80 + (int)(constrain(rollo / m, 0.f, 1.f) * (v - h)), 4, h, 2, BORDE); }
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
static void pantallaTutor(uint32_t ms, float dt) {
  sucio = false; Mundo m{tocando, bpm, nivel, {"Aquí suena tu música", "Aquí viven tus agentes", "Aquí hablas con ellos", "Aquí ves tu consumo", "Aquí repasas los gestos"}, usoMax, false};
  tutorialDibuja({leccion, logro > 0, dedoAbajo, conectado && !pruebaSola, hayMov, sostiene ? min(1.f, (ms - sostiene) / 900.f) : 0, ms}, m, dt);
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
  if (modo == INICIO && !memo.getBool("tutor", false)) modo = TUTOR;      // la primera vez, o si se fue la luz a medio tutorial
  chipsInicia(); inicioReloj(); hayMov = movimientoInicia(); hayPwr = encendidoInicia(); pinMode(0, INPUT_PULLUP);
  enlaceInicia(); hayPantalla = pantallaInicia(enlaceQuiere() ? FILAS_RED : FILAS_TODAS) && planetaInicia() && inicioInicia() && cortinaInicia(); brilloMax = memo.getUChar("brillo", 208); avisos = memo.getBool("avisos", true); vozSi = memo.getBool("voz", true); traba = memo.getChar("traba", -1); giroPide = memo.getUChar("giro", 0) & 3; hayMicro = microInicia(); vozInicia();
  secuencias();
  dedos = xQueueCreate(16, sizeof(Dedo));
  xTaskCreatePinnedToCore(tareaToque, "toque", 4096, nullptr, 4, nullptr, 0);
  xTaskCreatePinnedToCore(tareaMicro, "micro", 6144, nullptr, 3, nullptr, 0);
  ultimoUso = millis();
}
void loop() {
  static uint32_t ant = millis(), cuenta, desde;
  leeMac(); sacudida(); toque(); tutorPaso(); botones(); gira(); memoria();
  uint32_t ms = millis(); float dt = min(.1f, (ms - ant) / 1000.f); ant = ms;      // después de atender: ninguna espera empieza "en el futuro"
  CuentaVoz cv; if (vozTermino(cv)) manda("voz lista %u ms, %u huecos, %u malos, %u llenos", (unsigned)(cv.bytes / 32), (unsigned)cv.huecos, (unsigned)cv.malos, (unsigned)cv.llenos);
  if (apagada) { delay(15); return; }
  if ((tocando && modo != INICIO) || modo == ESCUCHA || modo == COMPONE || grabando) ultimoUso = ms;
  uint8_t b = (int32_t)(ms - ultimoUso) > 120000 ? min(60, brilloMax) : linterna ? 255 : brilloMax;         // descansa la pantalla tras 2 min dormida
  if (b != brillo) pantallaBrillo(brillo = b < brillo ? b : min<int>(b, brillo + 40));      // al girar, vuelve poco a poco
  if ((int32_t)(ms - ultimoToque) > 60000 && (modo == PLANETA || modo == PRONTO || modo == GASTO)) viaja(INICIO);      // sin uso, vuelve al reloj
  uint32_t u0 = micros(); cuadroN++; niveles(ms, dt); pasoViaje(dt);
  if (cortina && destino >= 0) cortinaQuita();
  if (linterna) pantallaLinterna(); else if (cortina) pantallaCortina(dt); else if (modo == LISTA) pantallaLista(ms, dt); else if (modo == CALIBRA) pantallaCalibra(ms); else if (modo == INICIO) pantallaInicioReloj(ms, dt); else if (modo == PLANETA) pantallaPlaneta(ms, dt); else if (modo == PRONTO) pantallaPronto(ms, dt); else if (modo == TUTOR) pantallaTutor(ms, dt); else if (modo > PRONTO) pantallaAgentes(ms, dt); else { escena(ms, dt); panel(ms); } usCuadro += micros() - u0;
  if (porPrender) { porPrender = false; pantallaPrende(true); }        // ya con la imagen al día
  cuenta++;
  if (ms - desde >= 5000) { if (conectado) manda("fps %u modo=%d dibujo=%u envio=%u us", (unsigned)(cuenta * 1000 / (ms - desde)), modo, (unsigned)((usCuadro - usEnvio) / cuenta), (unsigned)(usEnvio / cuenta)); cuenta = usCuadro = usEnvio = 0; desde = ms; }
  int falta = 25 - (int)(millis() - ms); if (falta > 0) delay(falta);
}
