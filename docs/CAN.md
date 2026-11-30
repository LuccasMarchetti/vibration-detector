# Rede CAN

O ESP32 tem um controlador CAN embutido (TWAI, CAN 2.0 clássica). Falta só o **transceiver**, que
converte os níveis lógicos de 3,3 V para o par diferencial CANH/CANL.

## Transceiver recomendado: SN65HVD230 (módulo “VP230”)

| | SN65HVD230 | TJA1051T/3 | MCP2515 + TJA1050 (módulo azul comum) |
|---|---|---|---|
| Alimentação | **3,3 V** (a mesma do ESP32) | 5 V, com pino VIO para lógica de 3,3 V | 5 V |
| Liga direto no ESP32? | **sim** | sim (VIO = 3,3 V), mas precisa de 5 V na placa | **não serve**: é um controlador CAN externo via SPI, desnecessário no ESP32 (que já tem TWAI); o TJA1050 é só 5 V |
| Taxa | até 1 Mbit/s | até 5 Mbit/s | — |
| No Brasil | **módulo pronto** na Usinainfo, MakerHero, Eletrogate e Mercado Livre (~R$ 10–30) | mais comum avulso (importado) | muito comum, mas não é o que você quer |

**Use o SN65HVD230.** Ele roda nos 3,3 V do ESP32, não precisa de conversor de nível e é o mais fácil
de achar já montado em módulo. Ponha o mesmo transceiver no nó do motor de passo/BLDC: assim a rede
inteira fica igual e mais fácil de diagnosticar.

Para ambientes com muito ruído, como perto de inversores de BLDC com cabos longos, uma opção é um
transceiver **isolado** (ISO1042, ADM3053), que corta laços de terra. Ele é importado e mais caro; use se
aparecerem erros na rede (o contador de erros do `candump`/SavvyCAN ajuda a ver).

## Fiação da rede

```
 [ponte USB-CAN]══════[nó do motor]══════════[nó de vibração]
   120 Ω                                          120 Ω
   (CANH/CANL em par trançado + GND comum; derivações curtas, < 30 cm)
```

- **Topologia em barramento** (linha), não em estrela.
- **Um resistor de 120 Ω em cada uma das duas pontas** da linha, e só nelas. Com tudo desligado, a
  resistência medida entre CANH e CANL deve dar ~60 Ω.
- Muitos módulos SN65HVD230 já vêm com um resistor de 120 Ω soldado. Com o módulo solto, meça entre
  CANH e CANL: se der ~120 Ω, ele tem. **Tire (dessolde) o resistor dos nós que não estão nas pontas.**
- Use par trançado para CANH/CANL; um par de cabo de rede serve bem. Leve também o **GND** entre os nós.
- **Mesma taxa em todos os nós e na ponte.** O padrão aqui é 500 kbit/s, o mesmo do `esp32_stepper`.

## IDs usados pela vibração

CAN 2.0A (11 bits). Base configurável no menuconfig (`VIB_CAN_BASE_ID`, padrão **0x300**). Quanto menor
o ID, maior a prioridade.

| ID | Direção | Conteúdo |
|----|---------|----------|
| **0x300** | ESP32 → todos | **STATUS do mancal 1** (8 bytes, abaixo). 10 Hz e na hora em que o estado muda |
| **0x301** | ESP32 → todos | **STATUS do mancal 2** |
| 0x30C | ESP32 → PC | STREAM: resultados da FFT no ESP32 (METRICS), STATUS de diagnóstico, respostas |
| 0x30D | PC → ESP32 | comandos (configuração, baseline, rearme, snapshot...) |
| 0x30F | ESP32 → PC | BULK: snapshots de 2048 amostras brutas (prioridade mais baixa da faixa) |

O STREAM e o BULK carregam os mesmos pacotes da USB, quebrados em pedaços de 8 bytes, então o software
do PC é o mesmo. A descrição para ferramentas (SavvyCAN, cantools, Vector) está em
[`vibration.dbc`](vibration.dbc).

### Frame de STATUS (0x300 / 0x301)

| Byte | Conteúdo | Escala |
|------|----------|--------|
| 0 | estado: 0 OK, 1 ALERTA, 2 PARADA, 3 FALHA (sensor ausente/sem dados) | — |
| 1 | flags: bit0 parada travada, bit1 tem baseline, bit2 buzzer silenciado, **bit3 saída de parada ativa**, bit4 baseline de outra janela | — |
| 2–3 | RMS global, uint16 | 0,1 mg por bit |
| 4–5 | frequência dominante, uint16 | 0,1 Hz por bit |
| 6 | maior desvio da baseline, int8 | dB |
| 7 | maior curtose entre os eixos, uint8 | 0,1 por bit |

### Integração com o driver do motor (`esp32_stepper`)

