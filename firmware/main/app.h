/*
 * app.h — tipos e estado compartilhados entre as partes do firmware.
 *
 * Mapa do firmware (1 ESP32 + 2 acelerometros, um por mancal):
 *
 *   acquisition.c  Core 1, prio alta   le a FIFO dos 2 sensores (SPI compartilhado)
 *        |  amostras  ------------------------------> edge_monitor (FFT/alarmes, Core 1, prio baixa)
 *        |  blocos brutos (opcional)                        |  resultados
 *        v                                                  v
 *   usb_link.c     Core 0              pacotes pela USB  <--+--> can_link.c  Core 0  frames pela CAN
 *
 * "node" / "mancal": 1 = MANCAL_1 (sensor no CS1), 2 = MANCAL_2 (sensor no CS2).
 * Internamente os vetores usam indice 0 e 1 ("canal" = node - 1).
 */
#pragma once
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#define VIB_NODES 2

/* Maior FIFO suportada: LSM6DS3 original, 4096 palavras = 1365 amostras XYZ */
#define VIB_BLOCK_MAX_SAMPLES 1364  /* par (multiplo de 2) — ver regra de DMA */
#define VIB_POOL_BLOCKS 6           /* ~6 x 8 KB = 49 KB de RAM DMA (so com VIB_USB_RAW) */

/* Bloco de amostras brutas de UM mancal, a caminho da USB */
typedef struct {
    uint64_t timestamp_us;   /* esp_timer no inicio da ultima leitura da FIFO */
    uint32_t first_sample;   /* indice global da 1a amostra */
    uint16_t n_samples;
    uint8_t flags;           /* VIB_FLAG_* */
    uint8_t node_id;         /* 1 ou 2 */
    int16_t data[VIB_BLOCK_MAX_SAMPLES * 3] __attribute__((aligned(4)));
} vib_block_t;

/* Informacoes e contadores de cada mancal (g_node[0] = mancal 1) */
typedef struct {
    volatile uint32_t fifo_overruns;
    volatile uint32_t block_drops;
    volatile uint32_t packets_sent;
    volatile uint16_t max_fifo_words;
    uint16_t wtm_samples;
    uint8_t who_am_i;        /* 0 = sensor nao encontrado */
    uint8_t full_scale_g;
    uint8_t sensor_type;     /* vib_sensor_type_t */
    uint16_t odr_hz;
    uint16_t bandwidth_hz;
} vib_node_info_t;

extern vib_node_info_t g_node[VIB_NODES];

/* Pool de blocos para a USB (NULL se VIB_USB_RAW estiver desligado) */
extern QueueHandle_t g_free_q;
extern QueueHandle_t g_tx_q;

/* acquisition.c — Core 1. Retorna quantos sensores foram encontrados (0, 1 ou 2). */
int acquisition_start(void);

/* usb_link.c / can_link.c — Core 0 */
esp_err_t usb_link_start(void);
esp_err_t can_link_start(void);
