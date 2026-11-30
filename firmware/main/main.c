/*
 * main.c — no de monitoramento de vibracao: 1 ESP32 + 2 acelerometros (1 por mancal).
 *
 * Ordem de partida:
 *   1. NVS e alarme local (saida de parada ja em "motor liberado")
 *   2. pool de blocos para a USB (so se VIB_USB_RAW)
 *   3. links: USB (sempre) e CAN (se VIB_CAN_ENABLE)
 *   4. sensores e aquisicao
 * Visao geral das partes: app.h. Pinos: idf.py menuconfig -> "Vibration Node".
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "sdkconfig.h"
#include "edge_monitor.h"
#include "app.h"

static const char *TAG = "main";

vib_node_info_t g_node[VIB_NODES];
QueueHandle_t g_free_q;
QueueHandle_t g_tx_q;

static void make_usb_pool(void)
{
#if CONFIG_VIB_USB_RAW
    g_free_q = xQueueCreate(VIB_POOL_BLOCKS, sizeof(vib_block_t *));
    g_tx_q = xQueueCreate(VIB_POOL_BLOCKS, sizeof(vib_block_t *));
    for (int i = 0; i < VIB_POOL_BLOCKS; i++) {
        vib_block_t *b = heap_caps_aligned_alloc(4, sizeof(vib_block_t), MALLOC_CAP_DMA);
        ESP_ERROR_CHECK(b ? ESP_OK : ESP_ERR_NO_MEM);
        xQueueSend(g_free_q, &b, 0);
    }
#endif
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS indisponivel: %s", esp_err_to_name(err));
    }
    if (edge_monitor_init() != ESP_OK) {
        ESP_LOGE(TAG, "alarme local nao iniciado (memoria)");
    }

    make_usb_pool();
    /* Links antes dos sensores: mesmo sem sensor o PC recebe STATUS com
     * who_am_i = 0, o que ajuda a diagnosticar a fiacao. */
    ESP_ERROR_CHECK(usb_link_start());
#if CONFIG_VIB_CAN_ENABLE
    if (can_link_start() != ESP_OK) {
        ESP_LOGE(TAG, "CAN indisponivel; seguindo so com a USB");
    }
#endif

    int found = acquisition_start();
    ESP_LOGI(TAG, "%d de %d sensores encontrados; memoria livre: %u bytes", found, VIB_NODES,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT));
}
