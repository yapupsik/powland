/*********
  powland7 — управление инвертором Voltronic PI30 (Powland) + Telegram-отчёты
  Основа: voltronic/solar_voltronic_v1.ino v1.8 (2026-12-11), скопирован без изменений.

  ================== ЛОГ ИЗМЕНЕНИЙ ==================
  v1.9  2026-12-24 20:37 — новый проект powland7: копия solar_voltronic_v1 v1.8,
      переименована в powland7.ino, лог и заголовок обновлены. Логика не менялась.

  v1.0  2026-12-11 11:05 — первый сбор нового файла на базе solar_esp.ino:
      * перенесён код Voltronic PI30 из voltronic_sendwithcrc.ino:
        - getVoltronicCRC(): CRC-16 XMODEM + "костыль" Voltronic (байты
          0x0A/0x0D/0x28 инкрементируются на +1);
        - buildCommand(): пакет = команда + CRC_hi + CRC_lo + \r;
        - drainResponse(): приём полного ответа (окно 4 с, ранний выход
          по паузе 1.2 с против хвостового мусора линии MAX3232);
      * Modbus-заглушки solar_esp убраны; UART только Voltronic, 2400 бод;
      * расписание по NTP-времени: 06:00 -> DAY (POP02+PCP03),
        22:00 -> NIGHT (POP00+PCP00) + отчёт в Telegram ya_userid,
        по одному разу в сутки (защита по tm_yday);
      * Telegram: day/night — ручной сценарий; ЛЮБАЯ другая строка
        (>=2 симв., без пробелов и '=') -> команда инвертору с авто-CRC,
        в TG приходит СЫРОЙ ответ инвертора;
      * веб: кнопки DAY / NIGHT + поле произвольной команды.

  v1.1  2026-12-11 11:20 — убран авто-рестарт раз в 30 мин (мешал бы
      стабильности расписания и счёта суток); устройство работает
      до первого отключения питания.

  v1.2  2026-12-11 11:35 — ручной ввод времени через веб (поля Часы+Минуты):
      * без интернета время вносится вручную, дальше ведётся от millis()
        (manual_epoch + (millis()-manual_ms)/1000);
      * единый источник virtualNow(): NTP приоритетнее ручного ввода;
      * расписание DAY/NIGHT переведено на virtualNow() — работает и офлайн;
      * якорь ручной даты фиктивный (13.09.2020), но через 86400 с сутки
        сдвигаются — tm_yday-защита расписания продолжает работать.

  v1.3  2026-12-11 11:50 — команды DAY/NIGHT с повторами:
      * sendInvCmdRetry(): до 20 попыток ИЛИ до подтверждения (ACK),
        интервал 3 сек;
      * цепочка сохранена: вторая команда не шлётся, если первая так
        и не получила ACK (в отчёте "skipped"/"FAIL after 20 tries").

  v1.4  2026-12-11 12:05 — два исправления по итогу ревизии ресетов:
      * убран циклический рестарт при офлайне Telegram (>60 с): теперь
        просто продолжаем работу, один предупреждающий лог за эпизод;
      * веб-кнопка "СБРОС EEPROM (дефолты)" -> /reset_eeprom:
        eeprom_init() (заводские ssid/pass/bot_password/token) + рестарт.

  v1.5  2026-12-11 12:20 — подробные комментарии по всему коду (логика не менялась).
  v1.6  2026-12-11 12:30 — пауза между командами сценария DAY/NIGHT: 500 -> 1500 мс.
  v1.7  2026-12-11 12:40 — исправлен лимит BOT_PASSWORD на 9 симв. (веб и Telegram):
      ячейка [40..49], байт длины токена на адресе 50 — более длинная строка
      затирала токен. Веб: ошибка "Too long (max 9)"; TG: обрезка до 9 симв.
  v1.8  2026-12-11 13:10 — защита от переполнения ячеек EEPROM «в память»:
      * таблица EEPROM_CELLS[] (адрес + максимум симв.) — единый источник правды;
      * ee_write_str() сама режет строку по таблице — забытая обрезка у
        вызывающего больше не может переполнить ячейку;
      * неизвестный адрес -> минимальный безопасный лимит 9 симв.;
      * ee_write_token() делегирует ee_write_str() (ячейка TOKEN = 46).

  ================== ТЕКУЩАЯ ВЕРСИЯ ==================
  v1.9  2026-12-24 20:37 (powland7)

  Итоговые пути ESP.restart():
    - веб: Submit PASS / TOKEN (SSID/BOT_PASSWORD — без рестарта);
    - веб: кнопка сброса EEPROM;
    - Telegram: смена ssid/pass/bpass/token.
    НЕ рестартует: офлайн TG, авто-таймер (убран).

  Архитектура "или веб, или Telegram" сохранена намеренно —
  одновременное поднятие AsyncWebServer + TLS-клиента не влезает в память.
  Веб доступен только в AP-режиме (SOLAR1, 10.10.1.1), когда STA/TG не поднялись.

  UART: ESP32 — Serial1 (RX=37, TX=39), 2400 бод; ESP8266 — общий Serial.
*********/
// v0.1 2026-12-05 — начальная заготовка (solar_esp.ino)

#include <Arduino.h>      // базовое API платформ (String, millis, delay...)
#include <EEPROM.h>       // flash-память конфигурации (ESP32/ESP8266 эмулируют EEPROM во flash)
#include <time.h>         // время: time(), localtime_r(), configTzTime()/configTime()

// Платформозависимые includes: у ESP32 и ESP8266 разные Wi-Fi/AsyncTCP/SSL-библиотеки
#ifdef ESP32
  #include <WiFi.h>
  #include <AsyncTCP.h>
  #include <WiFiClientSecure.h>
#elif defined(ESP8266)
  #include <ESP8266WiFi.h>
  #include <ESPAsyncTCP.h>
  #include <WiFiClientSecure.h>   // BearSSL
#else
  #error "Supported targets: ESP32 / ESP8266"
#endif

