# Hardware: pinagem, cabos e conectores

**Um ESP32** fica numa caixinha separada e atende **os dois mancais**. Cada acelerômetro vai preso no seu
mancal e se liga ao ESP32 por um cabo de 8 vias. Os dois sensores dividem o barramento SPI
(SCLK/MOSI/MISO); cada um tem o seu **CS** e o seu **INT**. O ESP32 fala com o PC pela USB e/ou pela
rede CAN (transceiver TJA1051, o mesmo do controlador do brushless).

```
  MANCAL 1                                    CAIXA DO ESP32                                   MANCAL 2
 ┌──────────┐   cabo 8 vias (≤ 1 m)   ┌──────────────────────────────┐   cabo 8 vias (≤ 1 m)   ┌──────────┐
 │ LSM6DS3  ├─────────────────────────┤ J1                        J2 ├─────────────────────────┤ LSM6DS3  │
 └──────────┘                         │          ESP32 DevKitC        │                         └──────────┘
                                      │                               │
                                      │  GPIO21/22 ── TJA1051 ───── J3 ├── CAN H / CAN L / GND ──► rede CAN
                                      │  GPIO25 buzzer · GPIO26 parada │                           (motor, ponte USB-CAN)
                                      │  USB ── PC (gravar firmware,   │
                                      │          baseline, dados brutos)│
                                      └───────────────────────────────┘
```

## Pinos do ESP32 (DevKitC / WROOM-32)

| Função | GPIO | Liga em | Observação |
|--------|------|---------|------------|
| SPI SCLK | **18** | SCL/SPC dos **dois** sensores | resistor série 33–47 Ω perto do ESP32 |
| SPI MOSI | **23** | SDA/SDI dos **dois** sensores | resistor série 33–47 Ω perto do ESP32 |
| SPI MISO | **19** | SDO/SA0 dos **dois** sensores | |
| CS mancal 1 | **5** | CS do sensor 1 | |
| INT mancal 1 | **4** | INT1 do sensor 1 | |
| CS mancal 2 | **32** | CS do sensor 2 | |
| INT mancal 2 | **33** | INT1 do sensor 2 | |
| CAN TX | **21** | TXD do transceiver (TJA1051) | |
| CAN RX | **22** | RXD do transceiver | resistor de 1 kΩ em série |
| Buzzer | **25** | buzzer (+) | opcional (`-1` no menuconfig desativa) |
| Saída de parada | **26** | IN do módulo relé / optoacoplador | opcional, **desabilitada por padrão** |
| Reconhecer / rearmar | **0** | botão BOOT da placa | |
| 3V3 / GND | — | alimentação dos sensores e do transceiver | |

Todos os pinos podem ser mudados em `idf.py menuconfig` → *Vibration Node (2 mancais)*.

> O GPIO27 (jumper de identificação da versão com um ESP32 por mancal) **não é mais usado**: agora o
> mancal é definido pelo CS em que o sensor está ligado.
>
> GPIO16/17 foram evitados porque, nas placas com módulo WROVER, eles são usados pela PSRAM.

## O cabo de cada sensor (8 vias)

Mesma pinagem nos dois cabos e nos dois lados (ESP32 e sensor):

| Via | Sinal | Pino no módulo LSM6DS3 | Par trançado (se usar cabo de rede) |
|-----|-------|------------------------|-------------------------------------|
| 1 | 3V3 | VCC / VIN | par 3 (com INT) |
| 2 | GND | GND | par 1 (com SCLK) |
| 3 | SCLK | SCL / SPC | par 1 |
| 4 | MOSI | SDA / SDI | par 4 (com CS) |
| 5 | MISO | SDO / SA0 | par 2 (com GND) |
| 6 | CS | CS | par 4 |
| 7 | INT | INT1 | par 3 |
| 8 | GND | GND | par 2 |

Por que assim: os sinais que mais variam (SCLK e MISO) ficam trançados com um GND, o que reduz o ruído
induzido e a interferência entre os fios.

### Comprimento, clock e cuidados com SPI em cabo

SPI não foi feito para cabos longos: acima de ~1 m o cabo começa a se comportar como linha de
transmissão (reflexões no SCLK geram “clocks fantasmas”).
- **Mantenha cada cabo com até 1 m.** Se precisar de mais, use outra arquitetura, por exemplo um ESP32
  junto de cada mancal falando pela CAN.
- O firmware usa **2 MHz** por padrão com cabo, o que dá folga de 4× para os dois sensores a 6,66 kHz.
  Se algum sensor não responder, baixe para 1 MHz no menuconfig.
- **Resistor série de 33–47 Ω** no SCLK e no MOSI, perto do ESP32: amortece as reflexões. É o mais
  importante. Opcionalmente, um de 33 Ω no MISO perto do sensor.
- **Desacoplamento no sensor:** um capacitor de 100 nF + 10 µF entre 3V3 e GND, no conector do sensor.
- Passe os cabos **longe dos cabos de potência do motor/inversor** e, se possível, use cabo blindado,
  com a malha no GND **só do lado do ESP32**.
- Nada de jumpers “Dupont” soltos: com vibração eles se soltam. Use conector com trava.

## Conectores recomendados

