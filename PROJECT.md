# powland7 — карта контекста проекта (для агентов и разработчика)

## Что это

ESP32-скетч `powland7/powland7/powland7.ino` (v2.0, ~1000 строк): управление инвертором
**POWLAND ISolar-SMS** (JSDSolar/ICAura-класс) по расписанию DAY/NIGHT + веб-интерфейс.
Протокол: **Modbus RTU 9600 8N1, slave=1**, чтение FC 0x03, запись FC 0x10, CRC-16/MODBUS (lo+hi).
База: voltronic/solar_voltronic_rtc v1.7 (часы NTP>DS1307>manual, AP SOLAR1, web-очереди),
протокольный слой заменён на Modbus.

## Ветки (reference — не сливать с master)

| Ветка | Содержимое | Когда открывать |
|---|---|---|
| `master` | powland7.ino v2.0 + voltronic-доки | рабочая версия, все правки сюда |
| `icaura-s3` | .bin ICAura S3 + `INV-ModbusV1.20.xlsx` (карта 4xxx) | сверка адресов регистров |
| `smgii-reference` | ESPHome SMG II, Modbus-карта 2xx/3xx/4xx | если инвертор отвечает не на 4xxx |
| `pipsolar-reference` | ESPHome PIP Voltronic ASCII (legacy v1.x) | откат/сравнение CRC-костыля |

## Ключевые регистры (из INV-ModbusV1.20.xlsx)

- WF_UserSet: `4102` output priority (0 GPB/1 PGB/2 PBG/3 MKS), `4104` charging priority
  (0 PNG/1 OPV/2 PVF), `4105` AC charge current (1A, 2–120), `4142` max discharge.
- WF_Simplify: `80` сеть V ×0.1, `93` нагрузка % ×0.1, `128/129` АКБ V/ток ×0.1, `132` SOC ×0.1.
- DAY = 4102→0, 4104→0, 4105→2; NIGHT = 4102→1, 4104→1, 4105→40 (одна проверка блоком 4102×4).

## Правила работы

- Оригинал в `/home/ya/esp32/voltronic/` НЕ трогать; все правки только в powland7.
- Версию и дату ставить в шапку .ino при каждой правке (AGENTS.md).
- Компиляция: `arduino-cli compile --fqbn esp32:esp32:esp32 powland7` (из /home/ya/esp32/powland7).
- Коммит после каждого успешающего изменения; сообщение по-русски, версия в заголовке.

## Как экономить контекст

1. Не читать .ino целиком — 1019 строк; использовать grep/sed по секциям
   (`MODBUS RTU: ПРОТОКОЛ`, `applyScenario`, `checkDayNightByTime`, `modbusStatusText`,
   `execUserModbusCmd`, веб-обработчики).
2. Документацию протокола не держать в чате: она в ветках (xlsx/PDF/README) — открывать точечно.
3. Новые идеи (MQTT, расширенный статус) — сначала одна строка в этот файл, потом код.