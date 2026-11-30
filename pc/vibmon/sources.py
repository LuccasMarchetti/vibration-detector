"""Fontes de dados: portas seriais reais (uma thread por porta) e simulador."""
from __future__ import annotations

import logging
import queue
import threading
import time
from typing import Callable

import numpy as np

from .protocol import (COMMAND_TYPES, PKT_ACK, PKT_CONFIG, PKT_DATA, PKT_METRICS, PKT_SPECTRUM, PKT_STATUS, STATUS,
                       Packet, StreamParser, encode_packet)
from .sensors import SensorInfo, by_name

log = logging.getLogger(__name__)

PacketCallback = Callable[[Packet, str], None]


class SerialSource(threading.Thread):
    """Le uma porta serial em thread dedicada. pyserial libera o GIL durante
    a leitura, entao duas portas a 921600 bps rodam em paralelo sem gargalo."""

    def __init__(self, port: str, baud: int, on_packet: PacketCallback):
        super().__init__(daemon=True, name=f"serial-{port}")
        self.port = port
        self.baud = baud
        self.on_packet = on_packet
        self.parser = StreamParser()
        self.error: str | None = None
        self._stop = threading.Event()
        self._ser = None
        self._wlock = threading.Lock()

    def stop(self) -> None:
        self._stop.set()

    def send(self, data: bytes) -> bool:
        """Envia um comando ao ESP32 (pode ser chamado de outra thread)."""
        with self._wlock:
            if self._ser is None:
                return False
            self._ser.write(data)
            return True

    def run(self) -> None:
        import serial  # pyserial

        while not self._stop.is_set():
            try:
                with serial.serial_for_url(self.port, self.baud, timeout=0.05) as ser:
                    # Evita reset do ESP32 ao abrir a porta (DTR/RTS ligados ao EN/IO0)
                    ser.dtr = False
                    ser.rts = False
                    ser.reset_input_buffer()
                    self._ser = ser
                    self.error = None
                    log.info("porta %s aberta @ %d bps", self.port, self.baud)
                    while not self._stop.is_set():
                        data = ser.read(max(1, min(ser.in_waiting, 65536)))
                        if data:
                            for pkt in self.parser.feed(data):
                                self.on_packet(pkt, self.port)
            except Exception as exc:  # porta desconectada, permissao, etc.
                self._ser = None
                self.error = str(exc)
                log.warning("porta %s: %s — tentando reconectar", self.port, exc)
                self._stop.wait(1.0)


