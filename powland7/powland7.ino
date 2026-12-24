/*********
  powland7 — управление инвертором Voltronic PI30 (Powland) ПО ЧАСAM + веб-формы
  Основа: voltronic/solar_voltronic_rtc/solar_voltronic_rtc.ino v1.7 (2026-12-18),
  скопирован в новый проект powland7 без изменения логики.

  ================== ЛОГ ИЗМЕНЕНИЙ ==================
  v1.9 2026-12-24 20:50 — powland7 пересобран на базе solar_voltronic_rtc v1.7
      (самый свежий voltronic-скаetch): DS1307/NTP/ручные часы, авто-контроль
      QPIRI каждые 5 мин, PCP_INVERTED (Fanus), MUCHGC больше не меняется в
      DAY/NIGHT. Заголовок/лог обновлены; логика не менялась.
      (Предыдущая база powland7 v1.8 = solar_voltronic_v1.ino от 11.12.)

  ================== БАЗА: solar_voltronic_rtc v1.7 ==================
  Основа: solar_growatt_rtc.ino v1.20 (рабочий, НЕ трогаем) — та же архитектура
  (AP SOLAR1 + веб + DS1307/NTP/ручные часы + контроль DAY/NIGHT по расписанию),
  но протокольный слой заменён с Growatt Modbus RTU на Voltronic ASCII.

  ================== ОТЛИЧИЯ ОТ БАЗЫ (GROWATT -> VOLTRONIC) ==================
  * Протокол: ASCII-команды вместо Modbus-регистров.
      кадр запроса:  <CMD> + CRC_hi + CRC_lo + 0x0D  (CRC-16/XMODEM по команде,
                     "костыль" Voltronic: байты CRC 0x0A/0x0D/0x28 инкрементируются +1);
      ответ записи:  "(ACK..." (успех) или "(NAK..." (отказ);
      ответ чтения:  "(" + payload(ASCII-поля через пробел) + CRC(2) + 0x0D.
  * Скорость обмена: 2400 бод 8N1 (у Growatt было 9600).
  * Сценарии DAY/NIGHT (как в voltronic_daynight_test / solar_voltronic_v1):
      DAY   = POP02 (SBU, посылка в сеть) + PCP03 (OSO: заряд только от солнца)
              + MUCHGC002 (макс. ток заряда от сети 2А);
      NIGHT = POP00 (UTI, стоп посылки)   + PCP02 (SNU: заряд солнце+сеть,
              ночью — от сети) + MUCHGC040 (макс. ток заряда от сети 40А).
      ВАЖНО (live-тест PI30, 14.12.2026): PCP00 (CU) в этой прошивке ОТСУТСТВУЕТ —
      инвертор отвечает ACK, но настройка НЕ применяется; поэтому для ночи
      используется SNU (PCP02), разрешающий заряд от сети.
      Подтверждение каждой команды — "(ACK"; между командами пауза 1500 мс.
  * Контроль соответствия настроек: вместо чтения Modbus-регистров 1-2 шлётся
    QPIRI и сверяются поля [16]=POP, [17]=PCP и [13]=MUCHGC (ток заряда от сети)
    с нормой текущего времени.
  * Кнопка статуса: QPIGS (сеть/нагрузка/АКБ/SOC/температура) вместо регистров
    Growatt.
  * Поле произвольной команды: ТЕКСТОВАЯ команда (напр. QPIRI, MUCHGC020),
    CRC добавляется автоматически (у Growatt были HEX-байты кадра).
  * Формы reg3/reg4 (holding-регистры Growatt) УБРАНЫ — у Voltronic нет
    аналога в этой задаче.
  * UART (прод-вариант v1.1):
      ESP32:   SoftwareSerial RX=GPIO3, TX=GPIO2 -> MAX3232 -> PI30
               (проверенная обвязка из voltronic_daynight_test); лог-порт
               Serial ОТДЕЛЁН от инвертора, дебаг-лог ВКЛ.
      ESP8266: UART инвертора ОБЩИЙ с USB (CH340, выводы TX/RX платы = GPIO1/GPIO3)
               — как в базе growatt_rtc. Один UART — одна скорость: 2400 бод
               (фиксирована протоколом Voltronic). В прод-варианте в эту линию
               шлём ТОЛЬКО валидные команды (фильтр [A-Z0-9.] + длина 1..16,
               регистр верхний) и НИКАКОГО лога: дебаг-лог выключен
               (DEBUG_LOG=0), иначе лог засоряет шину инвертора.

  ================== ЧТО СОХРАНЕНО ИЗ БАЗЫ БЕЗ ИЗМЕНЕНИЙ ==================
  * Приоритет времени: NTP > DS1307 > manual(millis) (RTClib, RTC_Millis);
  * AP SOLAR1 (10.10.1.1, pass 12345678) + STA из веб-формы/EEPROM (дефолт ya);
  * авто-контроль каждые 5 мин (v1.5): чтение QPIRI и сверка [16]/[17]/[13] с
    нормой времени (DAY 6:00-22:00 / NIGHT 22:00-6:00); при несоответствии —
    ОДНА попытка переключения (окна и повторы убраны);
  * веб-очереди: обработчик лишь ставит флаг, исполнение в loop() (CONT);
  * safeDelay() с кормлением watchdog;
  * тестовые хуки: /get_uart?chk=1 (цикл проверки), ?flag=d|n, ?dbg=1|0.

  ================== ТЕКУЩАЯ ВЕРСИЯ ==================
  v1.7 2026-12-18 — DAY/NIGHT больше НЕ меняют ток заряда от сети (MUCHGC):
       в applyScenario() и сверке checkDayNightByTime() отправка MUCHGC закомментирована
       (строки сохранены, не удалены). Сценарий теперь POP+PCP только.
  v1.6 2026-12-15 18:39 — опция Fanus: compile-time флаг PCP_INVERTED (по умолчанию 0 = PI30).
       У инвертора Fanus коды меню PCP работают наоборот (PCP02 -> OSO, PCP03 -> SNU), поэтому
       при стандартных кодах режимы выходят перепутанными (ночью ставится OSO). При
       PCP_INVERTED 1 applyScenario() шлёт инвертированные PCP-команды, а checkDayNightByTime()
       ожидает соответствующие значения [17]. POP/MUCHGC не инвертируются (проверен только PCP).
  v1.5 2026-12-14 11:46 — модель авто-контроля: каждые 5 мин (CHECK_INTERVAL_MS=300000)
       читается QPIRI, сверяются [16]=POP/[17]=PCP/[13]=MUCHGC с нормой времени; при
       несоответствии — ОДНА попытка переключения. Окон 6:00-6:03/22:00-22:03 и суточных
       защёлок больше нет; повторы команд убраны везде (sendInvCmdRetry -> sendInvCmd,
       INV_MAX_TRIES/INV_RETRY_MS удалены).
  v1.4 2026-12-14 11:28 — NIGHT-сценарий: PCP00 -> PCP02 (SNU). Live-тесты на PI30
       показали: PCP00 (CU) получает ACK, но НЕ применяется (опции нет в прошивке,
       см. пометку в voltronic_pi30.md «в 5ке этого нет»); PCP01/PCP02/PCP03 работают
       (проверено по полю [17] QPIRI). SNU (PCP02) разрешает заряд от сети — для ночи.
       Авто-контроль: норма NIGHT теперь [17]=2; обновлены подписи кнопок и подсказки.
  v1.3 2026-12-14 00:25 — в сценарий DAY/NIGHT добавлена установка макс. тока заряда
       от сети (MUCHGC, п.11): DAY -> MUCHGC002 (2А), NIGHT -> MUCHGC040 (40А);
       третья команда в цепочке POP->PCP->MUCHGC с паузой 1500 мс; авто-контроль
       теперь сверяет и поле [13] QPIRI (maxAcChargeA) вместе с [16]/[17].
  v1.2 2026-12-14 00:07 — веб-форма «макс. ток заряда от сети» (п.11, MUCHGC):
       ввод в амперах 0..999 -> MUCHGCxxx (3 цифры с нулями; проверенный формат
       MUCHGC020 -> ACK); постановка в очередь + исполнение в loop() с ретраями;
       результат последней установки показывается на главной до следующей смены.
  v1.1 2026-12-13 20:52 — ПРОД-вариант для ESP8266: UART инвертора общий с USB
       (CH340, TX/RX платы), 2400 бод; лог на этой линии отключён (DEBUG_LOG=0);
       добавлена валидация команд перед отправкой ([A-Z0-9.], длина 1..16) —
       в шину шлются только валидные команды; rawcmd с веб-страницы приводится
       к верхнему регистру. ESP32 без изменений (отдельный лог-порт, dbg ВКЛ).
  v1.0 2026-12-13 20:28 — первый порт solar_growatt_rtc v1.20 на Voltronic PI30.
*********/

