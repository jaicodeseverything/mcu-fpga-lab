#include "wifi_runtime.h"
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"

#define WIFI_UDP_PORT 4242

static const char *TAG = "fpga_wifi";
static bool s_inited = false;
static bool s_present = false;
static bool s_started = false;
static volatile bool s_connected = false;
static volatile bool s_rx_bit = false;
static int s_sock = -1;
static struct sockaddr_in s_peer;
static bool s_have_peer = false;

static void close_socket(void) {
    if (s_sock >= 0) {
        close(s_sock);
        s_sock = -1;
    }
}

static void open_socket(void) {
    if (s_sock >= 0) return;
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    if (fd < 0) {
        ESP_LOGW(TAG, "UDP socket create failed: errno %d", errno);
        return;
    }
    struct sockaddr_in local = {0};
    local.sin_family = AF_INET;
    local.sin_port = htons(WIFI_UDP_PORT);
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (struct sockaddr *)&local, sizeof(local)) < 0) {
        ESP_LOGW(TAG, "UDP bind failed: errno %d", errno);
        close(fd);
        return;
    }
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    s_sock = fd;
    ESP_LOGI(TAG, "UDP listening on port %d", WIFI_UDP_PORT);
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data) {
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        close_socket();
        if (s_started) esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "Wi-Fi connected, IP: " IPSTR, IP2STR(&event->ip_info.ip));
        s_connected = true;
        open_socket();
    }
}

static bool ensure_init(void) {
    if (s_inited) return s_present;
    s_inited = true;
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "esp_netif_init failed: %s", esp_err_to_name(err));
        return false;
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "event loop failed: %s", esp_err_to_name(err));
        return false;
    }
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_init failed: %s", esp_err_to_name(err));
        return false;
    }
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL);
    s_present = true;
    return true;
}

void lab_wifi_stop(void) {
    s_started = false;
    s_connected = false;
    s_rx_bit = false;
    s_have_peer = false;
    close_socket();
    if (s_present) {
        esp_wifi_disconnect();
        esp_wifi_stop();
    }
}

void lab_wifi_configure(const char *path) {
    lab_wifi_stop();
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char buf[256];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    int extra = fgetc(f);
    int err = ferror(f);
    fclose(f);
    if (err || extra != EOF || memchr(buf, 0, n)) {
        memset(buf, 0, sizeof(buf));
        ESP_LOGW(TAG, "Invalid wifi.txt");
        return;
    }
    buf[n] = 0;
    char *lines[3];
    char *p = buf;
    for (int i = 0; i < 3; i++) {
        lines[i] = p;
        char *e = strchr(p, '\n');
        if (!e && i < 2) {
            memset(buf, 0, sizeof(buf));
            ESP_LOGW(TAG, "wifi.txt must have 3 lines (SSID, password, peer IPv4)");
            return;
        }
        if (e) *e = 0;
        size_t len = strlen(p);
        if (len && p[len - 1] == '\r') p[len - 1] = 0;
        if (e) p = e + 1;
    }
    struct in_addr addr;
    if (!*lines[0] || strlen(lines[0]) > 32 || strlen(lines[1]) > 63 ||
        inet_pton(AF_INET, lines[2], &addr) != 1) {
        memset(buf, 0, sizeof(buf));
        ESP_LOGW(TAG, "Invalid SSID, password, or peer IPv4 in wifi.txt");
        return;
    }
    if (!ensure_init()) {
        memset(buf, 0, sizeof(buf));
        return;
    }
    memset(&s_peer, 0, sizeof(s_peer));
    s_peer.sin_family = AF_INET;
    s_peer.sin_port = htons(WIFI_UDP_PORT);
    s_peer.sin_addr = addr;
    s_have_peer = true;

    wifi_config_t wcfg = {0};
    strncpy((char *)wcfg.sta.ssid, lines[0], sizeof(wcfg.sta.ssid) - 1);
    if (*lines[1]) {
        strncpy((char *)wcfg.sta.password, lines[1], sizeof(wcfg.sta.password) - 1);
        wcfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    } else {
        wcfg.sta.threshold.authmode = WIFI_AUTH_OPEN;
    }
    memset(buf, 0, sizeof(buf));

    esp_err_t rc = esp_wifi_set_mode(WIFI_MODE_STA);
    if (rc == ESP_OK) rc = esp_wifi_set_config(WIFI_IF_STA, &wcfg);
    if (rc == ESP_OK) {
        s_started = true;
        rc = esp_wifi_start();
    }
    if (rc != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi start failed: %s", esp_err_to_name(rc));
        lab_wifi_stop();
    } else {
        ESP_LOGI(TAG, "Wi-Fi connecting (UDP port %d)", WIFI_UDP_PORT);
    }
}

void lab_wifi_poll(void) {
    if (s_sock < 0) return;
    uint8_t b = 0;
    while (recvfrom(s_sock, &b, 1, 0, NULL, NULL) == 1) {
        s_rx_bit = (b & 1) != 0;
    }
}

bool lab_wifi_present(void) { return s_present; }
bool lab_wifi_connected(void) { return s_connected; }
bool lab_wifi_rx(void) { return s_rx_bit; }

void lab_wifi_tx(bool bit) {
    if (!s_connected || !s_have_peer || s_sock < 0) return;
    uint8_t b = bit ? 1 : 0;
    sendto(s_sock, &b, 1, 0, (struct sockaddr *)&s_peer, sizeof(s_peer));
}