class SimulatedSource(threading.Thread):
    """Gera o MESMO fluxo de bytes do firmware (com CRC) para testar tudo sem hardware.

    Mancal 1: desbalanceamento leve (1x rotacao) + ruido.
    Mancal 2: 1x e 2x mais fortes + impactos periodicos de rolamento (BPFO),
              o que eleva a curtose — bom para ver os indicadores reagirem.

    sensor: emula a taxa e a banda do sensor (LSM6DS3, BMI160, ICM-20948).
            Componentes acima da banda sao atenuados como um filtro de 1a ordem.
    fault_after_s: apos esse tempo surge um defeito novo (tom em 3,2x rotacao +
            ressonancia), para testar a comparacao com a baseline.
    edge:   emula tambem a analise local do ESP32 (FFT/alarmes) rodando o
            MESMO codigo C do firmware (edge_core.c) via edge_native. Precisa de
            um compilador C; sem ele o simulador funciona sem essa parte.
    """

    def __init__(self, node_id: int, on_packet: PacketCallback, *, rpm: float = 1770.0,
                 sensor: str = "LSM6DS3", block: int = 512, full_scale_g: int = 8,
                 corrupt_every: int = 0, seed: int | None = None, fault_after_s: float = 0.0,
                 edge: bool = True):
        super().__init__(daemon=True, name=f"sim-{node_id}")
        self.node_id = node_id
        self.on_packet = on_packet
        self.rpm = rpm
        self.sensor: SensorInfo = by_name(sensor)
        self.fs = float(self.sensor.odr_hz)
        self.fault_after_s = fault_after_s
        self.block = block
        self.fs_g = full_scale_g
        self.corrupt_every = corrupt_every
        self.port = f"SIM{node_id}"
        self.parser = StreamParser()
        self._rng = np.random.default_rng(seed if seed is not None else node_id)
        self._stop = threading.Event()
        self._replies: queue.Queue[bytes] = queue.Queue()
        self._cmd_parser = StreamParser(accept=COMMAND_TYPES)
        self.edge = None
        if edge:
            from . import edge_native

            if edge_native.available():
                self.edge = _VirtualEdge(node_id, self.fs, full_scale_g)
            else:
                log.info("simulador sem analise local: %s", edge_native.error())

    def stop(self) -> None:
        self._stop.set()

    def send(self, data: bytes) -> bool:
        """Recebe comandos como o ESP32 real (ver _VirtualEdge.command)."""
        if self.edge is None:
            return False
        for pkt in self._cmd_parser.feed(data):
            reply = self.edge.command(pkt)
            if reply:
                self._replies.put(reply)
        return True

    def _gain(self, f: float) -> float:
        """Atenuacao de 1a ordem acima da banda do sensor."""
        return 1.0 / np.sqrt(1.0 + (f / self.sensor.bandwidth_hz) ** 2)

    def make_block(self, first: int) -> np.ndarray:
        n = self.block
        t = (first + np.arange(n)) / self.fs
        f1 = self.rpm / 60.0
        g = self._gain
        rng = self._rng
        if self.node_id == 1:
            a1, a2, imp = 0.05, 0.01, 0.0
        else:
            a1, a2, imp = 0.12, 0.06, 0.8
        x = a1 * np.sin(2 * np.pi * f1 * t) + a2 * g(2 * f1) * np.sin(2 * np.pi * 2 * f1 * t + 0.3)
        y = 0.8 * a1 * np.cos(2 * np.pi * f1 * t) + 0.02 * g(120) * np.sin(2 * np.pi * 120 * t)
        z = 0.3 * a1 * np.sin(2 * np.pi * f1 * t) + 1.0  # gravidade no eixo Z
        if imp:
            bpfo = 3.58 * f1  # frequencia de defeito na pista externa (exemplo)
            f_res = min(2800.0, 0.8 * self.sensor.bandwidth_hz)  # ressonancia visivel pelo sensor
            phase = (t * bpfo) % 1.0
            ring = imp * g(f_res) * np.exp(-phase * 60) * np.sin(2 * np.pi * f_res * t)
            x, y = x + ring, y + 0.5 * ring
        if self.fault_after_s and t[0] >= self.fault_after_s:
            ff = 3.2 * f1
            x = x + 0.04 * g(ff) * np.sin(2 * np.pi * ff * t)
            y = y + 0.03 * g(ff) * np.sin(2 * np.pi * ff * t + 1.0)
        sig = np.stack([x, y, z], axis=1) + rng.normal(0, 0.01, (n, 3))
        counts = np.clip(np.round(sig * 32768.0 / self.fs_g), -32768, 32767).astype("<i2")
        return counts

    def run(self) -> None:
        first, seq = 0, 0
        t0 = time.monotonic()
        next_status = t0
        while not self._stop.is_set():
            counts = self.make_block(first)
            ts = int((time.monotonic() - t0) * 1e6)
            data = encode_packet(PKT_DATA, self.node_id, counts.tobytes(), seq=seq, timestamp_us=ts,
                                 first_sample=first, full_scale_g=self.fs_g, odr_hz=int(self.fs),
                                 sensor_type=self.sensor.code)
            seq += 1
            first += self.block
            if self.corrupt_every and seq % self.corrupt_every == 0:
                data = data[:40] + bytes([data[40] ^ 0xFF]) + data[41:]
            if time.monotonic() >= next_status:
                chip_id = {1: 0x69, 2: 0x6A, 3: 0xD1, 4: 0xEA}[self.sensor.code]
                st = STATUS.pack(0, 0, seq, ts // 1000, self.block, self.block * 3, chip_id,
                                 self.sensor.code, self.sensor.bandwidth_hz)
                data += encode_packet(PKT_STATUS, self.node_id, st, seq=seq, timestamp_us=ts,
                                      full_scale_g=self.fs_g, odr_hz=int(self.fs),
                                      sensor_type=self.sensor.code)
                seq += 1
                next_status += 1.0
            if self.edge is not None:
                data += self.edge.feed(counts, ts)
            while not self._replies.empty():
                data += self._replies.get_nowait()
            for pkt in self.parser.feed(data):
                self.on_packet(pkt, self.port)
            # mantem o ritmo de tempo real
            target = t0 + first / self.fs
            self._stop.wait(max(0.0, target - time.monotonic()))