#include <ESPAsyncWebServer.h>   // асинхронный веб-сервер (не блокирует loop)
#include <AsyncTelegram2.h>      // Telegram long-polling клиент (даёт telegram_cert и TBMessage)

// ---------------- UART к инвертору Voltronic PI30 ----------------
// ESP32: отдельный аппаратный UART (Serial1) на пинах 37(RX)/39(TX) через MAX3232.
// ESP8266: отдельного удобного UART нет — используем общий Serial (лог и инвертор
// на одном порту; сырые ответы инвертора будут перемешаны с логами).
#ifdef ESP32
  #define TX1 39      // GPIO39 -> RX преобразователя MAX3232
  #define RX1 37      // GPIO37 -> TX преобразователя MAX3232
  #define SEERIAL Serial1
#elif defined(ESP8266)
  #define SEERIAL Serial     // общий с логом порт (как в solar_esp.ino)
#else
  #define SEERIAL Serial
#endif
#define SERIAL Serial

const long INV_BAUD = 2400;   // скорость обмена с PI30 — фиксированная протоколом (не настраивается)

#ifndef LED_BUILTIN
  #define LED_BUILTIN 2
#endif

// ---------------- ячейки EEPROM ----------------
// Формат каждой ячейки: [0]=длина строки, [1..]=символы.
// Лимиты подобраны так, чтобы строка не переполнила следующую ячейку:
//   ssid : байты [0..19]   (макс. 19 симв., PASS_ADDR-2)
//   pass : байты [20..39]  (макс. 19 симв.)
//   bpwd : байты [40..49]  (макс. 9 симв.)
//          ВАЖНО: bpwd ограничен 9 символами (40+1+9=50), иначе затрёт байт длины
//          токена, который лежит сразу на адресе TOKEN_ADDR=50.
//   token: байты [50..96]  (макс. 46 симв. — стандартная длина TG-токена)
#define SSID_ADDR      0
#define PASS_ADDR     20
#define BOT_PASSWORD_ADDR 40
#define TOKEN_ADDR    50

// Часовой пояс для localtime()/расписания: CET с летним переходом (ЕС-правила).
// "CET-1CEST,M3.5.0,M10.5.0/3" = последнее вскр. марта 02:00 -> CEST, последнее вскр. октября 03:00 -> CET.
#define MYTZ "CET-1CEST,M3.5.0,M10.5.0/3"

// 0 — использовать встроенный сертификат Telegram из AsyncTelegram2.h (telegram_cert);
// 1 — свой CA-сертификат (не используется)
#define USE_CLIENTSSL 0

// Режимы работы. "Или веб, или Telegram" — одновременно не поднимаем (экономия памяти):
//   TRY_TG    — стартовая попытка: Wi-Fi STA + подключение к боту;
//   TG_ACTIVE — всё работает через Telegram, веб-сервер НЕ аллоцируется;
//   AP_CONFIG — Telegram не поднялся: точка доступа SOLAR1 + веб на 10.10.1.1.
enum AppMode : uint8_t {
  MODE_TRY_TG = 0,
  MODE_TG_ACTIVE,
  MODE_AP_CONFIG
};

static const int MAX_TG_ATTEMPTS = 5;          // сколько попыток STA+TG при старте
static const uint32_t TG_INTERVAL_MS = 2000;   // пауза между попытками, мс
static const uint32_t TG_OFFLINE_RESET_MS = 60000; // порог «офлайн» (только для лога, с v1.4 без рестарта)

AppMode appMode = MODE_TRY_TG;
unsigned long lastTelegramAttempt = 0;
bool telegramInitialized = false;
unsigned long tgLastConnected = 0;
bool apStarted = false;
bool ntpStarted = false;
boolean wifi_flag = 0;

// ---------------- TLS-клиент (платформозависимый) ----------------
#ifdef ESP32
  WiFiClientSecure client;
#else
  BearSSL::WiFiClientSecure client;
  BearSSL::Session session;
  BearSSL::X509List cert(telegram_cert);   // telegram_cert из AsyncTelegram2.h
#endif
AsyncTelegram2 myBot(client);
AsyncWebServer server(80);

// ---------------- конфиг из EEPROM / формы ----------------
// Живые копии значений, прочитанных из EEPROM при старте (eeprom_read()).
String ssid = "", pass = "", bot_password = "";
uint64_t ya_userid = 170630879;      // разрешённый пользователь Telegram (ему шлются отчёты расписания)
int bot_master_password = 56491;     // второй вариант авторизации (одноразовый «мастер-ключ»)

// Токен бота: стандартная длина TG-токена 46 симв + '\0' = буфер 47.
// Значение по умолчанию перезаписывается из EEPROM при старте (eeprom_read()).
// ВНИМАНИЕ: реальный токен лучше держать только в EEPROM/веб-форме, а не в коде.
char token[47] = "1326598123:AAFV0IioZxXMQy2rsdyc8_ZlmSs9AUk_-v0";
String inputMessage = "";   // (не используется — оставлено для совместимости с базой)

// Имена параметров веб-форм (имя поля <input name=...> -> ключ в /get_uart):
const char* PARAM_SSID   = "SSID";
const char* PARAM_PASS   = "PASS";
const char* PARAM_BPW    = "BOT_PASSWORD";
const char* PARAM_TOKEN  = "TOKEN";
const char* PARAM_DAY    = "day";
const char* PARAM_NIGHT  = "night";
const char* PARAM_RAWCMD = "rawcmd";
const char* PARAM_HOUR   = "hour";
const char* PARAM_MINUTE = "minute";

// ---------------- прототипы ----------------
void setupWebRoutes();
void startProvisioning();
void initStartupMode();
void eeprom_read();
void eeprom_init();
bool telega0();
void telega1();
static void checkDayNightSchedule();

static void ee_write_str(uint8_t addr, const String& val);
static void ee_write_token(uint8_t addr, const String& val);
static bool parseWifiTokenCmd(const String& text,
                              String& outSsid, String& outPass,
                              String& outBotPass, String& outToken);

