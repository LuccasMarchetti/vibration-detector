# Rede CAN

O ESP32 tem um controlador CAN embutido (TWAI, CAN 2.0 clássica). Falta só o **transceiver**, que
converte os níveis lógicos de 3,3 V para o par diferencial CANH/CANL.

## Transceiver: o mesmo do controlador do brushless (TJA1051, módulo WCMCU-1051)

A rede é compartilhada com o `brushlessDCController` (branches `general_refactor` / `hardware`), que usa o
**TJA1051** no módulo **WCMCU-1051** (Usinainfo 5448, 21 × 14,5 mm). Use o **mesmo módulo** no nó de
vibração: a rede fica uniforme e as peças de reposição são as mesmas.

| | TJA1051 (WCMCU-1051) — **recomendado** | SN65HVD230 (módulo “VP230”) | MCP2515 + TJA1050 (módulo azul) |
|---|---|---|---|
| Alimentação | **VCC = 5 V**, **VIO = 3,3 V** (lógica do ESP32) | 3,3 V | 5 V |
| Liga direto no ESP32? | sim, com VIO no 3V3 (S = GND) | sim | **não serve**: controlador externo via SPI; o ESP32 já tem TWAI |
| Terminação no módulo | **não tem** | geralmente tem 120 Ω (confira) | — |
| No Brasil | Usinainfo | Usinainfo, MakerHero, Eletrogate, Mercado Livre | — |

Ligação do WCMCU-1051, igual à do controlador do brushless:
- **VCC = 5 V**: pino 5V/VIN do DevKit, que vem da USB ou da fonte;
- **VIO = 3V3**; **S = GND** (modo normal);
- **TXD ← GPIO21**, **RXD → GPIO22**, com um **resistor de 1 kΩ em série no RXD**. A documentação do
  brushless recomenda isso como proteção, caso o VIO fique em 5 V por engano: **o ESP32 não tolera 5 V**.

O SN65HVD230 também funciona na mesma rede; transceivers de 3,3 V e de 5 V convivem no mesmo
barramento. Ele é uma alternativa se não houver 5 V na caixa do ESP32.

## Fiação da rede

```
 [ponte USB-CAN]══════[nó do motor]══════════[nó de vibração]
   120 Ω                                          120 Ω
   (CANH/CANL em par trançado + GND comum; derivações curtas, < 30 cm)
```

- **Topologia em barramento** (linha), não em estrela.
- **Um resistor de 120 Ω em cada uma das duas pontas** da linha, e só nelas. Com tudo desligado, a
  resistência medida entre CANH e CANL deve dar ~60 Ω.
- O WCMCU-1051 **não tem** resistor de terminação: as placas do brushless têm 120 Ω com jumper (JP1).
  Se o nó de vibração ficar numa ponta da rede, ponha 120 Ω entre CANH e CANL nele e **abra o JP1** da
  placa que deixou de ser ponta. Se usar SN65HVD230, confira se o módulo já tem o resistor.
- Use par trançado para CANH/CANL; um par de cabo de rede serve bem. Leve também o **GND** entre os nós.
- **Mesma taxa em todos os nós e na ponte.** 500 kbit/s, o mesmo do controlador do brushless (`CAN_BITRATE`).

## IDs usados pela vibração

CAN 2.0A (11 bits). Base configurável no menuconfig (`VIB_CAN_BASE_ID`, padrão **0x300**). Quanto menor
o ID, maior a prioridade.

| ID | Direção | Conteúdo |
|----|---------|----------|
| **0x300** | ESP32 → todos | **STATUS do mancal 1** (8 bytes, abaixo). 10 Hz e na hora em que o estado muda |
| **0x301** | ESP32 → todos | **STATUS do mancal 2** |
| 0x30C | ESP32 → PC | STREAM: resultados da FFT no ESP32 (METRICS), STATUS de diagnóstico, respostas |
| 0x30D | PC → ESP32 | comandos (configuração, baseline, rearme, snapshot...) |
| 0x30E | ESP32 → PC | SPECTRUM: **espectro completo calculado no ESP32** (3 eixos, 512 raias), ~1×/s por mancal |
| 0x30F | ESP32 → PC | BULK: snapshots de 2048 amostras brutas, **sob demanda** (prioridade mais baixa da faixa) |

O STREAM, o SPECTRUM e o BULK carregam os mesmos pacotes da USB, quebrados em pedaços de 8 bytes, então o
software do PC é o mesmo.

### Espectro (0x30E)

O ESP32 já faz a FFT de cada mancal ~6,5 vezes por segundo para os alarmes. Uma vez por segundo, ele
envia o espectro de amplitude dos 3 eixos dessa mesma FFT:
- **conteúdo:** 512 raias de 0 a ~3,3 kHz, ou seja ~6,5 Hz por raia, com janela de 2048 amostras a 6660 Hz;
- **escala:** dB com passo de 0,5 dB, de −104 a +23,5 dB re 1 g;
- **redução:** ao juntar duas raias da FFT numa, fica o **maior** valor, para nenhum pico sumir;
- **tamanho:** ~1,6 KB, ou ~200 frames por espectro;
- **ritmo:** os dois mancais saem defasados em meio segundo.

Opções no menuconfig: `VIB_CAN_SPECTRUM_PERIOD_MS` (período) e `VIB_CAN_SPECTRUM_DECIM`. Com `DECIM = 1`
são 1024 raias de 3,3 Hz, e a ocupação de rede do espectro dobra. A descrição para ferramentas (SavvyCAN, cantools, Vector) está em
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

