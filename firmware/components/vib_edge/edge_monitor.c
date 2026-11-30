/*
 * edge_monitor.c — analise local dos 2 mancais, NVS, buzzer, saida de parada e botao.
 *
 * Fluxo de dados (ver edge_monitor.h):
 *   acquisition_task (Core 1, prio alta) --edge_monitor_feed(ch)--> anel do canal
 *   edge_task        (Core 1, prio baixa) a cada N/2 amostras novas de um canal,
 *                    copia as ultimas N, roda edge_core_analyze() e entrega o
 *                    resultado aos links (USB/CAN) pelas funcoes registradas
 *   esp_timer 50 ms  combina o estado dos 2 mancais e aciona buzzer / parada
 *
 * Memoria: cada canal tem o seu anel (4096 amostras = 24 KB) e o seu estado de
 * alarme; a area de trabalho da FFT (~37 KB) e UMA so, usada por um canal de
 * cada vez (edge_core_bind).
 *
 * Concorrencia: o anel tem 4096 amostras e a janela no maximo 2048. Mesmo que a
 * aquisicao escreva um bloco inteiro (1364 amostras) durante a copia, a regiao
 * copiada nao e sobrescrita; copy_latest() ainda confere isso.
 */
#include <math.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "nvs.h"
#include "sdkconfig.h"
#include "edge_core.h"
#include "edge_monitor.h"

static const char *TAG = "edge";

#define RING 4096u /* amostras XYZ por canal; potencia de 2 */
#define NVS_NS "vibedge"
#define TICK_MS 50

typedef struct {
    /* configuracao (protegida por s_mtx) */
    vib_edge_config_t cfg;
    vib_edge_baseline_t base;
    uint32_t base_gen;
    /* sensor e anel de amostras (escritos pela aquisicao) */
    float odr, gpl;                /* odr < 0: sensor ausente */
    int16_t *ring;                 /* RING * 3 */
    volatile uint32_t w;           /* total de amostras escritas */
    volatile uint32_t valid_from;  /* inicio do trecho continuo */
    uint32_t notified_at;
    volatile uint64_t last_t_us;
    uint64_t fs_t0;
    uint32_t fs_i0;
    volatile float fs_est;
    /* analise */
    edge_core_t core;
    bool core_ready;
    uint32_t base_gen_seen;
    vib_edge_metrics_t last;       /* ultimo resultado (protegido por s_mtx) */
    volatile int64_t last_us;      /* quando saiu o ultimo resultado */
    volatile uint8_t state;
    volatile bool reset_req;
    int64_t next_spec_us;          /* proximo espectro deste canal */
} channel_t;

static channel_t s_ch[EDGE_CHANNELS];
static SemaphoreHandle_t s_mtx;
static TaskHandle_t s_task;
static edge_result_cb_t s_cb[2];
static volatile bool s_silenced, s_trip_out;
static volatile int64_t s_test_buzzer_until, s_test_trip_until;
static uint32_t s_spec_period_ms;
static int s_spec_decim = 2;
/* pacote SPECTRUM: cabecalho + 3 eixos x ate EDGE_MAX_N/2 raias */
static uint8_t s_spec[sizeof(vib_edge_spectrum_hdr_t) + 3 * (EDGE_MAX_N / 2)];

static int baseline_ok(const vib_edge_baseline_t *b);

/* ================================================================ NVS (chaves cfg1/cfg2, base1/base2) */

static void nvs_load(void)
{
    nvs_handle_t h;
    bool open = nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK;
    for (int i = 0; i < EDGE_CHANNELS; i++) {
        channel_t *c = &s_ch[i];
        edge_default_config(&c->cfg);
        memset(&c->base, 0, sizeof(c->base));
        if (!open) {
            continue;
        }
        char key[8];
        vib_edge_config_t cfg;
        size_t len = sizeof(cfg);
        snprintf(key, sizeof(key), "cfg%d", i + 1);
        if (nvs_get_blob(h, key, &cfg, &len) == ESP_OK && len == sizeof(cfg) && edge_validate_config(&cfg) == 0) {
            c->cfg = cfg;
        }
        len = sizeof(c->base);
        snprintf(key, sizeof(key), "base%d", i + 1);
        if (nvs_get_blob(h, key, &c->base, &len) != ESP_OK || len != sizeof(c->base) || !baseline_ok(&c->base)) {
            memset(&c->base, 0, sizeof(c->base));
        }
        ESP_LOGI(TAG, "mancal %d: baseline com %u bandas", i + 1, c->base.n_bands);
    }
    if (open) {
        nvs_close(h);
    }
}

