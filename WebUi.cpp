/*
  WebUi.cpp - Implementacion del servidor web.

  Todo lo que se manda se arma con snprintf sobre un buffer static. Nunca con
  String: fragmenta el heap y a las horas de uptime la ESP se reinicia sola.
  Es la causa numero uno de reinicios misteriosos en proyectos ESP8266 con
  servidor web.
*/

#include "WebUi.h"
#include "Config.h"
#include "Page.h"
#include "Icon.h"
#include "Clock.h"
#include "LightSensor.h"
#include "Relay.h"
#include "Button.h"
#include "Net.h"
#include "Gateway.h"
#include "Log.h"
#include "Settings.h"
#include "LightController.h"
#include "TimeSync.h"
#include "Climate.h"

#include <ESP8266WebServer.h>
#include <stdarg.h>

static ESP8266WebServer server(WEB_PORT);

/*
  Acota cuanto puede frenar a la placa un cliente que deja de recibir: un
  celular que se bloquea o sale del alcance a mitad de una respuesta. Mandar
  bloquea el loop, la llave y las reglas de la luz incluidas, y el core espera
  5 s sin avance por cada escritura. Va al principio de cada respuesta, porque
  el core repone sus 5 s en cada pedido.
*/
static void limitSend() {
  server.client().setTimeout(WEB_SEND_MS);
}

// El motivo del reinicio se captura una sola vez: getResetReason() devuelve un
// String, y no conviene llamarlo en cada pedido HTTP.
static char resetReason[24] = "?";

/*
  Los valores del sensor viajan en decimas, como enteros, o null sin lectura:
  el mismo formato que usa el termometro.
*/
struct ClimateText {
  char t[8], h[8], dp[8], p[8];
};

static void tenths(char *out, size_t size, bool has, float value) {
  if (has && !isnan(value)) {
    snprintf(out, size, "%d", (int)lroundf(value * 10.0f));
  } else {
    snprintf(out, size, "null");
  }
}

static void climateFormat(ClimateText &c) {
  bool has = climateHasReading();
  tenths(c.t,  sizeof(c.t),  has, climateTemp());
  tenths(c.h,  sizeof(c.h),  has, climateHum());
  tenths(c.dp, sizeof(c.dp), has, climateDewPoint());
  tenths(c.p,  sizeof(c.p),  has, climatePressure());
}

// Todo lo del sensor, para que lo consulte el termometro (README.md, la web).
static void sendClimate() {
  limitSend();
  static char body[200];
  ClimateText c;
  climateFormat(c);

  snprintf(body, sizeof(body),
           "{\"r\":%u,\"t\":%s,\"h\":%s,\"dp\":%s,\"p\":%s,\"age\":%lu,"
           "\"sen\":\"%s\",\"sf\":%lu}",
           climateHasReading() ? 1u : 0u, c.t, c.h, c.dp, c.p,
           (unsigned long)climateAge(), climateStateText(),
           (unsigned long)climateFailures());
  server.sendHeader(F("Cache-Control"), F("no-store"));
  server.send(200, F("application/json"), body);
}

