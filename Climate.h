/*
  Climate.h - Temperatura, humedad y presion del exterior, con el BME680
  (MCU-680).

  Es el mismo sensor y el mismo driver que Termometro-LasLomitas: una medicion
  por minuto en modo forzado, sin calentador de gas (con el regulador del
  modulo puenteado, el gas termina reiniciando el sensor), y sin bloquear: se
  dispara la medicion y se la recoge en una vuelta posterior del loop.

  Correccion: el sensor se puede calibrar contra un termometro de referencia
  (Ajustes, en la web). Todo lo que sale de aca, y por lo tanto GET /clima, ya
  esta corregido. Lo que no hay es historial: eso es del termometro.

  No influye en las luces: el controlador no conoce este modulo.
*/

#ifndef CLIMATE_H
#define CLIMATE_H

#include <Arduino.h>

// Abre el bus I2C y busca el sensor. Sin sensor tarda alrededor de 1 s.
void climateInit();

void climateLoop();

// Hay una lectura de menos de BME_STALE_MS. Si no, no se muestra nada.
bool climateHasReading();

// Ultima lectura, corregida. Validas con climateHasReading().
float climateTemp();          // C
float climateHum();           // %
float climatePressure();      // hPa, a la altura del lugar
float climateDewPoint();      // C, punto de rocio (Magnus); NAN sin humedad

// Segundos desde la ultima lectura buena.
uint32_t climateAge();

// "ok", "midiendo", "buscando sensor", "fallando".
const char *climateStateText();

// Mediciones fallidas desde el arranque.
uint32_t climateFailures();

#endif // CLIMATE_H