// ---------------- время / часы ----------------
// Последний известный «сейчас» из серверного времени Telegram (UTC, unix-секунды).
// Обновляется в telega1() при каждом входящем сообщении (msg.date) — это ещё один
// источник реального времени besides NTP. 0 = ещё не было ни одного сообщения.
uint32_t tg_now = 0;

// локальное время по MYTZ: "DD.MM.YYYY HH:MM:SS"; если синхронизации нет — "(no-sync)"
static String fmtLocal(uint32_t unix) {
  static char buf[24];
  if (!unix) return String("(no-sync)");
  time_t t = (time_t)unix;
  struct tm *tmv = localtime(&t);   // часовой пояс задан configTzTime(MYTZ,...)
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

// ================= VOLTRONIC PI30: ПРОТОКОЛ ОБМЕНА =================
// (перенесено из voltronic_sendwithcrc.ino v4.1; логика не менялась)
//
// Кадр команды:  <CMD-ascii> + <CRC_hi> + <CRC_lo> + <\r>
// Пример: "POP00" + 2 байта CRC + 0x0D.
// Ответ инвертора: многострочный ASCII, заканчивается строкой с (ACK...OK) или (NAK...).

#define RESPONSE_BUFFER_MAX 480     // общий максимум длины ответа инвертора (запас под QPI/QMOD)

// CRC-16/XMODEM (полином 0x1021, начальное значение 0) по ASCII-команде.
// "Костыль" Voltronic: если какой-то из байтов CRC получился 0x0A, 0x0D или 0x28 —
// инкрементируем его на +1 (прошивка инвертора отвергает такие CRC; обходной путь,
// найденный сообществом PI30 — см. voltronic_pi30.md).
static void getVoltronicCRC(const char* cmd, uint8_t* crcOut) {
  uint16_t crc = 0x0000;
  for (int i = 0; cmd[i] != '\0'; i++) {
    crc ^= ((uint16_t)cmd[i] << 8);
    for (uint8_t j = 0; j < 8; j++) {
      if (crc & 0x8000) crc = (crc << 1) ^ 0x1021;
      else              crc <<= 1;
    }
  }
  crcOut[0] = (crc >> 8) & 0xFF;    // старший байт первым (порядок в кадре)
  crcOut[1] = crc & 0xFF;
  for (int i = 0; i < 2; i++) {     // применяем "костыль" Voltronic
    if (crcOut[i] == 0x0A || crcOut[i] == 0x0D || crcOut[i] == 0x28) crcOut[i]++;
  }
}

// Собирает полный кадр в packet[]: команда + CRC_hi + CRC_lo + \r (0x0D).
// Возвращает полную длину кадра. Буфер packet должен быть >= strlen(cmd)+3.
static size_t buildCommand(const char* cmd, uint8_t* packet) {
  uint8_t crc[2];
  getVoltronicCRC(cmd, crc);
  size_t cmdLen = strlen(cmd);
  for (size_t i = 0; i < cmdLen; i++) packet[i] = cmd[i];
  packet[cmdLen]     = crc[0];
  packet[cmdLen + 1] = crc[1];
  packet[cmdLen + 2] = 0x0D;
  return cmdLen + 3;
}

// Вычитывает ВЕСЬ ответ инвертора из UART в buf[].
// Два лимита времени:
//   TOTAL_WINDOW_MS = 4000 — жёсткое окно: после 4 с считаем ответ законченным;
//   EARLY_GAP_MS    = 1200 — ранний выход: если после первого байта тишина >=1.2 с,
//                            ответ закончился раньше (порог заведомо больше реальных
//                            межстрочных пауз PI30 -> не режет legit-ответы, но отсекает
//                            шумовой хвост от линии/MAX3232).
// Возвращает число принятых байт (0 = TIMEOUT).
static size_t drainResponse(uint8_t* buf, size_t maxLen) {
  unsigned long tStart = millis();
  const uint32_t EARLY_GAP_MS    = 1200;
  const uint32_t TOTAL_WINDOW_MS = 4000;
  size_t n = 0; bool got = false; unsigned long lastByte = tStart;
  while ((millis() - tStart) < TOTAL_WINDOW_MS && (n < maxLen)) {
    if (SEERIAL.available()) { buf[n++] = SEERIAL.read(); lastByte = millis(); got = true; }
    else if (got && (millis() - lastByte) >= EARLY_GAP_MS) break;
    else delay(1);   // yield-friendly пауза (на ESP32/8266 delay(1) даёт yield)
  }
  return n;
}

// Отправка ОДНОЙ произвольной команды (одна попытка, без повторов).
// Возвращает СЫРОЙ ответ инвертора (trim по краям) или "TIMEOUT".
static String sendInvCmd(const char* cmdStr) {
  uint8_t pkt[64];                             // кадр: команда до 61 символа + CRC + \r
  size_t len = buildCommand(cmdStr, pkt);

  SERIAL.printf("[inv] -> %s\n", cmdStr);      // лог отправляемой команды
  while (SEERIAL.available()) SEERIAL.read();   // очистка RX от хвостов предыдущего ответа
  SEERIAL.write(pkt, len);                      // отправка кадра целиком

  uint8_t buf[RESPONSE_BUFFER_MAX];
  size_t n = drainResponse(buf, sizeof(buf));
  if (n == 0) { SERIAL.println("[inv] TIMEOUT"); return String("TIMEOUT"); }

  String resp; resp.reserve(n + 4);
  for (size_t i = 0; i < n; i++) resp += (char)buf[i];
  resp.trim();                                  // убрать \r\n по краям для читаемости в TG
  SERIAL.print("[inv] <- "); SERIAL.println(resp.c_str());
  return resp;
}

// Команда с повторами: до INV_MAX_TRIES попыток ИЛИ до подтверждения (ACK),
// интервал INV_RETRY_MS = 3 сек. Возвращает true, если в итоге получен ACK.
// Худший случай одной команды: 20 * (4 с окно приёма + 3 с пауза) ~ 140 секунд.
#define INV_MAX_TRIES 20
#define INV_RETRY_MS  3000

// lastResp — выходной параметр: последний сырой ответ (для отчёта при FAIL)
static bool sendInvCmdRetry(const char* cmdStr, String& lastResp) {
  for (int i = 1; i <= INV_MAX_TRIES; i++) {
    lastResp = sendInvCmd(cmdStr);
    if (lastResp.indexOf("(ACK") >= 0) {
      SERIAL.printf("[inv] %s ACK after %d try/tries\n", cmdStr, i);
      return true;
    }
    SERIAL.printf("[inv] %s no ACK (try %d/%d), retry in %d s\n",
                  cmdStr, i, INV_MAX_TRIES, INV_RETRY_MS / 1000);
    delay(INV_RETRY_MS);
  }
  return false;
}

// Сценарий DAY/NIGHT — пара команд, меняющих режим инвертора:
//   DAY   = POP02 (посылка в сеть) + PCP03 (заряд от сети ~14А)
//   NIGHT = POP00 (стоп посылки)   + PCP00 (заряд от сети выключен)
// Каждая команда: до 20 попыток через 3 сек или до ACK.
// Цепочка обрывается: вторая команда не отправляется, если первая так и не получила ACK.
// Возвращает текст отчёта (строки "POPxx: OK/FAIL/skipped") для TG/веба.
static String applyScenario(bool day) {
  String report, r1;
  bool ok1 = sendInvCmdRetry(day ? "POP02" : "POP00", r1);
  const char* cmd1 = day ? "POP02" : "POP00";
  report += String(cmd1) + ": " + (ok1 ? "OK" : ("FAIL after " + String(INV_MAX_TRIES) + " tries [" + r1 + "]")) + "\n";

  if (!ok1) {
    const char* cmd2 = day ? "PCP03" : "PCP00";
    report += String(cmd2) + ": skipped (" + cmd1 + " no ACK)\n";
    return report;
  }

  delay(1500);   // пауза между командами сценария (v1.6: было 500 мс — даём инвертору осесться)
  String r2;
  bool ok2 = sendInvCmdRetry(day ? "PCP03" : "PCP00", r2);
  const char* cmd2 = day ? "PCP03" : "PCP00";
  report += String(cmd2) + ": " + (ok2 ? "OK" : ("FAIL after " + String(INV_MAX_TRIES) + " tries [" + r2 + "]")) + "\n";
  return report;
}

// ---------------- виртуальные часы: NTP -> ручной ввод -> нет времени ----------------
// Приоритет: 1) NTP (интернет); 2) вручную внесённые через веб часы+минуты,
// дальше время ведётся от millis(); 3) ничего — расписание молчит.
static bool     manual_time_set = false;
static uint32_t manual_epoch    = 0;   // «unix»-значение в момент установки
static unsigned long manual_ms  = 0;   // millis() в момент установки

// Якорь для ручного времени: фиксированный unix (13.09.2020, воскресенье).
// Реальная дата не важна — важны сутки: через 86400 с якорь сам сдвинется на
// следующий день, поэтому tm_yday-защита расписания продолжает работать.
#define MANUAL_EPOCH_ANCHOR 1599945600u

static uint32_t virtualNow() {
  time_t ntp = time(nullptr);
  if (ntp > 1600000000) return (uint32_t)ntp;          // NTP приоритетнее
  if (!manual_time_set) return 0;                      // времени нет вообще
  return manual_epoch + (millis() - manual_ms) / 1000; // ручной ввод + счёт от millis()
}

// установка ручного времени из веб-формы (часы, минуты)
static void setManualTime(uint8_t hour, uint8_t minute) {
  manual_epoch = MANUAL_EPOCH_ANCHOR + (uint32_t)hour * 3600u + (uint32_t)minute * 60u;
  manual_ms    = millis();
  manual_time_set = true;
}

// ---------------- расписание DAY/NIGHT по времени (NTP или ручной ввод) ----------------
// 06:00 -> DAY, 22:00 -> NIGHT (локальное время MYTZ). По одному разу в сутки.
static void checkDayNightSchedule() {
  if (appMode != MODE_TG_ACTIVE) return;

  uint32_t now = virtualNow();
  if (!now) return;                           // нет ни NTP, ни ручного времени — ждём

  struct tm lt;
  time_t tnow = (time_t)now;
  localtime_r(&tnow, &lt);

  static int lastDayYday = -1, lastNightYday = -1;

  if (lt.tm_hour == 6 && lt.tm_min == 0 && lastDayYday != lt.tm_yday) {
    lastDayYday = lt.tm_yday;
    SERIAL.println("[sched] 06:00 -> DAY");
    String rep = applyScenario(true);
    myBot.sendTo(ya_userid, String("DAY @ ") + fmtLocal(now) + "\n" + rep);
  }
  if (lt.tm_hour == 22 && lt.tm_min == 0 && lastNightYday != lt.tm_yday) {
    lastNightYday = lt.tm_yday;
    SERIAL.println("[sched] 22:00 -> NIGHT");
    String rep = applyScenario(false);
    myBot.sendTo(ya_userid, String("NIGHT @ ") + fmtLocal(now) + "\n" + rep);
  }
}

// ---------------- платформенные хелперы ----------------
#ifdef ESP32
  static inline uint32_t heapMaxBlock() { return ESP.getMaxAllocHeap(); }
  static inline void wifiStaOff() { WiFi.disconnect(true, true); }
  static inline void ntpStart() { configTzTime(MYTZ, "time.google.com", "time.windows.com", "pool.ntp.org"); }
#else
  static inline uint32_t heapMaxBlock() { return ESP.getMaxFreeBlockSize(); }
  static inline void wifiStaOff() { WiFi.disconnect(true); }
  static inline void ntpStart() { configTime(MYTZ, "time.google.com", "time.windows.com", "pool.ntp.org"); }
#endif

// ---------------- EEPROM ----------------
// Заводские настройки: вызывается ТОЛЬКО из веб-кнопки /reset_eeprom (v1.4).
// Пишет дефолты во все ячейки; применяются после ESP.restart().
void eeprom_init() {
  ssid = "ya"; pass = "1111222233334444ya"; bot_password = "123";
  int len_token = strlen(token);
  ee_write_token(TOKEN_ADDR, token);
  ee_write_str(SSID_ADDR, ssid);
  ee_write_str(PASS_ADDR, pass);
  ee_write_str(BOT_PASSWORD_ADDR, bot_password);
}

// Таблица ячеек EEPROM: адрес + максимум символов (без байта длины).
// Единый источник правды о размерах ячеек — см. карту в #define выше.
struct EepromCell { uint8_t addr; uint8_t maxLen; };
static const EepromCell EEPROM_CELLS[] = {
  { SSID_ADDR,         19 },   // байты [0..19]
  { PASS_ADDR,         19 },   // байты [20..39]
  { BOT_PASSWORD_ADDR,  9 },   // байты [40..49] (50 = длина токена!)
  { TOKEN_ADDR,        46 },   // байты [50..96]
};

// Безопасная запись строки: [addr]=длина, [addr+1..]=символы.
// Функция САМА режет строку по размеру ячейки из таблицы — даже если
// вызывающий забудет обрезку, соседние ячейки не пострадают.
// commit() — принудительный сброс flash-страницы (ESP32/ESP8266 обязательно).
static void ee_write_str(uint8_t addr, const String& val) {
  int maxLen = 0;
  for (size_t i = 0; i < sizeof(EEPROM_CELLS) / sizeof(EEPROM_CELLS[0]); i++)
    if (EEPROM_CELLS[i].addr == addr) { maxLen = EEPROM_CELLS[i].maxLen; break; }
  if (maxLen == 0) maxLen = 9;   // неизвестная ячейка — минимальный безопасный лимит
  int len = min((int)val.length(), maxLen);
  EEPROM.write(addr, len);
  for (int i = 0; i < len; i++) EEPROM.write(addr + 1 + i, (uint8_t)val[i]);
  EEPROM.commit();
}

// v1.8: делегируем безопасной ee_write_str() — ячейка TOKEN в таблице = 46.
static void ee_write_token(uint8_t addr, const String& val) {
  ee_write_str(addr, val);
}

// Чтение всех ячеек в живые переменные при старте (setup()).
// Каждый блок: сначала байт длины, потом символы; длина ограничивается сверху,
// чтобы повреждённая ячейка не вывела чтение за пределы EEPROM.
void eeprom_read() {
  ssid = ""; pass = ""; bot_password = "";
  char buf[64];

  int ss_len = EEPROM.read(SSID_ADDR); if (ss_len > 63) ss_len = 63;
  for (int i = 0; i < ss_len; i++) buf[i] = EEPROM.read(SSID_ADDR + 1 + i);
  buf[ss_len] = 0; ssid = String(buf);

  int pl = EEPROM.read(PASS_ADDR); if (pl > 63) pl = 63;
  for (int i = 0; i < pl; i++) buf[i] = EEPROM.read(PASS_ADDR + 1 + i);
  buf[pl] = 0; pass = String(buf);

  int bl = EEPROM.read(BOT_PASSWORD_ADDR); if (bl > 63) bl = 63;
  for (int i = 0; i < bl; i++) buf[i] = EEPROM.read(BOT_PASSWORD_ADDR + 1 + i);
  buf[bl] = 0; bot_password = String(buf);

  int tl = EEPROM.read(TOKEN_ADDR); if (tl > 46) tl = 46;
  for (int i = 0; i < tl; i++) token[i] = (char)EEPROM.read(TOKEN_ADDR + 1 + i);
  token[tl] = '\0';

  Serial.print("ssid: ");   Serial.println(ssid);
  Serial.print("pass: ");   Serial.println(pass);
  Serial.print("bpwd: ");   Serial.println(bot_password);
  Serial.print("token: ");  Serial.println(token);
}

void notFound(AsyncWebServerRequest *request) {
  request->send(404, "text/plain", "Not found");
}

// ---------------- точка доступа для настройки ----------------
void startProvisioning() {
  if (apStarted) return;
  apStarted = true;
  appMode = MODE_AP_CONFIG;
  setupWebRoutes();
  wifiStaOff();
  WiFi.mode(WIFI_AP);
  IPAddress local_IP(10, 10, 1, 1), gateway(10, 10, 1, 1), subnet(255, 255, 255, 0);
  WiFi.softAPConfig(local_IP, gateway, subnet);
  WiFi.softAP("SOLAR1", "12345678");
  server.begin();
  SERIAL.println("[provision] SoftAP SOLAR1 + web on 10.10.1.1");
}

// ---------------- веб-страницы и маршруты ----------------
void setupWebRoutes() {
  // Главная: статус + DAY/NIGHT + произвольная команда
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    String s; s.reserve(1500);
    s += "<!DOCTYPE HTML><html><head><title>SOLAR ESP</title>";
    s += "<meta name='viewport' content='width=device-width, initial-scale=1'>";
    s += "</head><body style='font-family:sans-serif;'>";
    s += "<h2>Solar Voltronic Control</h2>";

    IPAddress ip = (appMode == MODE_AP_CONFIG) ? WiFi.softAPIP() : WiFi.localIP();
    s += "WiFi IP: "; s += ip[0]; s += '.'; s += ip[1]; s += '.'; s += ip[2]; s += '.'; s += ip[3];
    s += "<br>Heap free: "; s += String(ESP.getFreeHeap());
    s += "<br><a href='/conf'>Настройка</a>";
    s += "<br><a href='/status'>Обновить статус</a>";

    uint32_t vn = virtualNow();
    s += "<br>Время: "; s += vn ? fmtLocal(vn) : String("(нет — внесите вручную)");
    s += vn && time(nullptr) > 1600000000 ? " (NTP)" : (manual_time_set ? " (ручное)" : "");

    s += "<hr><h3>Часы без интернета</h3>";
    s += "<form action='/get_uart'>Часы: <input type='number' name='" + String(PARAM_HOUR) + "' min='0' max='23' placeholder='HH' style='width:60px'>";
    s += " Минуты: <input type='number' name='" + String(PARAM_MINUTE) + "' min='0' max='59' placeholder='MM' style='width:60px'>";
    s += "<input type='submit' value='Уставить время'></form><br>";
    s += "<small>После установки время ведётся от millis() до перезагрузки.</small><br>";

    s += "<hr><h3>Сброс конфигурации</h3>";
    s += "<form action='/reset_eeprom' onsubmit=\"return confirm('Сбросить EEPROM к дефолтам и перезагрузиться?');\">";
    s += "<input type='submit' value='СБРОС EEPROM (дефолты)'></form><br>";
    s += "<small>Возвращает ssid/pass/bot_password/token к заводским значениям.</small><br>";

    s += "<hr><h3>Инвертор PI30</h3>";
    s += "<form action='/get_uart'><input type='submit' name='" + String(PARAM_DAY) + "' value='DAY (POP02+PCP03)'></form><br>";
    s += "<form action='/get_uart'><input type='submit' name='" + String(PARAM_NIGHT) + "' value='NIGHT (POP00+PCP00)'></form><br>";
    s += "<form action='/get_uart'>Команда: <input type='text' name='" + String(PARAM_RAWCMD) + "' placeholder='например POP00'><input type='submit' value='Send'></form><br>";

    s += "</body></html>";
    request->send(200, "text/html", s);
  });

  // Статус (перезагрузка страницы)
  server.on("/status", HTTP_GET, [](AsyncWebServerRequest *request) {
    String s; s.reserve(300);
    s += "Heap free: "; s += String(ESP.getFreeHeap());
    s += "<br>Mode: "; s += (int)appMode;
    uint32_t vn = virtualNow();
    s += "<br>Time: "; s += vn ? fmtLocal(vn) : String("(no time)");
    s += "<br><a href='/'>Return</a>";
    request->send(200, "text/html", s);
  });

  // Форма настройки Wi-Fi / Telegram
  server.on("/conf", HTTP_GET, [](AsyncWebServerRequest *request) {
    String s; s.reserve(1500);
    s += "<!DOCTYPE HTML><html><head><title>SOLAR ESP CONF</title>";
    s += "</head><body style='font-family:sans-serif;'>";
    s += "<h3>Настройка Wi-Fi и Telegram</h3>";
    s += "SSID: <input type='text' name='" + String(PARAM_SSID) + "'><br>;";
    s += "PASS: <input type='password' name='" + String(PARAM_PASS) + "'><br>;";
    s += "BOT_PASSWORD: <input type='text' name='" + String(PARAM_BPW) + "'><br>;";
    s += "TOKEN: <input type='text' name='" + String(PARAM_TOKEN) + "'><br>;";
    s += "<form action='/get_uart'><input type='submit' value=Уставить></form>";
    s += "<br><a href='/'>Return to Home Page</a>";
    s += "</body></html>";
    request->send(200, "text/html", s);
  });

  // Обработка форм: Wi-Fi/Telegram-конфиг + команды инвертору
  server.on("/get_uart", HTTP_ANY, [](AsyncWebServerRequest *request) {
    String localMsg; localMsg.reserve(300);
    bool needRestart = false;

    if (request->hasParam(PARAM_SSID)) {
      localMsg = request->getParam(PARAM_SSID)->value();
      if (localMsg.length() > 19) { request->send(400, "text/plain", "Too long"); return; }
      ee_write_str(SSID_ADDR, localMsg); ssid = localMsg;
    } else if (request->hasParam(PARAM_PASS)) {
      localMsg = request->getParam(PARAM_PASS)->value();
      if (localMsg.length() > 19) { request->send(400, "text/plain", "Too long"); return; }
      ee_write_str(PASS_ADDR, localMsg); pass = localMsg; needRestart = true; // применится после рестарта
    } else if (request->hasParam(PARAM_BPW)) {
      localMsg = request->getParam(PARAM_BPW)->value();
      // v1.7: лимит 9 симв.! Ячейка bpwd [40..49], байт длины токена лежит на 50 —
      // более длинная строка затрёт токен.
      if (localMsg.length() > 9) { request->send(400, "text/plain", "Too long (max 9)"); return; }
      ee_write_str(BOT_PASSWORD_ADDR, localMsg); bot_password = localMsg;
    } else if (request->hasParam(PARAM_TOKEN)) {
      localMsg = request->getParam(PARAM_TOKEN)->value();
      if (localMsg.length() > 46) { request->send(400, "text/plain", "Too long"); return; }
      ee_write_token(TOKEN_ADDR, localMsg); needRestart = true; // применится после рестарта
    } else if (request->hasParam(PARAM_DAY)) {
      String rep = applyScenario(true);
      localMsg = "DAY done:<br>" + rep;
    } else if (request->hasParam(PARAM_NIGHT)) {
      String rep = applyScenario(false);
      localMsg = "NIGHT done:<br>" + rep;
    } else if (request->hasParam(PARAM_HOUR) && request->hasParam(PARAM_MINUTE)) {
      int hh = request->getParam(PARAM_HOUR)->value().toInt();
      int mm = request->getParam(PARAM_MINUTE)->value().toInt();
      if (hh < 0 || hh > 23 || mm < 0 || mm > 59) {
        request->send(400, "text/plain", "Bad time: hours 0..23, minutes 0..59");
        return;
      }
      setManualTime((uint8_t)hh, (uint8_t)mm);
      localMsg = String("Time set manually: ") + hh + ":" + (mm < 10 ? "0" : "") + mm;
    } else if (request->hasParam(PARAM_RAWCMD)) {
      localMsg = request->getParam(PARAM_RAWCMD)->value();
      localMsg.trim();
      if (localMsg.length() == 0) {
        localMsg = "(empty command ignored)";
      } else {
        String resp = sendInvCmd(localMsg.c_str());   // сырой ответ инвертора на страницу
        localMsg = "Raw response:<br>" + resp;
      }
    } else {
      localMsg = "No message sent";
    }

    String s; s.reserve(600);
    s += "<body style='font-family:sans-serif;'>";
    s += "OK: "; s += localMsg;
    s += "<br><a href='/'>Return to Home Page</a>";
    s += "</body>";
    request->send(200, "text/html", s);

    if (needRestart) { delay(100); ESP.restart(); }
  });

  // Сброс EEPROM к дефолтам + перезагрузка (применение)
  server.on("/reset_eeprom", HTTP_GET, [](AsyncWebServerRequest *request) {
    eeprom_init();
    SERIAL.println("[eeprom] reset to defaults -> restart");
    request->send(200, "text/html",
      "<body style='font-family:sans-serif;'>EEPROM сброшен к дефолтам."
      "<br>Перезагрузка...</body>");
    delay(500); ESP.restart();
  });

  server.onNotFound(notFound);
}

