/*
 * edge_monitor.h — Monitor de vibracao autonomo no ESP32 (2 mancais).
 *
 * Para cada mancal (canal 0 = MANCAL_1, canal 1 = MANCAL_2) roda a analise de
 * edge_core.c continuamente, numa task de baixa prioridade no Core 1, para nunca
 * atrasar a aquisicao. Com o pior estado entre os dois mancais, aciona as saidas
 * locais:
 *
 *   ALERTA  -> buzzer intermitente (bip curto a cada 2 s)
 *   PARADA  -> buzzer continuo (pulsado) + saida de parada do motor, se habilitada
 *   botao BOOT (GPIO0) -> silencia o buzzer e rearma a parada travada
 *
 * Cada mancal tem a sua configuracao e a sua baseline, que chegam do PC
 * (comandos VIB_CMD_*, pela USB ou pela CAN) e ficam gravadas na NVS: o alarme
 * continua valendo com o PC desligado.
 *
 * IMPORTANTE: isto NAO e uma funcao de seguranca certificada. A parada de
 * emergencia do tunel deve continuar sendo o circuito fisico existente.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "vib_protocol.h"

#define EDGE_CHANNELS 2 /* canal 0 = mancal 1, canal 1 = mancal 2 */

/* Chamar cedo no boot: le a NVS e coloca as saidas no estado seguro. */
esp_err_t edge_monitor_init(void);

/* Informa o sensor de um canal. odr_hz < 0: sensor nao detectado (o buzzer avisa). */
void edge_monitor_set_sensor(int ch, float odr_hz, float g_per_lsb);

/* Chamado pela aquisicao a cada leitura da FIFO de um canal (n amostras XYZ).
 * gap = true quando houve perda de amostras (overrun). */
void edge_monitor_feed(int ch, const int16_t *xyz, uint32_t n, uint64_t t_us, bool gap);

/* Funcao chamada (na task de DSP) a cada resultado novo. Ate 2 funcoes (USB e CAN).
 * spectrum: payload de um pacote VIB_PKT_SPECTRUM (cabecalho + dB), ou NULL quando
 * esta janela nao gerou espectro (ver edge_monitor_spectrum_every). */
typedef void (*edge_result_cb_t)(uint8_t node, const vib_edge_metrics_t *m, const uint8_t *spectrum,
                                 uint16_t spectrum_len);
void edge_monitor_on_result(edge_result_cb_t cb);

/* Gera o espectro de cada mancal a cada period_ms (0 = nunca), reduzido por decim (1, 2 ou 4). */
void edge_monitor_spectrum_every(uint32_t period_ms, int decim);

/* Ultimo resultado de um mancal (node 1/2). Retorna false se o canal esta
 * sem dados (sensor ausente/parado ou analise desligada): estado FALHA. */
bool edge_monitor_last(uint8_t node, vib_edge_metrics_t *out);

/* Copia as ultimas n amostras brutas do mancal (node 1/2) para dst (n x 3).
 * Retorna quantas copiou (0 se nao ha dados). */
uint32_t edge_monitor_snapshot(uint8_t node, uint32_t n, int16_t *dst, uint32_t *first_index,
                               uint64_t *t_us, float *odr_hz, uint8_t *full_scale_g);

/* Trata um comando do PC. Preenche a resposta a enviar (ACK ou CONFIG) e o
 * mancal que responde. Retorna false se o comando nao e para este ESP32. */
bool edge_monitor_command(const vib_header_t *hdr, const uint8_t *payload,
                          uint8_t *reply_type, uint8_t *reply_node, uint8_t *reply, uint16_t *reply_len);