static void sendStatus() {
  limitSend();
  static char status[900];
  char ip[16];

  ClimateText cl;
  climateFormat(cl);

  IPAddress addr = netIP();
  snprintf(ip, sizeof(ip), "%u.%u.%u.%u", addr[0], addr[1], addr[2], addr[3]);

  const SettingsData &cfg = settings();

  snprintf(status, sizeof(status),
           "{\"on\":%u,\"l\":%u,\"r\":%u,\"rdy\":%u,\"sw\":%u,"
           "\"t\":\"%s\",\"rtc\":%u,\"arm\":%u,\"mode\":\"%s\","
           "\"why\":\"%s\",\"cd\":%d,\"cu\":%d,\"lb\":%u,\"cs\":%u,\"ntp\":%ld,"
           "\"src\":\"%s\",\"te\":%s,\"hu\":%s,\"dp\":%s,\"pr\":%s,\"sen\":\"%s\","
           "\"th\":%u,\"hy\":%u,\"bt\":%u,\"w0\":%u,\"w1\":%u,"
           "\"mx\":%u,\"rn\":%u,\"rd\":%u,"
           "\"ab\":%u,\"to\":%d,\"ho\":%d,\"btx\":%u,\"sim\":\"%s\","
           "\"ip\":\"%s\",\"db\":%ld,\"gw\":%ld,\"zr\":%lu,\"up\":%lu,\"heap\":%u,"
           "\"rst\":\"%s\"}",
           relayIsOn() ? 1u : 0u,
           (unsigned)lightSensorLevel(),
           (unsigned)lightSensorRaw(),
           lightSensorReady() ? 1u : 0u,
           buttonIsClosed() ? 1u : 0u,
           clockDateTimeText(),
           clockIsOk() ? 1u : 0u,
           lightControllerArmed() ? 1u : 0u,
           lightControllerModeText(),
           lightControllerLastReason(),
           (int)lightControllerConfirmLeft(),
           (int)lightControllerClearLeft(),
           (unsigned)lightControllerLampBoost(),
           lightControllerClearUnsafe() ? 1u : 0u,
           (long)timeSyncAge(),
           timeSyncSourceText(),
           cl.t, cl.h, cl.dp, cl.p, climateStateText(),
           (unsigned)cfg.threshold,
           (unsigned)cfg.hysteresis,
           (unsigned)cfg.bedtime,
           (unsigned)cfg.windowStart,
           (unsigned)cfg.windowEnd,
           (unsigned)cfg.maxOnMinutes,
           (unsigned)cfg.rawNight,
           (unsigned)cfg.rawDay,
           (unsigned)cfg.absent,
           (int)cfg.tempOffset, (int)cfg.humOffset,
           (unsigned)lightControllerBedtimeToday(),
           lightControllerSimText(),
           ip,
           (long)netRssi(),
           (long)gatewayAge(),
           (unsigned long)gatewayResets(),
           millis() / 1000UL,
           (unsigned)ESP.getFreeHeap(),
           resetReason);

  server.send(200, F("application/json"), status);
}

/*
  Manifiesto de aplicacion web. Es lo que hace que Android use el icono del
  foco y el fondo de la pagina al agregar el acceso directo, en lugar de una
  captura recortada.

  'purpose: any maskable' le dice a Android que puede recortar el icono en
  circulo o en cuadrado redondeado: el dibujo esta dentro de la zona segura y
  el resto se rellena con el mismo fondo, sin cuadrado blanco alrededor.
*/
static const char MANIFEST_JSON[] PROGMEM =
  "{\"name\":\"Las Lomitas\",\"short_name\":\"Las Lomitas\","
  "\"description\":\"Luces exteriores\",\"start_url\":\"/\","
  "\"display\":\"standalone\",\"orientation\":\"portrait\","
  "\"background_color\":\"#0d1117\",\"theme_color\":\"#0d1117\","
  "\"icons\":[{\"src\":\"/i.png\",\"sizes\":\"512x512\","
  "\"type\":\"image/png\",\"purpose\":\"any maskable\"}]}";

static void handleRoot() {
  limitSend();
  /*
    La pagina NO se cachea, a proposito.

    El uso desde el celular es esporadico: pueden pasar semanas sin que nadie
    abra la web mientras las luces funcionan solas. Con ese patron, cualquier
    max-age razonable vence antes del proximo uso, asi que la cache no ahorra
    nada -- y en cambio garantiza confusion cada vez que se reprograma la
    placa, porque el celular puede seguir mostrando la version anterior.

    El costo de no cachear son unos 5 kB por apertura, unos 50 ms en la red
    local. El icono y el manifiesto SI se cachean: esos se piden en cada carga
    de la pagina y pesan tres veces mas que ella.
  */
  server.sendHeader(F("Cache-Control"), F("no-store"));
  server.send_P(200, PSTR("text/html; charset=utf-8"), PAGE_HTML);
}