// ---------------- старт: пытаемся в сеть + Telegram ----------------
// до MAX_TG_ATTEMPTS раз: коннект Wi-Fi (до 8 с) -> telega0() (TLS+бот).
// Успех -> MODE_TG_ACTIVE (веб не поднимаем — экономим память).
// Неудача -> startProvisioning(): AP SOLAR1 + веб.
void initStartupMode() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  WiFi.setHostname("SolarEsp");
  WiFi.begin(ssid.c_str(), pass.c_str());

  for (int attempt = 1; attempt <= MAX_TG_ATTEMPTS; attempt++) {
    uint32_t wStart = millis();
    // ждём Wi-Fi до 8 секунд; yield() чтобы не срабатывал watchdog
    while (WiFi.status() != WL_CONNECTED && millis() - wStart < 8000) yield();
    wifi_flag = (WiFi.status() == WL_CONNECTED) ? 1 : 0;

    if (wifi_flag && telega0()) {
      telegramInitialized = true;
      appMode = MODE_TG_ACTIVE;
      tgLastConnected = millis();
      SERIAL.println("[init] STA + Telegram OK");
      return;
    }
    if (attempt < MAX_TG_ATTEMPTS) {
      uint32_t pauseStart = millis();
      while (millis() - pauseStart < TG_INTERVAL_MS) yield();
    }
  }
  wifi_flag = 0;
  startProvisioning();
}

