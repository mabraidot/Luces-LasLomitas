/*
  Monitor.cpp - Implementacion del aviso de cortes.
*/

#include "Monitor.h"
#include "Config.h"
#include "Secrets.h"
#include "Clock.h"
#include "TimeSync.h"
#include "Net.h"
#include "Relay.h"
#include "Settings.h"
#include "Log.h"

#include <ESP8266WiFi.h>
#include <time.h>
#include <user_interface.h>     // rst_info y los codigos REASON_*

/*
  Lo que se guarda en la RAM con pila del DS1302.

  Los reinicios pendientes de informar van aca y no solo en la RAM de la ESP
  porque el caso que importa es justamente el de cortes seguidos: vuelve la
  luz, Starlink tarda en reconectar, y se vuelve a cortar antes de que el
  informe salga. Con dos lugares alcanza; si se llenan, se descarta el mas
  viejo.

  'packed' para que el tamaño no dependa del relleno del compilador: son 26
  de los 31 bytes disponibles.
*/
#define MON_RAM_MAGIC   0x4D31   // "M1"
#define MON_SLOTS       2

struct __attribute__((packed)) MonRam {
  uint16_t magic;
  uint32_t lastAlive;           // ultima señal de vida; 0 = sin dato
  uint8_t  count;               // reinicios pendientes de informar
  uint32_t start[MON_SLOTS];    // ultima señal de vida antes del reinicio
  uint32_t end[MON_SLOTS];      // hora del arranque; 0 = todavia sin hora
  uint8_t  reason[MON_SLOTS];   // rst_info.reason del arranque
  uint8_t  crc;
};

static_assert(sizeof(MonRam) <= 31, "la RAM del DS1302 tiene 31 bytes");

static MonRam ram;

// Lugar de la cola que corresponde a ESTE arranque, o -1 si ya se informo.
static int8_t  bootSlot    = -1;
static bool    bootRefined = false;   // su hora ya se corrigio con NTP

static uint32_t lastAliveAt = 0;

// Envios.
static bool     wasConnected = false;
static uint32_t nextTryAt    = 0;
static uint8_t  fails        = 0;      // fallas seguidas
static bool     everOk       = false;
static uint32_t lastOkMs     = 0;
static uint32_t lastOkEpoch  = 0;      // 0 = sin contacto en esta corrida
static uint32_t firstFailMs  = 0;

// Caida de internet a informar (no se persiste: si ademas se corta la luz,
// el informe del corte la cubre).
static bool     offPending = false;
static uint32_t offStart   = 0;
static uint32_t offEnd     = 0;

// Router en fabrica a informar (ver Net.cpp). 'routerAt' es 0 sin hora.
static bool     wasFallback   = false;
static bool     routerPending = false;
static uint32_t routerAt      = 0;

// Partes de las URLs de Secrets.h.
static bool     enabled = false;
static char     host[40];
static char     pathPing[80];
static char     pathFail[88];
static char     pathLog[88];

static IPAddress hostIp;
static bool      resolved   = false;
static uint32_t  resolvedAt = 0;

// ---- RAM del RTC ---------------------------------------------------------

static uint8_t crc8(const uint8_t *data, size_t len) {
  uint8_t crc = 0;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
    }
  }
  return crc;
}

static void saveRam() {
  ram.crc = crc8((const uint8_t *)&ram, sizeof(ram) - 1);
  clockRamWrite(&ram, sizeof(ram));
}

// Saca el reinicio mas viejo de la cola.
static void dropFirst() {
  for (uint8_t i = 1; i < ram.count; i++) {
    ram.start[i - 1]  = ram.start[i];
    ram.end[i - 1]    = ram.end[i];
    ram.reason[i - 1] = ram.reason[i];
  }
  if (ram.count > 0) {
    ram.count--;
  }
  bootSlot = (bootSlot <= 0) ? -1 : (int8_t)(bootSlot - 1);
}

// ---- Formatos ------------------------------------------------------------

// "05/12 21:14". El epoch es hora local contada como UTC (ver Clock.h).
static void formatTime(char *out, size_t size, uint32_t epoch) {
  time_t t = (time_t)epoch;
  struct tm tm;
  gmtime_r(&t, &tm);
  snprintf(out, size, "%02d/%02d %02d:%02d",
           tm.tm_mday, tm.tm_mon + 1, tm.tm_hour, tm.tm_min);
}

