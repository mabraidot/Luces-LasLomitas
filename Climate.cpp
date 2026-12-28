/*
  Climate.cpp - Implementacion de la medicion.
*/

#include "Climate.h"
#include "Config.h"
#include "Log.h"
#include "Settings.h"

#include <Wire.h>
#include <math.h>

// ==================== BME680: driver minimo ===============================
// El mismo de Termometro-LasLomitas: si se corrige algo aca, corregirlo
// alla tambien. Los numeros de registro y las formulas de
// compensacion son las de la hoja de datos de Bosch.

static uint8_t bmeAddr = 0;

static uint16_t par_t1, par_p1, par_h1, par_h2;
static int16_t  par_t2, par_p2, par_p4, par_p5, par_p8, par_p9;
static int8_t   par_t3, par_p3, par_p6, par_p7, par_h3, par_h4, par_h5, par_h7;
static uint8_t  par_p10, par_h6;
static double   t_fine;

static void bmeWrite(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(bmeAddr);
  Wire.write(reg);
  Wire.write(v);
  Wire.endTransmission();
}

// Devuelve false si el sensor no respondio (por ejemplo, sin alimentacion).
static bool bmeRead(uint8_t reg, uint8_t *buf, uint8_t n) {
  Wire.beginTransmission(bmeAddr);
  Wire.write(reg);
  bool ok = (Wire.endTransmission(false) == 0);
  ok = (Wire.requestFrom(bmeAddr, n) == n) && ok;
  for (uint8_t i = 0; i < n; i++) {
    buf[i] = Wire.available() ? Wire.read() : 0xFF;
  }
  return ok;
}

static uint8_t bmeRead8(uint8_t reg) {
  uint8_t v;
  bmeRead(reg, &v, 1);
  return v;
}

// Escribe y verifica: despues de un reinicio el primer comando a veces se pierde.
static bool bmeWriteVerify(uint8_t reg, uint8_t v) {
  for (int i = 0; i < 3; i++) {
    bmeWrite(reg, v);
    if (bmeRead8(reg) == v) {
      return true;
    }
    delay(2);
  }
  return false;
}

static bool bmeBegin() {
  for (uint8_t a : {0x77, 0x76}) {
    bmeAddr = a;
    Wire.beginTransmission(a);
    uint8_t ack = Wire.endTransmission();
    uint8_t id = bmeRead8(0xD0);
    if (id != 0x61 && ack == 0) {
      // Responde pero con ID incorrecto: intentar un soft reset.
      bmeWrite(0xE0, 0xB6);
      delay(10);
      id = bmeRead8(0xD0);
    }
    if (id == 0x61) {
      break;
    }
    bmeAddr = 0;
  }
  if (!bmeAddr) {
    return false;
  }

  bmeWrite(0xE0, 0xB6);  // soft reset
  delay(10);

  uint8_t c[42];
  if (!bmeRead(0x8A, c, 23) || !bmeRead(0xE1, c + 23, 14) || !bmeRead(0x00, c + 37, 5)) {
    bmeAddr = 0;
    return false;
  }

  par_t1  = (uint16_t)(c[32] << 8 | c[31]);
  par_t2  = (int16_t)(c[1] << 8 | c[0]);
  par_t3  = (int8_t)c[2];
  par_p1  = (uint16_t)(c[5] << 8 | c[4]);
  par_p2  = (int16_t)(c[7] << 8 | c[6]);
  par_p3  = (int8_t)c[8];
  par_p4  = (int16_t)(c[11] << 8 | c[10]);
  par_p5  = (int16_t)(c[13] << 8 | c[12]);
  par_p6  = (int8_t)c[15];
  par_p7  = (int8_t)c[14];
  par_p8  = (int16_t)(c[19] << 8 | c[18]);
  par_p9  = (int16_t)(c[21] << 8 | c[20]);
  par_p10 = c[22];
  par_h1  = (uint16_t)((c[25] << 4) | (c[24] & 0x0F));
  par_h2  = (uint16_t)((c[23] << 4) | (c[24] >> 4));
  par_h3  = (int8_t)c[26];
  par_h4  = (int8_t)c[27];
  par_h5  = (int8_t)c[28];
  par_h6  = c[29];
  par_h7  = (int8_t)c[30];
  return true;
}