static void handleManifest() {
  limitSend();
  server.sendHeader(F("Cache-Control"), F("public, max-age=86400"));
  server.send_P(200, PSTR("application/manifest+json"), MANIFEST_JSON);
}

static void handleIcon() {
  limitSend();
  server.sendHeader(F("Cache-Control"), F("public, max-age=604800"));
  server.send_P(200, PSTR("image/png"),
                (const char *)ICON_PNG, (size_t)ICON_PNG_LEN);
}

static void handleToggle() {
  // Nadie fuera de LightController toca Relay: el toque en el foco es un
  // evento manual como el de la llave, y el controlador es el que decide.
  lightControllerManualToggle();
  sendStatus();
}

/*
  Lee un entero de la query string. Si el parametro no vino, devuelve el valor
  actual: asi se puede mandar un solo ajuste sin pisar los demas.
*/
static uint16_t argOr(const char *name, uint16_t fallback) {
  if (!server.hasArg(name)) {
    return fallback;
  }
  long value = server.arg(name).toInt();
  if (value < 0) {
    return 0;
  }
  if (value > 65535) {
    return 65535;
  }
  return (uint16_t)value;
}

// Lo mismo, para los ajustes que pueden ser negativos.
static int8_t argSigned(const char *name, int8_t fallback, int limit) {
  if (!server.hasArg(name)) {
    return fallback;
  }
  long value = server.arg(name).toInt();
  return (int8_t)constrain(value, (long)-limit, (long)limit);
}

static void handleConfig() {
  const SettingsData &cur = settings();
  SettingsData next;

  next.threshold    = (uint8_t)argOr("th", cur.threshold);
  next.hysteresis   = (uint8_t)argOr("hy", cur.hysteresis);
  next.bedtime      = argOr("bt", cur.bedtime);
  next.windowStart  = argOr("w0", cur.windowStart);
  next.windowEnd    = argOr("w1", cur.windowEnd);
  next.maxOnMinutes = argOr("mx", cur.maxOnMinutes);
  next.rawNight     = argOr("rn", cur.rawNight);
  next.rawDay       = argOr("rd", cur.rawDay);
  next.absent       = (uint8_t)(argOr("ab", cur.absent) ? 1 : 0);
  next.tempOffset   = argSigned("to", cur.tempOffset, SET_TEMP_OFFSET_MAX);
  next.humOffset    = argSigned("ho", cur.humOffset, SET_HUM_OFFSET_MAX);
  next.spare        = 0;

  /*
    Corregir el sensor de temperatura no toca las luces: avisarle al
    controlador descartaria el plan del modo ausente de esta noche. Se compara
    antes de guardar, porque 'cur' es el ajuste vivo.
  */
  bool lights = memcmp(&next, &cur, offsetof(SettingsData, tempOffset)) != 0;

  if (settingsSave(next) && lights) {
    // La calibracion pudo cambiar los extremos de la escala: hay que
    // recalcular los logaritmos que LightSensor tiene precalculados.
    lightSensorReloadCalibration();

    // Y los horarios pudieron cambiar: si la hora de dormir quedo en el
    // pasado, su cruce ya no va a ocurrir y hay que aplicarla ahora.
    lightControllerSettingsChanged();
  }

  sendStatus();
}

// Por linea: el texto, comillas y coma, mas la antiguedad y los corchetes.
static char    json[LOG_LINES * (LOG_LINE_LEN + 16) + 64];
static size_t  jsonLen = 0;

/*
  Agrega al buffer sin pasarse nunca.

  snprintf devuelve lo que HABRIA escrito, no lo que escribio. Acumular ese
  valor a ciegas ('n += snprintf(buf + n, sizeof(buf) - n, ...)') es un error
  clasico: si en algun momento trunca, n queda mayor que el buffer y en la
  llamada siguiente 'sizeof(buf) - n' se desborda en size_t, dando un tamano
  gigante y una escritura fuera de rango. Aca se recorta despues de cada uso.
*/
static void jsonAppend(const char *fmt, ...) {
  if (jsonLen >= sizeof(json) - 1) {
    return;
  }

  va_list args;
  va_start(args, fmt);
  int written = vsnprintf(json + jsonLen, sizeof(json) - jsonLen, fmt, args);
  va_end(args);

  if (written < 0) {
    return;
  }
  jsonLen += (size_t)written;
  if (jsonLen > sizeof(json) - 1) {
    jsonLen = sizeof(json) - 1;   // hubo truncamiento
  }
}

