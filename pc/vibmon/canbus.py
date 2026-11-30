"""Rede CAN: IDs, frame de STATUS e fonte de dados via python-can.

Espelho da secao "rede CAN" de firmware/components/vib_protocol/include/vib_protocol.h.

    base + 0x0 / 0x1   STATUS dos mancais 1 e 2 (8 bytes, ver decode_status)
    base + 0xC         STREAM ESP32 -> PC: bytes do protocolo (METRICS, STATUS, ACK, CONFIG)
    base + 0xD         STREAM PC -> ESP32: bytes de comandos
    base + 0xE         SPECTRUM ESP32 -> PC: espectro completo calculado no ESP32 (~1x/s por mancal)
    base + 0xF         BULK   ESP32 -> PC: pacotes DATA de snapshots (sob demanda)

Pela CAN nao ha amostras brutas continuas (nao cabem na rede). O ESP32 ja faz a
FFT e manda o ESPECTRO pronto; amostras brutas so em "snapshots" de 2048 amostras,
quando pedidos (para ver o sinal no tempo).

Qualquer ponte USB-CAN suportada pelo python-can serve. Exemplos de --can:
    slcan:COM5             CANable / adaptadores "slcan" (Windows/Linux/macOS)
    slcan:/dev/ttyACM0
    gs_usb:0               candleLight / CANable com firmware candleLight
    socketcan:can0         Linux com SocketCAN (candleLight, PEAK, ...)
    pcan:PCAN_USBBUS1      PEAK PCAN-USB
    seeedstudio:COM5       "USB-CAN Analyzer" (CH340) barato
    virtual:vib            rede de teste dentro do proprio PC (simulador)
"""
from __future__ import annotations

import logging
import struct
import threading
import time
from dataclasses import dataclass
from typing import Callable

from .protocol import Packet, StreamParser

log = logging.getLogger(__name__)

DEFAULT_BASE = 0x300
DEFAULT_BITRATE = 500_000
STATUS_OFS, STREAM_TX_OFS, STREAM_RX_OFS, SPECTRUM_OFS, BULK_TX_OFS = 0x0, 0xC, 0xD, 0xE, 0xF
SNAPSHOT_SAMPLES = 2048
CMD_SNAPSHOT = 0x87

STATE_TEXT = {0: "OK", 1: "ALERTA", 2: "PARADA", 3: "FALHA"}


@dataclass
class CanStatus:
    """Frame STATUS de um mancal (o que outros nos da rede, ex. o driver do motor, leem)."""
    state: int
    flags: int
    overall_rms_g: float
    dom_hz: float
    base_delta_db: int
    kurtosis: float
    rx_time: float = 0.0

    @property
    def state_text(self) -> str:
        return STATE_TEXT.get(self.state, "?")

    @property
    def trip_output_active(self) -> bool:
        return bool(self.flags & 0x08)


def decode_status(data: bytes) -> CanStatus:
    state, flags, rms, f, db, k = struct.unpack("<BBHHbB", bytes(data[:8]))
    return CanStatus(state, flags, rms / 10000.0, f / 10.0, db, k / 10.0, time.monotonic())


def encode_status(m) -> bytes:
    """Espelho de vib_can_status_pack() (m = edge.EdgeMetrics ou None)."""
    if m is None:
        return bytes([3, 0, 0, 0, 0, 0, 0, 0])
    ax = max(range(3), key=lambda a: m.dom_amp[a])
    sat = lambda v: max(0, min(65535, int(v + 0.5)))  # noqa: E731
    db = max(-128, min(127, int(m.base_delta_db + (0.5 if m.base_delta_db >= 0 else -0.5))))
    flags = (m.latched | m.has_baseline << 1 | m.silenced << 2 | m.trip_output_active << 3
             | m.base_mismatch << 4)
    return struct.pack("<BBHHbB", m.state, flags, sat(m.overall_rms * 10000), sat(m.dom_hz[ax] * 10), db,
                       min(255, sat(max(m.kurtosis) * 10)))


def parse_spec(spec: str) -> tuple[str, str]:
    """'slcan:COM5' -> ('slcan', 'COM5')."""
    if ":" not in spec:
        raise ValueError(f"use INTERFACE:CANAL, ex. slcan:COM5 ou socketcan:can0 (recebido {spec!r})")
    iface, chan = spec.split(":", 1)
    return iface.strip(), chan.strip()