class _VirtualEdge:
    """Imita edge_monitor.c: janela deslizante (passo N/2), edge_core_analyze()
    em C e tratamento de comandos com as mesmas respostas do firmware."""

    def __init__(self, node_id: int, fs: float, full_scale_g: int):
        from . import edge_native

        self.native = edge_native
        self.node_id = node_id
        self.fs = fs
        self.gpl = full_scale_g / 32768.0
        self.cfg = edge_native.default_config()
        self.base: bytes | None = None
        self.n_bands = 0
        self._make()
        self._buf = np.zeros((0, 3), dtype="<i2")
        self._since = 0
        self.total = 0            # amostras recebidas desde o inicio
        self.last = None          # ultimo resultado (bytes de vib_edge_metrics_t)
        self.spectrum_period = 0.0  # segundos (de sinal) entre espectros; 0 = nao gera
        self.spectrum_decim = 2
        self.spectrum_pkt = b""     # ultimo pacote SPECTRUM gerado (o chamador consome)
        self._next_spec = 0.0
        self.recent = np.zeros((0, 3), dtype="<i2")  # ultimas amostras, para snapshots

    def _make(self) -> None:
        n = int.from_bytes(self.cfg[2:4], "little")
        self.core = self.native.NativeEdge(n, self.cfg[4])
        self.n = n

    def feed(self, counts: np.ndarray, ts: int) -> bytes:
        self._buf = np.concatenate([self._buf, counts])[-self.n:]
        self.recent = np.concatenate([self.recent, counts])[-2048:]
        self.total += counts.shape[0]
        self._since += counts.shape[0]
        if not self.cfg[1] or self._buf.shape[0] < self.n or self._since < self.n // 2:
            return b""
        self._since = 0
        match = self.base is not None and self.base[1:4] == bytes([self.cfg[4]]) + self.cfg[2:4]
        t_sig = self.total / self.fs
        decim = self.spectrum_decim if self.spectrum_period and t_sig >= self._next_spec else 0
        m = bytearray(self.core.analyze(self._buf, self.gpl, self.fs, self.cfg, self.base if match else None,
                                        spectrum_decim=decim))
        if decim:  # mesmo pacote SPECTRUM do firmware (edge_monitor.c)
            import struct

            self._next_spec = t_sig + self.spectrum_period
            seq = int.from_bytes(m[0:4], "little")
            hdr = struct.pack("<IfHHBB2xff", seq, self.fs, self.n, (self.n // 2) // decim, decim, self.cfg[4],
                              -104.0, 0.5)
            self.spectrum_pkt = encode_packet(PKT_SPECTRUM, self.node_id, hdr + self.core.spectrum, odr_hz=0,
                                              sensor_type=0)
        if self.base is not None and not match:
            m[7] |= 0x10  # baseline de outra janela: ignorada
        outputs, state = self.cfg[6], m[6]
        if outputs & 0x02 and state == 2:
            m[7] |= 0x08  # saida de parada ativa
        self.last = bytes(m)
        return encode_packet(PKT_METRICS, self.node_id, bytes(m), timestamp_us=ts, odr_hz=0, sensor_type=0)

    def command(self, pkt: Packet) -> bytes | None:
        from .edge import BASELINE, CONFIG

        if pkt.node_id not in (0, self.node_id):
            return None
        cmd, pl, status = pkt.type, pkt.payload, 0
        if cmd == 0x81:
            if len(pl) != CONFIG.size:
                status = 1
            elif self.native.validate_config(pl) != 0:
                status = 2
            else:
                old = self.cfg
                self.cfg = bytes(pl)
                if old[2:5] != self.cfg[2:5]:
                    self._make()
                self.core.reset_alarm()
        elif cmd == 0x82:
            n_win = int.from_bytes(pl[2:4], "little") if len(pl) >= 4 else 0
            if len(pl) != BASELINE.size or pl[0] > 32 or pl[1] > 2 or n_win not in (1024, 2048):
                status = 1 if len(pl) != BASELINE.size else 2
            else:
                self.base, self.n_bands = bytes(pl), pl[0]
                self.core.reset_baseline()
        elif cmd == 0x83:
            self.base, self.n_bands = None, 0
        elif cmd == 0x84:
            self.core.reset_alarm()
        elif cmd == 0x85:
            return encode_packet(PKT_CONFIG, self.node_id, self.cfg + bytes([self.n_bands]), odr_hz=0, sensor_type=0)
        elif cmd == 0x86:
            status = 0 if pl[:1] in (b"\x01", b"\x02") else 5
        else:
            status = 3
        ack = bytes([cmd, status]) + pkt.seq.to_bytes(2, "little")
        return encode_packet(PKT_ACK, self.node_id, ack, odr_hz=0, sensor_type=0)


class SimulatedEsp32(threading.Thread):
    """Um ESP32 com os DOIS mancais, como no hardware final.

    link="usb": entrega os pacotes (DATA continuo, STATUS, METRICS, respostas) como
                uma porta serial faria.
    link="can": fala numa rede CAN virtual do python-can (canal can_channel), com
                os mesmos IDs, frames de STATUS, stream, bulk e snapshots do firmware.
    A analise local usa o mesmo codigo C do firmware (precisa de compilador C).
    """

    def __init__(self, on_packet: PacketCallback | None = None, *, link: str = "usb",
                 sensors: tuple[str, str] = ("lsm6ds3", "lsm6ds3"), rpm: float = 1770.0,
                 fault_after_s: float = 0.0, can_channel: str = "vib-sim", can_base: int = 0x300,
                 metrics_div: int = 2, edge: bool = True):
        super().__init__(daemon=True, name=f"sim-esp32-{link}")
        self.link = link
        self.on_packet = on_packet
        self.port = "SIM-ESP32" if link == "usb" else f"SIM-ESP32 (CAN {can_channel})"
        self.chs = [SimulatedSource(nid, None, rpm=rpm, sensor=s, edge=edge,
                                    fault_after_s=fault_after_s if nid == 1 else 0.0)
                    for nid, s in zip((1, 2), sensors)]
        self.parser = StreamParser()
        self.can_channel = can_channel
        self.base = can_base
        self.metrics_div = metrics_div
        self._stop = threading.Event()
        self._replies: queue.Queue[bytes] = queue.Queue()
        self._cmd_parser = StreamParser(accept=COMMAND_TYPES)
        if link == "can":  # como o firmware: espectro 1x/s por mancal so pela CAN,
            for c in self.chs:  # com os mancais defasados em meio periodo
                if c.edge is not None:
                    c.edge.spectrum_period = 1.0
                    c.edge._next_spec = 0.5 * (c.node_id - 1)

    def stop(self) -> None:
        self._stop.set()

    # ---- comandos (USB: chamado pelo hub; CAN: chegam pela rede)
    def send(self, data: bytes) -> bool:
        for pkt in self._cmd_parser.feed(data):
            self._command(pkt)
        return True

    def _command(self, pkt: Packet) -> None:
        if pkt.type == 0x87:  # SNAPSHOT
            self._snapshot_req.put(pkt)
            return
        targets = [c for c in self.chs if pkt.node_id in (0, c.node_id)]
        for i, c in enumerate(targets):
            if c.edge is None:
                continue
            reply = c.edge.command(pkt)
            if reply and (i == 0 or pkt.type not in (0x85,)):
                self._replies.put(reply)

    def _snapshot(self, pkt: Packet) -> list[bytes]:
        node = pkt.node_id or 1
        n = int.from_bytes(pkt.payload[:2], "little") if len(pkt.payload) >= 2 else 2048
        ch = next((c for c in self.chs if c.node_id == node), None)
        ok = ch is not None and ch.edge is not None and ch.edge.recent.shape[0] >= n and 0 < n <= 2048
        ack = encode_packet(PKT_ACK, node, bytes([0x87, 0 if ok else 5]) + pkt.seq.to_bytes(2, "little"),
                            odr_hz=0, sensor_type=0)
        if not ok:
            return [ack, b""]
        e = ch.edge
        data = encode_packet(PKT_DATA, node, e.recent[-n:].tobytes(), first_sample=e.total - n,
                             timestamp_us=int(e.total / ch.fs * 1e6), full_scale_g=ch.fs_g,
                             odr_hz=int(ch.fs), sensor_type=ch.sensor.code)
        return [ack, data]

    # ---- laco principal
    def run(self) -> None:
        self._snapshot_req: queue.Queue[Packet] = queue.Queue()
        bus = None
        if self.link == "can":
            import can

            bus = can.Bus(interface="virtual", channel=self.can_channel, receive_own_messages=False)
        bulk = b""
        spec = b""
        t0 = time.monotonic()
        first = {c.node_id: 0 for c in self.chs}
        count = {c.node_id: 0 for c in self.chs}
        next_hb = next_status = t0
        try:
            while not self._stop.is_set():
                now = time.monotonic()
                out = b""      # STREAM (eventos) / bytes da "USB"
                for c in self.chs:
                    while first[c.node_id] + c.block <= (now - t0) * c.fs:
                        counts = c.make_block(first[c.node_id])
                        ts = int((first[c.node_id] + c.block) / c.fs * 1e6)
                        if self.link == "usb":
                            out += encode_packet(PKT_DATA, c.node_id, counts.tobytes(), first_sample=first[c.node_id],
                                                 timestamp_us=ts, full_scale_g=c.fs_g, odr_hz=int(c.fs),
                                                 sensor_type=c.sensor.code)
                        if c.edge is not None:
                            m = c.edge.feed(counts, ts)
                            if c.edge.spectrum_pkt:
                                if not spec:  # cano livre (senao, como no firmware, descarta)
                                    spec = c.edge.spectrum_pkt
                                c.edge.spectrum_pkt = b""
                            if m:
                                count[c.node_id] += 1
                                if self.link == "usb" or count[c.node_id] % self.metrics_div == 0:
                                    out += m
                        first[c.node_id] += c.block
                if now >= next_hb:
                    for c in self.chs:
                        chip = {1: 0x69, 2: 0x6A, 3: 0xD1, 4: 0xEA}[c.sensor.code]
                        st = STATUS.pack(0, 0, 0, int((now - t0) * 1000), c.block, c.block * 3, chip,
                                         c.sensor.code, c.sensor.bandwidth_hz)
                        out += encode_packet(PKT_STATUS, c.node_id, st, full_scale_g=c.fs_g, odr_hz=int(c.fs),
                                             sensor_type=c.sensor.code)
                    next_hb = now + 1.0
                if bus is not None:  # comandos pela rede
                    while (msg := bus.recv(timeout=0)) is not None:
                        if msg.arbitration_id == self.base + 0xD:
                            self.send(bytes(msg.data))
                while not self._snapshot_req.empty():
                    req = self._snapshot_req.get_nowait()
                    if bulk:  # ainda enviando o anterior: como o firmware, responde "indisponivel"
                        out += encode_packet(PKT_ACK, req.node_id or 1,
                                             bytes([0x87, 5]) + req.seq.to_bytes(2, "little"), odr_hz=0, sensor_type=0)
                        continue
                    ack, data = self._snapshot(req)
                    out += ack
                    if self.link == "can":
                        bulk = data
                    else:
                        out += data
                while not self._replies.empty():
                    out += self._replies.get_nowait()

                if bus is None:
                    for pkt in self.parser.feed(out):
                        self.on_packet(pkt, self.port)
                else:
                    import can

                    send = lambda cid, d: bus.send(can.Message(arbitration_id=cid, data=d,  # noqa: E731
                                                               is_extended_id=False))
                    if now >= next_status:
                        from .canbus import encode_status
                        from .edge import EdgeMetrics

                        for c in self.chs:
                            last = c.edge.last if c.edge is not None else None
                            send(self.base + c.node_id - 1,
                                 encode_status(EdgeMetrics.from_bytes(last) if last else None))
                        next_status = now + 0.1
                    for i in range(0, len(out), 8):
                        send(self.base + 0xC, out[i:i + 8])
                    budget = 40  # ~1000 frames/s: espectro primeiro, snapshot com o resto
                    while budget and spec:
                        send(self.base + 0xE, spec[:8])
                        spec = spec[8:]
                        budget -= 1
                    while budget and bulk:
                        send(self.base + 0xF, bulk[:8])
                        bulk = bulk[8:]
                        budget -= 1
                self._stop.wait(0.04)
        finally:
            if bus is not None:
                bus.shutdown()
