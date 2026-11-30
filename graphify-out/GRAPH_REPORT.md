# Graph Report - vibration-detector  (2026-11-30)

## Corpus Check
- 49 files · ~40,216 words
- Verdict: corpus is large enough that graph structure adds value.
- Unclassified: 6 file(s) not represented in the graph (top: (none) 3, .dbc 1, .projbuild 1)

## Summary
- 619 nodes · 1593 edges · 32 communities (23 shown, 9 thin omitted)
- Extraction: 90% EXTRACTED · 10% INFERRED · 0% AMBIGUOUS · INFERRED: 164 edges (avg confidence: 0.88)
- Token cost: 0 input · 0 output

## Graph Freshness
- Built from commit: `abbb8440`
- Run `git rev-parse HEAD` and compare to check if the graph is stale.
- Run `graphify update .` after code changes (no API cost).

## Community Hubs (Navigation)
- test_edge.py
- can_link.c
- StreamParser
- edge_native.py
- Guia rápido
- AcquisitionHub
- vib_sensor_t
- numpy
- edge_core.c
- MainWindow
- edge_monitor.c
- vib_protocol.c
- vib_protocol.h
- usb_link.c
- test_can.py
- test_sensors_baseline.py
- baseline.py
- alarms.py
- gui.py
- SimulatedSource
- app_main
- Recorder
- Baseline
- acquisition.c
- vib_header_t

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
10. `main()` - 22 edges

## Surprising Connections (you probably didn't know these)
- `vibration-detector — contexto para assistentes de IA` --references--> `vib_can_status_pack()`  [INFERRED]
  CLAUDE.md → firmware/components/vib_protocol/vib_protocol.c
- `vibration-detector — contexto para assistentes de IA` --references--> `probe()`  [INFERRED]
  CLAUDE.md → firmware/components/vib_sensors/vib_sensor.c
- `6. Alarme no ESP32 (FFT no próprio ESP32)` --references--> `trip_output()`  [INFERRED]
  README.md → firmware/components/vib_edge/edge_monitor.c
- `Dois pontos de atenção no `TwaiDriver` do `esp32_stepper`` --references--> `on_rx_done()`  [INFERRED]
  docs/CAN.md → firmware/main/can_link.c
- `vibration-detector — contexto para assistentes de IA` --references--> `encode_status()`  [INFERRED]
  CLAUDE.md → pc/vibmon/canbus.py

## Import Cycles
- None detected.

## Communities (32 total, 9 thin omitted)

### Community 0 - "test_edge.py"
Cohesion: 0.08
Nodes (31): _run(), _signal(), _StrongToneNode, test_alarm_hold_latch_and_reset(), test_c_baseline_deviation_matches_python_tracker(), test_c_command_parser_accepts_python_commands(), test_config_json_and_validation(), test_esp32_baseline_uses_its_own_window() (+23 more)

### Community 1 - "can_link.c"
Cohesion: 0.24
Nodes (5): can_send(), can_task(), send_bytes(), send_packet(), send_status_packet()

### Community 2 - "StreamParser"
Cohesion: 0.08
Nodes (13): test_edge_cli_over_can(), push(), _data_pkt(), test_crc_little_endian_at_end(), test_crc_vector_matches_firmware(), test_resync_after_garbage_and_crc_error(), test_roundtrip_byte_by_byte(), test_status_payload() (+5 more)

### Community 3 - "edge_native.py"
Cohesion: 0.11
Nodes (10): available(), _build(), default_config(), error(), lib(), parse_commands(), validate_config(), by_name() (+2 more)

### Community 4 - "Guia rápido"
Cohesion: 0.04
Nodes (41): Dois pontos de atenção no `TwaiDriver` do `esp32_stepper`, Fiação da rede, Frame de STATUS (0x300 / 0x301), IDs usados pela vibração, Integração com o driver do motor (`esp32_stepper`), Ponte USB-CAN no PC, Quanto da rede a vibração ocupa (500 kbit/s), Rede CAN (+33 more)

### Community 5 - "AcquisitionHub"
Cohesion: 0.09
Nodes (9): test_can_end_to_end_metrics_snapshot_config_and_trip(), test_one_usb_port_carries_both_bearings(), wait(), run_gui(), AcquisitionHub, guess_esp32_ports(), list_serial_ports(), main() (+1 more)

### Community 6 - "vib_sensor_t"
Cohesion: 0.09
Nodes (37): configure(), fifo_read(), range_code(), wr(), bank(), configure(), fifo_read(), fifo_reset() (+29 more)

### Community 7 - "numpy"
Cohesion: 0.12
Nodes (18): test_impulsive_signal_raises_kurtosis(), test_metrics_sine_and_gaussian(), test_sine_amplitude_frequency_and_band_rms(), test_c_metrics_match_numpy(), test_third_octave_bands(), band_db(), _band_matrix(), compare() (+10 more)

