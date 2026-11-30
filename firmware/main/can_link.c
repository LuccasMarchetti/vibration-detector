/*
 * can_link.c — comunicacao pela rede CAN (TWAI do ESP32 + transceiver TJA1051, Core 0).
 *
 * A CAN classica (500 kbit/s) carrega no maximo ~30 kB/s de dados, e os 2 sensores
 * geram ~80 kB/s: as amostras brutas continuas NAO cabem. Por isso, pela CAN vao:
 *
 *   base+0x0/0x1  STATUS de cada mancal (8 bytes, 10 Hz e na hora que o estado muda):
 *                 qualquer no (ex.: o driver do motor) pode ler e parar o motor
 *   base+0xC      STREAM: METRICS (resultado da FFT no ESP32), STATUS, ACK, CONFIG
 *   base+0xD      comandos do PC (configuracao, baseline, rearme, snapshot...)
 *   base+0xF      BULK: snapshots de 2048 amostras brutas, enviados aos poucos
 *
 * Formato dos frames e uso da rede: ver vib_protocol.h e docs/CAN.md.
 *
 * Detalhe importante do driver TWAI do ESP-IDF 6: twai_node_transmit() guarda o
 * PONTEIRO do frame. O frame e os seus dados precisam continuar validos ate o fim
 * da transmissao; por isso os frames saem de um anel de "slots" que so e reusado
 * depois do callback on_tx_done.
 */
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_twai.h"
#include "esp_twai_onchip.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "sdkconfig.h"
#include "vib_protocol.h"
#include "edge_monitor.h"
#include "app.h"

#if CONFIG_VIB_CAN_ENABLE

static const char *TAG = "can";

#define BASE CONFIG_VIB_CAN_BASE_ID
#define ID_STATUS(node) (BASE + VIB_CAN_STATUS_OFS + (node) - 1)
#define ID_STREAM_TX (BASE + VIB_CAN_STREAM_TX_OFS)
#define ID_STREAM_RX (BASE + VIB_CAN_STREAM_RX_OFS)
#define ID_BULK_TX (BASE + VIB_CAN_BULK_TX_OFS)

#define SLOTS 32   /* frames em voo (tx_queue_depth do driver = SLOTS) */
#define TICK_MS 5

typedef struct {
    uint32_t id;
    uint8_t len;
    uint8_t data[8];
} rx_frame_t;

typedef struct {
    uint8_t node;
    vib_edge_metrics_t m;
} metrics_msg_t;

static twai_node_handle_t s_can;
static twai_frame_t s_slot[SLOTS];
static uint8_t s_slot_buf[SLOTS][8];
static volatile uint32_t s_sent, s_done;
static QueueHandle_t s_rx_q, s_metrics_q;
static vib_rx_parser_t s_rx;
static uint16_t s_seq;

/* snapshot em andamento no BULK */
static uint8_t *s_bulk;          /* pacote DATA completo (cabecalho + amostras + CRC) */
static size_t s_bulk_len, s_bulk_pos;

/* ---------------------------------------------------------------- envio de frames */

static bool IRAM_ATTR on_tx_done(twai_node_handle_t h, const twai_tx_done_event_data_t *e, void *ctx)
{
    s_done++; /* frames saem na ordem em que entraram: libera o slot mais antigo */
    return false;
}

static bool IRAM_ATTR on_rx_done(twai_node_handle_t h, const twai_rx_done_event_data_t *e, void *ctx)
{
    uint8_t buf[8];
    twai_frame_t f = {.buffer = buf, .buffer_len = sizeof(buf)};
    BaseType_t woken = pdFALSE;
    if (twai_node_receive_from_isr(h, &f) == ESP_OK && !f.header.ide) {
        rx_frame_t r = {.id = f.header.id, .len = (uint8_t)(f.header.dlc > 8 ? 8 : f.header.dlc)};
        memcpy(r.data, buf, r.len);
        xQueueSendFromISR(s_rx_q, &r, &woken);
    }
    return woken == pdTRUE;
}

