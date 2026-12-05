/*
  Monitor.h - Aviso de cortes de luz y de internet, via healthchecks.io.

  Mientras dura un corte de luz la placa esta apagada, asi que no puede avisar
  nada. Lo que si puede es MEDIRLO despues, y para eso usa dos piezas:

    - La RAM con pila del DS1302. Cada 30 s se anota ahi la hora: es la
      "ultima señal de vida". Sobrevive al corte y no se gasta, a diferencia
      de la EEPROM.
    - El motivo del reinicio. Si la placa arranca por "Power On", se corto la
      luz: empezo en la ultima señal de vida y termino al arrancar.

  Hacia afuera manda dos cosas, a dos checks distintos (Secrets.h):

    LATIDO    un ping cada 5 min. Es healthchecks el que avisa por mail
              cuando deja de llegar y cuando vuelve. Su historial (100
              entradas) se renueva cada unas 8 h, y no importa.
    EVENTOS   un informe por cada corte de luz, caida de internet o
              reinicio, por el sufijo /log: queda registrado sin cambiar el
              estado del check. 100 entradas son 100 eventos.

  El mail de "se cayo" no distingue un corte de luz de Starlink caido; el
  informe que llega despues si, y con la duracion medida por la placa en
  lugar de la que ve el servidor (que incluye los minutos que tarda Starlink
  en reconectar).

  Los informes pendientes de cortes se guardan tambien en la RAM del DS1302:
  si hay un segundo corte antes de que vuelva internet, el primero no se
  pierde.

  Como todo lo de red, es OPCIONAL: no toca las luces, y el controlador no lo
  conoce. Lo unico que cuesta es que cada envio frena el loop hasta unos
  segundos cuando internet esta caido, cosa que la logica por eventos tolera.
*/

#ifndef MONITOR_H
#define MONITOR_H

#include <Arduino.h>

// Llamar despues de clockInit() y antes de que nada mas toque la RAM del RTC.
void monitorInit();

// No bloquea salvo durante un envio, que tiene tiempos maximos acotados.
void monitorLoop();

// Estado en una linea, para la web: "ok hace 3 min", "sin conexion desde...".
const char *monitorStateText();

#endif // MONITOR_H