static esp_err_t nvs_save(const char *what, int ch, const void *data, size_t len)
{
    char key[8];
    snprintf(key, sizeof(key), "%s%d", what, ch + 1);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = data ? nvs_set_blob(h, key, data, len) : nvs_erase_key(h, key);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        err = ESP_OK;
    }
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

/* ================================================================ saidas */

static bool buzzer_on_hw;

static void buzzer(bool on)
{
#if CONFIG_VIB_PIN_BUZZER >= 0
    if (on == buzzer_on_hw) {
        return;
    }
    buzzer_on_hw = on;
#if CONFIG_VIB_BUZZER_PASSIVE
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, on ? 512 : 0); /* 50 % de 10 bits */
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
#else
    gpio_set_level(CONFIG_VIB_PIN_BUZZER, on);
#endif
#else
    (void)on;
#endif
}

static void trip_output(bool stop_motor)
{
    s_trip_out = stop_motor;
#if CONFIG_VIB_PIN_TRIP >= 0
#if CONFIG_VIB_TRIP_ACTIVE_HIGH
    gpio_set_level(CONFIG_VIB_PIN_TRIP, stop_motor ? 1 : 0);
#else
    gpio_set_level(CONFIG_VIB_PIN_TRIP, stop_motor ? 0 : 1); /* fail-safe: nivel alto = motor liberado */
#endif
#endif
}

static void outputs_init(void)
{
#if CONFIG_VIB_PIN_TRIP >= 0
    trip_output(false); /* estado definido ANTES de virar saida: motor liberado */
    gpio_config_t t = {.pin_bit_mask = 1ULL << CONFIG_VIB_PIN_TRIP, .mode = GPIO_MODE_OUTPUT};
    gpio_config(&t);
    trip_output(false);
#endif
#if CONFIG_VIB_PIN_BUZZER >= 0
#if CONFIG_VIB_BUZZER_PASSIVE
    ledc_timer_config_t tm = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = CONFIG_VIB_BUZZER_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&tm);
    ledc_channel_config_t chn = {
        .gpio_num = CONFIG_VIB_PIN_BUZZER,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
    };
    ledc_channel_config(&chn);
#else
    gpio_config_t b = {.pin_bit_mask = 1ULL << CONFIG_VIB_PIN_BUZZER, .mode = GPIO_MODE_OUTPUT};
    gpio_config(&b);
    gpio_set_level(CONFIG_VIB_PIN_BUZZER, 0);
#endif
#endif
#if CONFIG_VIB_PIN_ACK_BUTTON >= 0
    gpio_config_t k = {
        .pin_bit_mask = 1ULL << CONFIG_VIB_PIN_ACK_BUTTON,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&k);
#endif
}

/* Estado de um canal para as saidas: sem dados ha 3 s (ou sem sensor) conta como ALERTA. */
static uint8_t channel_state(channel_t *c, int64_t now, bool *stale)
{
    *stale = c->cfg.enabled && (c->odr < 0 || (c->odr > 0 && now - c->last_us > 3000000));
    if (!c->cfg.enabled || c->odr == 0) {
        return VIB_STATE_OK; /* canal desligado ou sensor ainda nao informado */
    }
    return (*stale && c->state == VIB_STATE_OK) ? VIB_STATE_WARN : c->state;
}