#include <Arduino.h>      // базовое API платформ (String, millis, delay...)
#include <time.h>         // localtime_r() для разбора часа
#include <Wire.h>         // I2C для DS1307 (ESP32: SDA=21/SCL=22; ESP8266: D2/D5)
#include <TimeLib.h>      // tmElements_t, makeTime()/breakTime()
#include <RTClib.h>       // Adafruit RTClib 2.1.4: RTC_DS1307 + RTC_Millis

// Платформозависимые includes: у ESP32 и ESP8266 разные Wi-Fi-библиотеки
#ifdef ESP32
  #include <WiFi.h>
  #include <AsyncTCP.h>
#elif defined(ESP8266)
  #include <ESP8266WiFi.h>
  #include <ESPAsyncTCP.h>
#else
  #error "Supported targets: ESP32 / ESP8266"
#endif

#ifdef ESP32
  #include <SoftwareSerial.h>    // отдельный SoftwareSerial для инвертора
#endif
#include <ESPAsyncWebServer.h>   // асинхронный веб-сервер (не блокирует loop)
#include <EEPROM.h>              // хранение STA-учётки в flash

// ---------------- UART к инвертору Voltronic PI30 ----------------
// Voltronic PI30: ASCII-протокол, 2400 бод 8N1 (скорость фиксирована протоколом).
#ifdef ESP32
  // ESP32: отдельный SoftwareSerial для инвертора + отдельный лог-порт Serial.
  #define SS_RX 3        // GPIO3  -> TX преобразователя MAX3232 (проверенная обвязка)
  #define SS_TX 2        // GPIO2  -> RX преобразователя MAX3232
  SoftwareSerial ss(SS_RX, SS_TX);
  #define SEERIAL ss
  #define SERIAL Serial
#elif defined(ESP8266)
  // ESP8266 (прод): UART инвертора ОБЩИЙ с USB-портом (CH340 на TX/RX платы).
  // Один UART — одна скорость: 2400 бод. Лог выключен (DEBUG_LOG=0), чтобы не
  // засорять линию инвертора; в шину шлются только валидные команды.
  #define SEERIAL Serial
  #define SERIAL Serial
#endif

// ---------------- Отладочный вывод в UART (условная компиляция) ----------------
// ESP32: лог-порт Serial отделён от инвертора — дебаг ВКЛ по умолчанию.
// ESP8266 (прод): UART общий с инвертором — дебаг ВЫКЛ, в линии только команды.
// Runtime-флаг gDbg (?dbg=1|0) позволяет заглушить лог без перепрошивки.
#ifndef DEBUG_LOG
  #ifdef ESP8266
    #define DEBUG_LOG 0   // прод: общий UART — только валидные команды, без лога
  #else
    #define DEBUG_LOG 1   // ESP32: отдельный лог-порт
  #endif
#endif
static volatile bool gDbg = true;

#if DEBUG_LOG
  #define DBG_ACTIVE() (gDbg)
  #define DBG_PRINT(x)     do { if (DBG_ACTIVE()) SERIAL.print(x); } while (0)
  #define DBG_PRINTF(...)  do { if (DBG_ACTIVE()) SERIAL.printf(__VA_ARGS__); } while (0)
  #define DBG_PRINTLN(x)   do { if (DBG_ACTIVE()) SERIAL.println(x); } while (0)
#else
  #define DBG_PRINT(x)     do {} while (0)
  #define DBG_PRINTF(...)  do {} while (0)
  #define DBG_PRINTLN(x)   do {} while (0)
#endif

#define FW_VERSION "1.7"

const long INV_BAUD = 2400;   // скорость обмена с PI30 — фиксирована протоколом

#ifndef LED_BUILTIN
  #define LED_BUILTIN 2
#endif

// ---------------- параметры контроля по часам ----------------
// 6:00–22:00 -> DAY, 22:00–6:00 -> NIGHT. Границы: ровно 6:00 уже DAY,
// ровно 22:00 уже NIGHT.
#define DAY_HOUR_START   6
#define NIGHT_HOUR_START 22

// Период контроля (v1.5): каждые 5 мин читаем QPIRI и сверяем [16]=POP, [17]=PCP,
// [13]=MUCHGC с нормой времени; при несоответствии — ОДНА попытка переключения.
#define CHECK_INTERVAL_MS 300000UL

// ---------------- Fanus: инверсия кодов PCP (v1.6) ----------------
// У инвертора Fanus коды меню PCP работают наоборот относительно PI30:
// PCP02 ведёт себя как OSO (заряд только от солнца), PCP03 — как SNU (сеть+солнце).
// При стандартных кодах такой инвертор получает перепутанные режимы (ночью = OSO).
// Для сборки под Fanus поставь PCP_INVERTED в 1: applyScenario() пошлёт
// инвертированные PCP-команды, а checkDayNightByTime() будет ждать соответствующих
// значений [17]. POP и MUCHGC инверсией не затронуты (на Fanus проверен только PCP).
#define PCP_INVERTED 1   // 0 = PI30 (стандарт: DAY=PCP03/OSO, NIGHT=PCP02/SNU)
                         // 1 = Fanus (коды наоборот: DAY=PCP02, NIGHT=PCP03)