static void handleLog() {
  limitSend();
  // Las lineas ya vienen sanitizadas desde Log.cpp, asi que entran al JSON sin
  // escapar nada.
  //
  // Cada linea va con su antiguedad en segundos, y 'now' es la hora actual en
  // la escala de clockEpoch(): el navegador resta y obtiene la fecha de cada
  // linea. Sin reloj 'now' va null y la pagina muestra solo la antiguedad.
  uint8_t count = logCount();

  char now[12] = "null";
  uint32_t epoch;
  if (clockEpoch(epoch)) {
    snprintf(now, sizeof(now), "%lu", (unsigned long)epoch);
  }

  jsonLen = 0;
  jsonAppend("{\"n\":%lu,\"now\":%s,\"lines\":[",
             (unsigned long)logTotal(), now);

  for (uint8_t i = 0; i < count; i++) {
    jsonAppend("%s[%lu,\"%s\"]", (i == 0) ? "" : ",",
               (unsigned long)logLineAge(i), logLine(i));
  }

  jsonAppend("]}");
  server.send(200, F("application/json"), json);
}

static void handleNotFound() {
  server.send(404, F("text/plain"), F("no existe"));
}

void webUiInit() {
  strncpy(resetReason, ESP.getResetReason().c_str(), sizeof(resetReason) - 1);
  resetReason[sizeof(resetReason) - 1] = '\0';

  server.on("/",              HTTP_GET,  handleRoot);
  server.on("/s",             HTTP_GET,  sendStatus);
  server.on("/clima",         HTTP_GET,  sendClimate);
  server.on("/l",             HTTP_GET,  handleLog);
  server.on("/i.png",         HTTP_GET,  handleIcon);
  server.on("/m.webmanifest", HTTP_GET,  handleManifest);
  server.on("/t",             HTTP_POST, handleToggle);
  server.on("/c",             HTTP_POST, handleConfig);
  server.onNotFound(handleNotFound);

  /*
    Conexiones persistentes. El core las trae DESACTIVADAS
    (_keepAlive = false), asi que sin esto cada pedido abre y cierra su propia
    conexion TCP. La pagina consulta /s cada 2 segundos: son ~1800 conexiones
    por hora, y cada una deja un socket en TIME_WAIT un rato despues de
    cerrarse.

    La lwip de la ESP8266 tiene pocos PCB disponibles, asi que se agotan y las
    conexiones nuevas se rechazan hasta que se liberan. Con keep-alive todo el
    sondeo reutiliza una sola conexion. (Esto es distinto del problema de
    resolucion de nombres: aca la conexion se rechaza, alla nunca se intenta.)
  */
  server.keepAlive(true);

  server.begin();
  logPrintf("Web: servidor en el puerto %u", WEB_PORT);
}

void webUiLoop() {
  /*
    En la red de fabrica (abierta, ver Net.h) la web se apaga del todo: no
    tiene contrasena, y cualquiera en el alcance podria prender las luces o
    ver que el modo ausente esta activo. No alcanza con dejar de atender: el
    puerto seguiria aceptando conexiones, que se acumulan sin respuesta.
  */
  static bool serving = true;
  bool allowed = !netIsFallback();

  if (allowed != serving) {
    serving = allowed;
    if (serving) {
      server.begin();
      logPrintf("Web: servidor de vuelta en el puerto %u", WEB_PORT);
    } else {
      server.stop();
      logPrintf("Web: servidor apagado en la red de fabrica");
    }
  }

  if (serving) {
    server.handleClient();
  }
}
