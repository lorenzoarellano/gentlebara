#include "enlace.h"
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <WiFi.h>
#include <freertos/idf_additions.h>
#include <mbedtls/base64.h>
#include <mbedtls/platform.h>
void avisaCable(const char *f, ...);                     // main.cpp: escribe siempre por USB
static Preferences memo; static char red[33], clave[65], psk[65], mac[64], casa[16]; static uint16_t puerto;
static volatile bool prendida, permiso, cable, radio, descansa, cambio; static volatile uint32_t forzada; static volatile bool pideLista;      // forzada: se está configurando, aunque haya cable
static volatile Enlace estado = SIN_RED; static const char *volatile falla = ""; static volatile int razon;
static StreamBufferHandle_t entra, sale; constexpr size_t TAM = 32768;
// La identidad la prueba la clave compartida; ECDHE da una llave nueva en cada conexión: lo de ayer no se puede abrir con la de hoy.
static const int CIFRAS[] = {MBEDTLS_TLS_ECDHE_PSK_WITH_AES_256_CBC_SHA384, MBEDTLS_TLS_ECDHE_PSK_WITH_AES_128_CBC_SHA256, 0};

Enlace enlaceEstado() { return !red[0] ? SIN_RED : !prendida ? RED_APAGADA : cable && !forzada ? EN_ESPERA : estado < BUSCA_RED ? BUSCA_RED : estado; }
const char *enlaceFalla() { return falla; }
bool enlaceQuiere() { return forzada || (prendida && red[0]); }
bool enlaceQuieto() { return !radio; }
void enlacePermiso(bool si) { permiso = si; }
void enlaceCable(bool hay) { cable = hay; }
void enlaceDescansa(bool si) { descansa = si; }
void enlacePrende(bool si) { if (si == prendida) return; prendida = si; falla = ""; memo.putBool("on", si); }
size_t enlaceLee(uint8_t *b, size_t n) { return entra ? xStreamBufferReceive(entra, b, n, 0) : 0; }
bool enlaceManda(const void *a, size_t na, const void *b, size_t nb) {
  if (estado != UNIDA) return false;
  for (int i = 0; xStreamBufferSpacesAvailable(sale) < na + nb + 1; i++) { if (i > 60 || estado != UNIDA) return false; vTaskDelay(pdMS_TO_TICKS(5)); }
  xStreamBufferSend(sale, a, na, 0); if (nb) xStreamBufferSend(sale, b, nb, 0); xStreamBufferSend(sale, "\n", 1, 0); return true;
}
static bool descifra(const char *s, char *d, size_t cabe) { size_t n; if (mbedtls_base64_decode((uint8_t *)d, cabe - 1, &n, (const uint8_t *)s, strlen(s))) return false; d[n] = 0; return strlen(d) == n; }
void enlaceOrden(char *l) {
  if (!strcmp(l, "$busca")) { forzada = millis() | 1; pideLista = true; return; }
  if (!strcmp(l, "$fin")) { forzada = 0; return; }
  if (!strcmp(l, "$olvida")) { memo.clear(); red[0] = clave[0] = psk[0] = mac[0] = 0; prendida = false; forzada = 0; cambio = true; avisaCable("red olvidada"); return; }
  if (!strncmp(l, "$red ", 5)) {                          // $red nombre contraseña clave mac puerto dirección (los tres de texto, en base64)
    char *t[6] = {}; int n = 0; for (char *p = strtok(l + 5, " "); p && n < 6; p = strtok(nullptr, " ")) t[n++] = p;
    static char r[33], c[65], m[64]; const bool bien = n >= 5 && strlen(t[2]) == 64 && strspn(t[2], "0123456789abcdef") == 64 && descifra(t[0], r, sizeof r) && r[0] && (!strcmp(t[1], "-") ? (c[0] = 0, true) : descifra(t[1], c, sizeof c)) && descifra(t[3], m, sizeof m) && m[0] && atoi(t[4]) > 1023;
    if (!bien) { avisaCable("red mal"); return; }
    strcpy(red, r); strcpy(clave, c); strcpy(mac, m); strcpy(psk, t[2]); puerto = atoi(t[4]); strlcpy(casa, t[5] ? t[5] : "", sizeof casa); memo.putString("casa", casa); memset(c, 0, sizeof c);
    memo.putString("red", red); memo.putString("clave", clave); memo.putString("psk", psk); memo.putString("mac", mac); memo.putUShort("puerto", puerto); memo.putBool("on", true);
    prendida = true; forzada = millis() | 1; falla = ""; cambio = true; avisaCable("red guardada");
  }
}
static void apagaRadio() { if (!radio) return; WiFi.disconnect(true); WiFi.mode(WIFI_OFF); radio = false; estado = BUSCA_RED; }
static bool prendeRadio() { if (radio) return true; if (!permiso) return false; WiFi.persistent(false); WiFi.setHostname("gentlebara"); if (!WiFi.mode(WIFI_STA)) { falla = "Sin memoria para el WiFi"; return false; } return radio = true; }
static void listaRedes() {
  pideLista = false; WiFi.disconnect(); const int n = WiFi.scanNetworks(); uint8_t b[48]; size_t t;
  for (int i = 0; i < n && i < 24; i++) { const String s = WiFi.SSID(i); if (!s.length() || mbedtls_base64_encode(b, sizeof b, &t, (const uint8_t *)s.c_str(), s.length())) continue; b[t] = 0; avisaCable("red ve %d %d %s", WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? 0 : 1, b); }
  WiFi.scanDelete(); avisaCable("red lista %d", n);
}
// El cifrado pide bloques de 16 KB: no caben en la memoria rápida que deja la pantalla, así que lo grande va a la otra.
static void *aparta(size_t n, size_t t) { return n * t >= 512 ? heap_caps_calloc_prefer(n, t, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) : heap_caps_calloc_prefer(n, t, 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
static int motivo(int r) { return r == WIFI_REASON_AUTH_FAIL || r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || r == WIFI_REASON_HANDSHAKE_TIMEOUT ? 2 : r == WIFI_REASON_NO_AP_FOUND || (r >= 210 && r <= 212) ? 1 : 0; }      // después llegan avisos que no dicen nada: se queda el que sí
static void tareaRed(void *) {
  static NetworkClientSecure c; static uint8_t b[1400]; uint32_t ini = 0, pausa = 0, latido = 0, llego = 0; int fallas = 0; bool llamando = false, dormida = false; Enlace dicho = SIN_RED;
  auto cuelga = [&] { c.stop(); estado = BUSCA_RED; llamando = false; };
  for (;;) {
    const uint32_t ms = millis();
    if (forzada && ms - forzada > 180000) forzada = 0;
    if (cambio) { cambio = false; if (radio) { cuelga(); WiFi.disconnect(); } fallas = 0; pausa = 0; }
    if (!(forzada || (prendida && red[0] && !cable))) { if (radio) { cuelga(); apagaRadio(); } fallas = 0; pausa = 0; vTaskDelay(pdMS_TO_TICKS(100)); continue; }
    if (!prendeRadio()) { vTaskDelay(pdMS_TO_TICKS(200)); continue; }
    if (pideLista) { cuelga(); listaRedes(); continue; }
    if (!red[0]) { vTaskDelay(pdMS_TO_TICKS(50)); continue; }
    if (forzada && estado != dicho) { dicho = estado; avisaCable("red estado %d %d", estado, estado >= BUSCA_MAC ? WiFi.RSSI() : 0); }
    if (WiFi.status() != WL_CONNECTED) {
      if (estado != BUSCA_RED) cuelga();
      if (!llamando) { if (pausa && (int32_t)(ms - pausa) < 0) { vTaskDelay(pdMS_TO_TICKS(50)); continue; } razon = 0; WiFi.begin(red, clave[0] ? clave : nullptr); llamando = true; ini = ms; }
      else if (ms - ini > 15000) {
        const int r = razon; falla = r == 2 ? "La contraseña no sirvió" : r == 1 ? "No encuentro tu red" : "La red no contesta";
        if (forzada) avisaCable("red falla %d %s", r, falla); WiFi.disconnect(); llamando = false; pausa = (millis() + min(60, 5 << min(fallas++, 4)) * 1000) | 1;
      }
      vTaskDelay(pdMS_TO_TICKS(50)); continue;
    }
    if (estado != UNIDA) {
      if (estado != BUSCA_MAC) { estado = BUSCA_MAC; fallas = 0; pausa = 0; falla = ""; WiFi.setSleep(false); dormida = false; continue; }
      if (pausa && (int32_t)(ms - pausa) < 0) { vTaskDelay(pdMS_TO_TICKS(50)); continue; }
      IPAddress ip; c.stop(); c.setPreSharedKey("gentlebara", psk); c.setCiphers(CIFRAS); c.setHandshakeTimeout(8); c.setConnectionTimeout(4000); c.setPlainStart(); const bool halla = WiFi.hostByName(mac, ip) == 1 || ip.fromString(casa);      // su nombre en la red; si el módem no lo da, su última dirección
      if (halla && c.connect(ip, puerto) && c.startTLS()) {      // con clave compartida, connect() no negocia el cifrado: hay que pedirlo, o se daría por unida sin comprobar nada
        c.setNoDelay(true); xStreamBufferReset(entra); xStreamBufferReset(sale); estado = UNIDA; falla = ""; fallas = 0; pausa = 0; latido = llego = millis(); }
      else { if (fallas >= 2) falla = halla ? "Tu Mac no contesta" : "No encuentro tu Mac"; if (forzada) avisaCable("red mac %d", halla); pausa = (millis() + min(30, 2 << min(fallas++, 4)) * 1000) | 1; }
      continue;
    }
    bool hizo = false; int n = c.available();
    if (n > 0) { llego = ms; const size_t cabe = xStreamBufferSpacesAvailable(entra); n = min<int>(min<size_t>(n, sizeof b), cabe); if (n > 0 && (n = c.read(b, n)) > 0) { xStreamBufferSend(entra, b, n, 0); hizo = true; } }
    if (const size_t k = xStreamBufferReceive(sale, b, sizeof b, 0)) { hizo = true; latido = ms; if (c.write(b, k) != k) { cuelga(); continue; } }
    else if (ms - latido > 3000) { latido = ms; if (c.write((const uint8_t *)"~\n", 2) != 2) { cuelga(); continue; } }
    if (!c.connected() || (ms > llego && ms - llego > 10000)) { cuelga(); continue; }
    if (descansa != dormida) { dormida = descansa; WiFi.setSleep(dormida); }
    if (!hizo) vTaskDelay(pdMS_TO_TICKS(3)); else taskYIELD();
  }
}
void enlaceInicia() {
  mbedtls_platform_set_calloc_free(aparta, heap_caps_free); memo.begin("red"); memo.getString("red", red, sizeof red); memo.getString("clave", clave, sizeof clave); memo.getString("psk", psk, sizeof psk); memo.getString("mac", mac, sizeof mac); memo.getString("casa", casa, sizeof casa); puerto = memo.getUShort("puerto", 0); prendida = memo.getBool("on", false);
  entra = xStreamBufferCreateWithCaps(TAM, 1, MALLOC_CAP_SPIRAM); sale = xStreamBufferCreateWithCaps(TAM, 1, MALLOC_CAP_SPIRAM); if (!entra || !sale) return;
  WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t i) { razon = max((int)razon, motivo(i.wifi_sta_disconnected.reason)); }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  xTaskCreatePinnedToCore(tareaRed, "red", 6656, nullptr, 1, nullptr, 0);
}