static double compTemp(uint32_t adc) {
  double v1 = ((double)adc / 16384.0 - (double)par_t1 / 1024.0) * (double)par_t2;
  double v2 = ((double)adc / 131072.0 - (double)par_t1 / 8192.0);
  v2 = v2 * v2 * ((double)par_t3 * 16.0);
  t_fine = v1 + v2;
  return t_fine / 5120.0;
}

static double compPres(uint32_t adc) {
  double v1 = (t_fine / 2.0) - 64000.0;
  double v2 = v1 * v1 * ((double)par_p6 / 131072.0);
  v2 = v2 + (v1 * (double)par_p5 * 2.0);
  v2 = (v2 / 4.0) + ((double)par_p4 * 65536.0);
  v1 = ((((double)par_p3 * v1 * v1) / 16384.0) + ((double)par_p2 * v1)) / 524288.0;
  v1 = (1.0 + (v1 / 32768.0)) * (double)par_p1;
  if (v1 == 0) {
    return 0;
  }
  double p = 1048576.0 - (double)adc;
  p = ((p - (v2 / 4096.0)) * 6250.0) / v1;
  v1 = ((double)par_p9 * p * p) / 2147483648.0;
  v2 = p * ((double)par_p8 / 32768.0);
  double v3 = (p / 256.0) * (p / 256.0) * (p / 256.0) * ((double)par_p10 / 131072.0);
  return p + (v1 + v2 + v3 + ((double)par_p7 * 128.0)) / 16.0;  // Pa
}

static double compHum(uint16_t adc) {
  double tc = t_fine / 5120.0;
  double v1 = (double)adc - (((double)par_h1 * 16.0) + (((double)par_h3 / 2.0) * tc));
  double v2 = v1 * (((double)par_h2 / 262144.0) *
              (1.0 + (((double)par_h4 / 16384.0) * tc) + (((double)par_h5 / 1048576.0) * tc * tc)));
  double v3 = (double)par_h6 / 16384.0;
  double v4 = (double)par_h7 / 2097152.0;
  double h = v2 + ((v3 + (v4 * tc)) * v2 * v2);
  return constrain(h, 0.0, 100.0);
}

/*
  Configura y dispara una medicion T+P+H en modo forzado, sin gas. Vuelve
  enseguida: el resultado se recoge con bmeCollect() unos milisegundos
  despues. False si el sensor no acepto la configuracion (se reinicio).
*/
static bool bmeTrigger() {
  bool ok = bmeWriteVerify(0x72, 0x01)     // humedad x1
         && bmeWriteVerify(0x75, 0x00)     // sin filtro IIR
         && bmeWriteVerify(0x70, 0x08)     // calentador apagado
         && bmeWriteVerify(0x71, 0x00)     // sin gas
         && bmeWriteVerify(0x74, 0x24);    // T x1, P x1, todavia en sleep
  if (!ok) {
    return false;
  }
  bmeWrite(0x74, 0x25);                    // modo forzado: arranca
  return true;
}

// Resultado de una medicion disparada.
enum Collect { COLLECT_WAIT, COLLECT_OK, COLLECT_BAD };

