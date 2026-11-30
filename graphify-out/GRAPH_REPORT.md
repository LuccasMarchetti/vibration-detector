# Graph Report - vibration-detector  (2026-11-30)

## Corpus Check
- 49 files · ~40,496 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 6 file(s) not represented in the graph (top: (none) 3, .dbc 1, .projbuild 1)

## Summary
- 620 nodes · 1594 edges · 27 communities (19 shown, 8 thin omitted)
- Extraction: 90% EXTRACTED · 10% INFERRED · 0% AMBIGUOUS · INFERRED: 164 edges (avg confidence: 0.88)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `15b023aa`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- AcquisitionHub
- can_link.c
- StreamParser
- edge_native.py
- Guia rápido
- main
- vib_sensor_t
- test_edge.py
- edge_core.c
- MainWindow
- edge_monitor.c
- vib_protocol.c
- vib_protocol.h
- acquisition.c
- test_sensors_baseline.py
- baseline.py
- alarms.py
- gui.py
- app_main
- Recorder

## God Nodes (most connected - your core abstractions)
1. `AcquisitionHub` - 34 edges
2. `NodeState` - 31 edges
3. `StreamParser` - 30 edges
4. `Packet` - 29 edges
5. `analyze()` - 28 edges
6. `MainWindow` - 27 edges
7. `SimulatedSource` - 26 edges
8. `EdgeConfig` - 24 edges
9. `encode_packet()` - 23 edges
10. `build_node()` - 22 edges

## Surprising Connections (you probably didn't know these)
- `vibration-detector — contexto para assistentes de IA` --references--> `vib_can_status_pack()`  [INFERRED]
  CLAUDE.md → firmware/components/vib_protocol/vib_protocol.c
- `vibration-detector — contexto para assistentes de IA` --references--> `encode_status()`  [INFERRED]
  CLAUDE.md → pc/vibmon/canbus.py
- `Convivência com o controlador do brushless` --references--> `on_tx_done()`  [INFERRED]
  docs/CAN.md → firmware/main/can_link.c
- `6. Alarme no ESP32 (FFT no próprio ESP32)` --references--> `trip_output()`  [INFERRED]
  README.md → firmware/components/vib_edge/edge_monitor.c
- `vibration-detector — contexto para assistentes de IA` --references--> `probe()`  [INFERRED]
  CLAUDE.md → firmware/components/vib_sensors/vib_sensor.c

## Import Cycles
- None detected.

## Communities (27 total, 8 thin omitted)

### Community 0 - "AcquisitionHub"
Cohesion: 0.05
Nodes (31): test_can_end_to_end_metrics_snapshot_config_and_trip(), test_dbc_matches_decoder(), test_one_usb_port_carries_both_bearings(), test_parse_spec(), test_status_frame_c_matches_python(), test_status_frame_decode_units(), wait(), test_config_json_and_validation() (+23 more)

### Community 1 - "can_link.c"
Cohesion: 0.29
Nodes (11): edge_monitor_command(), edge_monitor_snapshot(), vib_header_t, can_send(), can_task(), on_command(), send_bytes(), send_packet() (+3 more)

### Community 2 - "StreamParser"
Cohesion: 0.06
Nodes (18): test_edge_cli_over_can(), link(), _feed(), _data_pkt(), test_crc_little_endian_at_end(), test_crc_vector_matches_firmware(), test_resync_after_garbage_and_crc_error(), test_roundtrip_byte_by_byte() (+10 more)

### Community 3 - "edge_native.py"
Cohesion: 0.16
Nodes (8): test_c_command_parser_accepts_python_commands(), available(), _build(), default_config(), error(), lib(), parse_commands(), validate_config()

### Community 4 - "Guia rápido"
Cohesion: 0.04
Nodes (42): A ponte do brushless (`bridge/`), Convivência com o controlador do brushless, Fiação da rede, Frame de STATUS (0x300 / 0x301), IDs usados pela vibração, Ponte USB-CAN no PC, Pontes comuns suportadas, Quanto da rede a vibração ocupa (500 kbit/s) (+34 more)

### Community 5 - "main"
Cohesion: 0.33
Nodes (4): run_gui(), guess_esp32_ports(), list_serial_ports(), main()

### Community 6 - "vib_sensor_t"
Cohesion: 0.08
Nodes (38): graphify, vibration-detector — contexto para assistentes de IA, configure(), fifo_read(), range_code(), wr(), bank(), configure() (+30 more)

