"""Rede CAN e ESP32 com 2 mancais (rede CAN virtual do python-can, sem hardware)."""
import ctypes
import struct
import time

import numpy as np
import pytest

from vibmon import edge_native
from vibmon.analysis import analyze
from vibmon.canbus import decode_status, encode_status, parse_spec
from vibmon.edge import (CMD_GET_CONFIG, CMD_SET_CONFIG, EdgeConfig, EdgeMetrics, METRICS, ask, parse_ack,
                         parse_config_reply)
from vibmon.hub import AcquisitionHub

can = pytest.importorskip("can")
native = pytest.mark.skipif(not edge_native.available(), reason="sem compilador C")


def wait(cond, timeout=8.0):
    t_end = time.monotonic() + timeout
    while time.monotonic() < t_end:
        if cond():
            return True
        time.sleep(0.05)
    return False


def test_parse_spec():
    assert parse_spec("slcan:COM5") == ("slcan", "COM5")
    assert parse_spec("socketcan:can0") == ("socketcan", "can0")
    with pytest.raises(ValueError):
        parse_spec("COM5")


@native
def test_status_frame_c_matches_python():
    L = edge_native.lib()
    L.vib_can_status_pack.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
    rng = np.random.default_rng(3)
    for _ in range(200):
        vals = [int(rng.integers(1, 10**6)), 2048, int(rng.integers(0, 3)), int(rng.integers(0, 32)), 6660.0]
        vals += list(rng.uniform(0, 3, 15))                      # rms, p2p, kurt, dom_hz, dom_amp
        vals[5 + 3 * 3: 5 + 3 * 4] = rng.uniform(0, 3300, 3)     # dom_hz
        vals += [float(rng.uniform(0, 8))] + list(rng.uniform(0, 1, 4))
        vals += [float(rng.uniform(-150, 150)), 100.0, 1, 255, 0, 0]
        raw = METRICS.pack(*vals)
        out = ctypes.create_string_buffer(8)
        L.vib_can_status_pack(raw, out)
        assert out.raw == encode_status(EdgeMetrics.from_bytes(raw))
    nil = ctypes.create_string_buffer(8)
    L.vib_can_status_pack(None, nil)
    assert nil.raw == encode_status(None) and decode_status(nil.raw).state_text == "FALHA"


def test_status_frame_decode_units():
    st = decode_status(struct.pack("<BBHHbB", 2, 0x09, 5230, 295, -3, 42))
    assert st.state_text == "PARADA" and st.trip_output_active
    assert st.overall_rms_g == pytest.approx(0.523) and st.dom_hz == pytest.approx(29.5)
    assert st.base_delta_db == -3 and st.kurtosis == pytest.approx(4.2)


@native
def test_one_usb_port_carries_both_bearings():
    hub = AcquisitionHub()
    hub.add_simulated_esp32(link="usb", sensors=("lsm6ds3", "icm20948"))
    hub.start()
    try:
        assert wait(lambda: all(n.edge for n in hub.nodes.values()))
        assert hub.port_map == {"SIM-ESP32": [1, 2]}
        assert hub.nodes[2].sensor_name == "ICM-20948" and hub.nodes[2].fs_nominal == 4500
        cfg2 = EdgeConfig(kurtosis_warn=9.0)
        assert parse_ack(ask(hub, 2, CMD_SET_CONFIG, cfg2.to_bytes()))[1] == 0
        assert parse_config_reply(ask(hub, 2, CMD_GET_CONFIG))[0].kurtosis_warn == pytest.approx(9.0)
        assert parse_config_reply(ask(hub, 1, CMD_GET_CONFIG))[0].kurtosis_warn == 0  # o outro mancal nao muda
        assert not hub.warnings
    finally:
        hub.stop()


