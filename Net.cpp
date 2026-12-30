/*
  Net.cpp - Implementacion de la conexion WiFi.

  Por ahora solo DHCP. La IP fija con caida a DHCP entra cuando esten los
  datos de la red de instalacion (subred y gateway del Starlink).

  Red de fabrica como respaldo
  ----------------------------
  Una vez, con la tension de la red fluctuando, el router de Starlink arranco
  en su configuracion de fabrica: la red propia desaparece y en su lugar queda
  una red ABIERTA llamada STARLINK. Sin respaldo, la placa queda sin internet
  hasta que alguien vaya a reconfigurar el router, y sin NTP: el termometro no
  da la hora en esa red.

  Por eso, cada vez que falla un intento con la red propia, antes de esperar
  se prueba la red de fabrica. Pero solo la del router PROPIO: WiFi.begin()
  recibe el BSSID (la MAC de la radio del router), que no cambia al volver a
  fabrica. Cualquier otra red que se llame STARLINK, de un vecino o armada a
  proposito, se ignora. El BSSID se aprende solo, al conectarse a la red
  propia, y queda en la EEPROM; hasta la primera conexion no hay respaldo.

  No hace falta volver a la red propia "en segundo plano": el router levanta
  una red o la otra, nunca las dos. Al reconfigurarlo, STARLINK desaparece, se
  pierde la conexion y el ciclo de reintentos empieza por la red propia.
*/

#include "Net.h"
#include "Config.h"
#include "Secrets.h"
#include "Log.h"
#include "Settings.h"
#include "Gateway.h"

#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <ESP8266NetBIOS.h>

enum NetState {
  NET_CONNECTING,   // begin() ya llamado, esperando asociacion e IP
  NET_WAITING,      // radio en reposo, contando el backoff
  NET_CONNECTED
};

static NetState state       = NET_CONNECTING;
static uint32_t stateAt     = 0;
static uint32_t waitMs      = NET_BACKOFF_1_MS;
static uint8_t  failures    = 0;
static uint32_t healthAt    = 0;
static bool     weakSignal  = false;
static bool     lowHeap     = false;
static bool     mdnsUp      = false;
static bool     nbnsUp      = false;

// Respaldo: el intento o la conexion actual es a la red de fabrica.
static bool     fallback    = false;
static bool     haveRouter  = false;   // hay un BSSID aprendido
static uint8_t  router[6];

static void setState(NetState next) {
  state   = next;
  stateAt = millis();
}

static void startConnecting(bool toFallback) {
  /*
    WiFi.persistent(false) es obligatorio y no es un detalle de estilo.

    Por defecto el SDK de la ESP8266 escribe las credenciales en flash en
    CADA WiFi.begin(). Con una maquina de reintentos que llama a begin() cada
    60 s, eso son ~1400 escrituras por dia sobre el mismo sector. La flash
    tiene ciclos finitos: es desgaste real que termina en corrupcion a los
    meses, y no se parece a un problema de red cuando aparece.
  */
  WiFi.persistent(false);

  // Explicito: si no, la placa puede levantar tambien un access point propio,
  // gastando RAM y energia y dejando una red abierta dando vueltas.
  WiFi.mode(WIFI_STA);

  /*
    Radio siempre despierta.

    Por defecto la ESP8266 usa modem sleep: apaga el receptor entre beacons y
    lo despierta cada tanto. Ahorra unos 15 mA y rompe dos cosas justo para
    este uso:

      - Se pierden paquetes MULTICAST, y las consultas mDNS son multicast. Es
        la razon por la que "luces.local" resolvia a veces y a veces no.
      - Se pierden SYN entrantes, asi que el primer pedido despues de un rato
        de inactividad falla y hay que refrescar.

    El aparato esta enchufado a la red electrica: los 15 mA no importan.
  */
  WiFi.setSleepMode(WIFI_NONE_SLEEP);

  // Viaja en el pedido DHCP: la placa aparece identificable en la lista de
  // dispositivos del router, que es una de las formas de encontrar su IP.
  WiFi.hostname(NET_HOSTNAME);

  // Ayuda, pero no reemplaza a esta maquina de estados: no cubre todos los
  // modos de falla.
  WiFi.setAutoReconnect(true);

  fallback = toFallback;
  if (toFallback) {
    // Sin contrasena y fijada al BSSID del router propio (ver arriba).
    WiFi.begin(NET_FALLBACK_SSID, nullptr, 0, router);
  } else {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
  setState(NET_CONNECTING);
}

static void formatBssid(char *out, size_t size, const uint8_t *b) {
  snprintf(out, size, "%02X:%02X:%02X:%02X:%02X:%02X",
           b[0], b[1], b[2], b[3], b[4], b[5]);
}

// Anota el router por el que se conecto a la red propia. Settings solo
// escribe la flash si es distinto del guardado: en la practica, una vez.
static void learnRouter() {
  const uint8_t *bssid = WiFi.BSSID();
  if (haveRouter && memcmp(router, bssid, sizeof(router)) == 0) {
    return;
  }
  memcpy(router, bssid, sizeof(router));
  haveRouter = true;
  settingsSaveRouterBssid(router);

  char text[18];
  formatBssid(text, sizeof(text), router);
  logPrintf("WiFi: router registrado para el respaldo, %s", text);
}

// mDNS y NetBIOS anuncian "luces" a toda la red: en la de fabrica, no.
static void stopLocalServices() {
  if (mdnsUp) {
    MDNS.end();
    mdnsUp = false;
  }
  if (nbnsUp) {
    NBNS.end();
    nbnsUp = false;
  }
}

/*
  La pila WiFi de la ESP8266 se queda trabada en algunos estados y no sale
  sola. Apagar la radio y volver a prenderla la destraba. Es la diferencia
  entre reconectar solo y quedarse sin web hasta que alguien vaya a cortar la
  alimentacion.
*/
static void resetRadio() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  delay(50);
  WiFi.mode(WIFI_STA);
}

