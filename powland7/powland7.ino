/*********
  powland7 — управление инвертором POWLAND ISolar-SMS (JSDSolar/ICAura Modbus) ПО ЧАСAM + веб-формы
  Основа: voltronic/solar_voltronic_rtc v1.7 (логика часов/AP/очередей сохранена),
  протокольный слой заменён на Modbus RTU (док: github.com/pr0ma/icaura,
  INV-ModbusV1.20.xlsx — тот же класс инверторов, что POWLAND ISolar-SMS).

  ================== ЛОГ ИЗМЕНЕНИЙ ==================
  v2.4 2026-12-25 — ESP32/C3: Modbus-шина на АППАРАТНОМ UART1 (HardwareSerial
      inv(1), RX=GPIO3/TX=GPIO2, 9600 8N1) вместо SoftwareSerial — стабильнее под
      Wi-Fi; работает и на ESP32-C3 (та же обвязка MAX3232). SoftwareSerial только
      для ESP8266. Лог: ESP32/C3 — Serial (USB/UART0), ESP8266 — общий, выкл.

  v2.3 2026-12-25 — Веб-блок «Экспорт в сеть (feeder)»: поле мощности в Вт +
      кнопки ON/OFF (0 Вт = выключено). Запись reg412E (0 OFF / 1 INT internal
      sampling) + reg412F (0..65 x0.1kW, 65 = 6.5kW потолок). Исполнение через очередь
      gFeederPending в loop(). Карта: WF_UserSet INV-ModbusV1.20.xlsx.

  v2.2 2026-12-25 — ИСПРАВЛЕН ФАТАЛЬНЫЙ БАГ buildWriteFrame: CRC писались в idx
      need-2 (перетирали данные), длина была 7+2n — кадра записи уходили БЕЗ CRC
      и без данных, инвертор отклонял ВСЕ записи (DAY/NIGHT, ток, 'w'). Теперь:
      CRC на idx need/need+1, длина need+2, CRC по need байтам. Также: буфер
      execUserModbusCmd 40->48 (16 регистров = 41 байт), контроль сверяет и ток
      4105 (expCurr), версия FW 2.2.

  v2.1 2026-12-25 — Только веб-тексты и комментарии (логика не менялась):
      подписи кнопок DAY/NIGHT, подсказка часов, заголовок страницы и футер
      приведены к Modbus-реальности v2.0 (GPB/PGB+PNG/OPV+ток 4105 вместо
      устаревших POP/PCP/MUCHGC); "каждые 60 с" -> "каждые 5 мин"; футер
      ESP8266: 9600 бод (было "2400"). FW_VERSION=2.1.

  v2.0 2026-12-24 21:00 — СМЕНА ПРОТОКОЛА: Voltronic ASCII (2400 бод) ->
      Modbus RTU (JSDSolar/ICAura-класс). 9600 8N1, slave=1; чтение 0x03, запись 0x10.
      DAY   = reg4102=0 (GPB) + reg4104=0 (PNG) + reg4105=2A;
      NIGHT = reg4102=1 (PGB) + reg4104=1 (OPV) + reg4105=40A; сверка — те же
      регистры одним блоком 0x4102 x4; статус — WF_Simplify (сеть 80, нагрузка 93,
      АКБ V 128, ток 129, SOC 132); поле команды — "r|w <адрес> [значения]" hex.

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

// SoftwareSerial нужен только на ESP8266 (там нет HardwareSerial для этой задачи);
// на ESP32/C3 используется аппаратный UART1 (HardwareSerial inv(1)).
#include <ESPAsyncWebServer.h>   // асинхронный веб-сервер (не блокирует loop)
#include <EEPROM.h>              // хранение STA-учётки в flash

// ---------------- UART к инвертору (Modbus RTU, JSDSolar/ICAura-класс) ----------------
// POWLAND ISolar-SMS: Modbus RTU 9600 8N1, slave=1; чтение 0x03, запись 0x10.
// Док: ICAura INV-ModbusV1.20.xlsx (github.com/pr0ma/icaura).
#ifdef ESP32
  // ESP32/C3: Modbus-шина на АППАРАТНОМ UART1 — стабильнее SoftwareSerial под Wi-Fi.
  // RX=GPIO3 <- TX MAX3232, TX=GPIO2 -> RX MAX3232 (та же обвязка, что была для SS).
  #define INV_RX 3
  #define INV_TX 2
  HardwareSerial inv(1);
  #define SEERIAL inv
  #define SERIAL Serial          // лог: USB-CDC (C3) / UART0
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

#define FW_VERSION "2.4"

// Modbus RTU: скорость и адрес slave — как у ICAura/JSDSolar (Growatt тоже 9600/1)
const long INV_BAUD = 9600;
#define MODBUS_SLAVE 1

#ifndef LED_BUILTIN
  #define LED_BUILTIN 2
#endif

// ---------------- параметры контроля по часам ----------------
// 6:00–22:00 -> DAY, 22:00–6:00 -> NIGHT. Границы: ровно 6:00 уже DAY,
// ровно 22:00 уже NIGHT.
#define DAY_HOUR_START   6
#define NIGHT_HOUR_START 22

// Период контроля: каждые 5 мин читаем WF_UserSet (4102/4104/4105) и сверяем
// с нормой времени; при несоответствии — ОДНА попытка переключения.
#define CHECK_INTERVAL_MS 300000UL

// v2.0: флаг PCP_INVERTED (Fanus) УБРАН — Modbus JSDSolar/ICAura использует
// коды приоритетов 4102/4104; инверсия кодов не требуется.

// ---------------- веб-очереди команд ----------------
// Обработчики веб-сервера могут исполняться в контексте SYS, где долгие операции
// опасны — обработчик лишь ставит флаг и мгновенно отвечает; исполнение в loop().
volatile int8_t gScenarioPending = 0;   // 1=DAY, -1=NIGHT, 0=нет задачи
String gScenarioResult = "";            // последний результат сценария — для веб
// последний валидный ответ инвертора (текст) для страницы
static String gLastInvRaw = "";
static String gLastInvRawAt = "";
uint32_t gScenarioResultMs = 0;

volatile bool gStatusPending = false;   // запрос WF_Simplify-телеметрии из веб
String gStatusResult = "";
uint32_t gStatusResultMs = 0;
String gRawCmdPending = "";             // непустой = поставлен в очередь текстовая команда
String gMuchgcPending = "";             // непустой = в очереди "w 4105 <амперы>" (AC charge current)
String gMuchgcResult = "";              // результат последней установки — показывается до следующей смены
// Feeder (экспорт в сеть): регистры 412E enable / 412F power x0.1kW.
// gFeederPending = "off" | "watts:<N>" — исполнение в loop()
static String gFeederPending = "";
static String gFeederResult = "";
uint32_t gFeederResultMs = 0;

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
const char* PARAM_MUCHGC = "muchgc";    // AC charging current (амперы, reg 4105); имя поля унаследовано от v1.x — не менять без правки формы
const char* PARAM_FEEDER_ON   = "feeder_on";
const char* PARAM_FEEDER_OFF  = "feeder_off";
const char* PARAM_FEEDER_W    = "feeder_w";  // мощность экспорта, Вт (0..6500)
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

// ================= MODBUS RTU: ПРОТОКОЛ ОБМЕНА (JSDSolar/ICAura-класс) =================
// Кадр чтения:   slave + 0x03 + addr_hi + addr_lo + cnt_hi + cnt_lo + CRC_lo + CRC_hi
// Кадр записи:   slave + 0x10 + addr_hi + addr_lo + cnt_hi + cnt_lo + N + data(2N) + CRC_lo + CRC_hi
// Ответ чтения:  slave + 0x03 + byteCount(2N) + data(2N) + CRC_lo + CRC_hi
// Ответ записи:  slave + 0x10 + addr(2) + cnt(2) + CRC (эхо, 8 байт)
// Ошибка:        slave + (fn|0x80) + exception code + CRC (5 байт)
// CRC-16/MODBUS (полином 0x8005, начальное 0xFFFF), в кадре — lo, затем hi.

#define RESPONSE_BUFFER_MAX 480     // максимум длины принимаемого ответа
#define MAX_REG_CNT 16              // максимум регистров за один запрос

// CRC-16/MODBUS: полином 0x8005 (reflected 0xA001), начальное 0xFFFF.
static uint16_t modbusCRC(const uint8_t* d, size_t n) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < n; i++) {
    crc ^= d[i];
    for (uint8_t j = 0; j < 8; j++) crc = (crc & 1) ? ((crc >> 1) ^ 0xA001) : (crc >> 1);
  }
  return crc;
}

// Собирает кадр чтения (0x03): slave, addr, count. Возвращает длину (8).
static size_t buildReadFrame(uint16_t addr, uint16_t cnt, uint8_t* pkt) {
  pkt[0] = MODBUS_SLAVE; pkt[1] = 0x03;
  pkt[2] = addr >> 8;    pkt[3] = addr & 0xFF;
  pkt[4] = cnt >> 8;     pkt[5] = cnt & 0xFF;
  uint16_t crc = modbusCRC(pkt, 6);
  pkt[6] = crc & 0xFF;   pkt[7] = crc >> 8;   // CRC lo, hi
  return 8;
}

// Собирает кадр записи (0x10): slave, addr, values[]. Возвращает длину или 0.
static size_t buildWriteFrame(uint16_t addr, const uint16_t* vals, size_t n, uint8_t* pkt) {
  if (n == 0 || n > MAX_REG_CNT) return 0;
  // Полная длина: header(7) + data(2n) + CRC(2) = 9+2n; буфер должен вмещать всё
  size_t need = 7 + 2 * n;
  if (need + 2 > RESPONSE_BUFFER_MAX) return 0;
  pkt[0] = MODBUS_SLAVE; pkt[1] = 0x10;
  pkt[2] = addr >> 8;    pkt[3] = addr & 0xFF;
  pkt[4] = n >> 8;       pkt[5] = n & 0xFF;
  pkt[6] = (uint8_t)(2 * n);
  for (size_t i = 0; i < n; i++) { pkt[7 + 2*i] = vals[i] >> 8; pkt[8 + 2*i] = vals[i] & 0xFF; }
  uint16_t crc = modbusCRC(pkt, need);            // CRC по header+data
  pkt[need]     = crc & 0xFF;                     // CRC lo, hi — ПОСЛЕ данных
  pkt[need + 1] = crc >> 8;
  return need + 2;                                // полная длина кадра
}

// Разбирает ответ чтения (0x03) в значения регистров int16. Возвращает число
// регистров или -1 (кадр не является ответом чтения / exception).
static int parseReadReply(const uint8_t* buf, size_t n, int16_t* out, size_t maxOut) {
  if (n < 5 || buf[0] != MODBUS_SLAVE) return -1;
  uint16_t crcCalc = modbusCRC(buf, n - 2);
  if ((buf[n-2] | ((uint16_t)buf[n-1] << 8)) != crcCalc) return -1;   // CRC не сошёлся
  if (buf[1] & 0x80) { DBG_PRINTF("[inv] MODBUS exception %02X\n", buf[1]); return -1; }
  if (buf[1] != 0x03) return -1;
  size_t cnt = buf[2] / 2;
  if (3 + buf[2] + 2 != n || cnt > maxOut) return -1;
  for (size_t i = 0; i < cnt; i++)
    out[i] = (int16_t)((buf[3 + 2*i] << 8) | buf[4 + 2*i]);   // big-endian
  return (int)cnt;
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

// Вычитывает ответ инвертора из UART в buf[] до паузы тишины.
// GAP_MS = 60 — конец кадра Modbus; MAX_WINDOW_MS = 3500 — жёсткое окно
// (док: таймаут ответа устройства 3 с). Возвращает число байт (0 = TIMEOUT).
static size_t drainResponse(uint8_t* buf, size_t maxLen) {
  unsigned long tStart = millis();
  const uint32_t GAP_MS          = 60;
  const uint32_t MAX_WINDOW_MS   = 3500;
  size_t n = 0; bool got = false; unsigned long lastByte = tStart;
  while ((millis() - tStart) < MAX_WINDOW_MS && (n < maxLen)) {
    if (SEERIAL.available()) { buf[n++] = SEERIAL.read(); lastByte = millis(); got = true; }
    else if (got && (millis() - lastByte) >= GAP_MS) break;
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

// Ответ записи (0x10) — эхо slave+fn+addr+cnt, 8 байт; CRC в конце.
static bool respIsAck(const uint8_t* buf, size_t n) {
  if (n < 8 || buf[0] != MODBUS_SLAVE || buf[1] != 0x10) return false;
  return (buf[n-2] | ((uint16_t)buf[n-1] << 8)) == modbusCRC(buf, n - 2);
}

// Валидность «команды» веб-формы: Modbus-строка "r|w addr [val...]" (hex),
// например "r 0x4102 2" или "w 4102 0". В линию идут только такие строки.
static bool isValidCmd(const char* cmd) {
  size_t n = strlen(cmd);
  if (n == 0 || n > 64) return false;
  for (size_t i = 0; i < n; i++) {
    char c = cmd[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
         c == ' ')) return false;
  }
  return true;
}

// Отправка Modbus-кадра + приём ответа. Возвращает число байт ответа (0 = TIMEOUT).
static size_t sendModbusFrame(const uint8_t* pkt, size_t len, const char* label,
                              uint8_t* buf, size_t maxLen) {
  DBG_PRINTF("[inv] -> %s\n", label);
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

// Чтение regs cnt штук с адреса addr в out[]. Возвращает true при успешном разборе.
static bool readRegs(uint16_t addr, uint16_t cnt, int16_t* out) {
  static uint8_t buf[RESPONSE_BUFFER_MAX];
  uint8_t pkt[8];
  size_t len = buildReadFrame(addr, cnt, pkt);
  char label[24]; snprintf(label, sizeof(label), "READ 0x%04X x%u", addr, cnt);
  size_t n = sendModbusFrame(pkt, len, label, buf, sizeof(buf));
  if (n == 0) return false;
  int got = parseReadReply(buf, n, out, MAX_REG_CNT);
  return got == (int)cnt;
}

// Запись одного значения в регистр. true — эхо-ответ инвертора.
static bool writeReg(uint16_t addr, uint16_t value) {
  static uint8_t buf[RESPONSE_BUFFER_MAX];
  uint8_t pkt[16];
  size_t len = buildWriteFrame(addr, &value, 1, pkt);
  if (!len) return false;
  char label[24]; snprintf(label, sizeof(label), "WRITE 0x%04X=%u", addr, value);
  size_t n = sendModbusFrame(pkt, len, label, buf, sizeof(buf));
  return n > 0 && respIsAck(buf, n);
}

// Одна отправка записи в регистр (авто-контроль каждые 5 мин сам повторит при
// несоответствии). Возвращает true при эхо-ответе; lastResp — для отчёта.
static bool sendInvCmd(uint16_t addr, uint16_t value, String& lastResp) {
  static uint8_t buf[RESPONSE_BUFFER_MAX];
  uint8_t pkt[16];
  size_t len = buildWriteFrame(addr, &value, 1, pkt);
  if (!len) { lastResp = "bad frame"; return false; }
  char label[24]; snprintf(label, sizeof(label), "WRITE 0x%04X=%u", addr, value);
  size_t n = sendModbusFrame(pkt, len, label, buf, sizeof(buf));
  if (n == 0) { lastResp = "TIMEOUT"; return false; }
  lastResp = printableOf(buf, n);
  if (respIsAck(buf, n)) { lastResp = String("0x") + String(addr, HEX) + ": ACK"; return true; }
  DBG_PRINTF("[inv] write 0x%04X — bad echo\n", addr);
  return false;
}

// Короткий отчёт телеметрии для веб-страницы: WF_Simplify (ICAura INV-Modbus).
// Один блок 80..93 (сеть V 80, нагрузка % 93) + блок 128..132 (АКБ V/ток/SOC),
// все единицы x0.1.
static String modbusStatusText() {
  int16_t a[14];   // addr 80..93
  bool ok1 = readRegs(80, 14, a);
  int16_t b[5];    // addr 128..132: V, ток, -V, -ток, SOC
  bool ok2 = readRegs(128, 5, b);
  if (!ok1 && !ok2) return "Status: TIMEOUT";
  String s;
  if (ok1) {
    s += "Grid: " + String(a[0] / 10.0) + " V\n";
    s += "Load: " + String(a[13] / 10.0) + " %\n";   // addr 93
  }
  if (ok2) {
    s += "Bat: " + String(b[0] / 10.0) + " V, " + String(b[1] / 10.0) + " A\n";
    s += "SOC: " + String(b[4] / 10.0) + " %";
  }
  return s;
}

// Сценарий DAY/NIGHT — пара записей Modbus (WF_UserSet):
//   reg4102 = Output priority:   0 GPB / 1 PGB / 2 PBG / 3 MKS
//   reg4104 = Charging priority: 0 PNG / 1 OPV / 2 PVF
//   reg4105 = AC charging current, 1А (2–120).
// DAY   (6:00–22:00): GPB + PNG + ток 2А  (посылка в сеть, заряд только солнце)
// NIGHT (22:00–6:00): PGB + OPV + ток 40А (заряд от сети разрешён)
// Каждая запись — ОДНА отправка; между записями пауза 500 мс (Modbus быстрый).
static String applyScenario(bool day) {
  const uint16_t prioVal  = day ? 0 : 1;   // GPB / PGB
  const uint16_t cprioVal = day ? 0 : 1;   // PNG / OPV
  const uint16_t currVal  = day ? 2 : 40;  // AC charging current, A (как MUCHGC в v1.x)

  String lastResp;
  bool ok1 = sendInvCmd(0x4102, prioVal, lastResp);
  safeDelay(500);
  bool ok2 = ok1 ? sendInvCmd(0x4104, cprioVal, lastResp) : false;
  safeDelay(500);
  bool ok3 = ok2 ? sendInvCmd(0x4105, currVal, lastResp) : false;
  bool ok = ok1 && ok2 && ok3;

  gLastApplyOk = ok;
  if (ok) {
    struct tm lt; time_t t = (time_t)virtualNow(); localtime_r(&t, &lt);
    if (day) gDayAppliedYday = (uint16_t)lt.tm_yday;
    else     gNightAppliedYday = (uint16_t)lt.tm_yday;
  }
  String rep = String("4102=") + prioVal + (ok1 ? ":ACK" : ":FAIL") + " + "
             + "4104=" + cprioVal + (ok2 ? ":ACK" : (ok1 ? ":FAIL" : ":skip")) + " + "
             + "4105=" + currVal + (ok3 ? ":ACK" : (ok2 ? ":FAIL" : ":skip")) +
             " [" + lastResp + "]";
  return (ok ? "OK: " : "FAIL: ") + rep;
}

// ---------------- контроль DAY/NIGHT по часам (такт 5 мин) ----------------
// Каждые CHECK_INTERVAL_MS читаем WF_UserSet (reg4102..4105, один блок 0x03)
// и сверяем с нормой времени:
//   6:00–22:00  -> DAY:   4102=0 (GPB), 4104=0 (PNG), 4105=2А
//   22:00–6:00  -> NIGHT: 4102=1 (PGB), 4104=1 (OPV), 4105=40А
// При несоответствии — ОДНА попытка переключения (без повторов): не вышло —
// следующая попытка через 5 мин.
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

  int expPrio  = day ? 0 : 1;    // 4102: GPB / PGB
  int expCprio = day ? 0 : 1;    // 4104: PNG / OPV
  int expCurr  = day ? 2 : 40;   // 4105: AC charge current, A

  // чтение фактических настроек: один блок reg4102..4105 (0x4102)
  int16_t r[4] = {0,0,0,0};
  if (!readRegs(0x4102, 4, r)) {
    DBG_PRINTLN("[check] userset read timeout — skip this cycle");
    return;
  }
  int curPrio  = r[0];
  int curCprio = r[2];   // 4104 = 4102+2
  int curr     = r[3];   // 4105 = 4102+3

  DBG_PRINTF("[check] %02d:%02d -> %s (expect P=%d C=%d I=%d, actual P=%d C=%d I=%d)\n",
             lt.tm_hour, lt.tm_min, day ? "DAY" : "NIGHT", expPrio, expCprio, expCurr,
             curPrio, curCprio, curr);

  if (curPrio == expPrio && curCprio == expCprio && curr == expCurr) {
    DBG_PRINTLN("[check] settings match — nothing to do");
    return;
  }
  // (v2.2: сверяем и ток 4105 — ручное изменение тока больше не «залипает»)

  DBG_PRINTLN("[check] MISMATCH -> one switch attempt");
  String rep = applyScenario(day);   // ОДНА попытка: следующий контроль через 5 мин
  uint32_t vn = virtualNow();
  gScenarioResult = String(day ? "AUTO DAY @ " : "AUTO NIGHT @ ") + fmtLocal(vn) + "\n" + rep;
  gScenarioResultMs = millis();
}

// Пользовательская Modbus-команда из веб-формы:
//   "r 4102 4"   — чтение 4 регистров с адреса 4102 (hex/dec)
//   "w 4102 0 1" — запись значений в регистры, начиная с 4102
// Возвращает человекочитаемый ответ (или "TIMEOUT"/"bad command").
static String execUserModbusCmd(const String& cmdIn) {
  const char* p = cmdIn.c_str();
  while (*p == ' ') p++;
  char mode = *p ? (*p | 0x20) : ' ';
  String toks[6]; int nt = 0;
  if (*p) p++;
  while (*p && nt < 6) {
    while (*p == ' ') p++;
    if (!*p) break;
    const char* s = p;
    while (*p && *p != ' ') p++;
    toks[nt++] = String(s, p - s);
  }
  if (nt < 2 || (mode != 'r' && mode != 'w')) return "bad command";
  uint16_t addr = (uint16_t)strtoul(toks[0].c_str(), NULL, 0);
  static uint8_t buf[RESPONSE_BUFFER_MAX];
  if (mode == 'r') {
    long cntL = strtol(toks[1].c_str(), NULL, 0);
    if (cntL < 1 || cntL > MAX_REG_CNT) return "count 1.." + String(MAX_REG_CNT);
    int16_t vals[MAX_REG_CNT];
    uint8_t pkt[8];
    size_t len = buildReadFrame(addr, (uint16_t)cntL, pkt);
    char label[24]; snprintf(label, sizeof(label), "READ 0x%04X x%ld", addr, cntL);
    size_t n = sendModbusFrame(pkt, len, label, buf, sizeof(buf));
    if (n == 0) return "TIMEOUT";
    int got = parseReadReply(buf, n, vals, MAX_REG_CNT);
    if (got < 0) return "bad reply: " + printableOf(buf, n);
    String s = "READ 0x" + String(addr, HEX) + ":";
    for (int i = 0; i < got; i++) { s += ' '; s += String((int)vals[i]); s += " @0x" + String(addr + i, HEX); }
    return s;
  } else {
    uint16_t vals[MAX_REG_CNT]; size_t nv = 0;
    for (int i = 1; i < nt && nv < MAX_REG_CNT; i++) vals[nv++] = (uint16_t)strtoul(toks[i].c_str(), NULL, 0);
    if (nv == 0) return "no values";
    uint8_t pkt[48];                              // максимум 7+2*16+2 = 41 байт
    size_t len = buildWriteFrame(addr, vals, nv, pkt);
    if (!len) return "too many values";
    char label[32]; snprintf(label, sizeof(label), "WRITE 0x%04X x%u", addr, (unsigned)nv);
    size_t n = sendModbusFrame(pkt, len, label, buf, sizeof(buf));
    if (n == 0) return "TIMEOUT";
    return respIsAck(buf, n) ? "WRITE ACK" : ("bad reply: " + printableOf(buf, n));
  }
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
    s += "<h2>POWLAND ISolar-SMS Control (Modbus RTU, time-based)</h2>";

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
    s += "<small>Auto-check every 5 min: reg 4102/4104/4105 vs time norm — DAY 6:00-22:00 (GPB+PNG, 2A), NIGHT 22:00-6:00 (PGB+OPV, 40A). ";
    s += "При несоответствии — ОДНА попытка переключения, без повторов (v1.5).</small><br>";

    s += "<hr><h3>Inverter (Modbus RTU, JSDSolar/ICAura class, 9600 8N1)</h3>";
    s += "<form action='/get_uart'><input type='submit' name='" + String(PARAM_DAY) + "' value='DAY now (4102=GPB, 4104=PNG, 4105=2A)'></form><br>";
    s += "<form action='/get_uart'><input type='submit' name='" + String(PARAM_NIGHT) + "' value='NIGHT now (4102=PGB, 4104=OPV, 4105=40A)'></form><br>";
    s += "<small>Manual override: авто-контроль исправит несоответствие при ближайшей проверке (≤5 мин).</small><br>";
    s += "<form action='/voltronic_status'><input type='submit' value='Status (grid/load/battery/SOC)'></form><br>";
    s += "<small>Last inverter reply: ";
    s += gLastInvRaw.length() ? (gLastInvRaw + " @ " + gLastInvRawAt)
                              : "(none — кнопка не нажималась или ответа не было)";
    s += "</small><br>";
    s += "<form action='/get_uart'>AC charging current (A, reg 4105): ";
    s += "<input type='number' name='" + String(PARAM_MUCHGC) + "' min='0' max='999' placeholder='e.g. 20' style='width:80px'>";
    s += "<input type='submit' value='Set AC charge current'></form><br>";
    s += "<small>Регистр 4105 — AC charging current (2–120 A). Через поле команды можно писать любые регистры: 'w 4102 1'.</small><br>";
    // Экспорт в сеть (feeder): 412E enable + 412F power x0.1kW (0..65)
    s += "<hr><h3>Экспорт в сеть (feeder)</h3>";
    s += "<form action='/get_uart'>Мощность экспорта, Вт (0 = выключено): ";
    s += "<input type='number' name='" + String(PARAM_FEEDER_W) + "' min='0' max='6500' step='100' placeholder='e.g. 2000' style='width:90px'>";
    s += "<input type='submit' name='" + String(PARAM_FEEDER_ON) + "' value='Применить'>";
    s += "<input type='submit' name='" + String(PARAM_FEEDER_OFF) + "' value='Выключить'></form><br>";
    s += "<small>reg412E: 0=OFF / 1=INT (внутренний замер); reg412F: 0..65 x0.1kW (0..6.5kW). Значение 0 = экспорт полностью выключен.</small><br>";
    s += "<form action='/get_uart'>Command: <input type='text' name='" + String(PARAM_RAWCMD) + "' placeholder='r 4102 4 / w 4102 0 (hex)' style='width:220px'><input type='submit' value='Send'></form><br>";

    // последние результаты (показываются 5 минут)
    if (gScenarioResult.length() > 0 && (uint32_t)(millis() - gScenarioResultMs) < 300000UL) {
      s += "<hr><b>Last scenario:</b><br>";
      String tmp = gScenarioResult;
      tmp.replace("\n", "<br>");
      s += tmp;
    }
    if (gStatusResult.length() > 0 && (uint32_t)(millis() - gStatusResultMs) < 300000UL) {
      s += "<hr><b>Last status:</b><br>";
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
    if (gFeederResult.length() > 0) {
      s += "<hr><b>Last feeder set:</b><br>";
      String tmp = gFeederResult;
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
    s += "Прод-режим: общий UART (USB), 9600 бод, только валидные команды; лог выключен.";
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
      "<meta charset='utf-8'><body style='font-family:sans-serif;'>Status requested. "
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
      localMsg = "DAY command queued (4102=GPB, 4104=PNG, 4105=2A). Result will appear on this page after refresh (~10 s).";
    } else if (request->hasParam(PARAM_NIGHT)) {
      DBG_PRINTLN("[web] NIGHT button -> queued");
      gScenarioPending = -1;
      localMsg = "NIGHT command queued (4102=PGB, 4104=OPV, 4105=40A). Result will appear on this page after refresh (~10 s).";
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
                   ". Auto-check runs every 5 min.";
      } else {
        setManualTime((uint8_t)hh, (uint8_t)mm);
        localMsg = String("DS1307 not found — time set from millis(): ") + hh + ":" +
                   (mm < 10 ? "0" : "") + mm + ". Resets on reboot.";
        if (gNtpSynced) localMsg += " NOTE: NTP synced — NTP has priority, clock unchanged.";
      }
    } else if (request->hasParam(PARAM_MUCHGC)) {
      // AC charging current: регистр 4105 (1A, диапазон 2–120 по докам ICAura)
      String v = request->getParam(PARAM_MUCHGC)->value();
      v.trim();
      bool okDigits = v.length() > 0 && v.length() <= 3;
      for (unsigned i = 0; okDigits && i < v.length(); i++) {
        if (v[i] < '0' || v[i] > '9') okDigits = false;
      }
      long amps = okDigits ? v.toInt() : -1;
      if (!okDigits || amps < 2 || amps > 120) {
        localMsg = "Bad current: enter amps as digits, 2..120";
      } else {
        gMuchgcPending = String("w 4105 ") + amps;   // исполнение в loop()
        localMsg = String("Queued: write 0x4105 = ") + amps +
                   " A (AC charging current).<br>Result will appear on this page after refresh (~10 s).";
      }
    } else if (request->hasParam(PARAM_FEEDER_OFF)) {
      // Экспорт полностью выключен: 412F=0, 412E=0 (OFF)
      gFeederPending = "off";
      localMsg = "Feeder OFF queued (412F=0, 412E=0). Result after refresh.";
    } else if (request->hasParam(PARAM_FEEDER_W)) {
      // Мощность экспорта: 0..6500 Вт -> reg412F = Вт/100 (x0.1kW, 0..65)
      String v = request->getParam(PARAM_FEEDER_W)->value();
      v.trim();
      bool okDigits = v.length() > 0 && v.length() <= 4;
      for (unsigned i = 0; okDigits && i < v.length(); i++) {
        if (v[i] < '0' || v[i] > '9') okDigits = false;
      }
      long watts = okDigits ? v.toInt() : -1;
      if (!okDigits || watts < 0 || watts > 6500) {
        localMsg = "Bad feeder power: enter watts as digits, 0..6500";
      } else {
        gFeederPending = "watts:" + String(watts);
        localMsg = String("Feeder queued: ") + watts + " W (412E=1 INT, 412F=" + (watts / 100) + "). Result after refresh.";
      }
    } else if (request->hasParam(PARAM_RAWCMD)) {
      localMsg = request->getParam(PARAM_RAWCMD)->value();
      localMsg.trim();
      if (localMsg.length() == 0) {
        localMsg = "(empty command ignored)";
      } else if (!isValidCmd(localMsg.c_str())) {
        localMsg = "Invalid command (format: 'r|w addr [vals...]' hex, max 64 chars): " + localMsg;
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
  // прод: общий UART с USB — единственная скорость 9600 (Modbus), лог выключен
  SEERIAL.begin(INV_BAUD);
#else
  SERIAL.begin(115200);                           // лог-порт: USB-CDC/UART0 (ESP32/C3)
  SEERIAL.begin(INV_BAUD, SERIAL_8N1, INV_RX, INV_TX); // UART1: Modbus RTU 9600 8N1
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

  // телеметрия из веб — исполняем здесь (CONT), результат на главной
  if (gStatusPending) {
    gStatusPending = false;
    DBG_PRINTLN("[web] status queued -> execute");
    String rep = modbusStatusText();
    uint32_t now = virtualNow();
    gStatusResult = "Status @ " + fmtLocal(now) + "\n" + rep;
    gStatusResultMs = millis();
  }

  // текстовая команда из веб — исполняем здесь (CONT), результат на главной
  if (gRawCmdPending.length() > 0) {
    String cmdText = gRawCmdPending;
    gRawCmdPending = "";
    DBG_PRINTF("[web] rawcmd queued -> execute: %s\n", cmdText.c_str());
    String resp = execUserModbusCmd(cmdText);
    size_t n = resp.length();
    uint32_t now = virtualNow();
    gRawCmdResult = "[raw] " + cmdText + " @ " + fmtLocal(now) + "\n" + resp;
    gRawCmdResultMs = millis();
  }

  // AC charging current из веб — исполняем здесь (CONT), результат на главной
  if (gMuchgcPending.length() > 0) {
    String cmdText = gMuchgcPending;
    gMuchgcPending = "";
    DBG_PRINTF("[web] muchgc queued -> execute: %s\n", cmdText.c_str());
    String resp = execUserModbusCmd(cmdText);
    uint32_t now = virtualNow();
    gMuchgcResult = "[AC charge] @ " + fmtLocal(now) + "\n" + resp;
  }

  // Feeder из веб — исполнение здесь (CONT): 412E enable, затем 412F power
  if (gFeederPending.length() > 0) {
    String task = gFeederPending;
    gFeederPending = "";
    DBG_PRINTF("[web] feeder queued -> execute: %s\n", task.c_str());
    uint32_t enVal = 0, pwVal = 0;
    String label;
    if (task == "off") { label = "OFF"; }   // 412E=0, 412F=0 — экспорт выключен
    else { long w = task.substring(6).toInt(); pwVal = w / 100; enVal = 1; label = String(w) + "W"; }
    String lastResp;
    bool ok1 = sendInvCmd(0x412F, (uint16_t)pwVal, lastResp);
    safeDelay(500);
    bool ok2 = ok1 ? sendInvCmd(0x412E, (uint16_t)enVal, lastResp) : false;
    bool ok = ok1 && ok2;
    uint32_t now = virtualNow();
    gFeederResult = String("[feeder] ") + label + " @ " + fmtLocal(now) + "\n"
                  + (ok ? "OK: " : "FAIL: ") + "412F=" + pwVal + (ok1 ? ":ACK" : ":FAIL")
                  + " + 412E=" + enVal + (ok2 ? ":ACK" : ":skip") + " [" + lastResp + "]";
    gFeederResultMs = millis();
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

  // контроль по часам с тактом 5 мин (CHECK_INTERVAL_MS; первый цикл — сразу после старта)
  static uint32_t lastCheckMs = 0;
  if ((uint32_t)(millis() - lastCheckMs) >= CHECK_INTERVAL_MS) {
    lastCheckMs = millis();
    checkDayNightByTime();
  }
}