// ---------------- setup / loop ----------------
void setup() {
  SERIAL.begin(9600);                             // лог-порт
#ifdef ESP32
  SEERIAL.begin(INV_BAUD, SERIAL_8N1, RX1, TX1);   // аппаратный UART к PI30: 2400 8N1, пины 37/39
#else
  SEERIAL.begin(INV_BAUD);                         // ESP8266: общий Serial на 2400
#endif
  pinMode(LED_BUILTIN, OUTPUT);
  EEPROM.begin(130);                               // 130 байт flash-эмуляции (ячейки до адреса 96)
  eeprom_read();                                   // загрузить конфигурацию
  initStartupMode();                               // STA+TG или AP+веб (блокируется до результата)
}

void loop() {
  // heartbeat-лог раз в 3 с: heap, режим, IP — для отладки через монитор порта
  static uint32_t hb = 0;
  if (millis() - hb > 3000) {
    hb = millis();
    SERIAL.printf("heap=%u mode=%u ip=", (unsigned)ESP.getFreeHeap(), (unsigned)appMode);
    Serial.println((appMode == MODE_AP_CONFIG) ? WiFi.softAPIP().toString() : WiFi.localIP().toString());
  }

  if (appMode == MODE_TG_ACTIVE) {
    wifi_flag = (WiFi.status() == WL_CONNECTED) ? 1 : 0;
    static bool offlineWarned = false;   // один предупреждающий лог за эпизод офлайна
    if (wifi_flag) {
      tgLastConnected = millis();
      offlineWarned = false;
    } else if (tgLastConnected && (millis() - tgLastConnected > TG_OFFLINE_RESET_MS)) {
      // v1.4: БЕЗ рестарта — не зацикливаемся, просто продолжаем работу
      if (!offlineWarned) {
        offlineWarned = true;
        Serial.println("[TG] offline >60s — continue without restart");
      }
    }
    telega1();
    checkDayNightSchedule();     // 06:00 DAY / 22:00 NIGHT по NTP-времени
  } else {
    wifi_flag = 0;
  }
  // авто-рестарт раз в 30 мин УБРАН (v1.1) — работает до первого отключения питания
}