/* Coloca um frame na fila de transmissao. Espera ate 'wait_ms' por um slot livre. */
static bool can_send(uint32_t id, const uint8_t *data, uint8_t len, int wait_ms)
{
    int64_t t_end = esp_timer_get_time() + (int64_t)wait_ms * 1000;
    while (s_sent - s_done >= SLOTS - 1) {
        if (esp_timer_get_time() > t_end) {
            return false;
        }
        vTaskDelay(1);
    }
    uint32_t k = s_sent % SLOTS;
    memcpy(s_slot_buf[k], data, len);
    memset(&s_slot[k], 0, sizeof(s_slot[k]));
    s_slot[k].header.id = id;
    s_slot[k].header.dlc = len;
    s_slot[k].buffer = s_slot_buf[k];
    s_slot[k].buffer_len = len;
    if (twai_node_transmit(s_can, &s_slot[k], 0) != ESP_OK) {
        return false; /* bus-off ou fila cheia: o frame e perdido */
    }
    s_sent++;
    return true;
}

/* Envia bytes pelo cano 'id', 8 por frame (o ultimo pode ser menor). */
static void send_bytes(uint32_t id, const uint8_t *p, size_t len)
{
    for (size_t i = 0; i < len; i += 8) {
        size_t k = len - i < 8 ? len - i : 8;
        if (!can_send(id, p + i, (uint8_t)k, 50)) {
            return; /* rede travada: o PC descarta o pacote incompleto pelo CRC */
        }
    }
}

/* Monta um pacote do protocolo e o envia pelo STREAM. */
static void send_packet(uint8_t type, uint8_t node, const void *payload, uint16_t len)
{
    static uint8_t buf[VIB_HEADER_SIZE + sizeof(vib_edge_metrics_t) + 16];
    const vib_node_info_t *info = &g_node[node >= 1 && node <= VIB_NODES ? node - 1 : 0];
    vib_header_t h = {
        .type = type,
        .node_id = node,
        .full_scale_g = info->full_scale_g,
        .sensor_type = info->sensor_type,
        .seq = s_seq++,
        .timestamp_us = (uint64_t)esp_timer_get_time(),
        .odr_hz = info->odr_hz,
    };
    if (len > sizeof(buf) - VIB_HEADER_SIZE - VIB_CRC_SIZE) {
        return;
    }
    send_bytes(ID_STREAM_TX, buf, vib_build_packet(buf, &h, payload, len));
}

static void send_status_packet(int ch)
{
    const vib_node_info_t *i = &g_node[ch];
    vib_status_payload_t s = {
        .fifo_overruns = i->fifo_overruns,
        .block_drops = i->block_drops,
        .uptime_ms = (uint32_t)(esp_timer_get_time() / 1000),
        .wtm_samples = i->wtm_samples,
        .max_fifo_words = i->max_fifo_words,
        .who_am_i = i->who_am_i,
        .sensor_type = i->sensor_type,
        .bandwidth_hz = i->bandwidth_hz,
    };
    send_packet(VIB_PKT_STATUS, (uint8_t)(ch + 1), &s, sizeof(s));
}

/* ---------------------------------------------------------------- comandos */

