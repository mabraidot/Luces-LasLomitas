/*
  Config.h - Pines y constantes de todo el proyecto, en un solo lugar.

  Unica fuente de verdad del conexionado. Ningun otro archivo define pines.
  El esquema del conexionado y el razonamiento de cada eleccion estan en
  README.md.
*/

#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

/*
  El esquema del conexionado esta en README.md: es documentacion para una
  persona que cablea, no una nota para quien edita pines. Aca quedan solo
  los pines y las constantes, con el motivo de cada eleccion.
*/


// ---- Rele: D1 / GPIO5 ----------------------------------------------------
// D0 (GPIO16) NO sirve para esto: vive en el dominio RTC y su estado durante
// el reset no esta garantizado, lo que con logica inversa significa rele
// activado durante los ~250 ms del bootloader. D1 arranca en alta impedancia
// y el pull-up interno del modulo lo mantiene apagado.
#define PIN_RELAY             D1
#define RELAY_LEVEL_ON        LOW      // logica inversa del modulo
#define RELAY_LEVEL_OFF       HIGH

// ---- Llave de pared: D2 / GPIO4 -----------------------------------------
// Llave de palanca (latching): conmuta el estado en CUALQUIER flanco.
// No puede ir en D8/GPIO15: si quedara trabada en cerrado durante un corte
// de luz, la placa no arrancaria.
//
// NO es un contacto seco: la tecla es de 220 V y su retorno alimenta la
// FUENTE 2, cuya salida llega a D2 por un divisor (ver el esquema arriba).
// Por eso el pin va como INPUT pelado, sin pull-up: el divisor ya define los
// dos estados, y el pull-up interno le pelearia al resistor de abajo.
#define PIN_BUTTON            D2
#define BUTTON_LEVEL_CLOSED   HIGH    // F2 encendida = tecla cerrada

// 300 ms, no 40. Los 40 ms tipicos son para rebote mecanico de contactos, que
// aca no es el mecanismo: el capacitor de salida de la FUENTE 2 hace que las
// dos transiciones tarden cientos de milisegundos, y un arranque suave puede
// cruzar el umbral logico mas de una vez. Con una llave de palanca eso seria
// un doble flanco, o sea dos conmutaciones y ningun cambio neto.
#define BUTTON_DEBOUNCE_MS    300

// Hasta aca, contado desde el arranque, un cambio de la llave no es evento
// sino la FUENTE 2 levantando tension tras un corte (ver Button.cpp).
#define BUTTON_BOOT_SETTLE_MS 3000

// ---- LED de estado: D4 / GPIO2 (LED_BUILTIN, logica inversa) -----------
#define PIN_STATUS_LED        D4
#define LED_LEVEL_ON          LOW
#define LED_LEVEL_OFF         HIGH

// ---- LDR: A0 -------------------------------------------------------------
// LDR entre 3V3 y A0, resistencia de 10k entre A0 y GND.
// La lectura sube con la luz.
#define PIN_LDR               A0
#define LDR_SAMPLES           16       // sobremuestreo por ciclo
#define LDR_PERIOD_MS         50
#define LDR_EMA_ALPHA         0.0625f  // 1/16 -> constante de tiempo ~800 ms
#define LDR_READY_MS          2000     // hasta aca el nivel no es confiable
#define LDR_RAW_NIGHT_DEFAULT 15       // provisorio, recalibrar (README.md, calibracion)
#define LDR_RAW_DAY_DEFAULT   1023

// ---- BME680 (MCU-680) por I2C: D5 / D6 -----------------------------------
// NO es el cableado del termometro, que usa D1/D2: aca D1 es el rele y D2 la
// tecla. Con SCL en D1, cada medicion conmutaria las luces.
//
// Solo 3V3, y del NodeMCU: el modulo tiene el regulador puenteado, y el riel
// del AMS1117 es del rele. SDA y SCL llevan 4,7k a 3V3 (README.md).
//
//    MCU-680         NodeMCU
//    VCC y CS        3V3
//    GND             GND
//    SCL             D5   (GPIO14)
//    SDA             D6   (GPIO12)
#define PIN_I2C_SCL           D5
#define PIN_I2C_SDA           D6
#define I2C_CLOCK_HZ          100000   // hay un tramo de cable hasta el sensor

