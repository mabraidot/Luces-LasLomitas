/*
  Gateway.cpp - Implementacion del ping al router.

  Se usa ICMP y no una conexion TCP porque no bloquea, no gasta conexiones y no
  depende de que servicios tenga abiertos el router.
*/

#include "Gateway.h"
#include "Config.h"
#include "Log.h"

#include <ESP8266WiFi.h>
#include <lwip/raw.h>
#include <lwip/icmp.h>
#include <lwip/inet_chksum.h>
#include <lwip/ip4.h>

static struct raw_pcb *pcb = nullptr;

static uint16_t pingId   = 0;
static uint16_t pingSeq  = 0;
static volatile bool replied = false;   // lo pone onReply()

static bool     waiting  = false;       // ping enviado, sin respuesta todavia
static uint32_t sentAt   = 0;
static uint32_t nextAt   = 0;
static uint16_t fails    = 0;           // seguidos

static bool     answered = false;       // contesto alguna vez
static uint64_t okMicros = 0;           // micros64(): millis() da la vuelta
static uint32_t resets   = 0;
static uint8_t  inVain   = 0;           // reinicios de radio sin respuesta despues

/*
  La llama lwip con cada paquete ICMP que entra. Devolver 0 deja que la pila lo
  siga procesando: asi la placa sigue contestando los pings ajenos.
*/
static u8_t onReply(void *, struct raw_pcb *, struct pbuf *p, const ip_addr_t *) {
  struct ip_hdr ip;
  struct icmp_echo_hdr echo;

  if (pbuf_copy_partial(p, &ip, sizeof(ip), 0) != sizeof(ip)) {
    return 0;
  }
  if (pbuf_copy_partial(p, &echo, sizeof(echo), IPH_HL(&ip) * 4) != sizeof(echo)) {
    return 0;
  }
  if (echo.type != ICMP_ER || echo.id != lwip_htons(pingId)
      || echo.seqno != lwip_htons(pingSeq)) {
    return 0;
  }
  replied = true;
  pbuf_free(p);
  return 1;
}

static void sendPing() {
  replied = false;
  pingSeq++;

  IPAddress gw = WiFi.gatewayIP();
  if (!gw.isSet()) {
    return;             // sin gateway no hay red: vence y cuenta como falla
  }

  struct pbuf *p = pbuf_alloc(PBUF_IP, sizeof(struct icmp_echo_hdr), PBUF_RAM);
  if (p == nullptr) {
    return;
  }
  struct icmp_echo_hdr *echo = (struct icmp_echo_hdr *)p->payload;
  echo->type   = ICMP_ECHO;
  echo->code   = 0;
  echo->chksum = 0;
  echo->id     = lwip_htons(pingId);
  echo->seqno  = lwip_htons(pingSeq);
  echo->chksum = inet_chksum(echo, sizeof(*echo));

  raw_sendto(pcb, p, gw);
  pbuf_free(p);
}

/*
  Cuantas fallas seguidas hacen falta. Se duplica con cada reinicio que no
  sirvio: si el router esta colgado, o un dia deja de contestar pings,
  reiniciar la radio cada dos minutos solo cortaria una red que anda.
*/
static uint16_t failsNeeded() {
  uint8_t shift = (inVain < GW_BACKOFF_MAX) ? inVain : GW_BACKOFF_MAX;
  return (uint16_t)(GW_FAILS << shift);
}

void gatewayInit() {
  pingId = (uint16_t)ESP.random();
  pcb    = raw_new(IP_PROTO_ICMP);
  if (pcb == nullptr) {
    logPrintf("Router: sin memoria para comprobar la conexion");
    return;
  }
  raw_recv(pcb, onReply, nullptr);
}

void gatewayConnected() {
  waiting = false;
  fails   = 0;
  nextAt  = millis() + GW_FIRST_MS;
}

bool gatewayLoop() {
  if (pcb == nullptr) {
    return false;
  }
  uint32_t now = millis();

  if (!waiting) {
    if ((int32_t)(now - nextAt) >= 0) {
      sendPing();
      waiting = true;
      sentAt  = now;
    }
    return false;
  }

  if (replied) {
    if (inVain > 0) {
      logPrintf("Router: contesta de nuevo tras reiniciar la radio");
    }
    waiting  = false;
    answered = true;
    okMicros = micros64();
    fails    = 0;
    inVain   = 0;
    nextAt   = now + GW_PERIOD_MS;
    return false;
  }

  if (now - sentAt < GW_TIMEOUT_MS) {
    return false;
  }

  waiting = false;
  nextAt  = now + GW_RETRY_MS;
  fails++;
  if (fails < failsNeeded()) {
    return false;
  }

  // Quien nunca contesto un ping quiza no los conteste: no es prueba de nada.
  if (!answered) {
    fails  = 0;
    nextAt = now + GW_PERIOD_MS;
    return false;
  }

  logPrintf("Router: no contesta hace %ld s, con WiFi conectado", (long)gatewayAge());
  logPrintf("  Senal %ld dBm, memoria %u bytes", (long)WiFi.RSSI(),
            (unsigned)ESP.getFreeHeap());
  fails = 0;
  resets++;
  if (inVain < 255) {
    inVain++;
  }
  return true;
}

int32_t gatewayAge() {
  if (!answered) {
    return -1;
  }
  return (int32_t)((micros64() - okMicros) / 1000000ULL);
}

uint32_t gatewayResets() {
  return resets;
}