static void start_snapshot(const vib_header_t *hdr, const uint8_t *payload)
{
    vib_ack_payload_t ack = {.cmd = hdr->type, .status = VIB_ACK_OK, .cmd_seq = hdr->seq};
    uint8_t node = hdr->node_id ? hdr->node_id : 1;
    uint16_t n = hdr->payload_len >= 2 ? (uint16_t)(payload[0] | (payload[1] << 8)) : VIB_SNAPSHOT_MAX;
    uint32_t first = 0, got = 0;
    uint64_t t_us = 0;
    float odr = 0;
    uint8_t fs = 0;
    if (s_bulk_pos < s_bulk_len) {
        ack.status = VIB_ACK_UNAVAILABLE; /* ainda enviando o snapshot anterior */
    } else {
        got = edge_monitor_snapshot(node, n, (int16_t *)(s_bulk + VIB_HEADER_SIZE), &first, &t_us, &odr, &fs);
        if (!got) {
            ack.status = VIB_ACK_UNAVAILABLE;
        }
    }
    send_packet(VIB_PKT_ACK, node, &ack, sizeof(ack));
    if (!got) {
        return;
    }
    /* cabecalho e CRC montados no proprio buffer, em volta das amostras */
    const vib_node_info_t *info = &g_node[node - 1];
    vib_header_t h = {
        .sync = {VIB_SYNC0, VIB_SYNC1},
        .version = VIB_PROTO_VERSION,
        .type = VIB_PKT_DATA,
        .node_id = node,
        .full_scale_g = fs,
        .sensor_type = info->sensor_type,
        .seq = s_seq++,
        .payload_len = (uint16_t)(got * 6),
        .timestamp_us = t_us,
        .first_sample = first,
        .odr_hz = info->odr_hz, /* nominal, como nos outros pacotes */
    };
    memcpy(s_bulk, &h, sizeof(h));
    size_t end = VIB_HEADER_SIZE + got * 6;
    uint16_t crc = vib_crc16(0xFFFF, s_bulk + 2, end - 2);
    s_bulk[end] = (uint8_t)(crc & 0xFF);
    s_bulk[end + 1] = (uint8_t)(crc >> 8);
    s_bulk_len = end + 2;
    s_bulk_pos = 0;
}

static void on_command(const vib_header_t *hdr, const uint8_t *payload, void *ctx)
{
    static uint8_t reply[sizeof(vib_edge_config_t) + 8];
    if (hdr->type < 0x80) {
        return;
    }
    if (hdr->type == VIB_CMD_SNAPSHOT) {
        start_snapshot(hdr, payload);
        return;
    }
    uint8_t type = 0, node = 0;
    uint16_t len = 0;
    if (edge_monitor_command(hdr, payload, &type, &node, reply, &len)) {
        send_packet(type, node, reply, len);
    }
}

/* ---------------------------------------------------------------- task */

static void on_result(uint8_t node, const vib_edge_metrics_t *m)
{
    metrics_msg_t msg = {.node = node, .m = *m};
    xQueueSend(s_metrics_q, &msg, 0);
}

static void can_task(void *arg)
{
    const int64_t status_period = (int64_t)CONFIG_VIB_CAN_STATUS_PERIOD_MS * 1000;
    const int frames_per_tick = (CONFIG_VIB_CAN_SNAPSHOT_FPS * TICK_MS + 999) / 1000;
    int64_t next_status[VIB_NODES] = {0}, next_heartbeat = 0;
    uint8_t last_state[VIB_NODES] = {0xFF, 0xFF};
    uint32_t metrics_count[VIB_NODES] = {0};
    TickType_t wake = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(TICK_MS));
        int64_t now = esp_timer_get_time();

        /* comandos recebidos */
        rx_frame_t r;
        while (xQueueReceive(s_rx_q, &r, 0) == pdTRUE) {
            if (r.id == ID_STREAM_RX) {
                vib_rx_feed(&s_rx, r.data, r.len, on_command, NULL);
            }
        }

        /* STATUS de cada mancal: periodico, ou na hora se o estado mudou */
        for (int ch = 0; ch < VIB_NODES; ch++) {
            vib_edge_metrics_t m;
            uint8_t data[8];
            bool ok = edge_monitor_last((uint8_t)(ch + 1), &m);
            vib_can_status_pack(ok ? &m : NULL, data);
            if (now >= next_status[ch] || data[0] != last_state[ch]) {
                can_send(ID_STATUS(ch + 1), data, 8, 5);
                last_state[ch] = data[0];
                next_status[ch] = now + status_period;
            }
        }

        /* resultados da analise: 1 a cada VIB_CAN_METRICS_DIV */
        metrics_msg_t msg;
        while (xQueueReceive(s_metrics_q, &msg, 0) == pdTRUE) {
            if (metrics_count[msg.node - 1]++ % CONFIG_VIB_CAN_METRICS_DIV == 0) {
                send_packet(VIB_PKT_METRICS, msg.node, &msg.m, sizeof(msg.m));
            }
        }

        /* heartbeat com as informacoes dos sensores, 1x/s */
        if (now >= next_heartbeat) {
            for (int ch = 0; ch < VIB_NODES; ch++) {
                send_status_packet(ch);
            }
            next_heartbeat = now + 1000000;
        }

        /* snapshot em andamento: alguns frames por volta, para nao ocupar a rede */
        for (int i = 0; i < frames_per_tick && s_bulk_pos < s_bulk_len; i++) {
            size_t k = s_bulk_len - s_bulk_pos < 8 ? s_bulk_len - s_bulk_pos : 8;
            if (!can_send(ID_BULK_TX, s_bulk + s_bulk_pos, (uint8_t)k, 0)) {
                break; /* sem slot livre agora: continua na proxima volta */
            }
            s_bulk_pos += k;
        }
    }
}