static void formatDuration(char *out, size_t size, uint32_t seconds) {
  uint32_t minutes = (seconds + 30) / 60;
  if (minutes < 1) {
    snprintf(out, size, "menos de 1 min");
  } else if (minutes < 60) {
    snprintf(out, size, "%lu min", (unsigned long)minutes);
  } else if (minutes < 24 * 60) {
    snprintf(out, size, "%lu h %lu min",
             (unsigned long)(minutes / 60), (unsigned long)(minutes % 60));
  } else {
    snprintf(out, size, "%lu d %lu h",
             (unsigned long)(minutes / 1440), (unsigned long)(minutes % 1440 / 60));
  }
}

/*
  Que fue el reinicio, segun el codigo de la ESP.

  "Power On" es el corte de luz. El reset externo tambien se cuenta como
  corte: es el pin RST, que en la instalacion nadie toca, y algunas placas
  informan asi el arranque en frio. Lo demas son reinicios con la luz
  presente: una falla, o una subida de firmware.
*/
static const char *rebootLabel(uint8_t reason) {
  switch (reason) {
    case REASON_DEFAULT_RST:      return "corte de luz";
    case REASON_EXT_SYS_RST:      return "corte de luz";
    case REASON_SOFT_RESTART:     return "reinicio por software";
    case REASON_WDT_RST:          return "reinicio por watchdog de hardware";
    case REASON_SOFT_WDT_RST:     return "reinicio por watchdog de software";
    case REASON_EXCEPTION_RST:    return "reinicio por excepcion";
    case REASON_DEEP_SLEEP_AWAKE: return "despertar";
    default:                      return "reinicio";
  }
}

// ---- HTTP ----------------------------------------------------------------

/*
  Separa "http://host/camino" en sus partes. Solo HTTP plano: ver Secrets.h.
*/
static bool splitUrl(const char *url, char *outHost, size_t hostSize,
                     char *outPath, size_t pathSize) {
  const char *prefix = "http://";
  if (strncmp(url, prefix, strlen(prefix)) != 0) {
    return false;
  }
  const char *h = url + strlen(prefix);
  const char *slash = strchr(h, '/');
  if (slash == nullptr || (size_t)(slash - h) >= hostSize) {
    return false;
  }
  memcpy(outHost, h, slash - h);
  outHost[slash - h] = '\0';
  return snprintf(outPath, pathSize, "%s", slash) < (int)pathSize;
}

static bool resolve() {
  if (resolved && millis() - resolvedAt < MON_DNS_TTL_MS) {
    return true;
  }
  IPAddress ip;
  if (!WiFi.hostByName(host, ip, MON_DNS_TIMEOUT_MS)) {
    return false;
  }
  hostIp     = ip;
  resolved   = true;
  resolvedAt = millis();
  return true;
}

/*
  POST minimo, armado a mano. HTTPClient tambien serviria, pero arma String
  por dentro (heap fragmentado, ver WebUi.cpp) y no deja acotar la
  resolucion del nombre, que con internet caido es lo que mas tarda.

  Solo interesa saber si respondio 200: healthchecks contesta "OK".
*/
static bool post(const char *path, const char *body) {
  if (!resolve()) {
    return false;
  }

  WiFiClient client;
  client.setTimeout(MON_CONNECT_TIMEOUT_MS);
  if (!client.connect(hostIp, 80)) {
    resolved = false;   // por si cambio la direccion
    return false;
  }

  size_t len = strlen(body);
  client.printf("POST %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: luces\r\n"
                "Content-Type: text/plain\r\nContent-Length: %u\r\n"
                "Connection: close\r\n\r\n",
                path, host, (unsigned)len);
  client.write((const uint8_t *)body, len);

  char line[16];
  size_t n = client.readBytesUntil('\n', line, sizeof(line) - 1);
  line[n] = '\0';
  client.stop();

  // "HTTP/1.1 200 OK"
  return n >= 12 && strncmp(line, "HTTP/1.", 7) == 0
         && strncmp(line + 8, " 200", 4) == 0;
}

// ---- Mensajes ------------------------------------------------------------

static bool sendReboot() {
  char text[120];
  char from[16], to[16], dur[24];
  uint8_t  reason = ram.reason[0];
  uint32_t start  = ram.start[0];
  uint32_t end    = ram.end[0];

  if (start != 0 && end != 0 && end >= start) {
    formatTime(from, sizeof(from), start);
    formatTime(to, sizeof(to), end);
    formatDuration(dur, sizeof(dur), end - start);
    snprintf(text, sizeof(text), "%s: %s -> %s (%s)",
             rebootLabel(reason), from, to, dur);
  } else if (end != 0) {
    formatTime(to, sizeof(to), end);
    snprintf(text, sizeof(text), "%s: arranco %s, sin dato de cuando se apago",
             rebootLabel(reason), to);
  } else {
    snprintf(text, sizeof(text), "%s: sin hora", rebootLabel(reason));
  }

  if (!post(pathLog, text)) {
    return false;
  }
  logPrintf("Monitor: informado %s", text);
  dropFirst();
  saveRam();
  return true;
}

