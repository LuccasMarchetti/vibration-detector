"""Hub de aquisicao: liga as fontes (portas seriais, rede CAN, simulador) aos
estados dos mancais e repassa os pacotes ao gravador.

Um ESP32 atende os DOIS mancais: a mesma porta (ou a CAN) traz pacotes com
node_id 1 e 2. O hub aprende em qual fonte esta cada mancal pelos pacotes."""
from __future__ import annotations

import logging
import threading
from typing import Callable

from .node import NodeState
from .protocol import Packet
from .sources import SerialSource, SimulatedEsp32, SimulatedSource

log = logging.getLogger(__name__)


class AcquisitionHub:
    def __init__(self, buffer_seconds: float = 60.0):
        self.nodes: dict[int, NodeState] = {1: NodeState(1, buffer_seconds), 2: NodeState(2, buffer_seconds)}
        self.node_port: dict[int, str] = {}  # mancal -> porta onde ele aparece
        self.sources: list = []
        self.packet_listeners: list[Callable[[Packet, str], None]] = []
        self.warnings: list[str] = []
        self._lock = threading.Lock()

    # chamado nas threads das fontes
    def _on_packet(self, pkt: Packet, port: str) -> None:
        node = self.nodes.get(pkt.node_id)
        if node is None:
            return
        with self._lock:
            known = self.node_port.get(pkt.node_id)
            if known != port:
                if known is not None:
                    msg = f"ATENCAO: {node.name} aparece em {known} e em {port} — dois ESP32 ligados aos mesmos mancais?"
                    self.warnings.append(msg)
                    log.warning(msg)
                else:
                    log.info("%s identificado em %s", node.name, port)
                self.node_port[pkt.node_id] = port
        node.stats.port = port
        node.snapshot_mode = port.startswith("CAN")
        node.on_packet(pkt)
        for cb in self.packet_listeners:
            cb(pkt, port)

    def add_serial(self, port: str, baud: int) -> None:
        self.sources.append(SerialSource(port, baud, self._on_packet))

    def add_simulated(self, node_id: int, **kw) -> None:
        """Um mancal simulado sozinho numa porta (usado nos testes)."""
        self.sources.append(SimulatedSource(node_id, self._on_packet, **kw))

    def add_simulated_esp32(self, link: str = "usb", **kw) -> None:
        """Um ESP32 simulado com os 2 mancais, pela "USB" ou por uma rede CAN virtual."""
        snapshot_period = kw.pop("snapshot_period", 0.0)
        if link == "can":
            self.sources.append(SimulatedEsp32(link="can", can_channel="vib-sim", **kw))
            self.add_can("virtual:vib-sim", snapshot_period=snapshot_period)
        else:
            self.sources.append(SimulatedEsp32(on_packet=self._on_packet, link="usb", **kw))

    def add_can(self, spec: str, bitrate: int = 500_000, base: int = 0x300, snapshot_period: float = 0.0) -> None:
        from .canbus import CanSource

        self.sources.append(CanSource(spec, self._on_packet, self._on_can_status, bitrate=bitrate, base=base,
                                      snapshot_period=snapshot_period))

    def _on_can_status(self, node_id: int, status) -> None:
        node = self.nodes.get(node_id)
        if node is not None:
            node.can_status = status

    @property
    def port_map(self) -> dict[str, list[int]]:
        """porta -> mancais vistos nela (para exibir)."""
        out: dict[str, list[int]] = {}
        for nid, port in sorted(self.node_port.items()):
            out.setdefault(port, []).append(nid)
        return out

    def start(self) -> None:
        for s in self.sources:
            s.start()

    def stop(self) -> None:
        for s in self.sources:
            s.stop()
        for s in self.sources:
            s.join(timeout=2)

    def send_command(self, node_id: int, data: bytes) -> bool:
        """Envia um comando (edge.command(...)) para a fonte onde o mancal node_id aparece."""
        port = self.node_port.get(node_id)
        for s in self.sources:
            if s.port == port and hasattr(s, "send"):
                return s.send(data)
        return False

    def request_snapshot(self, node_id: int) -> bool:
        """Pede um snapshot de amostras brutas (so faz sentido pela CAN)."""
        port = self.node_port.get(node_id)
        for s in self.sources:
            if s.port == port and hasattr(s, "request_snapshot"):
                return s.request_snapshot(node_id)
        return False

    def contiguous_limit(self, node_id: int) -> int | None:
        """Maior janela continua de amostras na fonte do mancal (CAN: tamanho do snapshot)."""
        port = self.node_port.get(node_id)
        for s in self.sources:
            if s.port == port:
                return getattr(s, "contiguous_limit", None)
        return None

    def refresh_crc_stats(self) -> None:
        for nid, port in self.node_port.items():
            for s in self.sources:
                if s.port == port and nid in self.nodes:
                    self.nodes[nid].stats.crc_errors = s.parser.crc_errors


def list_serial_ports() -> list[tuple[str, str]]:
    from serial.tools import list_ports

    return [(p.device, p.description) for p in list_ports.comports()]


def guess_esp32_ports() -> list[str]:
    """Portas com cara de ponte USB-Serial de ESP32 (CP210x, CH340, FTDI, USB JTAG)."""
    keys = ("cp210", "ch340", "ch910", "usb-serial", "usb serial", "uart", "ftdi", "jtag", "silicon labs", "wch")
    return [dev for dev, desc in list_serial_ports() if any(k in (desc or "").lower() for k in keys)
            or "ttyUSB" in dev or "ttyACM" in dev or "usbserial" in dev]