#define BME_PERIOD_MS         60000UL  // una medicion por minuto
#define BME_RETRY_MS          5000UL   // tras una medicion fallida
#define BME_SEARCH_MS         10000UL  // si no se lo encuentra en el bus
#define BME_MIN_WAIT_MS       12       // T+P+H x1 tarda unos 9 ms
#define BME_TIMEOUT_MS        300
#define BME_MAX_FAILS         3        // seguidas: se vuelve a inicializar
#define BME_STALE_MS          (3UL * BME_PERIOD_MS)   // lectura vieja: no se muestra

// Rango creible de una lectura. Fuera de esto es basura del bus, no clima.
#define BME_TEMP_MIN          (-40.0f)
#define BME_TEMP_MAX          85.0f
#define BME_PRES_MIN          300.0f   // hPa
#define BME_PRES_MAX          1100.0f

// ---- Red -----------------------------------------------------------------
#define NET_HOSTNAME          "luces"  // aparece en el router y como luces.local
#define NET_CONNECT_TIMEOUT_MS 15000
#define NET_BACKOFF_1_MS      15000UL
#define NET_BACKOFF_2_MS      30000UL
#define NET_BACKOFF_MAX_MS    60000UL
#define NET_RADIO_RESET_TRIES 10       // destrabar la pila WiFi cada N fallos
#define NET_HEALTH_MS         60000UL  // cada cuanto se miran senal y memoria
#define NET_RSSI_WEAK_DBM     (-75)    // debajo de esto la conexion se empieza a cortar
#define NET_RSSI_OK_DBM       (-70)    // histeresis: recien aca se da por recuperada
#define NET_HEAP_LOW_BYTES    8000     // debajo de esto la ESP se reinicia sola
#define NET_HEAP_OK_BYTES     12000    // idem histeresis, para no alternar los avisos

// Ping al router: detecta el WiFi conectado pero muerto (ver Gateway.h).
#define GW_FIRST_MS           3000UL   // tras conectar
#define GW_PERIOD_MS          60000UL
#define GW_RETRY_MS           10000UL  // tras un ping sin respuesta
#define GW_TIMEOUT_MS         2000UL
#define GW_FAILS              6        // seguidas: reiniciar la radio (~1 min)
#define GW_BACKOFF_MAX        4        // si no sirve, duplicar hasta 16 veces la espera

#define NET_BLINK_MS          400      // parpadeo del LED buscando red
#define NET_BLINK_FALLBACK_MS 100      // parpadeo rapido: conectado a la red de fabrica

// Red que levanta el router de Starlink cuando vuelve a la configuracion de
// fabrica: abierta, sin contrasena. Solo se usa con el BSSID del router propio
// (ver Net.cpp).
#define NET_FALLBACK_SSID     "STARLINK"

// ---- Ajustes: valores por defecto ---------------------------------------
// Solo se usan con la EEPROM virgen. Despues manda lo guardado, que se edita
// desde la web (README.md, ajustes).
#define SET_THRESHOLD_DEFAULT     30    // ~53 cuentas crudas con la calibracion provisoria
#define SET_HYSTERESIS_DEFAULT    10    // en log, equivale a que el crudo suba ~1,5 veces
#define SET_BEDTIME_DEFAULT       (23 * 60)      // 23:00
#define SET_WINDOW_START_DEFAULT  (15 * 60)      // 15:00
#define SET_WINDOW_END_DEFAULT    (4 * 60)       // 04:00
#define SET_MAX_ON_DEFAULT        (12 * 60)      // 12 h; 0 = desactivado
#define SET_ABSENT_DEFAULT        0              // modo ausente apagado
#define SET_TEMP_OFFSET_MAX       50             // decimas de grado: +-5,0 C
#define SET_HUM_OFFSET_MAX        20             // puntos de humedad: +-20 %

// ---- Simulador de presencia (modo ausente) -------------------------------
// Despues de la hora de dormir, unos pocos encendidos cortos a horas al azar,
// hasta el fin de la ventana segura (README.md, modo ausente). Los numeros
// salen del generador por hardware de la ESP: el plan cambia cada noche, que
// es justamente lo que un observador no deberia poder anticipar.
#define SIM_PULSES_MIN            2     // encendidos por noche
#define SIM_PULSES_MAX            3
#define SIM_ON_MIN_MINUTES        5     // duracion de cada encendido
#define SIM_ON_MAX_MINUTES        20
#define SIM_GAP_MINUTES           20    // separacion minima entre encendidos
#define SIM_LEAD_MINUTES          10    // ni bien se apaga no vuelve a prender
// Corrimiento al azar de la hora de dormir, en mas o en menos: apagar todas
// las noches a la misma hora exacta tambien es un patron.
#define SIM_BEDTIME_JITTER_MIN    20
// Tope de cada encendido medido con millis(), independiente del reloj: si
// la hora salta en medio de un encendido, el cruce que lo apaga podria no
// ocurrir nunca.
#define SIM_ON_HARD_MAX_MINUTES   (SIM_ON_MAX_MINUTES + 5)