// ---------------- веб-очереди команд ----------------
// Обработчики веб-сервера могут исполняться в контексте SYS, где долгие операции
// опасны — обработчик лишь ставит флаг и мгновенно отвечает; исполнение в loop().
volatile int8_t gScenarioPending = 0;   // 1=DAY, -1=NIGHT, 0=нет задачи
String gScenarioResult = "";            // последний результат сценария — для веб
// последний валидный ответ инвертора (текст) для страницы
static String gLastInvRaw = "";
static String gLastInvRawAt = "";
uint32_t gScenarioResultMs = 0;

volatile bool gStatusPending = false;   // запрос QPIGS из веб
String gStatusResult = "";
uint32_t gStatusResultMs = 0;
String gRawCmdPending = "";             // непустой = поставлен в очередь текстовая команда
String gMuchgcPending = "";             // непустой = в очереди "MUCHGCxxx" (макс. ток заряда от сети)
String gMuchgcResult = "";              // результат последней установки — показывается до следующей смены
volatile bool gCheckPending = false;    // принудительный цикл проверки (?chk=1)
// флаги удачного переключения (сутки года, когда применено успешно)
static uint16_t gDayAppliedYday   = 0xFFFF;
static uint16_t gNightAppliedYday = 0xFFFF;
static bool gLastApplyOk = false;

// STA-учётка из веб-формы, хранится в flash (EEPROM, поля по 64 байта)
#define STA_DEF_SSID "ya"
#define STA_DEF_PASS "1111222233334444ya"
#define STA_EEP_SSID_OFF 0
#define STA_EEP_PASS_OFF 64
static String eepromStr(int off) {
  String v;
  for (int i = 0; i < 64; i++) {
    char c = (char)EEPROM.read(off + i);
    if (c < 32 || c > 126) break;
    v += c;
  }
  return v;
}
static void eepromPut(int off, const String& v) {
  for (int i = 0; i < 64; i++) EEPROM.write(off + i, i < (int)v.length() ? (uint8_t)v[i] : 0);
}
static String gStaSsid = "";
static String gStaPass = "";
static int gStaState = 0;   // 0=не настроен, 1=connecting, 2=connected(IP), 3=fail/lost
String gRawCmdResult = "";
uint32_t gRawCmdResultMs = 0;

AsyncWebServer server(80);

// Имена параметров веб-форм (имя поля <input name=...> -> ключ в /get_uart):
const char* PARAM_DAY    = "day";
const char* PARAM_NIGHT  = "night";
const char* PARAM_RAWCMD = "rawcmd";
const char* PARAM_MUCHGC = "muchgc";    // макс. ток заряда от сети (амперы, п.11)
const char* PARAM_HOUR   = "hour";
const char* PARAM_MINUTE = "minute";

// ---------------- прототипы ----------------
void setupWebRoutes();
void startAP();
static void checkDayNightByTime();

// ---------------- время: DS1307 (RTClib) или RTC_Millis-фолбэк ----------------
// Приоритет: NTP > DS1307 > manual(millis). Как в базе growatt_rtc.
static bool manual_time_set = false;
static RTC_Millis rtcMillis;

static uint8_t gTimeSource = 0;   // 0=нет, 1=DS1307, 2=manual(millis), 3=NTP
#define TZ_OFFSET_SEC (1 * 3600)  // локаль CET (UTC+1)
static bool gNtpSynced = false;   // защёлкивается навсегда после первой синхры
static bool gNtpStarted = false;
static RTC_DS1307 rtc;            // конструктор пуст — безопасен до setup()
static bool gRtcPresent = false;  // результат rtc.begin() (проба адреса 0x68)

static uint32_t virtualNow() {
  if (gNtpSynced) {                         // NTP — главный источник навсегда
    gTimeSource = 3;
    return (uint32_t)time(NULL);
  }
  if (gRtcPresent && rtc.isrunning()) {     // DS1307 есть и идёт — его время главное
    gTimeSource = 1;
    return rtc.now().unixtime();
  }
  if (!manual_time_set) {                   // чипа нет и вручную ничего не задано
    gTimeSource = 0;
    return 0;
  }
  gTimeSource = 2;                          // ручной ввод + счёт RTC_Millis
  return rtcMillis.now().unixtime();
}

// установка ручного времени из веб-формы (часы, минуты)
static void setManualTime(uint8_t hour, uint8_t minute) {
  rtcMillis.adjust(DateTime(2026, 12, 13, hour, minute, 0));
  manual_time_set = true;
}

// локальное время по unix-времени: "DD.MM.YYYY HH:MM:SS"; если нет — "(no-sync)"
static String fmtLocal(uint32_t unix) {
  static char buf[24];
  if (!unix) return String("(no-sync)");
  time_t t = (time_t)unix;
  struct tm *tmv = localtime(&t);
  snprintf(buf, sizeof(buf), "%02d.%02d.%04d %02d:%02d:%02d",
           tmv->tm_mday, tmv->tm_mon + 1, tmv->tm_year + 1900,
           tmv->tm_hour, tmv->tm_min, tmv->tm_sec);
  return String(buf);
}

// время работы устройства: "up XhYmZs"
static String uptimeStr() {
  unsigned long up = millis() / 1000;
  char buf[24];
  snprintf(buf, sizeof(buf), "up %uh%um%us",
           (unsigned)(up / 3600), (unsigned)((up % 3600) / 60), (unsigned)(up % 60));
  return String(buf);
}

// ================= VOLTRONIC PI30: ПРОТОКОЛ ОБМЕНА (ASCII) =================
// Кадр команды: <CMD-ascii> + CRC_hi + CRC_lo + 0x0D.
// Ответ записи: "(ACK..." / "(NAK..."; ответ чтения: "(" + payload + CRC(2) + 0x0D.
// CRC-16/XMODEM (полином 0x1021, начальное значение 0); "костыль" Voltronic:
// байты CRC, равные 0x0A/0x0D/0x28, инкрементируются на +1.

#define RESPONSE_BUFFER_MAX 480     // максимум длины принимаемого ответа (QPIRI ~98 б)
#define MAX_CMD_LEN 16              // самая длинная команда протокола: MNCHGC030 (9) + запас

// CRC-16/XMODEM по ASCII-команде + "костыль" Voltronic.
static void getVoltronicCRC(const char* cmd, uint8_t* crcOut) {
  uint16_t crc = 0x0000;
  for (size_t i = 0; cmd[i]; i++) {
    crc ^= ((uint16_t)(uint8_t)cmd[i] << 8);
    for (uint8_t j = 0; j < 8; j++) {
      if (crc & 0x8000) crc = (crc << 1) ^ 0x1021;
      else              crc <<= 1;
    }
  }
  crcOut[0] = (crc >> 8) & 0xFF;    // старший байт первым (порядок в кадре)
  crcOut[1] = crc & 0xFF;
  if (crcOut[0] == 0x0A || crcOut[0] == 0x0D || crcOut[0] == 0x28) crcOut[0]++;
  if (crcOut[1] == 0x0A || crcOut[1] == 0x0D || crcOut[1] == 0x28) crcOut[1]++;
}

