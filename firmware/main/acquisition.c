/*
 * acquisition.c — leitura dos 2 acelerometros (Core 1, prioridade alta).
 *
 * Os dois sensores dividem o barramento SPI (SCLK/MOSI/MISO) e cada um tem o seu
 * CS e o seu pino de interrupcao:
 *
 *   mancal 1: CS1 / INT1        mancal 2: CS2 / INT2       (pinos no menuconfig)
 *
 * Uma unica task atende os dois:
 *   - LSM6DS3 / BMI160: o INT do sensor sobe quando a FIFO atinge o watermark ->
 *     a ISR acorda a task com o bit do canal;
 *   - ICM-20948 (sem watermark configuravel): lido a cada 5 ms (polling).
 * A cada despertar, a task drena a FIFO do sensor (SPI burst via DMA), entrega as
 * amostras a analise local (edge_monitor) e, se VIB_USB_RAW estiver ligado, junta
 * as amostras num bloco que vai para a USB.
 */
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "sdkconfig.h"
#include "vib_sensor.h"
#include "vib_protocol.h"
#include "edge_monitor.h"
#include "app.h"

static const char *TAG = "acq";

typedef struct {
    bool present;
    vib_sensor_t sens;
    int cs_pin, int_pin;
    vib_block_t *cur;        /* bloco sendo preenchido (USB) */
    uint32_t sample_index;   /* amostras lidas desde o boot */
    uint8_t pending_flags;   /* flags para o proximo bloco */
} channel_t;

static channel_t s_ch[VIB_NODES] = {
    {.cs_pin = CONFIG_VIB_PIN_CS1, .int_pin = CONFIG_VIB_PIN_INT1},
    {.cs_pin = CONFIG_VIB_PIN_CS2, .int_pin = CONFIG_VIB_PIN_INT2},
};
static TaskHandle_t s_task;
static int16_t *s_discard; /* buffer DMA quando nao ha bloco (sem USB ou pool cheio) */

static void IRAM_ATTR int_isr(void *arg)
{
    BaseType_t hp = pdFALSE;
    xTaskNotifyFromISR(s_task, 1u << (uint32_t)arg, eSetBits, &hp); /* bit = canal */
    portYIELD_FROM_ISR(hp);
}

static void send_block(int ch)
{
    vib_block_t *blk = s_ch[ch].cur;
    s_ch[ch].cur = NULL;
    if (xQueueSend(g_tx_q, &blk, 0) != pdTRUE) {
        xQueueSend(g_free_q, &blk, 0);
        g_node[ch].block_drops++;
    }
}

/* Le tudo o que ha na FIFO de um sensor. */
static void drain(int ch)
{
    channel_t *c = &s_ch[ch];
    vib_node_info_t *info = &g_node[ch];

    for (int guard = 0; guard < 8; guard++) {
        /* pega um bloco livre, se a USB bruta estiver ligada */
        if (!c->cur && g_free_q && xQueueReceive(g_free_q, &c->cur, 0) == pdTRUE) {
            c->cur->n_samples = 0;
            c->cur->node_id = (uint8_t)(ch + 1);
            c->cur->flags = c->pending_flags;
            c->pending_flags = 0;
        }
        int16_t *dst = c->cur ? c->cur->data + (size_t)c->cur->n_samples * 3 : s_discard;
        uint32_t room = c->cur ? VIB_BLOCK_MAX_SAMPLES - c->cur->n_samples : VIB_BLOCK_MAX_SAMPLES;

        uint64_t t_us = esp_timer_get_time();
        uint32_t n = 0;
        bool overrun = false;
        if (vib_sensor_fifo_read(&c->sens, dst, room, &n, &overrun) != ESP_OK) {
            return;
        }
        if (overrun) {
            /* Perda dentro do sensor (nao deveria ocorrer): fecha o bloco atual para
             * nao misturar os dois lados da lacuna e estima as perdidas (1 FIFO). */
            info->fifo_overruns++;
            if (c->cur && c->cur->n_samples) {
                send_block(ch);
            }
            c->pending_flags |= VIB_FLAG_FIFO_OVERRUN;
            c->sample_index += c->sens.fifo_capacity_samples;
            edge_monitor_feed(ch, NULL, 0, t_us, true);
            return;
        }
        if (n == 0) {
            return;
        }
        edge_monitor_feed(ch, dst, n, t_us, false); /* analise local, sempre */
        if (n * 3 > info->max_fifo_words) {
            info->max_fifo_words = (uint16_t)(n * 3);
        }
        if (!c->cur) {
            if (g_free_q) { /* havia USB bruta, mas o pool estava cheio */
                info->block_drops++;
                c->pending_flags |= VIB_FLAG_BLOCK_DROP;
            }
            c->sample_index += n;
        } else {
            if (c->cur->n_samples == 0) {
                c->cur->first_sample = c->sample_index;
            }
            c->cur->n_samples += n;
            c->cur->timestamp_us = t_us;
            c->sample_index += n;
            if (c->cur->n_samples >= c->sens.watermark_samples ||
                VIB_BLOCK_MAX_SAMPLES - c->cur->n_samples < 2) {
                send_block(ch);
            }
        }
        if (n < room) {
            return; /* leu tudo que havia */
        }
    }
}

