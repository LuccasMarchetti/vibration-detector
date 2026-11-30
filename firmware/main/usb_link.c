/*
 * usb_link.c — comunicacao pela USB (UART0 da placa, Core 0).
 *
 * Envia ao PC:
 *   - DATA:    amostras brutas continuas dos 2 mancais (se VIB_USB_RAW)
 *   - STATUS:  1x por periodo para cada mancal (heartbeat + diagnostico)
 *   - METRICS: resultados da analise local (FFT/alarmes) de cada mancal
 *   - ACK / CONFIG / DATA de snapshot: respostas a comandos
 * e recebe comandos do PC (mesmo protocolo, type >= 0x80).
 * So esta task escreve na UART.
 */
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#include "vib_protocol.h"
#include "edge_monitor.h"
#include "app.h"

#define LINK_UART UART_NUM_0
#define LINK_TX_BUF (16 * 1024)

typedef struct {
    uint8_t node;
    vib_edge_metrics_t m;
} metrics_msg_t;

static uint16_t s_seq;
static vib_rx_parser_t s_rx;
static QueueHandle_t s_metrics_q;
static int16_t *s_snap; /* alocado no primeiro snapshot (12 KB) */

static void send_packet(uint8_t type, uint8_t node, uint8_t flags, uint64_t ts, uint32_t first,
                        const void *payload, uint16_t len)
{
    const vib_node_info_t *info = &g_node[node >= 1 && node <= VIB_NODES ? node - 1 : 0];
    vib_header_t h = {
        .sync = {VIB_SYNC0, VIB_SYNC1},
        .version = VIB_PROTO_VERSION,
        .type = type,
        .node_id = node,
        .flags = flags,
        .full_scale_g = info->full_scale_g,
        .sensor_type = info->sensor_type,
        .seq = s_seq++,
        .payload_len = len,
        .timestamp_us = ts,
        .first_sample = first,
        .odr_hz = info->odr_hz,
    };
    uint16_t crc = vib_crc16(0xFFFF, (const uint8_t *)&h + 2, sizeof(h) - 2);
    crc = vib_crc16(crc, payload, len);
    uart_write_bytes(LINK_UART, &h, sizeof(h));
    if (len) {
        uart_write_bytes(LINK_UART, payload, len);
    }
    uart_write_bytes(LINK_UART, &crc, sizeof(crc));
}

static void send_status(int ch)
{
    const vib_node_info_t *i = &g_node[ch];
    vib_status_payload_t s = {
        .fifo_overruns = i->fifo_overruns,
        .block_drops = i->block_drops,
        .packets_sent = i->packets_sent,
        .uptime_ms = (uint32_t)(esp_timer_get_time() / 1000),
        .wtm_samples = i->wtm_samples,
        .max_fifo_words = i->max_fifo_words,
        .who_am_i = i->who_am_i,
        .sensor_type = i->sensor_type,
        .bandwidth_hz = i->bandwidth_hz,
    };
    send_packet(VIB_PKT_STATUS, (uint8_t)(ch + 1), 0, esp_timer_get_time(), 0, &s, sizeof(s));
}

/* Resultado novo da analise (chamado na task de DSP): so enfileira. */
static void on_result(uint8_t node, const vib_edge_metrics_t *m, const uint8_t *spectrum, uint16_t spec_len)
{
    (void)spectrum; /* pela USB o PC ja recebe o sinal bruto e faz a propria FFT */
    (void)spec_len;
    metrics_msg_t msg = {.node = node, .m = *m};
    xQueueSend(s_metrics_q, &msg, 0); /* fila cheia: descarta */
}

/* Comando completo recebido do PC (chamado dentro de vib_rx_feed). */
static void on_command(const vib_header_t *hdr, const uint8_t *payload, void *ctx)
{
    static uint8_t reply[sizeof(vib_edge_config_t) + 8];
    if (hdr->type < 0x80) {
        return;
    }
    if (hdr->type == VIB_CMD_SNAPSHOT) {
        /* Pela USB as amostras ja chegam continuas (VIB_USB_RAW); o snapshot serve
         * quando ela esta desligada. Resposta: um pacote DATA. */
        uint16_t n = hdr->payload_len >= 2 ? (uint16_t)(payload[0] | (payload[1] << 8)) : 2048;
        uint8_t node = hdr->node_id ? hdr->node_id : 1;
        uint32_t first;
        uint64_t t;
        float odr;
        uint8_t fs;
        vib_ack_payload_t ack = {.cmd = hdr->type, .status = VIB_ACK_OK, .cmd_seq = hdr->seq};
        if (!s_snap) {
            s_snap = malloc(VIB_SNAPSHOT_MAX * 6);
        }
        uint32_t got = s_snap ? edge_monitor_snapshot(node, n, s_snap, &first, &t, &odr, &fs) : 0;
        if (!got) {
            ack.status = VIB_ACK_UNAVAILABLE;
        }
        send_packet(VIB_PKT_ACK, node, 0, esp_timer_get_time(), 0, &ack, sizeof(ack));
        if (got) {
            send_packet(VIB_PKT_DATA, node, 0, t, first, s_snap, (uint16_t)(got * 6));
        }
        return;
    }
    uint8_t type = 0, node = 0;
    uint16_t len = 0;
    if (edge_monitor_command(hdr, payload, &type, &node, reply, &len)) {
        send_packet(type, node, 0, esp_timer_get_time(), 0, reply, len);
    }
}

static void usb_task(void *arg)
{
    const int64_t status_period_us = (int64_t)CONFIG_VIB_STATUS_PERIOD_MS * 1000;
    int64_t next_status = 0;
    for (;;) {
        vib_block_t *blk = NULL;
        if (g_tx_q && xQueueReceive(g_tx_q, &blk, pdMS_TO_TICKS(20)) == pdTRUE) {
            send_packet(VIB_PKT_DATA, blk->node_id, blk->flags, blk->timestamp_us, blk->first_sample,
                        blk->data, (uint16_t)(blk->n_samples * 6));
            g_node[blk->node_id - 1].packets_sent++;
            xQueueSend(g_free_q, &blk, portMAX_DELAY);
        } else if (!g_tx_q) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
        metrics_msg_t msg;
        while (xQueueReceive(s_metrics_q, &msg, 0) == pdTRUE) {
            send_packet(VIB_PKT_METRICS, msg.node, 0, esp_timer_get_time(), 0, &msg.m, sizeof(msg.m));
        }
        uint8_t buf[128];
        int n;
        while ((n = uart_read_bytes(LINK_UART, buf, sizeof(buf), 0)) > 0) {
            vib_rx_feed(&s_rx, buf, (size_t)n, on_command, NULL);
        }
        int64_t now = esp_timer_get_time();
        if (now >= next_status) {
            for (int ch = 0; ch < VIB_NODES; ch++) {
                send_status(ch);
            }
            next_status = now + status_period_us;
        }
    }
}

esp_err_t usb_link_start(void)
{
    uart_config_t cfg = {
        .baud_rate = CONFIG_VIB_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    vib_rx_init(&s_rx);
    s_metrics_q = xQueueCreate(6, sizeof(metrics_msg_t));
    if (!s_metrics_q) {
        return ESP_ERR_NO_MEM;
    }
    edge_monitor_on_result(on_result);
    ESP_ERROR_CHECK(uart_driver_install(LINK_UART, 2048, LINK_TX_BUF, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(LINK_UART, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(LINK_UART, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    BaseType_t ok = xTaskCreatePinnedToCore(usb_task, "usb", 4096, NULL, configMAX_PRIORITIES - 4, NULL, 0);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