| Opção | Por que | Onde achar no Brasil | Quando usar |
|-------|---------|----------------------|-------------|
| **JST-XH 2,54 mm, 8 vias** (recomendado) | pequeno (~23 × 6 mm), trava por atrito, **PTH (fácil de soldar)**, passo de 2,54 mm igual ao das barras de pinos; **cabos prontos** com conector macho + fêmea | AutoCore Robótica, Saravati (“cabo motor de passo JST XH 8 vias”), Educonectores, Smartkits, Mercado Livre, Amazon.com.br | cabos de até ~50 cm, ambiente sem muito ruído |
| **RJ45 + cabo de rede pronto** (Cat5e/Cat6, de preferência blindado **STP/FTP**) | cabo pronto em **qualquer comprimento** e em qualquer loja, 4 pares trançados, trava firme, blindagem opcional | qualquer loja de informática; conector RJ45 de placa (PTH) ou módulo “RJ45 breakout com borne” | cabos de 50 cm a 1 m, ou perto do inversor do motor |
| GX12 (conector “aviação”) | rosqueado, muito robusto contra vibração | versões de 4–5 vias são comuns; **8 vias geralmente é importado** | se a montagem sofrer muita vibração e os outros soltarem |

Os cabos JST-XH prontos costumam ter 15–30 cm, com fios paralelos (não trançados). Para comprimentos
maiores, ou para ter pares trançados, você pode crimpar terminais XH (22–28 AWG) num pedaço de cabo
de rede flexível (patch).

O lado do sensor pode ser uma plaquinha perfurada com o conector, os capacitores de desacoplamento e a
barra de pinos do módulo soldada nela. Assim, o módulo fica preso por baixo e o cabo não puxa os pinos.

## Dimensões do módulo do acelerômetro

O chip LSM6DS3 em si tem só **2,5 × 3 × 0,83 mm** (encapsulamento LGA-14). O tamanho da **placa**
depende do fabricante do módulo:

| Módulo | Dimensões da placa | Fonte |
|--------|--------------------|-------|
| Adafruit LSM6DS3TR-C (STEMMA QT) | 25,3 × 17,8 × 4,6 mm, 4 furos de fixação | ficha do revendedor (Pimoroni) |
| KAmodLSM6DS3 (Kamami) | 27 × 16 × 3 mm (sem conectores) | wiki do fabricante |
| GY-LSM6DS3 (o genérico mais vendido no Mercado Livre) | **não publicada** pelos vendedores | — |

**Meça a placa que for comprada** e projete a fixação (e a plaquinha do conector) para ela. Para a
medição de vibração, o importante é a placa ficar **rígida** no mancal (parafuso ou base colada com
epóxi/cianoacrilato), e não o tamanho exato.

Pinos do GY-LSM6DS3: VCC, GND, SCL, SDA, SDO/SA0, CS, INT1, INT2. Ele tem regulador, então aceita
3,3 V ou 5 V no VCC; use **3,3 V** do ESP32.

## Transceiver CAN (TJA1051, módulo WCMCU-1051 — o mesmo do controlador do brushless)

| WCMCU-1051 | Liga em |
|------------|---------|
| VCC | **5 V** (pino 5V/VIN do DevKit) |
| VIO | **3V3** do ESP32 |
| S | GND (modo normal) |
| GND | GND |
| TXD | GPIO21 |
| RXD | GPIO22, **com resistor de 1 kΩ em série** (proteção: o ESP32 não tolera 5 V) |
| CANH / CANL | par trançado da rede CAN |

O módulo não tem resistor de terminação. Ver [`CAN.md`](CAN.md) (terminação, IDs, ponte). O SN65HVD230
(3,3 V) também funciona, ligado em 3V3/GND/GPIO21/GPIO22.

## Alarme local: buzzer, saída de parada e botão (opcional)

```
  ESP32 GPIO25 ──────────────────► buzzer (+)      buzzer (−) ── GND
                                    passivo ou ativo; até ~20 mA direto no pino,
                                    acima disso use um transistor (ex.: 2N2222 + resistor de 1 kΩ na base)

  ESP32 GPIO26 ──► IN do módulo relé / optoacoplador ──► contato ──► entrada de PARADA/HABILITA do inversor

  Botão BOOT da placa (GPIO0) = reconhecer: silencia o buzzer e rearma a parada travada
```

> ⚠️ **A saída de parada NÃO é uma função de segurança certificada.** A parada de emergência do túnel
> continua sendo o circuito físico existente. Nunca ligue o motor ou a rede elétrica direto no ESP32:
> use um módulo relé ou optoacoplador atuando na **entrada de comando** do inversor/contator.
>
> Polaridade (menuconfig → *Alarme local*): por padrão, **nível alto = parar**. Na opção *fail-safe*, a
> saída fica em 3,3 V com o motor liberado, então um ESP32 desligado, travado ou com cabo solto também
> para o motor. É a opção recomendada depois que os limites estiverem validados, mas qualquer reinício
> do ESP32 vai parar o túnel.
>
> Com a rede CAN, há uma alternativa à saída física: o **driver do motor lê o frame de STATUS** da
> vibração e para sozinho (ver [`CAN.md`](CAN.md)).

## Sensores alternativos (mesma fiação)

| ESP32 / cabo | LSM6DS3 | BMI160 (ex.: GY-BMI160) | ICM-20948 |
|--------------|---------|-------------------------|-----------|
| SCLK | SCL / SPC | SCL | SCL / SCLK |
| MOSI | SDA / SDI | SDA | SDA / SDI |
| MISO | SDO / SA0 | SAO / SDO | AD0 / SDO |
| CS | CS | CS | CS / NCS |
| INT | INT1 | INT1 | *não usado* (lido por polling) |

O firmware detecta sozinho qual sensor está em cada cabo. Para comparar os dois mancais, use o mesmo
modelo nos dois.
