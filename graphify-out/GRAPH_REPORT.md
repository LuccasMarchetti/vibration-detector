# Graph Report - vibration-detector  (2026-11-30)

## Corpus Check
- 49 files · ~42,825 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 6 file(s) not represented in the graph (top: (none) 3, .dbc 1, .projbuild 1)

## Summary
- 641 nodes · 1639 edges · 30 communities (22 shown, 8 thin omitted)
- Extraction: 89% EXTRACTED · 11% INFERRED · 0% AMBIGUOUS · INFERRED: 173 edges (avg confidence: 0.88)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `7bd34e61`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- test_edge.py
- can_link.c
- test_can.py
- edge_native.py
- Hardware: pinagem, cabos e conectores
- AcquisitionHub
- vib_sensor_t
- test_edge.py
- edge_core.c
- vib_sensor
- MainWindow
- edge_monitor.c
- vib_protocol.c
- IDs usados pela vibração
- usb_link.c
- Guia rápido
- test_sensors_baseline.py
- vibration-detector
- Rede CAN
- CAN.md
- app_main
- Packet

## God Nodes (most connected - your core abstractions)
1. `AcquisitionHub` - 35 edges
2. `NodeState` - 32 edges
3. `StreamParser` - 30 edges
4. `MainWindow` - 29 edges
5. `Packet` - 29 edges
6. `analyze()` - 28 edges
7. `SimulatedSource` - 26 edges
8. `EdgeConfig` - 25 edges
9. `encode_packet()` - 23 edges
10. `main()` - 22 edges

## Surprising Connections (you probably didn't know these)
- `vibration-detector — contexto para assistentes de IA` --references--> `edge_core_request_spectrum()`  [INFERRED]
  CLAUDE.md → firmware/components/vib_edge/edge_core.c
- `vibration-detector — contexto para assistentes de IA` --references--> `encode_status()`  [INFERRED]
  CLAUDE.md → pc/vibmon/canbus.py
- `vibration-detector — contexto para assistentes de IA` --references--> `probe()`  [INFERRED]
  CLAUDE.md → firmware/components/vib_sensors/vib_sensor.c
- `6. Alarme no ESP32 (FFT no próprio ESP32)` --references--> `trip_output()`  [INFERRED]
  README.md → firmware/components/vib_edge/edge_monitor.c
- `Convivência com o controlador do brushless` --references--> `on_tx_done()`  [INFERRED]
  docs/CAN.md → firmware/main/can_link.c

## Import Cycles
- None detected.

## Communities (30 total, 8 thin omitted)

### Community 0 - "test_edge.py"
Cohesion: 0.07
Nodes (33): _run(), _signal(), _StrongToneNode, test_alarm_hold_latch_and_reset(), test_c_baseline_deviation_matches_python_tracker(), test_c_command_parser_accepts_python_commands(), test_c_metrics_match_numpy(), test_c_spectrum_matches_numpy() (+25 more)

### Community 1 - "can_link.c"
Cohesion: 0.22
Nodes (13): edge_monitor_command(), edge_monitor_snapshot(), vib_header_t, vib_build_packet(), can_send(), can_task(), on_command(), pipe_pump() (+5 more)

### Community 2 - "test_can.py"
Cohesion: 0.06
Nodes (23): test_dbc_matches_decoder(), test_edge_cli_over_can(), test_parse_spec(), test_status_frame_c_matches_python(), test_status_frame_decode_units(), push(), link(), _feed() (+15 more)

### Community 3 - "edge_native.py"
Cohesion: 0.17
Nodes (7): available(), _build(), default_config(), error(), lib(), parse_commands(), validate_config()

### Community 4 - "Hardware: pinagem, cabos e conectores"
Cohesion: 0.22
Nodes (9): Alarme local: buzzer, saída de parada e botão (opcional), Comprimento, clock e cuidados com SPI em cabo, Conectores recomendados, Dimensões do módulo do acelerômetro, Hardware: pinagem, cabos e conectores, O cabo de cada sensor (8 vias), Pinos do ESP32 (DevKitC / WROOM-32), Sensores alternativos (mesma fiação) (+1 more)

### Community 5 - "AcquisitionHub"
Cohesion: 0.09
Nodes (9): test_can_end_to_end_metrics_snapshot_config_and_trip(), test_one_usb_port_carries_both_bearings(), wait(), run_gui(), AcquisitionHub, guess_esp32_ports(), list_serial_ports(), main() (+1 more)

### Community 6 - "vib_sensor_t"
Cohesion: 0.08
Nodes (31): edge_monitor_feed(), configure(), fifo_read(), range_code(), wr(), bank(), configure(), fifo_read() (+23 more)

### Community 7 - "test_edge.py"
Cohesion: 0.07
Nodes (25): test_impulsive_signal_raises_kurtosis(), test_metrics_sine_and_gaussian(), test_sine_amplitude_frequency_and_band_rms(), test_short_capture_raises(), test_third_octave_bands(), band_db(), _band_matrix(), build_from_session() (+17 more)

### Community 8 - "edge_core.c"
Cohesion: 0.19
Nodes (19): bad(), edge_core_analyze(), edge_core_bind(), edge_core_init(), edge_core_mem_size(), edge_core_request_spectrum(), edge_core_reset_alarm(), edge_core_reset_baseline() (+11 more)