static void announceConnected() {
  IPAddress ip = WiFi.localIP();

  if (fallback) {
    stopLocalServices();
    logPrintf("WiFi: conectado a %s, la red de fabrica del router", NET_FALLBACK_SSID);
    logPrintf("  El router de Starlink volvio a fabrica: reconfigurarlo");
    logPrintf("  IP:      %s", ip.toString().c_str());
    logPrintf("  Senal:   %ld dBm", (long)WiFi.RSSI());
    logPrintf("  Solo salida: sin web, sin OTA, sin mDNS");
    return;
  }

  learnRouter();

  // Se imprime en CADA reconexion, no solo la primera: con DHCP la IP puede
  // cambiar, y este cartel es la unica forma de enterarse desde el monitor.
  logPrintf("WiFi conectado a %s", WIFI_SSID);
  logPrintf("  IP:      %s", ip.toString().c_str());
  logPrintf("  Gateway: %s", WiFi.gatewayIP().toString().c_str());
  logPrintf("  Mascara: %s", WiFi.subnetMask().toString().c_str());
  logPrintf("  DNS:     %s", WiFi.dnsIP().toString().c_str());
  logPrintf("  Senal:   %ld dBm", (long)WiFi.RSSI());
  logPrintf("  Web:     http://%s/", ip.toString().c_str());
  logPrintf("  o bien:  http://%s.local/", NET_HOSTNAME);

  // mDNS se liga a la IP, asi que hay que rearrancarlo en cada reconexion y
  // no una sola vez en setup().
  if (mdnsUp) {
    MDNS.end();
    mdnsUp = false;
  }
  if (MDNS.begin(NET_HOSTNAME)) {
    MDNS.addService("http", "tcp", WEB_PORT);

    /*
      Anuncia el servicio "arduino", que es lo que hace aparecer la placa en
      Herramientas > Puerto > Puertos de red del IDE. Va aca y no en Ota
      porque mDNS es de este modulo: en cada reconexion se rehace el responder
      y hay que volver a publicar los dos servicios.
    */
    MDNS.enableArduino(OTA_PORT, OTA_HAS_PASSWORD);
    mdnsUp = true;
  }

  /*
    NetBIOS, para que "http://luces/" ande desde Windows.

    Windows no resuelve nombres .local de forma confiable sin Bonjour
    instalado: Chrome devuelve DNS_PROBE_POSSIBLE porque el resolver del
    sistema no contesta. Lo que Windows si entiende de fabrica es NetBIOS, y
    responder a eso cuesta un socket UDP.

    Queda entonces un nombre por plataforma, y la IP como respaldo universal:
      luces.local  -> iPhone, iPad, macOS, Android 12+
      luces        -> Windows
    Solo hace falta una vez: al responder usa la IP que la interfaz tenga en
    ese momento, asi que sobrevive los cambios de IP sin reiniciarlo.
  */
  if (!nbnsUp) {
    nbnsUp = NBNS.begin(NET_HOSTNAME);
  }
  if (nbnsUp) {
    logPrintf("  y desde Windows: http://%s/", NET_HOSTNAME);
  }
  logPrintf("  OTA: %s en Puertos de red del IDE", NET_HOSTNAME);
}

/*
  Latido al reves: mientras todo anda bien no se escribe nada.

  El buffer de log tiene LOG_LINES lugares y es lo unico que queda de lo que
  paso cuando nadie estaba mirando. Una linea periodica de "todo ok" no agrega
  nada que la pagina de diagnostico no muestre en vivo, y en cambio empuja
  fuera del buffer justo las lineas que explicarian una falla.

  Se avisa entonces solo en los cruces de umbral, una vez por cruce: cuando la
  senal cae al nivel en que la conexion se empieza a cortar, o cuando la
  memoria libre baja al punto en que la ESP se reinicia sola. El umbral de
  vuelta es mas exigente que el de ida para que un valor rondando el limite no
  llene el log alternando aviso y recuperacion.
*/
static void checkHealth() {
  long     rssi = (long)WiFi.RSSI();
  unsigned heap = (unsigned)ESP.getFreeHeap();

  if (!weakSignal && rssi <= NET_RSSI_WEAK_DBM) {
    weakSignal = true;
    logPrintf("WiFi: senal debil, %ld dBm", rssi);
  } else if (weakSignal && rssi >= NET_RSSI_OK_DBM) {
    weakSignal = false;
    logPrintf("WiFi: senal normalizada, %ld dBm", rssi);
  }

  if (!lowHeap && heap <= NET_HEAP_LOW_BYTES) {
    lowHeap = true;
    logPrintf("Memoria libre baja: %u bytes", heap);
  } else if (lowHeap && heap >= NET_HEAP_OK_BYTES) {
    lowHeap = false;
    logPrintf("Memoria libre normalizada: %u bytes", heap);
  }
}