// Собирает полный кадр в pkt[]: команда + CRC_hi + CRC_lo + 0x0D.
// Возвращает длину кадра или 0 (команда слишком длинная).
static size_t buildCommand(const char* cmd, uint8_t* pkt, size_t maxLen) {
  size_t cmdLen = strlen(cmd);
  if (cmdLen == 0 || cmdLen + 3 > maxLen) return 0;
  memcpy(pkt, cmd, cmdLen);
  uint8_t crc[2];
  getVoltronicCRC(cmd, crc);
  pkt[cmdLen]     = crc[0];
  pkt[cmdLen + 1] = crc[1];
  pkt[cmdLen + 2] = 0x0D;
  return cmdLen + 3;
}

// Пауза с периодическим кормлением watchdog и yield — долгие ожидания
// не должны ронять чип по watchdog.
static void safeDelay(uint32_t ms) {
  uint32_t t0 = millis();
  while ((uint32_t)(millis() - t0) < ms) {
#ifdef ESP8266
    ESP.wdtFeed();
    esp_yield();
#else
    yield();
#endif
    delay(1);
  }
}

// Вычитывает ВЕСЬ ответ инвертора из UART в buf[].
// EARLY_GAP_MS = 2000 — ранний выход по тишине после последнего байта;
// TOTAL_WINDOW_MS = 5000 — жёсткое окно (проверенные значения для QPIRI/QPIGS).
// Возвращает число принятых байт (0 = TIMEOUT).
static size_t drainResponse(uint8_t* buf, size_t maxLen) {
  unsigned long tStart = millis();
  const uint32_t EARLY_GAP_MS    = 2000;
  const uint32_t TOTAL_WINDOW_MS = 5000;
  size_t n = 0; bool got = false; unsigned long lastByte = tStart;
  while ((millis() - tStart) < TOTAL_WINDOW_MS && (n < maxLen)) {
    if (SEERIAL.available()) { buf[n++] = SEERIAL.read(); lastByte = millis(); got = true; }
    else if (got && (millis() - lastByte) >= EARLY_GAP_MS) break;
    else {
#ifdef ESP8266
      ESP.wdtFeed();
      esp_yield();
#else
      yield();
#endif
      delay(1);
    }
  }
  return n;
}

// Переводит сырые байты ответа в читаемый текст: печатные символы как есть,
// непечатные (CRC, 0x0D) — как <XX>. Для показа на веб-странице и в логе.
static String printableOf(const uint8_t* buf, size_t n) {
  String s; s.reserve(n + 8);
  for (size_t i = 0; i < n; i++) {
    uint8_t c = buf[i];
    if (c >= 0x20 && c <= 0x7E) s += (char)c;
    else { char h[8]; snprintf(h, sizeof(h), "<%02X>", c); s += h; }
  }
  return s;
}

// Ответы записи: "(ACK..." — успех, "(NAK..." — отказ инвертора.
static bool respIsAck(const uint8_t* buf, size_t n) {
  return n >= 4 && buf[0] == '(' && buf[1] == 'A' && buf[2] == 'C' && buf[3] == 'K';
}
static bool respIsNak(const uint8_t* buf, size_t n) {
  return n >= 4 && buf[0] == '(' && buf[1] == 'N' && buf[2] == 'A' && buf[3] == 'K';
}

// Валидность команды для отправки в линию: команды Voltronic — заглавные буквы,
// цифры и точка (пороговые PBCVxx.x и т.п.), длина 1..MAX_CMD_LEN.
// ПРОД: в общую линию (ESP8266) шлются ТОЛЬКО валидные команды — мусор на шину
// не отправляется ни при каком пути (web/расписание/статус).
static bool isValidCmd(const char* cmd) {
  size_t n = strlen(cmd);
  if (n == 0 || n > MAX_CMD_LEN) return false;
  for (size_t i = 0; i < n; i++) {
    char c = cmd[i];
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.')) return false;
  }
  return true;
}

// Отправка команды + приём ответа. Возвращает число байт ответа (0 = TIMEOUT).
static size_t sendVoltronicRaw(const char* cmd, uint8_t* buf, size_t maxLen) {
  if (!isValidCmd(cmd)) {
    DBG_PRINTF("[inv] REJECT invalid command (not sent to line): %s\n", cmd);
    return 0;
  }
  uint8_t pkt[MAX_CMD_LEN + 4];
  size_t len = buildCommand(cmd, pkt, sizeof(pkt));
  if (!len) { DBG_PRINTLN("[inv] bad command (empty or too long)"); return 0; }

  DBG_PRINT("[inv] -> "); DBG_PRINTLN(cmd);
  while (SEERIAL.available()) SEERIAL.read();   // очистка RX от хвостов прошлого
  SEERIAL.write(pkt, len);
  size_t n = drainResponse(buf, maxLen);
  if (n == 0) { DBG_PRINTLN("[inv] TIMEOUT"); return 0; }

  String resp = printableOf(buf, n);
  DBG_PRINT("[inv] <- "); DBG_PRINTLN(resp.c_str());
  gLastInvRaw = resp;
  gLastInvRawAt = fmtLocal(virtualNow());
  return n;
}

// Извлекает поля ответа чтения "(" + payload + CRC(2) + 0x0D: печатные символы
// после '(' до первого непечатного (CRC), разбивка по пробелам.
// Возвращает число полей (0 — кадр не является ответом чтения).
static size_t extractFields(const uint8_t* buf, size_t n, String f[], size_t maxF) {
  if (n < 2 || buf[0] != '(') return 0;
  String payload;
  payload.reserve(n);
  for (size_t i = 1; i < n; i++) {
    uint8_t c = buf[i];
    if (c < 0x20 || c > 0x7E) break;   // CRC / конец кадра
    payload += (char)c;
  }
  size_t cnt = 0; int start = -1;
  for (size_t i = 0; i <= payload.length() && cnt < maxF; i++) {
    if (i < payload.length() && payload[i] != ' ') {
      if (start < 0) start = (int)i;
    } else if (start >= 0) {
      f[cnt++] = payload.substring(start, i);
      start = -1;
    }
  }
  return cnt;
}

// Одна отправка команды записи (v1.5: повторы убраны — авто-контроль каждые 5 мин
// сам повторит при несоответствии настроек; ретраи внутри команды не нужны).
// Возвращает true только при "(ACK"; lastResp — ответ инвертора или "TIMEOUT".
static bool sendInvCmd(const char* cmd, String& lastResp) {
  static uint8_t buf[RESPONSE_BUFFER_MAX];   // static — экономия стека
  size_t n = sendVoltronicRaw(cmd, buf, sizeof(buf));
  if (n == 0) {
    lastResp = "TIMEOUT";
    DBG_PRINTF("[inv] %s TIMEOUT\n", cmd);
    return false;
  }
  lastResp = printableOf(buf, n);
  if (respIsAck(buf, n)) {
    DBG_PRINTF("[inv] %s ACK\n", cmd);
    lastResp = String(cmd) + ": ACK";
    return true;
  }
  if (respIsNak(buf, n)) DBG_PRINTF("[inv] %s NAK (отказ инвертора)\n", cmd);
  return false;
}

