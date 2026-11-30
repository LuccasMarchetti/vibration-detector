# vibration-detector — contexto para assistentes de IA

Monitoramento de vibracao dos 2 mancais do motor do tunel de vento.
- `firmware/` — ESP-IDF v6 (C). 1 ESP32 + 2 sensores no mesmo SPI (CS1 = MANCAL_1, CS2 = MANCAL_2).
  Mapa das partes no topo de `main/app.h`; pinos/opcoes em `main/Kconfig.projbuild`.
  `components/vib_sensors` (deteccao automatica pelo ID do chip + drivers LSM6DS3, BMI160, ICM-20948;
  interface em vib_sensor.h), `components/vib_protocol` (cabecalho + CRC16),
  `main/acquisition.c` (Core 1, 2 canais, INT ou polling -> burst read), `main/usb_link.c` (Core 0,
  UART0 2 Mbaud, dados brutos + comandos), `main/can_link.c` (Core 0, TWAI 500 kbit/s: STATUS 8 bytes,
  stream/bulk com os mesmos pacotes da USB; ver docs/CAN.md), `components/vib_edge` (FFT/alarmes no
  ESP32, 2 canais: `edge_core.c` e C puro, compilado tambem no PC por `pc/vibmon/edge_native.py`;
  `edge_monitor.c` = task, NVS por mancal, buzzer, parada).
- CAN: dados brutos continuos NAO cabem (80 kB/s vs ~30 kB/s); pela CAN vao METRICS, STATUS, o espectro
  calculado no ESP32 (pacote SPECTRUM, ID base+0xE, 1x/s por mancal, defasados) e snapshots sob demanda.
  Espectro: `edge_core_request_spectrum` (C) = `dsp.spectrum().amp` com max por grupo (teste em test_edge.py).
- Frame CAN de STATUS: `vib_can_status_pack` (C) = `canbus.encode_status` (Py) = `docs/vibration.dbc`.
- `pc/vibmon/` — Python: `protocol.py` (espelho exato do protocolo C), `sources.py` (serial + simulador
  de 1 ESP32 com 2 mancais por USB ou CAN virtual), `canbus.py` (python-can),
  `sensors.py`, `hub.py`, `node.py`, `dsp.py`, `analysis.py`, `baseline.py`, `alarms.py`, `recorder.py`,
  `export.py`, `edge.py` (structs/comandos do alarme no ESP32), `edge_native.py`, `gui.py` (pyqtgraph).
- Formulas de `edge_core.c` devem continuar iguais a `dsp.py`/`baseline.py` (testes em `tests/test_edge.py`).
- Firmware no emulador: `tests/test_firmware_qemu.py` (opcional, VIBMON_QEMU_URL).
- Novo sensor: driver em `firmware/components/vib_sensors/` + ID em `probe()` (vib_sensor.c) + `pc/vibmon/sensors.py`.
- Testes: `cd pc && python -m pytest -q`. Rodar sem hardware: `python -m vibmon --simulate [--sim-link can]`.
- Qualquer mudanca no protocolo deve ser feita nos DOIS lados (vib_protocol.h e protocol.py) e no teste de CRC.

## graphify

This project has a knowledge graph at graphify-out/ with god nodes, community structure, and cross-file relationships.

Rules:
- When graphify-out/graph.json exists, run `graphify query "<question>"` before your first grep, search or source-file read for a codebase question, and put this rule in every subagent prompt that explores code. Read raw files only for lines the graph or an earlier read already located. Use `graphify path "<A>" "<B>"` for relationships and `graphify explain "<concept>"` for focused concepts. When the answer is under a Markdown heading, `graphify section "<heading>"` prints that section's text, so the .md need not be opened. These return a scoped subgraph, usually much smaller than GRAPH_REPORT.md or raw grep output.
- If graphify-out/wiki/index.md exists, use it for broad navigation instead of raw source browsing.
- Read graphify-out/GRAPH_REPORT.md only for broad architecture review or when query/path/explain do not surface enough context.
- After modifying code, run `graphify update .` to keep the graph current (AST-only, no API cost).
- A committed graphify-out/graph.json is rewritten whole on every build, so a large diff to it in a pull request is expected. Do not flag it as churn or suggest skipping the graph rebuild or its hooks.