static Collect bmeCollect(float &t, float &p, float &h) {
  if (!(bmeRead8(0x1D) & 0x80)) {          // new_data_0
    return COLLECT_WAIT;
  }

  uint8_t d[10];
  if (!bmeRead(0x1D, d, 10) || d[0] == 0xFF) {   // 0xFF: el sensor no responde
    return COLLECT_BAD;
  }
  uint32_t pAdc = ((uint32_t)d[2] << 12) | ((uint32_t)d[3] << 4) | (d[4] >> 4);
  uint32_t tAdc = ((uint32_t)d[5] << 12) | ((uint32_t)d[6] << 4) | (d[7] >> 4);
  uint16_t hAdc = ((uint16_t)d[8] << 8) | d[9];

  // 0x80000 / 0x8000 = valor de reinicio; 0xFFFFF / 0xFFFF = sin responder.
  if (tAdc == 0x80000 || pAdc == 0x80000 || tAdc == 0xFFFFF || pAdc == 0xFFFFF
      || hAdc == 0x8000 || hAdc == 0xFFFF) {
    return COLLECT_BAD;
  }

  t = (float)compTemp(tAdc);   // primero: calcula t_fine para los otros dos
  p = (float)(compPres(pAdc) / 100.0);
  h = (float)compHum(hAdc);

  if (t < BME_TEMP_MIN || t > BME_TEMP_MAX || p < BME_PRES_MIN || p > BME_PRES_MAX) {
    return COLLECT_BAD;
  }
  return COLLECT_OK;
}

// ==================== Estado de la medicion ===============================

enum State { ST_SEARCH, ST_IDLE, ST_WAIT };

static State    state       = ST_SEARCH;
static uint32_t stateAt     = 0;     // cuando se busco o se disparo
static uint32_t nextAt      = 0;     // proxima medicion
static uint8_t  failsInRow  = 0;
static uint32_t failures    = 0;

static bool     has   = false;
static uint32_t gotAt = 0;
static float    rawT  = NAN, rawH = NAN, pres = NAN;

// ==================== Bus I2C =============================================

enum Bus { BUS_FREE, BUS_SDA_LOW, BUS_SCL_LOW };

static Bus  busLogged = BUS_FREE;    // lo ultimo que se anoto
static bool lostNoted = false;       // ya se aviso que el sensor no aparece

/*
  Si la placa se reinicia en medio de una lectura, el sensor queda esperando
  pulsos de reloj con SDA en 0. Con SDA en 0 Wire no puede ni empezar, asi que
  buscarlo de nuevo falla siempre: primero hay que darle esos pulsos, y es lo
  que hace Wire.status(). Con SCL en 0 no hay nada que hacer por software.
*/
static Bus busRecover() {
  if (digitalRead(PIN_I2C_SCL) == LOW) {
    return BUS_SCL_LOW;
  }
  if (digitalRead(PIN_I2C_SDA) == HIGH) {
    return BUS_FREE;
  }
  Wire.status();
  if (digitalRead(PIN_I2C_SDA) == LOW) {
    return BUS_SDA_LOW;
  }
  logPrintf("BME680: SDA estaba trabada, la destrabe");
  return BUS_FREE;
}

static const char *busText(Bus b) {
  switch (b) {
    case BUS_SDA_LOW: return "SDA (D6) fija en 0";
    case BUS_SCL_LOW: return "SCL (D5) fija en 0";
    default:          return "lineas libres, nadie contesta";
  }
}

// ==================== API =================================================

static void search() {
  stateAt = millis();
  Bus bus = busRecover();
  if (bus == BUS_FREE && bmeBegin()) {
    lostNoted = false;
    logPrintf("BME680: encontrado en 0x%02X", bmeAddr);
    state      = ST_IDLE;
    nextAt     = millis();      // medir ya
    failsInRow = 0;
  } else {
    state = ST_SEARCH;
    // Una vez avisado, se anota solo cuando cambia: el log es corto.
    if (lostNoted && bus != busLogged) {
      logPrintf("BME680: %s", busText(bus));
      busLogged = bus;
    }
  }
}

// Avisa una sola vez por caida, con el estado de las lineas.
static void noteLost() {
  busLogged = busRecover();
  lostNoted = true;
  logPrintf("BME680: no aparece (%s), lo sigo buscando", busText(busLogged));
}

