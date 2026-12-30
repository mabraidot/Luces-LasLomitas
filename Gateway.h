/*
  Gateway.h - Comprueba que la red ande de verdad, con un ping al router.

  WiFi.status() solo dice que la radio cree estar conectada. La noche del
  30/12/2026 la placa quedo asi casi seis horas: conectada segun ella, con la
  llave y las luces andando, y sin que pasara un solo paquete.

  Este modulo solo mide. El que reinicia la radio es Net.
*/

#ifndef GATEWAY_H
#define GATEWAY_H

#include <Arduino.h>

void gatewayInit();

// Llamar en cada conexion: el proximo ping sale enseguida.
void gatewayConnected();

// Llamar en cada vuelta con WiFi conectado. No bloquea. Verdadero cuando el
// router dejo de contestar y hay que reiniciar la radio.
bool gatewayLoop();

// Segundos desde la ultima respuesta del router, o -1 si nunca contesto.
int32_t gatewayAge();

// Reinicios de radio pedidos desde el arranque.
uint32_t gatewayResets();

#endif // GATEWAY_H