static bool sendOffline() {
  char text[120];
  char from[16], to[16], dur[24];

  formatTime(from, sizeof(from), offStart);
  formatTime(to, sizeof(to), offEnd);
  formatDuration(dur, sizeof(dur), offEnd - offStart);

  // El comienzo es el ultimo contacto bueno: la caida empezo en algun momento
  // entre ese y el ping siguiente, hasta 5 min despues.
  snprintf(text, sizeof(text),
           "sin internet: ultimo contacto %s, volvio %s (%s)", from, to, dur);

  if (!post(pathLog, text)) {
    return false;
  }
  logPrintf("Monitor: informado %s", text);
  offPending = false;
  return true;
}

static bool sendRouter() {
  char text[120];
  char at[16];

  if (routerAt != 0) {
    formatTime(at, sizeof(at), routerAt);
    snprintf(text, sizeof(text),
             "router en configuracion de fabrica (red %s) desde %s",
             NET_FALLBACK_SSID, at);
  } else {
    snprintf(text, sizeof(text), "router en configuracion de fabrica (red %s)",
             NET_FALLBACK_SSID);
  }

  if (!post(pathLog, text)) {
    return false;
  }
  logPrintf("Monitor: informado %s", text);
  routerPending = false;
  return true;
}

static bool sendPing() {
  char text[96];
  char up[24];
  formatDuration(up, sizeof(up), millis() / 1000UL);

  /*
    En la red de fabrica el latido va a /fail: healthchecks marca el check
    caido y manda el mail en el momento, con este texto, en lugar de esperar
    a que deje de llegar. Asi no se confunde con un corte de luz. Al volver a
    la red propia, el primer latido normal lo da por recuperado.

    Sin estado de la luz ni del modo ausente: la red es abierta y el envio va
    en texto plano, cualquiera en el alcance lo puede leer.
  */
  if (netIsFallback()) {
    snprintf(text, sizeof(text),
             "router en fabrica, conectado a %s; encendida hace %s, %ld dBm",
             NET_FALLBACK_SSID, up, (long)netRssi());
    return post(pathFail, text);
  }

  snprintf(text, sizeof(text), "luz %s, ausente %s, encendida hace %s, %ld dBm, %u B",
           relayIsOn() ? "on" : "off",
           settings().absent ? "si" : "no",
           up, (long)netRssi(), (unsigned)ESP.getFreeHeap());

  return post(pathPing, text);
}

// ---- API -----------------------------------------------------------------

void monitorInit() {
  enabled = splitUrl(HC_PING_LATIDO, host, sizeof(host), pathPing, sizeof(pathPing))
            && splitUrl(HC_PING_LATIDO, host, sizeof(host), pathFail, sizeof(pathFail) - 5)
            && splitUrl(HC_PING_EVENTOS, host, sizeof(host), pathLog, sizeof(pathLog) - 4);
  if (enabled) {
    strcat(pathFail, "/fail");
    strcat(pathLog, "/log");
  } else {
    logPrintf("Monitor: URLs invalidas en Secrets.h (solo http://), desactivado");
  }

  MonRam stored;
  bool valid = clockRamRead(&stored, sizeof(stored))
               && stored.magic == MON_RAM_MAGIC
               && stored.count <= MON_SLOTS
               && stored.crc == crc8((const uint8_t *)&stored, sizeof(stored) - 1);

  if (valid) {
    ram = stored;
  } else {
    memset(&ram, 0, sizeof(ram));
    ram.magic = MON_RAM_MAGIC;
  }

  // Se anota este arranque en la cola: empezo en la ultima señal de vida de
  // la corrida anterior, y termina ahora (la hora se completa en cuanto la
  // haya; ver monitorLoop).
  if (ram.count == MON_SLOTS) {
    dropFirst();
  }
  bootSlot = (int8_t)ram.count++;
  ram.start[bootSlot]  = ram.lastAlive;
  ram.end[bootSlot]    = 0;
  ram.reason[bootSlot] = (uint8_t)ESP.getResetInfoPtr()->reason;
  bootRefined = false;

  // La señal de vida de ESTA corrida todavia no existe.
  ram.lastAlive = 0;
  saveRam();

  // Primera señal de vida y primer envio, cuanto antes.
  lastAliveAt  = millis() - MON_ALIVE_PERIOD_MS;
  nextTryAt    = millis() + MON_FIRST_PING_MS;
  wasConnected = false;

  logPrintf("Monitor: %s, %u informe(s) pendiente(s)",
            rebootLabel(ram.reason[bootSlot]), (unsigned)ram.count);
}