void climateInit() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  Wire.setClock(I2C_CLOCK_HZ);

  /*
    Al conectar la alimentacion el BME680 puede tardar en estar listo, asi que
    se le dan unos intentos. En setup() esperar un segundo no molesta a nadie;
    despues, si sigue sin aparecer, se lo busca desde el loop.
  */
  for (int i = 0; i < 10; i++) {
    search();
    if (state != ST_SEARCH) {
      return;
    }
    delay(100);
  }
  noteLost();
}

static void failed() {
  failures++;
  failsInRow++;
  if (failsInRow == 1) {
    logPrintf("BME680: medicion fallida, reintento");
  }
  if (failsInRow >= BME_MAX_FAILS) {
    logPrintf("BME680: %u fallas seguidas, lo vuelvo a inicializar", (unsigned)failsInRow);
    search();
    if (state == ST_SEARCH) {
      noteLost();
    }
    return;
  }
  state  = ST_IDLE;
  nextAt = millis() + BME_RETRY_MS;
}

void climateLoop() {
  uint32_t now = millis();

  switch (state) {
    case ST_SEARCH:
      if (now - stateAt >= BME_SEARCH_MS) {
        search();
      }
      break;

    case ST_IDLE:
      if ((int32_t)(now - nextAt) < 0) {
        break;
      }
      nextAt += BME_PERIOD_MS;
      if ((int32_t)(now - nextAt) >= 0) {
        nextAt = now + BME_PERIOD_MS;   // se atraso mucho: no recuperar de golpe
      }
      if (bmeTrigger()) {
        state   = ST_WAIT;
        stateAt = now;
      } else {
        failed();
      }
      break;

    case ST_WAIT: {
      if (now - stateAt < BME_MIN_WAIT_MS) {
        break;
      }
      float t, p, h;
      Collect c = bmeCollect(t, p, h);
      if (c == COLLECT_WAIT) {
        if (now - stateAt > BME_TIMEOUT_MS) {
          failed();
        }
        break;
      }
      if (c == COLLECT_BAD) {
        failed();
        break;
      }
      if (failsInRow > 0) {
        logPrintf("BME680: midiendo de nuevo");
      }
      failsInRow = 0;
      rawT  = t;
      rawH  = h;
      pres  = p;
      has   = true;
      gotAt = now;
      state = ST_IDLE;
      break;
    }
  }
}

bool climateHasReading() {
  return has && (millis() - gotAt) < BME_STALE_MS;
}

static float satVapor(float t) {
  return 6.112f * expf(17.62f * t / (243.12f + t));   // hPa, Magnus
}

/*
  Aplica la correccion de los ajustes. Igual que en el termometro.

  La humedad relativa depende de la temperatura: el mismo aire, medido 1 C mas
  caliente, da ~6 % menos de humedad relativa. Por eso no alcanza con sumarle
  un numero: se conserva la presion de vapor y se recalcula la humedad a la
  temperatura corregida; despues se suma la correccion de humedad, si la hay.
*/
static void correct(float &t, float &h) {
  const SettingsData &s = settings();
  t = rawT + s.tempOffset / 10.0f;
  h = rawH * satVapor(rawT) / satVapor(t) + s.humOffset;
  h = constrain(h, 0.0f, 100.0f);
}

float climateTemp() {
  float t, h;
  correct(t, h);
  return t;
}

float climateHum() {
  float t, h;
  correct(t, h);
  return h;
}

float climatePressure() {
  return pres;
}

float climateDewPoint() {
  float t, h;
  correct(t, h);
  if (!(h > 0.0f)) {
    return NAN;
  }
  float g = logf(h / 100.0f) + 17.62f * t / (243.12f + t);
  return 243.12f * g / (17.62f - g);
}

uint32_t climateAge() {
  return has ? (millis() - gotAt) / 1000UL : 0;
}

const char *climateStateText() {
  if (state == ST_SEARCH) {
    return "buscando sensor";
  }
  if (failsInRow > 0) {
    return "fallando";
  }
  return has ? "ok" : "midiendo";
}

uint32_t climateFailures() {
  return failures;
}