// ---------------- Telegram: получение и обработка сообщений ----------------
// Вызывается из loop() в MODE_TG_ACTIVE. getNewMessage() — немедленный опрос
// (long-polling внутри AsyncTelegram2, updateInterval 5 с).
void telega1() {
  if (appMode != MODE_TG_ACTIVE || wifi_flag == 0) return;

  TBMessage msg;
  static uint64_t id = 0;        // id последнего сообщившего пользователя
  static uint64_t auth_id = 0;   // id, однажды авторизовавшийся мастер-паролем
  if (myBot.getNewMessage(msg)) {
    id = msg.sender.id;
    tg_now = msg.date;                       // время из сервера Telegram (интернет)
    String message;
    message += myBot.getBotName(); message += "\n\n";
    message += msg.text; message += "\n"; message += String(id);

    // Авторизация, два пути:
    //   1) уже известный авторизованный id или зашитый ya_userid — доступ всегда;
    //   2) сообщение равно bot_password или bot_master_password — тогда id
    //      запоминается как auth_id (одноразовая выдача доступа паролем).
    bool authed = (id == auth_id || id == ya_userid) ||
                  (msg.text == bot_password || msg.text == String(bot_master_password));
    if (authed && (msg.text == bot_password || msg.text == String(bot_master_password))) {
      auth_id = id;
    }

    if (authed) {
      // настройка Wi-Fi / Telegram из сообщений: ssid=... pass=... token=...
      String cSsid = "", cPass = "", cBotPass = "", cToken = "";
      bool changedWifi = parseWifiTokenCmd(msg.text, cSsid, cPass, cBotPass, cToken);
      if (changedWifi) {
        const uint8_t SSID_MAX  = PASS_ADDR - SSID_ADDR - 1;          // 19
        const uint8_t PASS_MAX  = BOT_PASSWORD_ADDR - PASS_ADDR - 1;   // 19
        if (cSsid.length() > SSID_MAX) cSsid.remove(SSID_MAX);
        if (cPass.length() > PASS_MAX) cPass.remove(PASS_MAX);
        if (cSsid.length() > 0)   { ee_write_str(SSID_ADDR, cSsid);   ssid  = cSsid; }
        if (cPass.length() > 0)   { ee_write_str(PASS_ADDR, cPass);    pass  = cPass; }
        if (cBotPass.length() > 0){ ee_write_str(BOT_PASSWORD_ADDR, cBotPass); bot_password = cBotPass; }
        if (cToken.length() > 0)  { ee_write_token(TOKEN_ADDR, cToken); }

        String reply = "Saved: ";
        if (cSsid.length())   reply += "ssid=" + cSsid + " ";
        if (cPass.length())   reply += "pass=*** ";
        if (cBotPass.length())reply += "bpass=*** ";
        if (cToken.length())  reply += "token=***";
        myBot.sendMessage(msg, reply);
        SERIAL.println("[cfg] wifi/token changed -> restart");
        delay(200); ESP.restart();
      }

      // ручное применение сценариев DAY/NIGHT (вне расписания, с повторами до ACK)
      if (msg.text == "day" || msg.text == "d") {
        String rep = applyScenario(true);
        myBot.sendMessage(msg, String("[DAY] @ ") + fmtLocal(tg_now) + "\n" + rep);
      }
      if (msg.text == "night" || msg.text == "n") {
        String rep = applyScenario(false);
        myBot.sendMessage(msg, String("[NIGHT] @ ") + fmtLocal(tg_now) + "\n" + rep);
      }

      // отображаем часы
      if (msg.text == "time" || msg.text == "clock") {
        myBot.sendMessage(msg, String("Time: ") + fmtLocal(tg_now) + "   " + uptimeStr());
      }

      // справка
      if (msg.text == "/help" || msg.text.length() == 0) {
        String help = "/help: ssid=... pass=... token=... — настройка\n"
                      "day / night — сценарии DAY(POP02+PCP03)/NIGHT(POP00+PCP00)\n"
                      "time — время\n"
                      "любая другая команда (напр. POP00, QPI, MUCHGC030) —\n"
                      "  отправка инвертору с авто-CRC, ответ сырой строкой";
        myBot.sendMessage(msg, help);
      }
      // ЛЮБАЯ другая строка — произвольная команда инвертору; в TG летит сырой ответ.
      // Фильтры: >=2 символа, без пробелов и '=' — чтобы случайный текст/команды
      // вида key=value не улетали на инвертор.
      else if (msg.text.length() >= 2 && msg.text.indexOf(' ') < 0 && msg.text.indexOf('=') < 0) {
        String resp = sendInvCmd(msg.text.c_str());
        myBot.sendMessage(msg, String("[raw] ") + msg.text + "\n" + resp);
      }
    } else {
      SERIAL.println("FU (unauthorized)");
    }
  }
}