esp_err_t can_link_start(void)
{
    s_rx_q = xQueueCreate(64, sizeof(rx_frame_t));
    s_metrics_q = xQueueCreate(4, sizeof(metrics_msg_t));
    s_bulk = heap_caps_malloc(VIB_HEADER_SIZE + VIB_SNAPSHOT_MAX * 6 + VIB_CRC_SIZE, MALLOC_CAP_8BIT);
    if (!s_rx_q || !s_metrics_q || !s_bulk) {
        return ESP_ERR_NO_MEM;
    }
    vib_rx_init(&s_rx);

    twai_onchip_node_config_t cfg = {
        .io_cfg = {
            .tx = CONFIG_VIB_PIN_CAN_TX,
            .rx = CONFIG_VIB_PIN_CAN_RX,
            .quanta_clk_out = -1,
            .bus_off_indicator = -1,
        },
        .bit_timing = {.bitrate = CONFIG_VIB_CAN_BITRATE},
        /* -1 = retransmite ate receber ACK. No ESP32 classico QUALQUER valor finito liga o
         * modo single-shot (twai_hal_v1.c: .ss = retry_cnt != -1): o frame seria perdido ao
         * perder a arbitragem para o trafego do motor. Sem nenhum outro no na rede, os slots
         * enchem e can_send() descarta os frames novos depois do tempo de espera. */
        .fail_retry_cnt = -1,
        .tx_queue_depth = SLOTS,
    };
    esp_err_t err = twai_new_node_onchip(&cfg, &s_can);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "TWAI nao iniciou: %s", esp_err_to_name(err));
        return err;
    }
    /* so recebe os comandos destinados a este ESP32 (ignora o trafego do motor) */
    twai_mask_filter_config_t filt = {.id = ID_STREAM_RX, .mask = 0x7FF};
    twai_node_config_mask_filter(s_can, 0, &filt);
    twai_event_callbacks_t cbs = {.on_tx_done = on_tx_done, .on_rx_done = on_rx_done};
    ESP_ERROR_CHECK(twai_node_register_event_callbacks(s_can, &cbs, NULL));
    ESP_ERROR_CHECK(twai_node_enable(s_can));

    edge_monitor_on_result(on_result);
    BaseType_t ok = xTaskCreatePinnedToCore(can_task, "can", 4096, NULL, configMAX_PRIORITIES - 5, NULL, 0);
    ESP_LOGI(TAG, "CAN %d bit/s, IDs 0x%03X..0x%03X", CONFIG_VIB_CAN_BITRATE, BASE, BASE + 0xF);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

#else
esp_err_t can_link_start(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}
#endif