class CanSource(threading.Thread):
    """Le a rede CAN numa thread e entrega os pacotes do ESP32 como uma porta serial faria.

    on_packet(pkt, port) recebe METRICS/STATUS/ACK/CONFIG (STREAM) e DATA (snapshots).
    on_status(node_id, CanStatus) recebe os frames de STATUS de 8 bytes.
    snapshot_period: a cada quantos segundos pedir um snapshot (alterna os mancais); 0 = so sob demanda.
    """

    contiguous_limit = SNAPSHOT_SAMPLES  # maior janela FFT continua disponivel

    def __init__(self, spec: str, on_packet: Callable[[Packet, str], None],
                 on_status: Callable[[int, CanStatus], None] | None = None, *, bitrate: int = DEFAULT_BITRATE,
                 base: int = DEFAULT_BASE, snapshot_period: float = 0.0, nodes: tuple[int, ...] = (1, 2)):
        super().__init__(daemon=True, name=f"can-{spec}")
        self.spec = spec
        self.interface, self.channel = parse_spec(spec)
        self.port = f"CAN {spec}"
        self.on_packet = on_packet
        self.on_status = on_status
        self.bitrate = bitrate
        self.base = base
        self.snapshot_period = snapshot_period
        self.nodes = nodes
        self.parser = StreamParser()       # STREAM (eventos)
        self.spectrum_parser = StreamParser()  # SPECTRUM
        self.bulk_parser = StreamParser()  # BULK (snapshots)
        self.error: str | None = None
        self.frames_rx = 0
        self._snap_pending = 0.0  # instante do pedido de snapshot ainda sem resposta
        self._bus = None
        self._wlock = threading.Lock()
        self._stop = threading.Event()

    def stop(self) -> None:
        self._stop.set()

    def _open(self):
        import can

        kw = {"interface": self.interface, "channel": self.channel}
        if self.interface not in ("virtual", "socketcan"):
            kw["bitrate"] = self.bitrate
        bus = can.Bus(**kw)
        try:
            bus.set_filters([{"can_id": self.base, "can_mask": 0x7F0, "extended": False}])
        except Exception:  # algumas pontes nao filtram: filtramos aqui mesmo
            pass
        return bus

    def send(self, data: bytes) -> bool:
        """Envia um comando (bytes do protocolo) pelo STREAM PC -> ESP32."""
        import can

        with self._wlock:
            if self._bus is None:
                return False
            for i in range(0, len(data), 8):
                msg = can.Message(arbitration_id=self.base + STREAM_RX_OFS, data=data[i:i + 8],
                                  is_extended_id=False)
                self._bus.send(msg, timeout=0.2)
                if i and i % 128 == 0:
                    time.sleep(0.002)  # nao encher a fila de recepcao do ESP32
            return True

    def request_snapshot(self, node: int, n: int = SNAPSHOT_SAMPLES) -> bool:
        from .edge import command

        return self.send(command(CMD_SNAPSHOT, node, struct.pack("<H", n)))

    def run(self) -> None:
        while not self._stop.is_set():
            try:
                self._bus = self._open()
                self.error = None
                log.info("CAN %s aberta (%d bit/s, IDs 0x%03X..0x%03X)", self.spec, self.bitrate, self.base,
                         self.base + 0xF)
                next_snap, k = time.monotonic() + 1.0, 0
                self._snap_pending = 0.0
                while not self._stop.is_set():
                    msg = self._bus.recv(timeout=0.05)
                    if msg is not None and not msg.is_extended_id:
                        self._on_frame(msg.arbitration_id, bytes(msg.data))
                    now = time.monotonic()
                    # um snapshot por vez: o proximo so depois que o anterior chegou
                    # (ou depois de 6 s, se ele se perdeu), alternando os mancais
                    if self.snapshot_period and now >= next_snap and (
                            not self._snap_pending or now - self._snap_pending > 6.0):
                        self.request_snapshot(self.nodes[k % len(self.nodes)])
                        self._snap_pending = now
                        k += 1
                        next_snap = now + self.snapshot_period
            except Exception as exc:
                self.error = str(exc)
                log.warning("CAN %s: %s — tentando de novo", self.spec, exc)
                self._stop.wait(1.0)
            finally:
                with self._wlock:
                    if self._bus is not None:
                        try:
                            self._bus.shutdown()
                        except Exception:
                            pass
                    self._bus = None

    def _on_frame(self, can_id: int, data: bytes) -> None:
        ofs = can_id - self.base
        if not 0 <= ofs <= 0xF:
            return
        self.frames_rx += 1
        if ofs in (STATUS_OFS, STATUS_OFS + 1) and len(data) == 8:
            if self.on_status:
                self.on_status(ofs - STATUS_OFS + 1, decode_status(data))
        elif ofs == STREAM_TX_OFS:
            for pkt in self.parser.feed(data):
                self.on_packet(pkt, self.port)
        elif ofs == SPECTRUM_OFS:
            for pkt in self.spectrum_parser.feed(data):
                self.on_packet(pkt, self.port)
        elif ofs == BULK_TX_OFS:
            for pkt in self.bulk_parser.feed(data):
                self._snap_pending = 0.0
                self.on_packet(pkt, self.port)
