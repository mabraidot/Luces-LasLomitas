/*
  TimeSync.h - Pone en hora el reloj de sistema.

  Esta placa no tiene reloj con pila. La hora la da Termometro-LasLomitas, que
  tiene un DS3231 y sirve la hora por UDP:

    Termometro   se le pregunta al conectar y despues cada hora. La primera vez
                 por broadcast; despues, directo a la IP que contesto.
    NTP          respaldo: solo si el termometro no contesta, o en la red de
                 fabrica del router, donde el termometro no atiende. Se apaga
                 cuando el termometro vuelve.

  Entre sincronizaciones la hora la lleva el oscilador de la ESP.
*/

#ifndef TIMESYNC_H
#define TIMESYNC_H

#include <Arduino.h>

void timeSyncInit();

// No bloquea. Llamar justo antes de lightControllerLoop(): si la hora salto,
// el controlador se tiene que enterar antes de evaluar los eventos de reloj.
void timeSyncLoop();

// Segundos desde la ultima puesta en hora, o -1 si nunca hubo.
int32_t timeSyncAge();

// De donde salio: "termometro (ntp)", "NTP directo", "sin hora".
const char *timeSyncSourceText();

#endif // TIMESYNC_H