// ---- Controlador ---------------------------------------------------------
#define CTRL_PERIOD_MS            200   // cadencia de evaluacion de reglas
#define CTRL_CONFIRM_MS           30000 // el nivel tiene que sostenerse 30 s
#define CTRL_BOOT_CONFIRM_MS      3000  // ...salvo al arrancar (README.md)
#define CTRL_BOOT_GRACE_MS        20000 // cuanto dura esa ventana de arranque
#define CTRL_DEGRADED_MAX_ON_MIN  360   // sin hora, apagar a las 6 h (README.md, modo degradado)
// Tras un corte de luz la placa arranca sin hora y el router tarda minutos en
// volver. Hasta aca se la espera sin encender: a las 3 de la mañana tambien
// esta oscuro. Pasado este tiempo se trabaja sin reloj.
#define CTRL_CLOCK_WAIT_MS        600000UL     // 10 min

// Evento "aclaro": una tormenta que se disipa tiene que apagar las luces.
// La confirmacion es varias veces mas larga que la del atardecer, para que un
// claro pasajero de sol no apague y vuelva a encender un minuto despues. El
// costo de ser lento es lampara encendida de mas; el de ser rapido, conmutar
// el rele de mas.
//
// La proteccion principal contra el ciclado no es este tiempo sino la
// histeresis: para volver a encender, el nivel tiene que caer de
// umbral+histeresis hasta el umbral, que en escala logaritmica son unos 10
// puntos, o sea un factor de 1,5 en el crudo. No alcanza un parpadeo.
#define CTRL_CLEAR_CONFIRM_MS     120000UL

// Medicion del aporte de la propia lampara al sensor. Al encender se compara
// el nivel de antes con el de unos segundos despues; la diferencia es cuanto
// se ilumina el LDR a si mismo. Es lo que acota la histeresis (README.md, evento "aclaro").
// 3 s: la media movil tiene una constante de tiempo de 800 ms, asi que a los
// 3 s ya esta asentada al 98%. Cuanto mas corta la ventana, menos posibilidad
// de que un cambio de luz ambiente se cuele en la medicion.
#define CTRL_BOOST_SETTLE_MS      3000
#define CTRL_BOOST_MARGIN         3     // puntos de margen sobre lo medido

// ---- Hora ----------------------------------------------------------------
// La da el termometro por UDP (protocolo en su TimeServer.h). Argentina es
// UTC-3 fijo, sin horario de verano.
#define TZ_OFFSET_SECONDS         (-3L * 3600L)
#define TIME_EPOCH_PLAUSIBLE      1600000000UL // debajo, el reloj no esta en hora
#define TIME_UDP_PORT             5123         // el del termometro
#define TIME_UDP_LOCAL_PORT       5124
#define TIME_PERIOD_MS            3600000UL    // volver a preguntar cada 1 h
#define TIME_REPLY_TIMEOUT_MS     1500UL       // sin respuesta: otro intento
#define TIME_DIRECT_TRIES         3            // a la IP conocida, antes del broadcast
#define TIME_TRIES                8            // intentos por tanda
#define TIME_RETRY_MS             60000UL      // entre tandas sin respuesta
// Un salto mayor a esto obliga a resincronizar los eventos del controlador,
// que tienen resolucion de un minuto.
#define TIME_JUMP_SECONDS         60
// NTP directo, solo de respaldo: si el termometro no contesta por este rato.
#define TIME_NTP_AFTER_MS         60000UL
#define NTP_SERVER_1              "pool.ntp.org"
#define NTP_SERVER_2              "time.google.com"

// ---- OTA -----------------------------------------------------------------
// 8266 es el que espera el IDE de Arduino. La contrasena vive en Secrets.h.
#define OTA_PORT              8266

// ---- Web -----------------------------------------------------------------
#define WEB_PORT              80
#define WEB_SEND_MS           2000     // sin avance al mandar: bloquea el loop

// ---- Log circular --------------------------------------------------------
// Espeja a Serial y se puede leer desde la web: en la instalacion no hay
// monitor serie, y es la unica forma de ver por que se reinicio la placa.
#define LOG_LINES             24
#define LOG_LINE_LEN          80

#endif // CONFIG_H