/* Roda a cada 50 ms (task do esp_timer): combina os 2 mancais e aciona as saidas. */
static void outputs_tick(void *arg)
{
    static uint32_t tick;
    static uint8_t prev = VIB_STATE_OK;
    static int btn_prev = 1;
    tick++;
    int64_t now = esp_timer_get_time();

#if CONFIG_VIB_PIN_ACK_BUTTON >= 0
    int btn = gpio_get_level(CONFIG_VIB_PIN_ACK_BUTTON);
    if (btn == 0 && btn_prev == 1) { /* apertou: silencia e rearma os dois mancais */
        s_silenced = true;
        for (int i = 0; i < EDGE_CHANNELS; i++) {
            s_ch[i].reset_req = true;
        }
    }
    btn_prev = btn;
#endif

    uint8_t buzz_state = VIB_STATE_OK; /* pior estado entre os canais com buzzer habilitado */
    bool trip = now < s_test_trip_until;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    for (int i = 0; i < EDGE_CHANNELS; i++) {
        channel_t *c = &s_ch[i];
        bool stale;
        uint8_t st = channel_state(c, now, &stale);
        if ((c->cfg.outputs & VIB_OUT_BUZZER) && st > buzz_state) {
            buzz_state = st;
        }
        if ((c->cfg.outputs & VIB_OUT_TRIP) && st == VIB_STATE_TRIP) {
            trip = true;
        }
    }
    xSemaphoreGive(s_mtx);

    if (buzz_state > prev || buzz_state == VIB_STATE_OK) {
        s_silenced = false; /* evento mais grave (ou tudo normal): volta a tocar */
    }
    prev = buzz_state;

    if (trip != s_trip_out) {
        trip_output(trip);
        if (trip) {
            ESP_LOGW(TAG, "SAIDA DE PARADA ACIONADA");
        }
    }
    /* PARADA = 250 ms liga/desliga; ALERTA = bip de 100 ms a cada 2 s */
    bool on = false;
    if (!s_silenced) {
        if (buzz_state == VIB_STATE_TRIP) {
            on = (tick / 5) % 2 == 0;
        } else if (buzz_state == VIB_STATE_WARN) {
            on = (tick % 40) < 2;
        }
    }
    buzzer(on || now < s_test_buzzer_until);
}

/* ================================================================ alimentacao (Core 1, prio alta) */

void edge_monitor_feed(int ch, const int16_t *xyz, uint32_t n, uint64_t t_us, bool gap)
{
    if (ch < 0 || ch >= EDGE_CHANNELS || !s_ch[ch].ring) {
        return;
    }
    channel_t *c = &s_ch[ch];
    uint32_t w = c->w;
    if (gap) {
        c->valid_from = w; /* janelas nao podem atravessar a lacuna */
        c->fs_t0 = 0;
        return;
    }
    for (uint32_t i = 0; i < n; i++) {
        uint32_t k = (w + i) & (RING - 1);
        c->ring[3 * k] = xyz[3 * i];
        c->ring[3 * k + 1] = xyz[3 * i + 1];
        c->ring[3 * k + 2] = xyz[3 * i + 2];
    }
    w += n;
    c->w = w;
    c->last_t_us = t_us;

    /* taxa real: (amostras) / (tempo) num intervalo longo */
    if (c->fs_t0 == 0) {
        c->fs_t0 = t_us;
        c->fs_i0 = w;
    } else if (t_us - c->fs_t0 > 2000000) {
        c->fs_est = (float)(w - c->fs_i0) / ((float)(t_us - c->fs_t0) * 1e-6f);
    }

    uint32_t hop = c->cfg.n_window / 2; /* leitura sem trava: so decide quando acordar */
    if (s_task && w - c->notified_at >= hop) {
        c->notified_at = w;
        xTaskNotify(s_task, 1u << ch, eSetBits);
    }
}

/* Copia as ultimas n amostras continuas do anel. Retorna false se nao ha n amostras
 * continuas ou se a aquisicao sobrescreveu a regiao durante a copia. */
static bool copy_latest(channel_t *c, uint32_t n, int16_t *dst, uint32_t *first)
{
    uint32_t w = c->w;
    if (w - c->valid_from < n) {
        return false;
    }
    for (uint32_t i = 0; i < n; i++) {
        uint32_t k = (w - n + i) & (RING - 1);
        dst[3 * i] = c->ring[3 * k];
        dst[3 * i + 1] = c->ring[3 * k + 1];
        dst[3 * i + 2] = c->ring[3 * k + 2];
    }
    if (c->w - w > RING - n) {
        return false;
    }
    if (first) {
        *first = w - n;
    }
    return true;
}

/* ================================================================ task de DSP (Core 1, prio baixa) */