### Community 8 - "edge_core.c"
Cohesion: 0.19
Nodes (18): bad(), edge_core_analyze(), edge_core_bind(), edge_core_init(), edge_core_mem_size(), edge_core_reset_alarm(), edge_core_reset_baseline(), edge_default_config() (+10 more)

### Community 11 - "MainWindow"
Cohesion: 0.09
Nodes (3): MainWindow, NodePanel, Spectrogram

### Community 13 - "edge_monitor.c"
Cohesion: 0.15
Nodes (14): baseline_ok(), buzzer(), channel_state(), command_channel(), copy_latest(), edge_monitor_init(), edge_monitor_last(), edge_monitor_set_sensor() (+6 more)

### Community 14 - "vib_protocol.c"
Cohesion: 0.29
Nodes (9): vib_rx_cb_t, vib_rx_parser_t, build_table(), drop(), sat_u16(), vib_build_packet(), vib_can_status_pack(), vib_crc16() (+1 more)

### Community 15 - "vib_protocol.h"
Cohesion: 0.27
Nodes (3): vib_ack_payload_t, vib_edge_band_t, vib_status_payload_t

### Community 16 - "usb_link.c"
Cohesion: 0.27
Nodes (6): vib_edge_metrics_t, on_result(), on_result(), send_packet(), send_status(), usb_task()

### Community 17 - "test_can.py"
Cohesion: 0.10
Nodes (12): graphify, vibration-detector — contexto para assistentes de IA, test_dbc_matches_decoder(), test_parse_spec(), test_status_frame_c_matches_python(), test_status_frame_decode_units(), test_short_capture_raises(), CanSource (+4 more)

### Community 18 - "test_sensors_baseline.py"
Cohesion: 0.14
Nodes (10): _baseline_and_node(), feed(), test_baseline_alarm_and_save_load(), test_baseline_detects_new_fault(), test_each_sensor_end_to_end(), test_pc_deviation_ignores_gui_window_and_unit(), test_single_window_compare_still_works(), _track() (+2 more)

### Community 19 - "baseline.py"
Cohesion: 0.19
Nodes (6): build_from_session(), main(), load_vib(), main(), read_vib(), sensor_name()

### Community 20 - "alarms.py"
Cohesion: 0.18
Nodes (5): AlarmChecker, AlarmEvent, _value(), NodeAnalysis, DeviationTracker

### Community 22 - "SimulatedSource"
Cohesion: 0.19
Nodes (6): _feed(), test_alarm_hold_and_hook(), test_example_thresholds_file_loads(), test_node_gap_detection_and_analysis(), Threshold, SimulatedSource

### Community 23 - "app_main"
Cohesion: 0.24
Nodes (7): edge_monitor_on_result(), vib_rx_init(), acquisition_start(), can_link_start(), app_main(), make_usb_pool(), usb_link_start()

### Community 24 - "Recorder"
Cohesion: 0.40
Nodes (3): test_record_and_export(), test_baseline_from_recording(), Recorder

### Community 26 - "acquisition.c"
Cohesion: 0.38
Nodes (4): edge_monitor_feed(), acquisition_task(), drain(), send_block()

### Community 27 - "vib_header_t"
Cohesion: 0.60
Nodes (6): edge_monitor_command(), edge_monitor_snapshot(), vib_header_t, on_command(), start_snapshot(), on_command()

## Knowledge Gaps
- **11 isolated node(s):** `drv`, `spi`, `type`, `chip_id`, `odr_hz` (+6 more)
  These have ≤1 connection - possible missing edges or undocumented components. (Counts symbols only; 191 node(s) total have ≤1 connection when file, concept and rationale nodes are included.)
- **9 thin communities (<3 nodes) omitted from report** — run `graphify query` to explore isolated nodes.

## Suggested Questions
_Questions this graph is uniquely positioned to answer:_

- **Why does `6. Alarme no ESP32 (FFT no próprio ESP32)` connect `edge_monitor.c` to `Guia rápido`?**
  _High betweenness centrality (0.096) - this node is a cross-community bridge._
- **Are the 8 inferred relationships involving `AcquisitionHub` (e.g. with `MainWindow` and `run_gui()`) actually correct?**
  _`AcquisitionHub` has 8 INFERRED edges - model-reasoned connections that need verification._
- **What connects `drv`, `spi`, `type` to the rest of the system?**
  _11 weakly-connected nodes found - possible documentation gaps or missing edges._
- **Should `test_edge.py` be split into smaller, more focused modules?**
  _Cohesion score 0.07589285714285714 - nodes in this community are weakly interconnected._
- **Why does `Guia rápido` connect `Guia rápido` to `edge_monitor.c`?**
  _High betweenness centrality (0.095) - this node is a cross-community bridge._
- **Are the 5 inferred relationships involving `NodeState` (e.g. with `_StrongToneNode` and `analyze()`) actually correct?**
  _`NodeState` has 5 INFERRED edges - model-reasoned connections that need verification._
- **Should `StreamParser` be split into smaller, more focused modules?**
  _Cohesion score 0.07712765957446809 - nodes in this community are weakly interconnected._