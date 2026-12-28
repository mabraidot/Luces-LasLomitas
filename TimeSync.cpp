/*
  TimeSync.cpp - Implementacion de la puesta en hora.
*/

#include "TimeSync.h"
#include "Config.h"
#include "LightController.h"
#include "Net.h"
#include "Log.h"

#include <WiFiUdp.h>
#include <time.h>
#include <sys/time.h>
#include <coredecls.h>          // settimeofday_cb
#include <sntp.h>

// ---- Ultima puesta en hora -----------------------------------------------

static bool     synced     = false;
static char     source[24] = "sin hora";
static uint32_t refUtc     = 0;       // hora puesta, y cuando
static uint64_t refMicros  = 0;

// ---- Cliente del termometro ----------------------------------------------

static WiFiUDP   udp;
static bool      listening  = false;
static IPAddress server;
static bool      haveServer = false;
static bool      waiting    = false;
static uint32_t  askedAt    = 0;
static uint32_t  nextAskAt  = 0;
static uint8_t   tries      = 0;
static char      askId[9]   = "";

// ---- NTP de respaldo -----------------------------------------------------

static bool     ntpOn        = false;
static bool     ntpFired     = false;
static bool     wasConnected = false;
static uint32_t aloneSince   = 0;     // desde cuando no contesta el termometro

/*
  Registra una puesta en hora ya hecha y avisa al controlador si el reloj
  salto. La hora anterior se reconstruye con micros64(), que settimeofday() no
  toca: asi sirve tambien para SNTP, que cambia el reloj por su cuenta.
*/
static void noteSync(const char *from) {
  uint64_t nowMicros = micros64();
  uint32_t utc       = (uint32_t)time(nullptr);

  int64_t diff = 0;
  if (synced) {
    diff = (int64_t)utc
           - ((int64_t)refUtc + (int64_t)((nowMicros - refMicros) / 1000000ULL));
  }
  bool jump = !synced || diff >= TIME_JUMP_SECONDS || diff <= -TIME_JUMP_SECONDS;

  if (jump || strcmp(source, from) != 0) {
    logPrintf("Hora: puesta por %s (%+ld s)", from, (long)diff);
  }

  synced    = true;
  refUtc    = utc;
  refMicros = nowMicros;
  snprintf(source, sizeof(source), "%s", from);

  if (jump) {
    lightControllerClockChanged();
  }
}

static void setSystem(uint32_t utc, uint32_t ms) {
  struct timeval tv;
  tv.tv_sec  = (time_t)(utc + ms / 1000UL);
  tv.tv_usec = (suseconds_t)((ms % 1000UL) * 1000UL);
  settimeofday(&tv, nullptr);
}

static void ntpStop() {
  if (ntpOn) {
    sntp_stop();
    ntpOn    = false;
    ntpFired = false;
  }
}

// ---- Termometro ----------------------------------------------------------

static void ask(uint32_t now) {
  // Un id distinto por pedido: una respuesta atrasada no se toma por la nueva,
  // con la demora mal calculada.
  snprintf(askId, sizeof(askId), "%08lx", (unsigned long)ESP.random());

  bool direct = haveServer && tries < TIME_DIRECT_TRIES;
  char req[24];
  int  len = snprintf(req, sizeof(req), "LLHORA? %s", askId);

  if (udp.beginPacket(direct ? server : IPAddress(255, 255, 255, 255), TIME_UDP_PORT)) {
    udp.write((const uint8_t *)req, (size_t)len);
    udp.endPacket();
  }
  waiting = true;
  askedAt = now;
}

static void readReplies() {
  while (udp.parsePacket() > 0) {
    char resp[64];
    int  n = udp.read(resp, sizeof(resp) - 1);
    if (n <= 0) {
      continue;
    }
    resp[n] = '\0';

    char id[17], src[8];
    unsigned long utc;
    unsigned ms;
    if (!waiting
        || sscanf(resp, "LLHORA %16s %lu %u %7s", id, &utc, &ms, src) != 4
        || strcmp(id, askId) != 0) {
      continue;
    }
    if (utc < TIME_EPOCH_PLAUSIBLE || ms > 999 || strcmp(src, "none") == 0) {
      continue;   // contesta, pero no tiene hora: cuenta como sin respuesta
    }

    uint32_t now = millis();
    // La respuesta tardo en llegar: se suma la mitad de la ida y vuelta.
    setSystem((uint32_t)utc, ms + (now - askedAt) / 2);
    ntpStop();

    char from[24];
    snprintf(from, sizeof(from), "termometro (%s)", src);
    noteSync(from);

    if (!haveServer || server != udp.remoteIP()) {
      server = udp.remoteIP();
      logPrintf("Hora: el termometro es %u.%u.%u.%u",
                server[0], server[1], server[2], server[3]);
    }
    haveServer = true;
    waiting    = false;
    tries      = 0;
    aloneSince = now;
    nextAskAt  = now + TIME_PERIOD_MS;
  }
}

static void clientLoop(uint32_t now) {
  /*
    El socket se rehace en cada reconexion, porque despues de un corte de WiFi
    no siempre vuelve a recibir. En la red de fabrica no se pregunta: es
    abierta, y cualquiera podria contestar.
  */
  bool allowed = netIsConnected() && !netIsFallback();
  if (allowed != listening) {
    waiting = false;
    tries   = 0;
    if (allowed) {
      listening = udp.begin(TIME_UDP_LOCAL_PORT);
      nextAskAt = now;
    } else {
      udp.stop();
      listening = false;
    }
  }
  if (!listening) {
    return;
  }

  readReplies();

  if (waiting) {
    if (now - askedAt < TIME_REPLY_TIMEOUT_MS) {
      return;
    }
    waiting   = false;
    nextAskAt = now;
    if (++tries >= TIME_TRIES) {
      tries     = 0;
      nextAskAt = now + TIME_RETRY_MS;
    }
  }

  if ((int32_t)(now - nextAskAt) >= 0) {
    ask(now);
  }
}

// ---- NTP -----------------------------------------------------------------

static void ntpLoop(uint32_t now) {
  bool connected = netIsConnected();
  if (connected && !wasConnected) {
    aloneSince = now;
  }
  wasConnected = connected;

  if (ntpFired) {
    ntpFired = false;
    noteSync("NTP directo");
  }

  if (ntpOn || !connected) {
    return;
  }

  // Ya en hora se le pregunta una vez por hora: ese silencio es normal.
  uint32_t limit = synced ? TIME_PERIOD_MS + TIME_NTP_AFTER_MS : TIME_NTP_AFTER_MS;
  if (netIsFallback() || now - aloneSince >= limit) {
    logPrintf("Hora: sin termometro, uso NTP de respaldo");
    configTime(0, 0, NTP_SERVER_1, NTP_SERVER_2);   // UTC
    ntpOn = true;
  }
}

// ---- API -----------------------------------------------------------------

void timeSyncInit() {
  // El argumento es true solo cuando la hora la puso SNTP.
  settimeofday_cb([](bool fromSntp) {
    if (fromSntp) {
      ntpFired = true;
    }
  });
}

void timeSyncLoop() {
  uint32_t now = millis();
  ntpLoop(now);
  clientLoop(now);
}

int32_t timeSyncAge() {
  if (!synced) {
    return -1;
  }
  return (int32_t)((micros64() - refMicros) / 1000000ULL);
}

const char *timeSyncSourceText() {
  return source;
}