static void analyze_channel(int ch, void *mem, int *mem_n, int *mem_wt, int16_t *win)
{
    channel_t *c = &s_ch[ch];
    if (c->odr <= 0) {
        return;
    }
    vib_edge_config_t cfg;
    static vib_edge_baseline_t base; /* 644 bytes: fora da pilha */
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    cfg = c->cfg;
    bool new_base = c->base_gen_seen != c->base_gen;
    base = c->base;
    c->base_gen_seen = c->base_gen;
    xSemaphoreGive(s_mtx);
    if (!cfg.enabled) {
        c->state = VIB_STATE_OK;
        return;
    }

    /* a area de trabalho e compartilhada: recalcula janela/FFT se o outro canal
     * a deixou com outra configuracao */
    if (!c->core_ready) {
        edge_core_init(&c->core, cfg.n_window, cfg.window_type, mem);
        c->core_ready = true;
        *mem_n = cfg.n_window;
        *mem_wt = cfg.window_type;
    } else if (cfg.n_window != *mem_n || cfg.window_type != *mem_wt || c->core.n != cfg.n_window ||
               c->core.window_type != cfg.window_type) {
        edge_core_bind(&c->core, cfg.n_window, cfg.window_type, mem);
        *mem_n = cfg.n_window;
        *mem_wt = cfg.window_type;
    }
    if (new_base) {
        edge_core_reset_baseline(&c->core);
    }
    if (c->reset_req) {
        c->reset_req = false;
        edge_core_reset_alarm(&c->core);
    }
    if (!copy_latest(c, cfg.n_window, win, NULL)) {
        return;
    }

    float fs = c->fs_est > 0 ? c->fs_est : c->odr;
    bool base_match = base.n_bands && base.n_window == cfg.n_window && base.window_type == cfg.window_type;
    int64_t now = esp_timer_get_time();
    if (s_spec_period_ms && c->next_spec_us == 0) {
        /* defasa os mancais em meio periodo: os espectros saem alternados e um nunca
         * encontra o canal da CAN ocupado pelo outro */
        c->next_spec_us = now + (int64_t)ch * s_spec_period_ms * 500;
    }
    bool want_spec = s_spec_period_ms && now >= c->next_spec_us;
    if (want_spec) {
        edge_core_request_spectrum(&c->core, s_spec + sizeof(vib_edge_spectrum_hdr_t), s_spec_decim);
        c->next_spec_us = now + (int64_t)s_spec_period_ms * 1000;
    }
    vib_edge_metrics_t m;
    edge_core_analyze(&c->core, win, c->gpl, fs, &cfg, base_match ? &base : NULL, &m);
    uint16_t spec_len = 0;
    if (want_spec) {
        vib_edge_spectrum_hdr_t h = {
            .window_seq = m.window_seq,
            .fs_hz = fs,
            .n_window = cfg.n_window,
            .n_bins = (uint16_t)edge_spectrum_bins(cfg.n_window, s_spec_decim),
            .decim = (uint8_t)s_spec_decim,
            .window_type = cfg.window_type,
            .db_min = EDGE_SPEC_DB_MIN,
            .db_step = EDGE_SPEC_DB_STEP,
        };
        memcpy(s_spec, &h, sizeof(h));
        spec_len = (uint16_t)(sizeof(h) + 3 * h.n_bins);
    }
    if (base.n_bands && !base_match) {
        m.flags |= VIB_MF_BASE_MISMATCH;
    }
    if (s_silenced) {
        m.flags |= VIB_MF_SILENCED;
    }
    if (s_trip_out) {
        m.flags |= VIB_MF_TRIP_OUT;
    }
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    c->last = m;
    xSemaphoreGive(s_mtx);
    c->state = m.state;
    c->last_us = esp_timer_get_time();
    for (int i = 0; i < 2; i++) {
        if (s_cb[i]) {
            s_cb[i]((uint8_t)(ch + 1), &m, spec_len ? s_spec : NULL, spec_len);
        }
    }
}

static void edge_task(void *arg)
{
    void *mem = heap_caps_malloc(edge_core_mem_size(EDGE_MAX_N), MALLOC_CAP_8BIT);
    int16_t *win = heap_caps_malloc((size_t)EDGE_MAX_N * 6, MALLOC_CAP_8BIT);
    if (!mem || !win) {
        ESP_LOGE(TAG, "sem memoria para a analise local");
        vTaskDelete(NULL);
    }
    int mem_n = 0, mem_wt = -1;
    for (;;) {
        uint32_t bits = 0;
        xTaskNotifyWait(0, UINT32_MAX, &bits, pdMS_TO_TICKS(1000));
        for (int ch = 0; ch < EDGE_CHANNELS; ch++) {
            if (bits & (1u << ch)) {
                analyze_channel(ch, mem, &mem_n, &mem_wt, win);
            }
        }
    }
}