### Community 10 - "vib_sensor"
Cohesion: 0.14
Nodes (13): vib_sensor, bandwidth_hz, chip_id, vib_sensor_driver_t, drv, fifo_capacity_samples, full_scale_g, odr_hz (+5 more)

### Community 11 - "MainWindow"
Cohesion: 0.07
Nodes (4): Baseline, MainWindow, NodePanel, Spectrogram

### Community 13 - "edge_monitor.c"
Cohesion: 0.14
Nodes (15): baseline_ok(), buzzer(), channel_state(), command_channel(), copy_latest(), edge_monitor_init(), edge_monitor_last(), edge_monitor_set_sensor() (+7 more)

### Community 14 - "vib_protocol.c"
Cohesion: 0.15
Nodes (14): graphify, vibration-detector — contexto para assistentes de IA, vib_ack_payload_t, vib_edge_band_t, vib_edge_spectrum_hdr_t, vib_rx_cb_t, vib_rx_parser_t, vib_status_payload_t (+6 more)

### Community 15 - "IDs usados pela vibração"
Cohesion: 0.22
Nodes (6): Convivência com o controlador do brushless, Espectro (0x30E), Frame de STATUS (0x300 / 0x301), IDs usados pela vibração, on_rx_done(), on_tx_done()

### Community 16 - "usb_link.c"
Cohesion: 0.31
Nodes (6): vib_edge_metrics_t, on_result(), on_result(), send_packet(), send_status(), usb_task()

### Community 17 - "Guia rápido"
Cohesion: 0.22
Nodes (9): 0. O que você precisa, 1. Instalar o ESP-IDF v6 (uma vez só), 2. Compilar e gravar o firmware, 3. Instalar o software do PC, 4. Rodar, 5. Baseline: comparar com o motor saudável, 7. Exportar as gravações, 8. Problemas comuns (+1 more)

### Community 18 - "test_sensors_baseline.py"
Cohesion: 0.06
Nodes (24): test_alarm_hold_and_hook(), test_example_thresholds_file_loads(), test_node_gap_detection_and_analysis(), _baseline_and_node(), feed(), test_baseline_alarm_and_save_load(), test_baseline_detects_new_fault(), test_each_sensor_end_to_end() (+16 more)

### Community 19 - "vibration-detector"
Cohesion: 0.22
Nodes (9): Arquitetura, Banda útil do sensor (conferida no AN4650 da ST), Da baseline aos alarmes, Firmware (ESP-IDF v6, FreeRTOS dual-core), graphify — economizar tokens com assistentes de IA, Sensores suportados, Software do PC (`pc/vibmon`), Testes (+1 more)

### Community 20 - "Rede CAN"
Cohesion: 0.25
Nodes (8): A ponte do brushless (`bridge/`), E se subir para 1 Mbit/s?, Fiação da rede, Ponte USB-CAN no PC, Pontes comuns suportadas, Quanto da rede a vibração ocupa (500 kbit/s), Rede CAN, Transceiver: o mesmo do controlador do brushless (TJA1051, módulo WCMCU-1051)

### Community 21 - "CAN.md"
Cohesion: 0.38
Nodes (3): Alarme local (FFT no ESP32), Pela rede CAN, Protocolo serial ESP32 ↔ PC (versão 1)

### Community 23 - "app_main"
Cohesion: 0.29
Nodes (5): edge_monitor_on_result(), edge_monitor_spectrum_every(), vib_rx_init(), can_link_start(), usb_link_start()

### Community 24 - "Packet"
Cohesion: 0.12
Nodes (5): test_record_and_export(), test_baseline_from_recording(), Packet, Recorder, _VirtualEdge

## Knowledge Gaps
- **11 isolated node(s):** `bandwidth_hz`, `chip_id`, `drv`, `fifo_capacity_samples`, `full_scale_g` (+6 more)
  These have ≤1 connection - possible missing edges or undocumented components. (Counts symbols only; 200 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **8 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `AcquisitionHub` connect `AcquisitionHub` to `test_edge.py`, `test_can.py`, `MainWindow`, `test_sensors_baseline.py`, `Packet`?**
  _High betweenness centrality (0.089) - this node is a cross-community bridge._
- **Are the 8 inferred relationships involving `AcquisitionHub` (e.g. with `MainWindow` and `run_gui()`) actually correct?**
  _`AcquisitionHub` has 8 INFERRED edges - model-reasoned connections that need verification._
- **What connects `bandwidth_hz`, `chip_id`, `drv` to the rest of the system?**
  _11 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `test_edge.py` be split into smaller, more focused modules?**
  _Cohesion score 0.07042253521126761 - nodes in this community are weakly interconnected._
- **Why does `6. Alarme no ESP32 (FFT no próprio ESP32)` connect `edge_monitor.c` to `Guia rápido`?**
  _High betweenness centrality (0.075) - this node is a cross-community bridge._
- **Are the 6 inferred relationships involving `NodeState` (e.g. with `_StrongToneNode` and `analyze()`) actually correct?**
  _`NodeState` has 6 INFERRED edges - model-reasoned connections that need verification._
- **Should `test_can.py` be split into smaller, more focused modules?**
  _Cohesion score 0.06060606060606061 - nodes in this community are weakly interconnected._