// Короткий отчёт телеметрии для веб-страницы: QPIGS.
// Поля (из parse_QPIGS.ino): [0] сеть V, [6] нагрузка %, [8] АКБ V,
// [9] ток заряда АКБ A, [10] SOC %, [11] температура C.
static String voltronicStatusText() {
  static uint8_t buf[RESPONSE_BUFFER_MAX];
  size_t n = sendVoltronicRaw("QPIGS", buf, sizeof(buf));
  if (n == 0) return "Status: TIMEOUT";
  String f[24];
  size_t cnt = extractFields(buf, n, f, 24);
  if (cnt < 12) return "Status: unexpected reply (" + printableOf(buf, n) + ")";
  String s;
  s += "Grid: " + f[0] + " V\n";
  s += "Load: " + f[6] + " %\n";
  s += "Bat: " + f[8] + " V, charge " + f[9] + " A\n";
  s += "SOC: " + f[10] + " %\n";
  s += "Temp: " + f[11] + " C";
  return s;
}

// Сценарий DAY/NIGHT — пара команд Voltronic (как в voltronic_daynight_test):
//   DAY   = POP02 (SBU: солнце->АКБ->сеть, посылка разрешена) + PCP03 (OSO: только солнце)
//            + MUCHGC002 (макс. ток заряда от сети 2А);
//   NIGHT = POP00 (UTI: стоп посылки)                        + PCP02 (SNU: солнце+сеть;
//            ночью — заряд от сети) + MUCHGC040 (макс. ток заряда от сети 40А).
//   PCP00 (CU) в прошивке PI30 отсутствует: ACK есть, эффект нулевой (live-тест
//   14.12.2026: после PCP00 поле [17] QPIRI не изменилось) — поэтому SNU.
// Каждая команда — ОДНА отправка (v1.5); между командами пауза 1500 мс
// (стабилизация настроек инвертором, не повтор).
static String applyScenario(bool day) {
  const char* popCmd = day ? "POP02" : "POP00";
  // Fanus (PCP_INVERTED 1): коды PCP инвертированы — PCP02 -> OSO, PCP03 -> SNU,
  // поэтому команды меняются местами, чтобы сохранить функциональный смысл
  // (день = только солнце, ночь = сеть+солнце). PI30 (PCP_INVERTED 0): NIGHT = SNU
  // (PCP00 в прошивке нет).
  const char* pcpCmd = PCP_INVERTED ? (day ? "PCP02" : "PCP03")   // Fanus
                                    : (day ? "PCP03" : "PCP02");  // PI30
  // v1.7: MUCHGC (ток заряда от сети) УБРАН из DAY/NIGHT по просьбе — строки
  // закомментированы (не удалены), вдруг потом понадобятся:
  // const char* gcCmd = day ? "MUCHGC002" : "MUCHGC040";

  String lastResp;
  bool ok1 = sendInvCmd(popCmd, lastResp);
  safeDelay(1500);   // пауза между командами сценария (как в solar_voltronic_v1 v1.6)
  bool ok2 = ok1 ? sendInvCmd(pcpCmd, lastResp) : false;
  // safeDelay(1500);
  // bool ok3 = (ok1 && ok2) ? sendInvCmd(gcCmd, lastResp) : false;   // MUCHGC отключён
  bool ok = ok1 && ok2;

  gLastApplyOk = ok;
  if (ok) {
    struct tm lt; time_t t = (time_t)virtualNow(); localtime_r(&t, &lt);
    if (day) gDayAppliedYday = (uint16_t)lt.tm_yday;
    else     gNightAppliedYday = (uint16_t)lt.tm_yday;
  }
  String rep = String(popCmd) + "=" + (ok1 ? "ACK" : "FAIL") + " + " +
               pcpCmd + "=" + (ok2 ? "ACK" : (ok1 ? "FAIL" : "skipped")) +
               " [" + lastResp + "]";
  // MUCHGC отключён в v1.7 (см. выше)
  return (ok ? "OK: " : "FAIL: ") + rep;
}

// ---------------- контроль DAY/NIGHT по часам (такт 5 мин, v1.5) ----------------
// Каждые CHECK_INTERVAL_MS (5 мин) читаем QPIRI и сверяем поля [16]=POP, [17]=PCP
// и [13]=MUCHGC с нормой текущего времени:
//   6:00–22:00  -> DAY:   POP=2 (POP02 SBU), PCP=3 (PCP03 OSO), MUCHGC=2А
//   22:00–6:00  -> NIGHT: POP=0 (POP00 UTI), PCP=2 (PCP02 SNU), MUCHGC=40А
// При несоответствии — ОДНА попытка переключения (без повторов): не вышло —
// следующая попытка через 5 мин. Окон и суточных защёлок больше нет (v1.5).
static void checkDayNightByTime() {
  uint32_t now = virtualNow();
  if (!now) {
    DBG_PRINTLN("[check] no time set — skip (set clock on web page)");
    return;
  }

  struct tm lt;
  time_t tnow = (time_t)now;
  localtime_r(&tnow, &lt);

  bool day = (lt.tm_hour >= DAY_HOUR_START && lt.tm_hour < NIGHT_HOUR_START);

  int expPop = day ? 2 : 0;   // POP: DAY=2 (POP02 SBU), NIGHT=0 (POP00 UTI)
  // Fanus: предполагается, что QPIRI [17] отражает номер отправленного кода как есть
  // (raw-код), поэтому при PCP_INVERTED ожидаемые значения тоже меняются местами.
  // При подключении Fanus сверить эмпирически: послать PCP02/PCP03 и прочитать [17].
  int expPcp = PCP_INVERTED ? (day ? 2 : 3)    // Fanus
                            : (day ? 3 : 2);   // PI30: DAY=3 (PCP03 OSO), NIGHT=2 (PCP02 SNU)
  // int expGc = day ? 2 : 40;  // v1.7: MUCHGC исключён из сверки (DAY/NIGHT)

  // чтение фактических настроек: QPIRI, поля [16]=POP, [17]=PCP
  static uint8_t buf[RESPONSE_BUFFER_MAX];
  size_t n = sendVoltronicRaw("QPIRI", buf, sizeof(buf));
  if (n == 0) {
    DBG_PRINTLN("[check] QPIRI timeout — skip this cycle");
    return;
  }
  String f[26];
  size_t cnt = extractFields(buf, n, f, 26);
  if (cnt < 18) {
    DBG_PRINTLN("[check] unexpected QPIRI reply — skip this cycle");
    return;
  }
  int curPop = f[16].toInt();
  int curPcp = f[17].toInt();
  int curGc  = f[13].toInt();   // макс. ток заряда от сети (амперы)

  DBG_PRINTF("[check] %02d:%02d -> %s (expect POP=%d PCP=%d GC=%d, actual POP=%d PCP=%d GC=%d)\n",
             lt.tm_hour, lt.tm_min, day ? "DAY" : "NIGHT", expPop, expPcp, curPop, curPcp, curGc);

  if (curPop == expPop && curPcp == expPcp) {   // v1.7: сверка только POP+PCP (MUCHGC исключён)
    DBG_PRINTLN("[check] settings match — nothing to do");
    return;
  }

  DBG_PRINTLN("[check] MISMATCH -> one switch attempt");
  String rep = applyScenario(day);   // ОДНА попытка (v1.5): следующий контроль через 5 мин
  uint32_t vn = virtualNow();
  gScenarioResult = String(day ? "AUTO DAY @ " : "AUTO NIGHT @ ") + fmtLocal(vn) + "\n" + rep;
  gScenarioResultMs = millis();
}