O driver do motor pode **ler o STATUS e parar sozinho**, sem fio de parada extra: basta tratar o ID
0x300/0x301. Por exemplo, no callback de recepção do `TwaiDriver`:

```cpp
// Parada por vibração: estado 2 (PARADA) em qualquer mancal.
// Opcional: tratar também a FALTA de frames (> 0,5 s) como falha do monitor.
if ((frame.id == 0x300 || frame.id == 0x301) && frame.length == 8) {
    const uint8_t state = frame.data[0];
    if (state == 2) {
        stepper.emergencyStop();   // função equivalente do seu driver
    }
}
```

Sugestão de faixas de ID para a rede toda, para não haver colisão (o `esp32_stepper` ainda não define IDs):

| Faixa | Uso sugerido |
|-------|--------------|
| 0x000–0x0FF | emergência / comandos de altíssima prioridade |
| 0x100–0x1FF | motor de passo / BLDC (comandos e telemetria) |
| **0x300–0x30F** | **vibração (este projeto)** |
| 0x700–0x7FF | diagnóstico / ponte |

#### Dois pontos de atenção no `TwaiDriver` do `esp32_stepper`

Encontrei estes dois pontos ao comparar com a API do ESP-IDF 6.1, que é a usada aqui:
1. **Recepção:** ele chama `twai_node_receive()`, que não existe no 6.1. A recepção é por callback
   (`on_rx_done` + `twai_node_receive_from_isr()`), como em `firmware/main/can_link.c` e nos exemplos
   oficiais do IDF.
2. **Transmissão:** o `twai_frame_t` e os dados são variáveis locais do laço da `txTaskWorker`. O
   `twai_node_transmit()` guarda o **ponteiro** do frame quando o hardware está ocupado; a documentação
   do IDF diz que frame e buffer devem continuar válidos até o fim da transmissão. Com a rede carregada,
   isso troca os dados dos frames. Veja a solução com um anel de *slots* em `can_link.c`. Além disso,
   o campo do tamanho é `header.dlc`, e não `dlc`.

## Quanto da rede a vibração ocupa (500 kbit/s)

Um frame de 8 bytes tem ~110–135 bits. A 500 kbit/s cabem ~3700–4500 frames/s, ou **~30 kB/s de dados
com a rede 100 % ocupada**. Os dois sensores geram ~80 kB/s de amostras brutas: por isso as amostras
contínuas vão só pela USB, e pela CAN vão os resultados e snapshots.

| Tráfego | Frames/s | Ocupação |
|---------|----------|----------|
| STATUS dos 2 mancais (10 Hz) | 20 | 0,5 % |
| resultados da FFT (1 de cada 2, `VIB_CAN_METRICS_DIV`) | ~110 | ~3 % |
| diagnóstico (1 Hz) | 14 | 0,4 % |
| **subtotal, sempre** | **~145** | **~4 %** |
| snapshot de 2048 amostras, enquanto dura (~2 s, `VIB_CAN_SNAPSHOT_FPS` = 800) | 800 | ~20 % |

Com o PC pedindo snapshots sem parar (padrão do `vibmon --can`, alternando os mancais), a vibração
ocupa ~25 % da rede. Sobram ~75 % para o motor, com prioridade maior (IDs menores). Para usar menos,
aumente `--snapshot-period` ou baixe `VIB_CAN_SNAPSHOT_FPS`.

## Ponte USB-CAN no PC

O `vibmon` usa o **python-can**, que suporta a maioria das pontes. A mesma ponte serve ao motor e à
vibração, desde que ambos os programas não abram a ponte ao mesmo tempo. No Linux com SocketCAN
(`can0`), vários programas podem usar a rede juntos.

| Ponte | Opção do vibmon | Observação |
|-------|-----------------|------------|
| CANable / clones com firmware **slcan** | `--can slcan:COM5` | aparece como porta serial; funciona em Windows/Linux/macOS |
| CANable com **candleLight**, DSD TECH SH-C30A | `--can gs_usb:0` (ou `socketcan:can0` no Linux) | no Windows precisa do driver libusbK (Zadig) |
| PEAK PCAN-USB | `--can pcan:PCAN_USBBUS1` | |
| “USB-CAN Analyzer” (CH340) | `--can seeedstudio:COM5` | o mais barato; protocolo próprio |

Exemplos:

```bash
python -m vibmon --can slcan:COM5
```

```bash
python -m vibmon --can socketcan:can0 --can-bitrate 500000
```

Teste sem hardware (rede CAN virtual dentro do PC, mesmo protocolo e mesmos IDs):

```bash
python -m vibmon --simulate --sim-link can
```

Pela CAN, a GUI mostra o sinal no tempo e a FFT a partir dos snapshots (2048 amostras, a cada ~2 s por
mancal). Os resultados calculados pelo ESP32 chegam continuamente. **Para gravar baseline e dados
contínuos, ligue o ESP32 na USB.**