/* ================================================================ API */

esp_err_t edge_monitor_init(void)
{
    s_mtx = xSemaphoreCreateMutex();
    if (!s_mtx) {
        return ESP_ERR_NO_MEM;
    }
    for (int i = 0; i < EDGE_CHANNELS; i++) {
        s_ch[i].ring = heap_caps_malloc(RING * 6, MALLOC_CAP_8BIT);
        if (!s_ch[i].ring) {
            return ESP_ERR_NO_MEM;
        }
    }
    nvs_load();
    outputs_init();

    const esp_timer_create_args_t ta = {.callback = outputs_tick, .name = "edge_out"};
    esp_timer_handle_t timer;
    ESP_ERROR_CHECK(esp_timer_create(&ta, &timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer, TICK_MS * 1000));

    /* Core 1, prioridade baixa: a aquisicao (prio maxima-2) sempre preempta */
    BaseType_t ok = xTaskCreatePinnedToCore(edge_task, "edge", 4096, NULL, 3, &s_task, 1);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

void edge_monitor_set_sensor(int ch, float odr_hz, float g_per_lsb)
{
    if (ch < 0 || ch >= EDGE_CHANNELS) {
        return;
    }
    s_ch[ch].gpl = g_per_lsb;
    s_ch[ch].odr = odr_hz;
    s_ch[ch].last_us = esp_timer_get_time();
}

void edge_monitor_spectrum_every(uint32_t period_ms, int decim)
{
    s_spec_decim = (decim == 1 || decim == 2 || decim == 4) ? decim : 2;
    s_spec_period_ms = period_ms;
}

void edge_monitor_on_result(edge_result_cb_t cb)
{
    for (int i = 0; i < 2; i++) {
        if (!s_cb[i]) {
            s_cb[i] = cb;
            return;
        }
    }
}

bool edge_monitor_last(uint8_t node, vib_edge_metrics_t *out)
{
    if (node < 1 || node > EDGE_CHANNELS) {
        return false;
    }
    channel_t *c = &s_ch[node - 1];
    bool stale;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    *out = c->last;
    channel_state(c, esp_timer_get_time(), &stale);
    bool ok = c->odr > 0 && c->cfg.enabled && !stale && c->last.window_seq != 0;
    xSemaphoreGive(s_mtx);
    if (ok && s_trip_out) {
        out->flags |= VIB_MF_TRIP_OUT;
    }
    return ok;
}

uint32_t edge_monitor_snapshot(uint8_t node, uint32_t n, int16_t *dst, uint32_t *first_index,
                               uint64_t *t_us, float *odr_hz, uint8_t *full_scale_g)
{
    if (node < 1 || node > EDGE_CHANNELS || n == 0 || n > VIB_SNAPSHOT_MAX) {
        return 0;
    }
    channel_t *c = &s_ch[node - 1];
    if (c->odr <= 0) {
        return 0;
    }
    for (int tries = 0; tries < 3; tries++) {
        if (copy_latest(c, n, dst, first_index)) {
            *t_us = c->last_t_us;
            *odr_hz = c->fs_est > 0 ? c->fs_est : c->odr;
            *full_scale_g = (uint8_t)(c->gpl * 32768.0f + 0.5f);
            return n;
        }
    }
    return 0;
}

static int baseline_ok(const vib_edge_baseline_t *b)
{
    if (b->n_bands > VIB_EDGE_MAX_BASE_BANDS || b->window_type > 2 ||
        (b->n_window != 1024 && b->n_window != 2048)) {
        return 0;
    }
    for (int i = 0; i < b->n_bands; i++) {
        if (!(b->f_lo[i] > 0.0f) || !(b->f_hi[i] > b->f_lo[i])) {
            return 0;
        }
        for (int a = 0; a < 3; a++) {
            if (!isfinite(b->mean_db[a][i])) {
                return 0;
            }
        }
    }
    return 1;
}

/* Aplica um comando a um canal. Retorna o status do ACK. */
static uint8_t command_channel(int ch, uint8_t type, const uint8_t *payload, uint16_t len)
{
    channel_t *c = &s_ch[ch];
    switch (type) {
    case VIB_CMD_SET_CONFIG: {
        vib_edge_config_t cfg;
        if (len != sizeof(cfg)) return VIB_ACK_BAD_LENGTH;
        memcpy(&cfg, payload, sizeof(cfg));
        if (edge_validate_config(&cfg) != 0) return VIB_ACK_BAD_VALUE;
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        c->cfg = cfg;
        xSemaphoreGive(s_mtx);
        c->reset_req = true; /* limites novos: recomeca contagens */
        ESP_LOGI(TAG, "mancal %d: nova configuracao (saidas 0x%02X)", ch + 1, cfg.outputs);
        return nvs_save("cfg", ch, &cfg, sizeof(cfg)) == ESP_OK ? VIB_ACK_OK : VIB_ACK_STORAGE;
    }
    case VIB_CMD_SET_BASELINE: {
        if (len != sizeof(vib_edge_baseline_t)) return VIB_ACK_BAD_LENGTH;
        static vib_edge_baseline_t b; /* so a task de link chama: sem disputa */
        memcpy(&b, payload, sizeof(b));
        if (!baseline_ok(&b)) return VIB_ACK_BAD_VALUE;
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        c->base = b;
        c->base_gen++;
        xSemaphoreGive(s_mtx);
        return nvs_save("base", ch, &b, sizeof(b)) == ESP_OK ? VIB_ACK_OK : VIB_ACK_STORAGE;
    }
    case VIB_CMD_CLEAR_BASE:
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        c->base.n_bands = 0;
        c->base_gen++;
        xSemaphoreGive(s_mtx);
        return nvs_save("base", ch, NULL, 0) == ESP_OK ? VIB_ACK_OK : VIB_ACK_STORAGE;
    case VIB_CMD_RESET_ALARM:
        c->reset_req = true;
        s_silenced = false;
        return VIB_ACK_OK;
    default:
        return VIB_ACK_UNKNOWN;
    }
}

bool edge_monitor_command(const vib_header_t *hdr, const uint8_t *payload,
                          uint8_t *reply_type, uint8_t *reply_node, uint8_t *reply, uint16_t *reply_len)
{
    if (hdr->node_id > EDGE_CHANNELS) {
        return false; /* mancal de outro ESP32 */
    }
    int first = hdr->node_id ? hdr->node_id - 1 : 0;           /* node 0 = os dois mancais */
    int last = hdr->node_id ? hdr->node_id - 1 : EDGE_CHANNELS - 1;
    vib_ack_payload_t ack = {.cmd = hdr->type, .status = VIB_ACK_OK, .cmd_seq = hdr->seq};
    uint16_t len = hdr->payload_len;
    *reply_node = hdr->node_id ? hdr->node_id : 1;

    if (hdr->type == VIB_CMD_GET_CONFIG) {
        channel_t *c = &s_ch[first];
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        memcpy(reply, &c->cfg, sizeof(c->cfg));
        reply[sizeof(c->cfg)] = c->base.n_bands;
        xSemaphoreGive(s_mtx);
        *reply_type = VIB_PKT_CONFIG;
        *reply_len = sizeof(vib_edge_config_t) + 1;
        *reply_node = (uint8_t)(first + 1);
        return true;
    }
    if (hdr->type == VIB_CMD_TEST_OUTPUT) {
        int64_t now = esp_timer_get_time();
        uint8_t what = len ? payload[0] : 0;
        if (what == 1 && CONFIG_VIB_PIN_BUZZER >= 0) {
            s_test_buzzer_until = now + 1000000;
        } else if (what == 2 && CONFIG_VIB_PIN_TRIP >= 0) {
            s_test_trip_until = now + 2000000;
        } else {
            ack.status = VIB_ACK_UNAVAILABLE;
        }
    } else {
        for (int ch = first; ch <= last; ch++) {
            uint8_t st = command_channel(ch, hdr->type, payload, len);
            if (st != VIB_ACK_OK) {
                ack.status = st;
            }
        }
    }
    memcpy(reply, &ack, sizeof(ack));
    *reply_type = VIB_PKT_ACK;
    *reply_len = sizeof(ack);
    return true;
}