// ---------------- точка доступа для веб-интерфейса ----------------
void startAP() {
  WiFi.mode(WIFI_AP_STA);
  IPAddress local_IP(10, 10, 1, 1), gateway(10, 10, 1, 1), subnet(255, 255, 255, 0);
  WiFi.softAPConfig(local_IP, gateway, subnet);
  WiFi.softAP("SOLAR1", "12345678");
  // поднять STA, если учётка сохранена ранее (иначе — дефолты из кода)
  EEPROM.begin(128);
  gStaSsid = eepromStr(STA_EEP_SSID_OFF);
  gStaPass = eepromStr(STA_EEP_PASS_OFF);
  if (gStaSsid.length() == 0) gStaSsid = STA_DEF_SSID;
  if (gStaPass.length() == 0) gStaPass = STA_DEF_PASS;
  if (gStaSsid.length()) {
    WiFi.begin(gStaSsid.c_str(), gStaPass.c_str());
    gStaState = 1;
    DBG_PRINTF("[sta] connecting to '%s'\n", gStaSsid.c_str());
  } else {
    gStaState = 0;
  }
  setupWebRoutes();
  server.begin();
  DBG_PRINTLN("[ap] SoftAP SOLAR1 + web on 10.10.1.1");
}

// ---------------- веб-страницы и маршруты ----------------
void setupWebRoutes() {
  // Главная: статус + DAY/NIGHT + часы + произвольная команда
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    String s; s.reserve(1500);
    s += "<!DOCTYPE HTML><html><head><title>SOLAR ESP</title>";
    s += "<meta charset='utf-8'>";
    s += "<meta name='viewport' content='width=device-width, initial-scale=1'>";
    s += "</head><body style='font-family:sans-serif;'>";
    s += "<h2>Solar Voltronic Control (time-based)</h2>";

    IPAddress ip = WiFi.softAPIP();
    s += "WiFi IP: "; s += ip[0]; s += '.'; s += ip[1]; s += '.'; s += ip[2]; s += '.'; s += ip[3];
    s += "<br>Heap free: "; s += String(ESP.getFreeHeap());

    uint32_t vn = virtualNow();
    s += "<br>Time: ";
    if (vn) { s += fmtLocal(vn); s += gTimeSource == 3 ? " [NTP]" : (gTimeSource == 1 ? " [DS1307]" : " [manual/millis]"); }
    else     s += "(none — set manually)";
    s += manual_time_set ? " (manual)" : "";
    s += "<br>Uptime: " + uptimeStr();

    s += "<hr><h3>Wi-Fi STA (home network, для NTP)</h3>";
    s += "<form action='/get_uart'>SSID: <input type='text' name='wifi_ssid' style='width:140px'>";
    s += " Pass: <input type='password' name='wifi_pass' style='width:140px'>";
    s += "<input type='submit' value='Connect STA'></form><br>";
    s += "<small>STA: ";
    if (gStaState == 2)      s += "connected, IP " + WiFi.localIP().toString();
    else if (gStaState == 1) s += "connecting...";
    else if (gStaState == 3)     s += "connect FAILED (" + gStaSsid + ") — проверь пароль";
    else if (gStaSsid.length()) s += "not connected (" + gStaSsid + ")";
    else                     s += "not configured";
    s += "</small><br>";

    s += "<hr><h3>Day/Night status</h3>";
    uint32_t vn2 = virtualNow();
    if (vn2) {
      struct tm lt; time_t t = (time_t)vn2; localtime_r(&t, &lt);
      bool schedDay = (lt.tm_hour >= DAY_HOUR_START && lt.tm_hour < NIGHT_HOUR_START);
      s += "Schedule now: " + String(schedDay ? "DAY" : "NIGHT");
      uint16_t yd = (uint16_t)lt.tm_yday;
      s += "<br>Applied today: ";
      if (gDayAppliedYday == yd)         s += "DAY (flag set)";
      else if (gNightAppliedYday == yd)  s += "NIGHT (flag set)";
      else                               s += "none yet";
    } else {
      s += "Schedule now: — (no time set)";
    }
    String lr = gScenarioResult; lr.replace("\n", "<br>");
    s += "<br>Last command: "; s += lr.length() ? lr : "(none)";
    s += "<br><small>Flags reset on date change; manual DAY/NIGHT sets them too.</small>";

    s += "<hr><h3>Clock (drives DAY/NIGHT schedule)</h3>";
    s += "<form action='/get_uart'>Clock: <input type='number' name='" + String(PARAM_HOUR) + "' min='0' max='23' placeholder='HH' style='width:60px'>";
    s += " Minutes: <input type='number' name='" + String(PARAM_MINUTE) + "' min='0' max='59' placeholder='MM' style='width:60px'>";
    s += "<input type='submit' value='Set time'></form><br>";
    s += "<small>Auto-check every 5 min: QPIRI vs time norm — DAY 6:00-22:00 (POP02+PCP03), NIGHT 22:00-6:00 (POP00+PCP03 SNU). MUCHGC отключён в сценарии. ";
    s += "При несоответствии — ОДНА попытка переключения, без повторов (v1.5).</small><br>";

    s += "<hr><h3>Voltronic PI30 inverter (ASCII protocol, 2400 baud)</h3>";
    s += "<form action='/get_uart'><input type='submit' name='" + String(PARAM_DAY) + "' value='DAY now (POP02 SBU + PCP03)'></form><br>";
    s += "<form action='/get_uart'><input type='submit' name='" + String(PARAM_NIGHT) + "' value='NIGHT now (POP00 + PCP03 SNU)'></form><br>";
    s += "<small>Manual override: авто-контроль исправит несоответствие при ближайшей проверке (≤5 мин).</small><br>";
    s += "<form action='/voltronic_status'><input type='submit' value='Voltronic status (QPIGS: grid/load/bat/SOC/temp)'></form><br>";
    s += "<small>Last inverter reply: ";
    s += gLastInvRaw.length() ? (gLastInvRaw + " @ " + gLastInvRawAt)
                              : "(none — кнопка не нажималась или ответа не было)";
    s += "</small><br>";
    s += "<form action='/get_uart'>Max grid charge current (A, menu 11): ";
    s += "<input type='number' name='" + String(PARAM_MUCHGC) + "' min='0' max='999' placeholder='e.g. 20' style='width:80px'>";
    s += "<input type='submit' value='Set MUCHGC'></form><br>";
    s += "<small>MUCHGCxxx — макс. ток заряда от сети (амперы, 3 цифры с нулями). Общий лимит солнце+сеть — MNCHGCxxx (п.02) через поле команды ниже.</small><br>";
    s += "<form action='/get_uart'>Command: <input type='text' name='" + String(PARAM_RAWCMD) + "' placeholder='e.g. QPIRI, QPIGS, MNCHGC030' style='width:220px'><input type='submit' value='Send'></form><br>";

    // последние результаты (показываются 5 минут)
    if (gScenarioResult.length() > 0 && (uint32_t)(millis() - gScenarioResultMs) < 300000UL) {
      s += "<hr><b>Last scenario:</b><br>";
      String tmp = gScenarioResult;
      tmp.replace("\n", "<br>");
      s += tmp;
    }
    if (gStatusResult.length() > 0 && (uint32_t)(millis() - gStatusResultMs) < 300000UL) {
      s += "<hr><b>Last voltronic status:</b><br>";
      String tmp = gStatusResult;
      tmp.replace("\n", "<br>");
      s += tmp;
    }
    if (gRawCmdResult.length() > 0 && (uint32_t)(millis() - gRawCmdResultMs) < 300000UL) {
      s += "<hr><b>Last raw command:</b><br>";
      String tmp = gRawCmdResult;
      tmp.replace("\n", "<br>");
      s += tmp;
    }
    if (gMuchgcResult.length() > 0) {   // результат установки — до следующей смены
      s += "<hr><b>Last grid charge current set:</b><br>";
      String tmp = gMuchgcResult;
      tmp.replace("\n", "<br>");
      s += tmp;
    }
    s += "<hr><small>";
#ifdef ESP8266
    s += "Прод-режим: общий UART (USB), 2400 бод, только валидные команды; лог выключен.";
#else
    s += "Debug log (UART): ";
    s += gDbg ? "ON" : "OFF";
    s += " — toggle: /get_uart?dbg=1|0";
#endif
    s += " | FW v" FW_VERSION "</small>";
    s += "</body></html>";
    request->send(200, "text/html", s);
  });

  // Статус (перезагрузка страницы)
  server.on("/status", HTTP_GET, [](AsyncWebServerRequest *request) {
    String s; s.reserve(300);
    s += "Heap free: "; s += String(ESP.getFreeHeap());
    uint32_t vn = virtualNow();
    s += "<br>Time: "; s += vn ? fmtLocal(vn) : String("(no time)");
    s += "<br><a href='/'>Return</a>";
    request->send(200, "text/html", s);
  });

  // Телеметрия Voltronic: QPIGS (сеть/нагрузка/АКБ/SOC/temp)
  server.on("/voltronic_status", HTTP_GET, [](AsyncWebServerRequest *request) {
    // исполнение в loop() — блокирующий UART-обмен внутри async-обработчика
    // роняет ESP8266; результат появится на главной странице после обновления
    gStatusPending = true;
    request->send(200, "text/html",
      "<meta charset='utf-8'><body style='font-family:sans-serif;'>Voltronic status requested. "
      "Result will appear on the home page after refresh (~10 s). "
      "<br><a href='/'>Return</a></body>");
  });

  // Обработка форм: команды инвертору + ручной ввод часов
  server.on("/get_uart", HTTP_ANY, [](AsyncWebServerRequest *request) {
    String localMsg; localMsg.reserve(300);

    if (request->hasParam(PARAM_DAY)) {
      // НЕ исполняем здесь — ставим задачу, loop() выполнит в безопасном
      // CONT-контексте. Обработчик мгновенно отвечает, без блокировок.
      DBG_PRINTLN("[web] DAY button -> queued");
      gScenarioPending = 1;
      localMsg = "DAY command queued (POP02+PCP03). Result will appear on this page after refresh (~10 s).";
    } else if (request->hasParam(PARAM_NIGHT)) {
      DBG_PRINTLN("[web] NIGHT button -> queued");
      gScenarioPending = -1;
      localMsg = "NIGHT command queued (POP00+PCP03 SNU). Result will appear on this page after refresh (~10 s).";
    } else if (request->hasParam(PARAM_HOUR) && request->hasParam(PARAM_MINUTE)) {
      int hh = request->getParam(PARAM_HOUR)->value().toInt();
      int mm = request->getParam(PARAM_MINUTE)->value().toInt();
      if (hh < 0 || hh > 23 || mm < 0 || mm > 59) {
        request->send(400, "text/plain", "Bad time: hours 0..23, minutes 0..59");
        return;
      }
      if (gRtcPresent) {
        rtc.adjust(DateTime(2026, 12, 13, hh, mm, 0));
        localMsg = String("DS1307 time set: ") + hh + ":" + (mm < 10 ? "0" : "") + mm +
                   ". Auto DAY/NIGHT check runs every 60 s.";
      } else {
        setManualTime((uint8_t)hh, (uint8_t)mm);
        localMsg = String("DS1307 not found — time set from millis(): ") + hh + ":" +
                   (mm < 10 ? "0" : "") + mm + ". Resets on reboot.";
        if (gNtpSynced) localMsg += " NOTE: NTP synced — NTP has priority, clock unchanged.";
      }
    } else if (request->hasParam(PARAM_MUCHGC)) {
      // макс. ток заряда от сети (п.11): MUCHGCxxx, цифры = амперы
      // (формат проверен: MUCHGC020 -> ACK; сверка — QPIRI поле [13])
      String v = request->getParam(PARAM_MUCHGC)->value();
      v.trim();
      bool okDigits = v.length() > 0 && v.length() <= 3;
      for (unsigned i = 0; okDigits && i < v.length(); i++) {
        if (v[i] < '0' || v[i] > '9') okDigits = false;
      }
      long amps = okDigits ? v.toInt() : -1;
      if (!okDigits || amps < 0 || amps > 999) {
        localMsg = "Bad current: enter amps as digits, 0..999";
      } else {
        char cmd[16];
        snprintf(cmd, sizeof(cmd), "MUCHGC%03ld", amps);
        gMuchgcPending = cmd;   // исполнение в loop(), не в контексте веб-обработчика
        localMsg = String("Queued: ") + cmd + " (max grid charge current = " + amps +
                   " A).<br>Result will appear on this page after refresh (~10 s).";
      }
    } else if (request->hasParam(PARAM_RAWCMD)) {
      localMsg = request->getParam(PARAM_RAWCMD)->value();
      localMsg.trim();
      localMsg.toUpperCase();   // команды Voltronic — заглавные
      if (localMsg.length() == 0) {
        localMsg = "(empty command ignored)";
      } else if (!isValidCmd(localMsg.c_str())) {
        // прод: в линию шлются только валидные команды ([A-Z0-9.], 1..MAX_CMD_LEN)
        localMsg = "Invalid command (allowed: A-Z, 0-9, '.', max " + String(MAX_CMD_LEN) +
                   " chars): " + localMsg;
      } else {
        // постановка в очередь для loop() вместо блокирующей отправки
        gRawCmdPending = localMsg;
        localMsg = "Command queued: " + localMsg +
                   ".<br>Result will appear on this page after refresh (~10 s).";
      }
    } else if (request->hasParam("wifi_ssid")) {
      // сохранить STA-учётку в flash и подключиться
      gStaSsid = request->getParam("wifi_ssid")->value();
      gStaPass = request->hasParam("wifi_pass") ? request->getParam("wifi_pass")->value() : "";
      EEPROM.begin(128);
      eepromPut(STA_EEP_SSID_OFF, gStaSsid);
      eepromPut(STA_EEP_PASS_OFF, gStaPass);
      EEPROM.commit();
      WiFi.begin(gStaSsid.c_str(), gStaPass.c_str());
      gStaState = 1;
      DBG_PRINTF("[sta] credentials saved, connecting to '%s'\n", gStaSsid.c_str());
      localMsg = "STA credentials saved, connecting to '" + gStaSsid + "'.";
    } else if (request->hasParam("flag")) {
      // тестовый хук: пометить сегодняшнее переключение успешным (?flag=d|n)
      String fv = request->getParam("flag")->value();
      struct tm lt; time_t t = (time_t)virtualNow(); localtime_r(&t, &lt);
      if (fv == "d") gDayAppliedYday = (uint16_t)lt.tm_yday;
      else if (fv == "n") gNightAppliedYday = (uint16_t)lt.tm_yday;
      localMsg = "Applied-flag set: " + fv;
    } else if (request->hasParam("chk")) {
      // тестовый хук: исполнить один цикл проверки немедленно
      gCheckPending = true;
      localMsg = "Auto-check cycle queued.";
    } else if (request->hasParam("dbg")) {
      // переключатель дебаг-лога через HTTP
      gDbg = request->getParam("dbg")->value().toInt() != 0;
      localMsg = String("Debug log ") + (gDbg ? "ON" : "OFF");
    } else {
      localMsg = "No message sent";
    }

    String s; s.reserve(600);
    s += "<meta charset='utf-8'><body style='font-family:sans-serif;'>";
    s += "OK: "; s += localMsg;
    s += "<br><a href='/'>Return to Home Page</a>";
    s += "</body>";
    // не отправляем ответ, если клиент уже отключился (таймаут браузера)
    AsyncClient* cl = request->client();
    if (cl && cl->canSend()) request->send(200, "text/html", s);
  });

  server.onNotFound(notFound);
}

