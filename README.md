# vibration-detector

Monitoramento de vibração em tempo real dos **dois mancais do motor do túnel de vento**.

- **Um ESP32** ligado por cabo a **dois acelerômetros**, um preso em cada mancal.
- Comunicação com o PC pela **USB** (dados brutos contínuos) e/ou pela **rede CAN** (resultados,
  alarmes e snapshots), na mesma rede do driver do motor de passo/BLDC.
- Sensores suportados com **detecção automática**: **LSM6DS3** (recomendado), **BMI160** e **ICM-20948**.
- Software no PC: leitura pela USB ou pela CAN, remoção de DC, **FFT**, **RMS / pico a pico / curtose**,
  gráficos em tempo real, **espectrograma**, gravação com anotação de rotação, **baseline espectral** do motor
  saudável com comparação ao vivo e **ganchos para alarmes**.
- **Alarme no próprio ESP32:** o ESP32 também faz a FFT e as regras de alarme, e aciona **buzzer** e uma
  **saída de parada do motor** sem depender do PC.

```
 Mancal 1: sensor ─cabo 8 vias (SPI + INT)─┐                ┌─ USB (2 Mbaud): dados brutos contínuos ──┐
                                           ├─► ESP32 ───────┤                                          ├─► PC: python -m vibmon
 Mancal 2: sensor ─cabo 8 vias (SPI + INT)─┘   FFT/alarmes  └─ CAN 500 kbit/s: resultados, alarmes, ───┘
                                               buzzer/parada     snapshots  (+ driver do motor na mesma rede)
```

### Sensores suportados

| Sensor | Taxa por eixo | Banda útil (−3 dB) | Fonte | Para que serve |
|--------|---------------|--------------------|-------|----------------|
| **LSM6DS3** | 6660 Hz | **3160 Hz** | ST AN4650, tab. 9 | desbalanceamento, desalinhamento, folga **e** frequências de rolamento |
| ICM-20948 | 4500 Hz | 1209 Hz | TDK DS-000189 v1.6, tab. 18 | até ~40× a rotação; rolamento só em baixa frequência |
| BMI160 | 1600 Hz | 684 Hz | Bosch DS rev 0.9, tab. 12 | 1×, 2×, 3× rotação (desbalanceamento, desalinhamento, folga) |
| LSM6DS3TR-C | 6660 Hz | ~1500 Hz (não conferida) | — | detectado como variante do LSM6DS3 |

O firmware lê o registrador de identificação do chip e configura tudo sozinho: taxa, filtro, FIFO e
interrupção. O sensor e a banda aparecem no painel de cada mancal na GUI, e a FFT marca com uma linha
pontilhada onde termina a banda útil de cada sensor. Acima dessa linha, as amplitudes não são confiáveis.

| Pasta | Conteúdo |
|-------|----------|
| [`docs/PINAGEM.md`](docs/PINAGEM.md) | **Hardware:** pinagem, cabo de 8 vias, **conectores**, dimensões do módulo, transceiver CAN |
| [`docs/CAN.md`](docs/CAN.md) | **Rede CAN:** transceiver, terminação, IDs, ocupação da rede, ponte USB-CAN, integração com o motor |
| [`docs/vibration.dbc`](docs/vibration.dbc) | frames CAN para ferramentas (SavvyCAN, cantools, Vector) |
| [`docs/PROTOCOLO.md`](docs/PROTOCOLO.md) | Formato dos pacotes (cabeçalho, timestamp, CRC), iguais na USB e na CAN |
| `firmware/` | Projeto **ESP-IDF v6** (C) |
| `pc/` | Aplicação Python (`vibmon`) + testes |
| `graphify-out/`, `CLAUDE.md` | Grafo de conhecimento do código para assistentes de IA (ver seção *graphify*) |

---

## Guia rápido

### 0. O que você precisa

- 1× ESP32 DevKitC (WROOM-32), 2× módulo de acelerômetro (LSM6DS3, ICM-20948 ou BMI160; use o **mesmo
  modelo** nos dois), 2 cabos de 8 vias com conector (JST-XH ou RJ45, ver [`docs/PINAGEM.md`](docs/PINAGEM.md)),
  1 cabo USB **de dados**.
- Para a rede CAN: 1× módulo transceiver **WCMCU-1051 (TJA1051)**, o mesmo do controlador do brushless
  (ver [`docs/CAN.md`](docs/CAN.md)).
