# esphome-smg-ii — reference-ветка (открытый Modbus для JSDSolar/SMG II)

Справка для powland7: открытый ESPHome-проект [syssi/esphome-smg-ii](https://github.com/syssi/esphome-smg-ii)
(commit `e4fdd9a`) — инверторы ISolar/EASUN SMG II и клоны (PowMr POW-HVM, Qoltec 53963, SRNE…).
Взят только нужный минимум: README с картой регистров, рабочие примеры yaml и PDF-протоколы.

## Чем полезно powland7

- **Тот же уровень:** Modbus RTU 9600 8N1, slave=0x01, FC 0x03/0x10, пауза между кадрами
  (`send_wait_time: 200ms`) — совпадает с нашим `safeDelay`.
- **Другая карта регистров** (для сравнения с ICAura 4xxx): статусы 201–234 (сеть V — 202,
  ток АКБ 216/232 ×0.1A, SOC 229 ×1%), настройки R/W 300–337 (output priority **301**,
  charging priority **331**, max mains charge current **333** ×0.1A), remote on/off **420**.
- Практика: не читать несуществующие регистры (exception 2 валит склейку соседних);
  каждый контроллер ESPHome — свой диапазон, merge только внутри него.

## Файлы

| Файл | Источник |
|---|---|
| `README.md`, `LICENSE`, `pyproject.toml` | репозиторий (таблица регистров в README) |
| `esp32-example.yaml`, `esp32-example-advanced-multiple-uarts.yaml`, `yaml-snippets/` | рабочие конфиги |
| `SMG-RS232+Communication+Protocol+V1.0.1.pdf` | протокол SMG II |
| `SRNE.Solar.Charge.Inverter.MODBUS.Protocol1.96.pdf` | протокол SRNE (другая карта 0xExxx) |

Ветки-ветки НЕ сливаются с master: master = powland7 (ICAura 4xxx), эта — только источник идей.