static void notFound(AsyncWebServerRequest *request) {
  request->send(404, "text/plain", "Not found");
}

// ---------------- setup / loop ----------------
void setup() {
#ifdef ESP8266
  // прод: общий UART с USB — единственная скорость 2400 (Voltronic), лог выключен
  SEERIAL.begin(INV_BAUD);
#else
  SERIAL.begin(9600);                             // отдельный лог-порт (ESP32)
  SEERIAL.begin(INV_BAUD);                         // Voltronic PI30: 2400 бод 8N1
#endif
  pinMode(LED_BUILTIN, OUTPUT);
  gRtcPresent = rtc.begin();                      // проба DS1307 на 0x68
  DBG_PRINTF("[rtc] DS1307 present=%d\n", (int)gRtcPresent);
  startAP();                                      // AP SOLAR1 + веб (+STA если настроена)
}

void loop() {
  // heartbeat-лог раз в 3 с: heap, IP — для отладки через монитор порта
#if DEBUG_LOG
  static uint32_t hb = 0;
  if (millis() - hb > 3000) {
    hb = millis();
    DBG_PRINTF("heap=%u ip=%s time_set=%d src=%d\n",
               (unsigned)ESP.getFreeHeap(), WiFi.softAPIP().toString().c_str(),
               (int)manual_time_set, (int)gTimeSource);
  }
#endif

  // DAY/NIGHT-задача из веб-кнопки — исполняем здесь, в loop() (CONT)
  if (gScenarioPending != 0) {
    bool day = (gScenarioPending > 0);
    gScenarioPending = 0;
    DBG_PRINTLN(day ? "[web] DAY queued -> execute" : "[web] NIGHT queued -> execute");
    String rep = applyScenario(day);   // одна попытка (v1.5)
    uint32_t now = virtualNow();
    gScenarioResult = String(day ? "DAY @ " : "NIGHT @ ") + fmtLocal(now) + "\n" + rep;
    gScenarioResultMs = millis();
  }

  // телеметрия QPIGS из веб — исполняем здесь (CONT), результат на главной
  if (gStatusPending) {
    gStatusPending = false;
    DBG_PRINTLN("[web] voltronic status queued -> execute");
    String rep = voltronicStatusText();
    uint32_t now = virtualNow();
    gStatusResult = "Voltronic status @ " + fmtLocal(now) + "\n" + rep;
    gStatusResultMs = millis();
  }

  // текстовая команда из веб — исполняем здесь (CONT), результат на главной
  if (gRawCmdPending.length() > 0) {
    String cmdText = gRawCmdPending;
    gRawCmdPending = "";
    DBG_PRINTF("[web] rawcmd queued -> execute: %s\n", cmdText.c_str());
    static uint8_t buf[RESPONSE_BUFFER_MAX];
    size_t n = sendVoltronicRaw(cmdText.c_str(), buf, sizeof(buf));
    String resp = (n == 0) ? "TIMEOUT" : printableOf(buf, n);
    uint32_t now = virtualNow();
    gRawCmdResult = "[raw] " + cmdText + " @ " + fmtLocal(now) + "\n" + resp;
    gRawCmdResultMs = millis();
  }

  // макс. ток заряда от сети из веб — исполняем здесь (CONT), результат на главной
  if (gMuchgcPending.length() > 0) {
    String cmdText = gMuchgcPending;
    gMuchgcPending = "";
    DBG_PRINTF("[web] muchgc queued -> execute: %s\n", cmdText.c_str());
    String resp;
    sendInvCmd(cmdText.c_str(), resp);
    uint32_t now = virtualNow();
    gMuchgcResult = "[MUCHGC] @ " + fmtLocal(now) + "\n" + resp;
  }

  // отслеживание статуса STA
  static int lastSta = -1;
  wl_status_t st = WiFi.status();
  if (st == WL_CONNECTED && gStaState != 2) {
    gStaState = 2;
    DBG_PRINTF("[sta] connected, IP=%s\n", WiFi.localIP().toString().c_str());
    // интернет есть — поднимаем SNTP один раз
    if (!gNtpStarted) {
      gNtpStarted = true;
      configTime(TZ_OFFSET_SEC, 0, "pool.ntp.org", "time.google.com");
      DBG_PRINTLN("[ntp] SNTP started (pool.ntp.org, time.google.com)");
    }
  } else if ((st == WL_CONNECT_FAILED || st == WL_CONNECTION_LOST) && gStaState != 3) {
    gStaState = 3;   // явный фейл (неверный пароль / нет сети)
    DBG_PRINTLN("[sta] connect failed");
  } else if (st != WL_CONNECTED && gStaState == 2) {
    gStaState = 3;
    DBG_PRINTLN("[sta] link lost");
  }

  // защёлка NTP-синхронизации (до синхры time(NULL) ~ 1970)
  if (!gNtpSynced && time(NULL) > 1500000000UL) {
    gNtpSynced = true;
    DBG_PRINTLN("[ntp] synced — time source locked to NTP");
  }

  // принудительный цикл проверки из web (?chk=1)
  if (gCheckPending) { gCheckPending = false; checkDayNightByTime(); }

  // контроль по часам с тактом 60 с (первый цикл — через 60 с после старта)
  static uint32_t lastCheckMs = 0;
  if ((uint32_t)(millis() - lastCheckMs) >= CHECK_INTERVAL_MS) {
    lastCheckMs = millis();
    checkDayNightByTime();
  }
}