// ---------------- Telegram: подключение (одноразово при старте) ----------------
// Возвращает true, если бот ответил на тестовый запрос.
// Побочный эффект: стартует NTP — источник реального времени для расписания.
bool telega0() {
  if (wifi_flag == 0 || appMode != MODE_TRY_TG) return false;
  Serial.println("\nStarting TelegramBot...");
  if (!ntpStarted) { ntpStart(); ntpStarted = true; }   // время из интернета (NTP), один раз

#ifdef ESP32
  #if USE_CLIENTSSL == false
    client.setCACert(telegram_cert);
  #endif
#else
  client.setSession(&session);
  client.setTrustAnchors(&cert);
  client.setBufferSizes(1024, 1024);
#endif

  myBot.setUpdateTime(5000);          // интервал long-polling getUpdates, мс
  myBot.setTelegramToken(token);      // токен из EEPROM (или дефолт из кода)
  bool tgOk = myBot.begin();          // тестовый запрос к api.telegram.org
  Serial.print("\nTest Telegram connection... ");
  Serial.println(tgOk ? "OK" : "NOK");
  if (tgOk) {
    char welcome_msg[128];
    snprintf(welcome_msg, sizeof(welcome_msg), "SOLAR BOT @%s online\n/help — команды", myBot.getBotName());
    myBot.sendTo(ya_userid, welcome_msg);
  }
  return tgOk;
}