static void acquisition_task(void *arg)
{
    /* interrupcoes instaladas a partir do Core 1 (atendidas no mesmo nucleo) */
    gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
    bool any_polled = false;
    TickType_t irq_timeout = portMAX_DELAY;
    for (int ch = 0; ch < VIB_NODES; ch++) {
        channel_t *c = &s_ch[ch];
        if (!c->present) {
            continue;
        }
        if (c->sens.use_irq) {
            gpio_config_t io = {
                .pin_bit_mask = 1ULL << c->int_pin,
                .mode = GPIO_MODE_INPUT,
                .pull_down_en = GPIO_PULLDOWN_ENABLE,
                .intr_type = GPIO_INTR_POSEDGE,
            };
            gpio_config(&io);
            gpio_isr_handler_add(c->int_pin, int_isr, (void *)(uint32_t)ch);
            /* timeout de seguranca: ~3 periodos de watermark recuperam uma borda perdida */
            TickType_t t = pdMS_TO_TICKS(3 * 1000 * c->sens.watermark_samples / c->sens.odr_hz + 10);
            if (t < irq_timeout) {
                irq_timeout = t;
            }
        } else {
            any_polled = true;
        }
    }
    const TickType_t wait = any_polled ? pdMS_TO_TICKS(5) : irq_timeout;
    TickType_t last_irq_read[VIB_NODES] = {0};
    uint32_t bits = (1u << VIB_NODES) - 1; /* primeira volta: le todos (FIFO pode ja estar cheia) */

    for (;;) {
        TickType_t now = xTaskGetTickCount();
        for (int ch = 0; ch < VIB_NODES; ch++) {
            channel_t *c = &s_ch[ch];
            if (!c->present) {
                continue;
            }
            bool irq_due = c->sens.use_irq &&
                           ((bits & (1u << ch)) || now - last_irq_read[ch] > irq_timeout);
            if (!c->sens.use_irq || irq_due) {
                drain(ch);
                last_irq_read[ch] = now;
            }
        }
        bits = 0;
        xTaskNotifyWait(0, UINT32_MAX, &bits, wait);
    }
}

/* Inicializa um sensor. Retorna true se ele respondeu. */
static bool start_sensor(int ch)
{
    channel_t *c = &s_ch[ch];
    vib_sensor_config_t cfg = {
        .host = SPI3_HOST, /* VSPI no ESP32 classico */
        .pin_sclk = CONFIG_VIB_PIN_SCLK,
        .pin_mosi = CONFIG_VIB_PIN_MOSI,
        .pin_miso = CONFIG_VIB_PIN_MISO,
        .pin_cs = c->cs_pin,
        .max_clock_hz = CONFIG_VIB_SPI_CLOCK_HZ,
        .full_scale_g = CONFIG_VIB_FS_G,
        .watermark_samples = CONFIG_VIB_WTM_SAMPLES,
        .forced = (vib_sensor_type_t)CONFIG_VIB_SENSOR_TYPE,
    };
    vib_node_info_t *info = &g_node[ch];
    if (vib_sensor_init(&cfg, &c->sens) != ESP_OK) {
        ESP_LOGE(TAG, "mancal %d: sensor nao respondeu (CS GPIO%d)", ch + 1, c->cs_pin);
        info->who_am_i = 0;
        edge_monitor_set_sensor(ch, -1.0f, 0.0f); /* buzzer avisa: sem sensor */
        return false;
    }
    info->who_am_i = c->sens.chip_id;
    info->sensor_type = (uint8_t)c->sens.type;
    info->odr_hz = c->sens.odr_hz;
    info->bandwidth_hz = c->sens.bandwidth_hz;
    info->wtm_samples = c->sens.watermark_samples;
    info->full_scale_g = c->sens.full_scale_g;
    edge_monitor_set_sensor(ch, (float)c->sens.odr_hz, (float)c->sens.full_scale_g / 32768.0f);
    ESP_LOGI(TAG, "mancal %d: %s", ch + 1, vib_sensor_type_name(c->sens.type));
    c->present = true;
    return true;
}

int acquisition_start(void)
{
    /* Os dois CS em nivel alto ANTES de qualquer trafego SPI: senao o sensor que
     * ainda nao foi configurado tambem responderia. */
    for (int ch = 0; ch < VIB_NODES; ch++) {
        gpio_config_t io = {.pin_bit_mask = 1ULL << s_ch[ch].cs_pin, .mode = GPIO_MODE_OUTPUT};
        gpio_config(&io);
        gpio_set_level(s_ch[ch].cs_pin, 1);
    }
    int found = 0;
    for (int ch = 0; ch < VIB_NODES; ch++) {
        found += start_sensor(ch) ? 1 : 0;
    }
    if (!found) {
        return 0;
    }
    s_discard = heap_caps_malloc(VIB_BLOCK_MAX_SAMPLES * 6, MALLOC_CAP_DMA);
    if (!s_discard ||
        xTaskCreatePinnedToCore(acquisition_task, "acq", 4096, NULL, configMAX_PRIORITIES - 2, &s_task, 1) != pdPASS) {
        ESP_LOGE(TAG, "sem memoria para a aquisicao");
        return 0;
    }
    return found;
}