// Parpadeo lento buscando red, fijo al conectar. Sin necesidad de Serial,
// resuelve el "se conecto o no" parado abajo de la galeria.
static void updateLed() {
  bool on;

  if (state == NET_CONNECTED && fallback) {
    // Avisa en el lugar por que la web no contesta: hay que reconfigurar el router.
    on = ((millis() / NET_BLINK_FALLBACK_MS) % 2) == 0;
  } else if (state == NET_CONNECTED) {
    on = true;
  } else {
    on = ((millis() / NET_BLINK_MS) % 2) == 0;
  }

  digitalWrite(PIN_STATUS_LED, on ? LED_LEVEL_ON : LED_LEVEL_OFF);
}

void netInit() {
  digitalWrite(PIN_STATUS_LED, LED_LEVEL_OFF);
  pinMode(PIN_STATUS_LED, OUTPUT);

  failures    = 0;
  waitMs      = NET_BACKOFF_1_MS;
  healthAt    = millis();
  weakSignal  = false;
  lowHeap     = false;

  gatewayInit();

  haveRouter = settingsRouterBssid(router);
  if (!haveRouter) {
    logPrintf("WiFi: sin router registrado, respaldo %s inactivo", NET_FALLBACK_SSID);
  }

  logPrintf("WiFi: conectando a %s", WIFI_SSID);
  startConnecting(false);
}

void netLoop() {
  uint32_t now = millis();
  bool connected = (WiFi.status() == WL_CONNECTED);

  switch (state) {

    case NET_CONNECTING:
      if (connected) {
        failures = 0;
        waitMs   = NET_BACKOFF_1_MS;
        setState(NET_CONNECTED);
        announceConnected();
        gatewayConnected();
        healthAt   = now;
        weakSignal = false;
        break;
      }
      if (now - stateAt >= NET_CONNECT_TIMEOUT_MS) {
        WiFi.disconnect();
        // Fallo la red propia: antes de esperar, una pasada por la de fabrica.
        // Sin log: con el router en orden falla siempre, y llenaria el buffer.
        if (!fallback && haveRouter) {
          startConnecting(true);
          break;
        }
        failures++;
        logPrintf("WiFi: sin conexion, reintento en %lu s", waitMs / 1000);
        setState(NET_WAITING);
      }
      break;

    case NET_WAITING:
      if (now - stateAt < waitMs) {
        break;
      }
      // Backoff escalonado: recupera rapido de un corte breve del router, que
      // es lo mas comun, sin machacar el aire durante una caida larga.
      if (waitMs == NET_BACKOFF_1_MS) {
        waitMs = NET_BACKOFF_2_MS;
      } else if (waitMs < NET_BACKOFF_MAX_MS) {
        waitMs = NET_BACKOFF_MAX_MS;
      }
      if (failures > 0 && (failures % NET_RADIO_RESET_TRIES) == 0) {
        logPrintf("WiFi: reiniciando la radio tras %u fallos", (unsigned)failures);
        resetRadio();
      }
      startConnecting(false);   // cada ciclo empieza por la red propia
      break;

    case NET_CONNECTED:
      if (!connected) {
        logPrintf("WiFi: se perdio la conexion");
        waitMs = NET_BACKOFF_1_MS;
        setState(NET_WAITING);
        break;
      }
      if (mdnsUp) {
        MDNS.update();
      }
      if (now - healthAt >= NET_HEALTH_MS) {
        healthAt = now;
        checkHealth();
      }
      // Conectado segun la radio, pero sin trafico: ella sola no se entera.
      if (gatewayLoop()) {
        logPrintf("WiFi: reiniciando la radio");
        resetRadio();
        waitMs = NET_BACKOFF_1_MS;
        startConnecting(false);
      }
      break;
  }

  updateLed();
}

bool netIsConnected() {
  return state == NET_CONNECTED && WiFi.status() == WL_CONNECTED;
}

bool netIsFallback() {
  return fallback && netIsConnected();
}

IPAddress netIP() {
  if (!netIsConnected()) {
    return IPAddress(0, 0, 0, 0);
  }
  return WiFi.localIP();
}

int32_t netRssi() {
  if (!netIsConnected()) {
    return 0;
  }
  return WiFi.RSSI();
}

const char *netStateText() {
  switch (state) {
    case NET_CONNECTED:  return fallback ? "red de fabrica" : "conectado";
    case NET_CONNECTING: return "buscando";
    default:             return "esperando";
  }
}