void monitorLoop() {
  uint32_t now = millis();

  /*
    Hora del arranque: la hora actual menos lo que lleva encendida. Primero
    con lo que haya (el RTC, que tiene pila) y una vez mas cuando NTP
    sincronice, porque el RTC de este proyecto atrasa y durante un corte
    largo no hay quien lo corrija.
  */
  if (bootSlot >= 0 && (ram.end[bootSlot] == 0 || (!bootRefined && timeSyncAge() >= 0))) {
    uint32_t epoch;
    if (timeSyncLocalNow(epoch)) {
      ram.end[bootSlot] = epoch - now / 1000UL;
      bootRefined = timeSyncAge() >= 0;
      saveRam();
    }
  }

  // Ultima señal de vida.
  if (now - lastAliveAt >= MON_ALIVE_PERIOD_MS) {
    lastAliveAt = now;
    uint32_t epoch;
    if (timeSyncLocalNow(epoch)) {
      ram.lastAlive = epoch;
      saveRam();
    }
  }

  if (!enabled) {
    return;
  }

  // Router en fabrica: se informa una vez por cada vez que pasa, aunque el
  // informe salga recien al volver a la red propia.
  bool fallback = netIsFallback();
  if (fallback && !wasFallback) {
    routerPending = true;
    uint32_t epoch;
    routerAt = timeSyncLocalNow(epoch) ? epoch : 0;
  }
  wasFallback = fallback;

  // Al (re)conectar el WiFi, probar enseguida en lugar de esperar el periodo.
  bool connected = netIsConnected();
  if (connected && !wasConnected) {
    nextTryAt = now + MON_FIRST_PING_MS;
  }
  wasConnected = connected;

  if ((int32_t)(now - nextTryAt) < 0) {
    return;
  }

  /*
    Un envio por vuelta. Los informes pendientes van antes que el latido; el
    de un reinicio espera a tener hora, salvo que no llegue nunca (RTC muerto
    y sin NTP), y a los 10 minutos sale igual.
  */
  bool rebootReady = ram.count > 0
                     && (ram.end[0] != 0 || now > 10UL * 60UL * 1000UL);
  bool ok;
  if (!connected) {
    ok = false;                // sin WiFi tambien es "sin conexion"
  } else if (rebootReady) {
    ok = sendReboot();
  } else if (offPending) {
    ok = sendOffline();
  } else if (routerPending) {
    ok = sendRouter();
  } else {
    ok = sendPing();
  }

  if (ok) {
    uint32_t epoch = 0;
    bool hasTime = timeSyncLocalNow(epoch);

    if (fails >= MON_OFFLINE_MIN_FAILS && lastOkEpoch != 0 && hasTime) {
      offPending = true;
      offStart   = lastOkEpoch;
      offEnd     = epoch;
    }
    if (fails > 0) {
      logPrintf("Monitor: conexion recuperada");
    }

    fails    = 0;
    everOk   = true;
    lastOkMs = now;
    if (hasTime) {
      lastOkEpoch = epoch;
    }

    bool more = (ram.count > 0 && ram.end[0] != 0) || offPending || routerPending;
    nextTryAt = now + (more ? MON_QUEUE_GAP_MS : MON_PING_PERIOD_MS);
  } else {
    if (fails == 0) {
      firstFailMs = now;
      logPrintf("Monitor: sin conexion con healthchecks");
    }
    if (fails < 255) {
      fails++;
    }
    nextTryAt = now + MON_RETRY_MS;
  }
}

const char *monitorStateText() {
  static char text[64];
  char ago[24];

  if (!enabled) {
    return "desactivado (revisar Secrets.h)";
  }

  if (fails > 0) {
    formatDuration(ago, sizeof(ago), (millis() - firstFailMs) / 1000UL);
    snprintf(text, sizeof(text), "sin conexion hace %s", ago);
  } else if (everOk) {
    formatDuration(ago, sizeof(ago), (millis() - lastOkMs) / 1000UL);
    snprintf(text, sizeof(text), "ok, ultimo envio hace %s", ago);
  } else {
    snprintf(text, sizeof(text), "todavia sin enviar");
  }

  uint8_t pending = ram.count + (offPending ? 1 : 0) + (routerPending ? 1 : 0);
  if (pending > 0) {
    size_t len = strlen(text);
    snprintf(text + len, sizeof(text) - len, ", %u pendiente(s)", (unsigned)pending);
  }
  return text;
}