@native
def test_can_end_to_end_metrics_snapshot_config_and_trip():
    hub = AcquisitionHub()
    hub.add_simulated_esp32(link="can", sensors=("lsm6ds3", "bmi160"), snapshot_period=1.0)
    hub.start()
    try:
        n1, n2 = hub.nodes[1], hub.nodes[2]
        assert wait(lambda: n1.can_status and n2.can_status and n1.edge and n2.edge)
        assert hub.port_map == {"CAN virtual:vib-sim": [1, 2]}
        assert n2.sensor_name == "BMI160" and n2.fs_nominal == 1600

        # snapshots: 2048 amostras continuas; a FFT do PC concorda com o ESP32
        assert wait(lambda: n1.total_samples >= 2048 and n2.total_samples >= 2048, 12)
        assert n1.snapshot_mode and n1.stats.lost_samples == 0
        for n in (n1, n2):
            res = analyze(n, 2048)
            assert res.overall_rms == pytest.approx(n.edge.overall_rms, rel=0.1)
            assert res.axes["x"].dom_freq == pytest.approx(29.5, abs=1.5)

        # espectro completo calculado no ESP32, ~1x/s por mancal, pelo ID 0x30E
        assert wait(lambda: n1.edge_spectrum and n2.edge_spectrum)
        for n in (n1, n2):
            sp = n.edge_spectrum
            assert len(sp.freqs) == 512 and sp.freqs[-1] < n.fs_nominal / 2
            k = 1 + int(np.argmax(sp.amp["x"][1:]))
            assert sp.amp["x"][k] == pytest.approx(n.edge.dom_amp[0], rel=0.1)   # mesmo pico dos METRICS
            assert abs(sp.freqs[k] - 29.5) <= 2 * n.fs_nominal / sp.n_window

        # configuracao pela CAN, so no mancal 1: limites baixos + parada habilitada
        cfg = EdgeConfig(hold=1, overall_rms_warn=0.01, overall_rms_trip=0.02, trip_output=True)
        assert parse_ack(ask(hub, 1, CMD_SET_CONFIG, cfg.to_bytes()))[1] == 0
        assert wait(lambda: n1.can_status.state == 2 and n1.can_status.trip_output_active)
        assert wait(lambda: n1.edge.state_text == "PARADA")  # o METRICS sai 1 a cada 2 janelas
        assert n2.can_status.state == 0  # o mancal 2 segue normal
        st = n1.can_status
        # STATUS (10 Hz) e METRICS (1 a cada 2 janelas) podem ser de janelas vizinhas
        assert st.overall_rms_g == pytest.approx(n1.edge.overall_rms, rel=0.03)
    finally:
        hub.stop()


@native
def test_edge_cli_over_can(capsys):
    from vibmon import edge
    from vibmon.sources import SimulatedEsp32

    sim = SimulatedEsp32(link="can", can_channel="cli-test")
    sim.start()
    try:
        time.sleep(1.0)
        assert edge.main(["--can", "virtual:cli-test", "--mancal", "2", "--show"]) == 0
        out = capsys.readouterr().out
        assert "mancais encontrados: 1" in out and '"n_window": 2048' in out
    finally:
        sim.stop()
        sim.join(2)


def test_dbc_matches_decoder():
    cantools = pytest.importorskip("cantools")
    from pathlib import Path

    db = cantools.database.load_file(Path(__file__).parents[2] / "docs" / "vibration.dbc")
    data = struct.pack("<BBHHbB", 2, 0x09, 5230, 295, -3, 42)
    for msg_id in (0x300, 0x301):
        d = db.decode_message(msg_id, data, decode_choices=False)
        st = decode_status(data)
        assert d["State"] == st.state and d["TripOutput"] == 1 and d["Latched"] == 1
        assert d["RmsOverall"] == pytest.approx(st.overall_rms_g)
        assert d["DomFreq"] == pytest.approx(st.dom_hz)
        assert d["BaselineDelta"] == st.base_delta_db
        assert d["Kurtosis"] == pytest.approx(st.kurtosis)