### Community 7 - "test_edge.py"
Cohesion: 0.06
Nodes (33): test_impulsive_signal_raises_kurtosis(), test_metrics_sine_and_gaussian(), test_sine_amplitude_frequency_and_band_rms(), _run(), _signal(), _StrongToneNode, test_alarm_hold_latch_and_reset(), test_c_baseline_deviation_matches_python_tracker() (+25 more)

### Community 8 - "edge_core.c"
Cohesion: 0.20
Nodes (17): bad(), edge_core_analyze(), edge_core_bind(), edge_core_init(), edge_core_mem_size(), edge_core_reset_alarm(), edge_core_reset_baseline(), edge_default_config() (+9 more)

### Community 11 - "MainWindow"
Cohesion: 0.09
Nodes (3): MainWindow, NodePanel, Spectrogram

### Community 13 - "edge_monitor.c"
Cohesion: 0.18
Nodes (13): baseline_ok(), buzzer(), channel_state(), command_channel(), copy_latest(), edge_monitor_init(), edge_monitor_last(), nvs_load() (+5 more)

### Community 14 - "vib_protocol.c"
Cohesion: 0.29
Nodes (9): vib_rx_cb_t, vib_rx_parser_t, build_table(), drop(), sat_u16(), vib_build_packet(), vib_can_status_pack(), vib_crc16() (+1 more)

### Community 15 - "vib_protocol.h"
Cohesion: 0.18
Nodes (7): vib_ack_payload_t, vib_edge_band_t, vib_edge_baseline_t, vib_edge_metrics_t, vib_status_payload_t, on_result(), on_result()

### Community 16 - "acquisition.c"
Cohesion: 0.13
Nodes (10): edge_monitor_feed(), edge_monitor_set_sensor(), acquisition_start(), acquisition_task(), drain(), send_block(), start_sensor(), send_packet() (+2 more)

### Community 18 - "test_sensors_baseline.py"
Cohesion: 0.12
Nodes (11): test_node_gap_detection_and_analysis(), _baseline_and_node(), feed(), test_baseline_alarm_and_save_load(), test_baseline_detects_new_fault(), test_each_sensor_end_to_end(), test_single_window_compare_still_works(), _track() (+3 more)

### Community 19 - "baseline.py"
Cohesion: 0.19
Nodes (6): Baseline, build_from_session(), main(), load_vib(), main(), sensor_name()

### Community 20 - "alarms.py"
Cohesion: 0.15
Nodes (8): test_alarm_hold_and_hook(), test_example_thresholds_file_loads(), test_pc_deviation_ignores_gui_window_and_unit(), AlarmChecker, AlarmEvent, Threshold, _value(), NodeAnalysis

### Community 23 - "app_main"
Cohesion: 0.28
Nodes (6): edge_monitor_on_result(), vib_rx_init(), can_link_start(), app_main(), make_usb_pool(), usb_link_start()

### Community 24 - "Recorder"
Cohesion: 0.32
Nodes (4): test_record_and_export(), test_baseline_from_recording(), read_vib(), Recorder

## Knowledge Gaps
- **11 isolated node(s):** `bandwidth_hz`, `chip_id`, `drv`, `fifo_capacity_samples`, `full_scale_g` (+6 more)
  These have ≤1 connection - possible missing edges or undocumented components. (Counts symbols only; 192 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **8 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `AcquisitionHub` connect `AcquisitionHub` to `StreamParser`, `main`, `test_edge.py`, `MainWindow`, `test_sensors_baseline.py`, `gui.py`?**
  _High betweenness centrality (0.084) - this node is a cross-community bridge._
- **Are the 8 inferred relationships involving `AcquisitionHub` (e.g. with `MainWindow` and `run_gui()`) actually correct?**
  _`AcquisitionHub` has 8 INFERRED edges - model-reasoned connections that need verification._
- **What connects `bandwidth_hz`, `chip_id`, `drv` to the rest of the system?**
  _11 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `AcquisitionHub` be split into smaller, more focused modules?**
  _Cohesion score 0.05471956224350205 - nodes in this community are weakly interconnected._
- **Why does `6. Alarme no ESP32 (FFT no próprio ESP32)` connect `edge_monitor.c` to `Guia rápido`?**
  _High betweenness centrality (0.077) - this node is a cross-community bridge._
- **Are the 5 inferred relationships involving `NodeState` (e.g. with `_StrongToneNode` and `analyze()`) actually correct?**
  _`NodeState` has 5 INFERRED edges - model-reasoned connections that need verification._
- **Should `StreamParser` be split into smaller, more focused modules?**
  _Cohesion score 0.0553116769095698 - nodes in this community are weakly interconnected._