### Convivência com o controlador do brushless

O `brushlessDCController` (branches `general_refactor`, `general_refactor-ai-context` e `hardware`) já
define o protocolo CAN dele (`docs/obsidian/specs/Protocolo CAN.md`): 500 kbit/s e IDs **0x100–0x142**
(`CAN_ID_BASE` 0x100: emergência 0x100, heartbeats 0x110/0x111, comandos e respostas de texto
0x120/0x121, log 0x130, telemetria 0x140–0x142). A vibração usa **0x300–0x30F**: **não há colisão**, e os
frames do motor têm prioridade maior (IDs menores).

| Faixa | Quem usa |
|-------|----------|
| 0x100–0x142 | controlador do brushless e a ponte dele |
| **0x300–0x30F** | **vibração (este projeto)** |

**Parada do motor por vibração pela rede:** hoje o controlador do brushless não lê os IDs da vibração.
Para ele parar sozinho com um alarme, bastaria tratar 0x300/0x301 no despacho por ID do `CanLink`
(estado = byte 0; 2 = PARADA). Seria o mesmo tratamento do frame de emergência, que ele já tem.
Alternativa sem mexer no controlador: a saída física de parada do ESP32 (GPIO26) ligada à entrada de
habilitação do inversor.

> Não use o ID de emergência do brushless (0x100) a partir do nó de vibração: dois nós transmitindo o
> mesmo ID com dados diferentes ao mesmo tempo causam erro de bit no barramento.

O driver TWAI do controlador do brushless já trata os dois pontos delicados do ESP-IDF 6, e este
firmware faz igual:
- **frames em voo:** o `twai_node_transmit()` guarda o ponteiro do frame, então a transmissão usa um
  pool de *slots* liberados no `on_tx_done`;
- **retransmissão:** `fail_retry_cnt = -1`, porque no ESP32 clássico qualquer valor finito vira
  single-shot.

## Quanto da rede a vibração ocupa (500 kbit/s)

Um frame de 8 bytes tem ~110–135 bits. A 500 kbit/s cabem ~3700–4500 frames/s, ou **~30 kB/s de dados
com a rede 100 % ocupada**. Os dois sensores geram ~80 kB/s de amostras brutas: por isso as amostras
contínuas vão só pela USB, e pela CAN vão os resultados e snapshots.

| Tráfego | Frames/s | Ocupação |
|---------|----------|----------|
| STATUS dos 2 mancais (10 Hz) | 20 | 0,5 % |
| resultados da FFT (1 de cada 2, `VIB_CAN_METRICS_DIV`) | ~110 | ~3 % |
| diagnóstico (1 Hz) | 14 | 0,4 % |
| espectro completo dos 2 mancais (512 raias, 1×/s cada) | ~400 | ~10 % |
| **total, sempre** | **~545** | **~14 %** |
| snapshot de 2048 amostras brutas, só quando pedido (~1540 frames) | até 1000, por ~1,5 s | até ~25 % enquanto dura |

Sobram ~85 % da rede para o motor, que tem prioridade maior (IDs menores). Os snapshots saem pelo botão
**Snapshot (sinal bruto)** da GUI ou, se quiser automático, com `--snapshot-period S`.

### E se subir para 1 Mbit/s?

Dá: o ESP32, o TJA1051 e o controlador do brushless (`CAN_BITRATE`) suportam. Mas **todos os nós e a
ponte** precisam mudar juntos, e o comprimento total do cabo cai para ~25–40 m. A capacidade dobra para
~60 kB/s, o que **ainda não cabe** os ~80 kB/s de amostras brutas dos dois sensores. Com o espectro vindo
pronto do ESP32, 500 kbit/s sobra.

## Ponte USB-CAN no PC

### A ponte do brushless (`bridge/`)

A ponte do controlador do brushless é um ESP32 com TJA1051 e firmware próprio. Ela é um **console de
texto**: cada linha digitada na USB vira comando para o controlador, e as respostas, logs e telemetria
dele voltam como texto. Ela **não repassa frames CAN brutos** para o PC, então o `vibmon` não consegue
usá-la como está. Os frames da vibração (0x300–0x30F) chegam até ela, mas são ignorados.

Para usar uma única ponte para os dois projetos, há duas opções:
1. **Modo “slcan” na ponte do brushless** (recomendado): um comando local, por exemplo `!slcan`, que passa
   a ponte para o protocolo slcan/Lawicel. Esse protocolo é texto simples, suportado pelo python-can, pelo
   SavvyCAN e pelo Linux (`slcand`). Aí o `vibmon` usa `--can slcan:COM5`, e as ferramentas de CAN em geral
   também passam a enxergar a rede.
2. **Repassar só os frames da vibração** num formato próprio pela USB da ponte. Dá menos trabalho na
   ponte, mas exige um leitor específico no `vibmon`.

Enquanto isso, o `vibmon` funciona com uma ponte USB-CAN comum ou com o ESP32 de vibração direto na USB.

### Pontes comuns suportadas

O `vibmon` usa o **python-can**, que suporta a maioria das pontes. No Linux com SocketCAN (`can0`), vários
programas podem usar a rede ao mesmo tempo.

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

Pela CAN, a GUI mostra os indicadores e o **espectro calculados pelo ESP32**, atualizados
continuamente. O sinal no tempo aparece quando você pede um snapshot. **Para gravar baseline e dados
brutos contínuos, ligue o ESP32 na USB.**