- PC com Windows, Linux ou macOS e Python 3.10 ou mais novo.
- Monte a fiação conforme [`docs/PINAGEM.md`](docs/PINAGEM.md). O sensor ligado no **CS1 (GPIO5)** é o
  **Mancal 1** e o do **CS2 (GPIO32)** é o **Mancal 2**.

### 1. Instalar o ESP-IDF v6 (uma vez só)

Siga o guia oficial *Get Started* da Espressif para a versão **v6.x**
(<https://docs.espressif.com/projects/esp-idf/en/stable/esp32/get-started/>):

- **Windows:** use o instalador oficial (ESP-IDF Installation Manager) e abra o terminal “ESP-IDF” que ele cria.
- **Linux/macOS:**

```bash
git clone -b v6.1.1 --recursive https://github.com/espressif/esp-idf.git ~/esp/esp-idf
```

```bash
~/esp/esp-idf/install.sh esp32
```

Em **todo terminal novo** (Linux/macOS), ative o ambiente antes de usar o `idf.py`:

```bash
. ~/esp/esp-idf/export.sh
```

> Alternativa sem linha de comando: extensão **ESP-IDF** do VS Code (ela instala e compila pelos botões da barra inferior).

### 2. Compilar e gravar o firmware

```bash
cd firmware
```

```bash
idf.py set-target esp32
```

```bash
idf.py build
```

Conecte o ESP32 e grave (troque a porta: `COM3` no Windows, `/dev/ttyUSB0` no Linux,
`/dev/cu.usbserial-XXXX` no macOS):

```bash
idf.py -p COM3 flash
```

Os sensores não precisam ser escolhidos: o firmware detecta qual está em cada cabo. Se um dos dois não
responder, o outro continua funcionando, e o buzzer avisa.

> Se a gravação não começar, segure o botão **BOOT** da placa enquanto aparece `Connecting....`.
>
> `idf.py monitor` vai mostrar “lixo”: a USB transmite dados **binários**. Para ver os dados, use o `vibmon` (passo 4).

Configurações opcionais (pinos, clock SPI, modelo do sensor fixo em vez de automático, fundo de escala
±4/8/16 g, rede CAN: pinos, taxa e ID base; USB: baud rate e dados brutos):

```bash
idf.py menuconfig
```

Menu **Vibration Node (Mancal)**. Se mudar o baud rate, use o mesmo valor no `--baud` do `vibmon`.

### 3. Instalar o software do PC

```bash
cd pc
```

```bash
python -m venv .venv
```

Ative o ambiente virtual — Windows: `.venv\Scripts\activate` · Linux/macOS: `source .venv/bin/activate`. Depois:

```bash
pip install -r requirements.txt
```

### 4. Rodar

Teste **sem hardware** primeiro (dois mancais simulados; o Mancal 2 simula um defeito de rolamento):

```bash
python -m vibmon --simulate
```

O simulador também imita os outros sensores, inclusive taxa e banda de cada um, e pode fazer surgir um
defeito novo no Mancal 1 depois de N segundos. Assim dá para treinar a captura da baseline antes de ter
hardware:

```bash
python -m vibmon --simulate --sim-sensors bmi160,icm20948 --sim-fault-after 40
```

Simulação pela rede CAN (uma rede virtual dentro do PC, com os mesmos IDs e frames do firmware):

```bash
python -m vibmon --simulate --sim-link can
```

**Pela USB:** liste as portas e abra a do ESP32. Os dois mancais chegam pela mesma porta.

```bash
python -m vibmon --list-ports
```

```bash
python -m vibmon COM3
```

Sem argumentos, o `vibmon` tenta encontrar a porta sozinho (`python -m vibmon`).

**Pela CAN** (ponte USB-CAN; outras pontes em [`docs/CAN.md`](docs/CAN.md)):

```bash
python -m vibmon --can slcan:COM5
```

Pela CAN, o ESP32 manda os indicadores (RMS, curtose, frequência dominante, alarmes) e o **espectro
completo** que ele mesmo calcula: 3 eixos, 512 raias até 3,3 kHz, 1×/s por mancal. Isso ocupa ~14 % da
rede. O sinal no tempo aparece quando você clica em **Snapshot (sinal bruto)**. Os dados brutos
contínuos (~80 kB/s) não cabem na rede CAN, nem a 1 Mbit/s; para gravar baseline, use a USB.

**Na janela:**

| Elemento | Função |
|----------|--------|
| Gráficos superiores | Aceleração no tempo (X, Y, Z) de cada mancal — últimos 0,5 s |
| Aba **Espectro (FFT)** | Mancal 1 × Mancal 2, pico dominante marcado, baseline tracejada e linha da banda de cada sensor |
| Aba **Espectrograma** | “cascata” dos últimos 60 s (tempo × frequência, cor = dB): mostra picos que surgem ou que andam com a rotação |
| Painéis à direita | sensor detectado, RMS, pico a pico, curtose, frequência dominante por eixo, RMS global, desvio da baseline e diagnóstico do link |
| `Faixa de frequência` | zoom de 0–200 Hz até a banda toda, na FFT e no espectrograma |
| `Capturar baseline` / `Carregar baseline…` | ver “Baseline” abaixo |
| `Janela FFT` / tipo | 1024–8192 amostras; janela Hann, Hamming ou retangular |
| `Eixo` / `Unidade` | eixo mostrado na FFT; `g` ou `m/s²` |
| `● Gravar` | inicia/para a gravação da sessão em `pc/recordings/` |
| `RPM`, `vel. m/s`, observação, `Anotar` | registra a condição do túnel **durante** a gravação |

Sem interface gráfica (ex.: PC do laboratório via SSH), imprimindo as métricas a cada segundo e gravando por 60 s:

```bash
python -m vibmon COM3 --headless --record ensaio_1200rpm --duration 60
```

### 5. Baseline: comparar com o motor saudável

A baseline é a “assinatura” espectral do motor em bom estado, numa rotação fixa. Depois de carregada, a GUI
compara o sinal ao vivo com ela, banda a banda (bandas de 1/3 de oitava), e mostra no painel o **maior
aumento em dB** e onde ele está, por exemplo “Δ baseline: +7,3 dB em 2,50 kHz (eixo X)”. Uma banda que sobe
muito indica que algo novo apareceu no mancal.

**Capturar ao vivo:** com o motor saudável e a rotação estável, preencha rótulo e RPM e clique em
**Capturar baseline**. A GUI usa os N segundos seguintes (30 s por padrão), salva em `pc/baselines/` e já
carrega a baseline.

**A partir de uma gravação** (escolha um trecho de rotação estável com `--start`/`--end`, em segundos):

```bash
python -m vibmon.baseline recordings/20261123_143000_ensaio --label 1200rpm --rpm 1200 --start 10 --end 70
```

Para usar uma baseline ao abrir o programa:

```bash
python -m vibmon COM3 --baseline baselines/1200rpm.json
```

Regras importantes:
- **Uma baseline por rotação.** A assinatura muda com a velocidade do motor; carregue a da rotação atual.
- **Mesma fixação, mesmo sensor.** Se o sensor for trocado ou reposicionado, capture outra baseline.
- Ao carregar uma baseline, entra automaticamente um **alerta** para quando alguma banda ficar **6 dB acima**
  por 5 análises seguidas. O limite pode ser ajustado com a regra `baseline_db` em
  `config/thresholds.example.json`.
- A potência atual é suavizada por ~1 s antes da comparação. Uma única janela FFT oscila alguns dB por
  ruído, e isso geraria alarmes falsos. No simulador, o pior desvio sem defeito ficou em 2,5 dB.
- Bandas mais fracas que 1 mg RMS (−60 dB) são ignoradas, para o ruído de fundo do sensor não alarmar.

### 6. Alarme no ESP32 (FFT no próprio ESP32)

Cada ESP32 calcula, sozinho, a cada ~0,15 s (janela de 2048 amostras com 50 % de sobreposição):
RMS, pico a pico, curtose e frequência dominante por eixo, RMS global, RMS em até 4 bandas de frequência
e o desvio em relação à baseline. As regras de alarme decidem entre **OK**, **ALERTA** e **PARADA**:

| Estado | Buzzer (GPIO25) | Saída de parada (GPIO26) |
|--------|-----------------|--------------------------|
| ALERTA | bip curto a cada 2 s | — |
| PARADA | bipes contínuos | **aciona**, se `trip_output` estiver habilitado |
| sensor ausente ou parado | bip curto a cada 2 s | — |

O botão **BOOT** silencia o buzzer e **rearma** uma parada travada. Se a vibração continuar alta, a parada
volta. A configuração e a baseline ficam **gravadas no ESP32 (NVS)** e valem com o PC desligado ou o
programa fechado. Fiação em [`docs/PINAGEM.md`](docs/PINAGEM.md).

**Como configurar:** copie `pc/config/edge.example.json`, ajuste os limites (em g ou dB; 0 = regra
desligada) e envie pela barra **Alarme no ESP32** da GUI:

| Botão | O que faz |
|-------|-----------|
| `Enviar config…` | envia e grava o JSON para os dois mancais (pede confirmação se habilitar a parada do motor) |
| `Enviar baseline` | envia a baseline carregada, na variante da janela que cada ESP32 usa |
| `Ler config` | mostra a configuração gravada para cada mancal |
| `Rearmar` | o mesmo que o botão BOOT |
| `Testar buzzer` / `Testar parada…` | aciona a saída por 1–2 s para conferir a fiação |

O painel de cada mancal mostra uma linha “ESP32: …” com o estado calculado **pelo ESP32**. É útil para
conferir que o ESP32 e o PC concordam. Com a GUI fechada, o mesmo pode ser feito pela linha de comando:

```bash
python -m vibmon.edge COM3 --config config/edge.json
```

```bash
python -m vibmon.edge COM3 --baseline baselines/1200rpm.json --watch 10
```

Recomendações:
- A saída de parada vem **desligada** (`"trip_output": false`). Use primeiro só os **alertas** por alguns
  dias de operação normal e só então habilite a parada, com limites folgados.
- **Isto não substitui a parada de emergência** do túnel. Veja os avisos de fiação e de polaridade
  (*fail-safe*) em [`docs/PINAGEM.md`](docs/PINAGEM.md).
- A baseline no ESP32 vale para uma rotação, como no PC. Ao trocar de rotação, envie a baseline daquela
  rotação; ao mudar `n_window`/`window`, reenvie a baseline (o ESP32 avisa “baseline de outra janela”).
- Por que a janela importa: perto de um tom forte (1× rotação), a energia que “vaza” para as bandas vizinhas
  depende do tamanho e do tipo da janela. Por isso a baseline guarda médias calculadas com as janelas que o
  ESP32 usa, e o PC compara sempre na janela da baseline.

### 7. Exportar as gravações

Cada sessão fica em `pc/recordings/AAAAMMDD_HHMMSS_rotulo/` com `mancal_1.vib`, `mancal_2.vib`
(binário compacto, sem perdas, ~41 kB/s por mancal), `annotations.csv` e `session.json`. Para CSV
(ou `--format npz` para NumPy):

```bash
python -m vibmon.export recordings/20261123_143000_ensaio_1200rpm
```

Colunas: `sample_index, t_s, x_g, y_g, z_g`. Saltos em `sample_index` indicam amostras perdidas.

### 8. Problemas comuns

| Sintoma na GUI | Causa provável |
|----------------|----------------|
| “sem dados (cabo USB / porta?)” | porta errada, cabo só de carga, baud diferente do firmware, porta aberta em outro programa |
| “nenhum sensor respondeu” | fiação SPI/alimentação; teste clock SPI de 4 MHz no menuconfig |
| sensor errado / “menuconfig pede X mas foi detectado Y” | o modelo foi fixado no menuconfig; volte para *Automático* |
| alerta “Desvio da baseline” logo após carregar | baseline de outra rotação, outro sensor ou outra fixação |
| “ESP32: sem análise local” | análise desligada na config (`enabled`) ou firmware antigo; regrave o firmware |
| buzzer bipando sem motivo aparente | sensor não detectado ou parado: veja o painel do mancal |
| só um mancal aparece / “sensor não respondeu” | cabo ou conector do sensor; troque os cabos entre os conectores para ver se o problema segue o cabo; baixe o clock SPI para 1 MHz |
| “MANCAL_n aparece em X e em Y” | o mesmo ESP32 aberto pela USB e pela CAN, ou dois ESP32 na mesma rede com o mesmo ID base |
| nada chega pela CAN | taxa diferente entre ESP32 e ponte, CANH/CANL trocados, falta de terminação (medir ~60 Ω entre CANH e CANL com tudo desligado), ID base diferente (`--can-base`) |
| contador `CRC` subindo (USB) | cabo USB ruim/longo; ponte USB que não suporta 2 Mbaud: use 921600 nos dois lados e só sensores mais lentos, ou só a CAN |
| `perdidas` / `overrun` / `drops` > 0 | PC sobrecarregado ou USB lenta; feche outros programas |
| Linux: “Permission denied” na porta | `sudo usermod -aG dialout $USER` e faça logout/login |

---

## Arquitetura

### Firmware (ESP-IDF v6, FreeRTOS dual-core)

```
vib_sensor_init(): lê o ID do chip → escolhe o driver (lsm6ds3.c / bmi160.c / icm20948.c)
edge_monitor_init(): lê config/baseline da NVS; saída de parada em "motor liberado" logo no boot

FIFO do sensor (contínua)
   │ LSM6DS3 / BMI160: INT1 sobe no watermark     ICM-20948: timer de 5 ms (sem watermark)
   ▼                                              ▼
acquisition_task  [Core 1, prioridade máx-2]  — atende os 2 sensores (SPI compartilhado, CS1/CS2, INT1/INT2)
   driver.fifo_read(): SPI burst read (DMA) de toda a FIFO, já em int16 little-endian
   acumula no bloco do pool até ≥ 512 amostras ──────► cópia para o anel da análise local
   │ fila de ponteiros (zero-cópia)                         │
   │                                     edge_task [Core 1, prioridade baixa]
   │                                       a cada N/2 amostras: edge_core_analyze()
   │                                       (FFT real, métricas, baseline, regras)
   │                                       → METRICS ao PC; estado → buzzer / parada
   ▼
                           usb_task  [Core 0]                       can_task  [Core 0]
                             DATA contínuo + STATUS + METRICS         STATUS 8 bytes por mancal (10 Hz)
                             → UART0/USB (2 Mbaud)                    METRICS / respostas (stream 0x30C)
                             comandos ← PC                            snapshots (bulk 0x30F), comandos ← 0x30D
```

O mapa das partes do firmware está no começo de `firmware/main/app.h`.

- **Nunca deixa a FIFO do sensor transbordar:** se o PC/USB atrasar e o pool de blocos encher, a FIFO é
  drenada mesmo assim e o pacote seguinte sai com a flag `BLOCK_DROP`; o índice `first_sample`
  continua contando, então o PC sabe exatamente quantas amostras faltaram.
- Banda necessária ≈ 80 kB/s para os dois mancais no pior caso (LSM6DS3): por isso a USB usa 2 Mbaud
  (~200 kB/s) e a CAN (~30 kB/s no máximo a 500 kbit/s) leva só resultados e snapshots.
- Memória medida no emulador, com tudo alocado: sobram ~70 KB de RAM livre.
- Os registradores de cada driver foram conferidos nos documentos oficiais: AN4650 (ST), datasheet
  BMI160 rev 0.9 + driver oficial da Bosch, datasheet ICM-20948 DS-000189 v1.6. Os drivers do BMI160 e
  do ICM-20948 ainda **não foram testados em hardware**.
- Compilado e verificado com **ESP-IDF v6.1.1** (alvo `esp32`).

### Software do PC (`pc/vibmon`)

| Módulo | Papel |
|--------|-------|
| `protocol.py` | parser incremental com ressincronização e verificação de CRC |
| `sources.py` | thread da porta serial (pyserial libera o GIL) + simulador de um ESP32 com os 2 mancais (USB ou CAN virtual) |
| `canbus.py` | rede CAN via python-can: IDs, frame de STATUS, stream/bulk, pedidos de snapshot |
| `hub.py` / `node.py` | descobre em que fonte está cada mancal; buffer circular de 60 s; sensor, perdas, `seq`, taxa real estimada |
| `sensors.py` | tabela dos sensores suportados (nome, taxa, banda e fonte) |
| `baseline.py` | baseline espectral (Welch + bandas de 1/3 de oitava), comparação suavizada, CLI |
| `dsp.py` / `analysis.py` | remoção de DC, janela Hann/Hamming, FFT com amplitude corrigida, RMS por banda, RMS, pico a pico, curtose, fator de crista |
| `alarms.py` | **gancho de limiares** (RMS, curtose, RMS em banda, desvio da baseline…) com debounce e callbacks |
| `recorder.py` / `export.py` | gravação binária sem perdas + anotações; exportação para CSV/NPZ |
| `gui.py` | interface em tempo real (pyqtgraph): tempo, FFT, espectrograma, baseline, alarme no ESP32 |
| `edge.py` | estruturas e comandos do alarme no ESP32 + CLI `python -m vibmon.edge` |
| `edge_native.py` | compila e carrega no PC o **mesmo** `edge_core.c` do firmware (testes e simulador) |

### Da baseline aos alarmes

1. Grave sessões com o motor **em bom estado** em várias rotações (anote RPM/velocidade em cada patamar)
   e gere uma baseline por rotação (seção 5 do guia). Isso já dá o alerta de desvio espectral.
2. Para limites absolutos, exporte e calcule, por rotação, a média e o desvio padrão do RMS global, do RMS
   por banda (ex.: 1× rotação, 2×, banda alta de rolamento) e da curtose.
3. Copie `pc/config/thresholds.example.json`, ajuste os limites (ex.: média + 3σ como alerta; normas como a
   ISO 20816 ajudam a escolher os níveis) e mude `"enabled": true`.
4. Rode com `python -m vibmon --thresholds config/meus_limites.json`. A GUI pinta o painel do mancal e emite um
   bipe; para intertravamento (relé/CLP), adicione um callback em `AlarmChecker.hooks` (ver `alarms.py`).

### Banda útil do sensor (conferida no AN4650 da ST)

Com ODR de 6,66 kHz, o LSM6DS3 original (WHO_AM_I = 0x69) tem **banda total de 3160 Hz** (AN4650 Rev 2,
tabela 9). O motivo é que, a 3,33 e 6,66 kHz, o **filtro anti-aliasing analógico não é usado** quando
`XL_BW_SCAL_ODR = 0` (tabela 7). Sobra só o filtro digital LPF1, com corte em 3320 Hz (tabela 8).

O firmware deixa `XL_BW_SCAL_ODR = 0` de propósito. Com esse bit em 1, a banda analógica passaria a ser
definida por `BW_XL`, cujo máximo é **400 Hz** (tabela 6). Isso eliminaria justamente as frequências de
defeito de rolamento.

Como não há filtro analógico antes do conversor nesse modo, vibrações muito acima de ~3,3 kHz (por exemplo,
impactos metálicos ou a ressonância da fixação) podem aparecer **rebatidas** (aliasing) dentro do espectro.
A nota da ST não informa a ordem do LPF1. Na prática, vale validar com um sinal de referência (um *shaker*,
ou um motor girando a uma rotação conhecida) e desconfiar de picos que mudam de frequência de forma estranha
quando a rotação muda.

O LSM6DS3TR-C (0x6A) também é suportado. A FIFO dele é de 4 kB, então o watermark fica limitado a ~600 amostras.

---

## Testes

```bash
cd pc
```

```bash
pip install -r requirements-dev.txt
```

```bash
python -m pytest -q
```

Os testes cobrem:
- o protocolo, incluindo o vetor de CRC usado pelo firmware em C e a ressincronização após o lixo do bootloader;
- FFT e métricas com sinais conhecidos, detecção de perdas, alarmes, gravação → exportação, baseline e sensores;
- o **código C do firmware** (`edge_core.c`, `vib_protocol.c`), que é compilado no PC e comparado com o NumPy
  (erro relativo < 10⁻⁴) — precisa de um compilador C (`gcc`/`clang`); sem ele esses testes são pulados.
- a rede CAN numa rede virtual do python-can: frames de STATUS (C = Python = DBC), resultados, configuração
  por mancal, snapshots e parada, com um ESP32 simulado com os dois mancais.

Há ainda um teste opcional que conversa com o **firmware real rodando no emulador QEMU do ESP32**:
configuração, validação, baseline, gravação na NVS. As instruções estão em `pc/tests/test_firmware_qemu.py`.

---

## graphify — economizar tokens com assistentes de IA

> **graphify não é uma biblioteca de gráficos.** É uma ferramenta que transforma o código do repositório num
> **grafo de conhecimento** consultável (`graphify-out/graph.json`). Assistentes como o Claude Code consultam o
> grafo em vez de ler arquivos inteiros, o que reduz bastante o consumo de tokens. Por isso os gráficos de
> vibração usam **pyqtgraph**, e o graphify foi configurado para o seu propósito real.

O que já está pronto no repositório:

- `graphify-out/graph.json` e `GRAPH_REPORT.md` — grafo do firmware + software (gerado só por análise de código
  local, sem LLM e sem enviar nada para fora).
- `CLAUDE.md` — resumo do projeto + regras para o assistente usar `graphify query/explain/path` antes de abrir arquivos.
- `.claude/settings.json` — hooks do Claude Code que lembram o assistente de consultar o grafo.
- `.graphifyignore` — exclui build, gravações e binários do grafo.

Para usar na sua máquina:

```bash
pip install graphifyy
```

Exemplos de consulta:

```bash
graphify query "como a FIFO do sensor é lida"
```

```bash
graphify explain "StreamParser"
```

```bash
graphify path "acquisition_task" "send_packet"
```

Depois de alterar o código, atualize o grafo (rápido, sem custo de API):

```bash
graphify update .
```