// Разбор конфиг-строк из сообщения Telegram: "ssid=...", "pass=...",
// "bpass="/"botpassword"/"bp"=..., "token=...". Строки можно слать несколько,
// по одной на строку (разделитель '\n').
// Возвращает true, если хотя бы одно поле распознано (нужен рестарт для применения).
static bool parseWifiTokenCmd(const String& text,
                              String& outSsid, String& outPass,
                              String& outBotPass, String& outToken) {
  bool changed = false;
  int start = 0;
  for (int i = 0; i <= text.length(); i++) {
    if (i == text.length() || text[i] == '\n') {
      String line = text.substring(start, i);
      start = i + 1;
      int eq = line.indexOf('=');
      if (eq <= 0) continue;
      String key = line.substring(0, eq);
      key.trim();   key.toLowerCase();
      String val = line.substring(eq + 1);
      if (val.length() == 0) continue;
      if (key == "ssid") { outSsid = val; changed = true; }
      else if (key == "pass") { outPass = val; changed = true; }
      else if (key == "bpass" || key == "botpassword" || key == "bp") {
        // v1.7: обрезка до 9 симв. — лимит ячейки BOT_PASSWORD_ADDR [40..49],
        // иначе запись затрёт байт длины токена на адресе 50.
        int blen = min((int)val.length(), 9);
        outBotPass = val.substring(0, blen); changed = true;
      }
      else if (key == "token") { outToken = val; changed = true; }
    }
  }
  return changed;
}
