#include "game.h"
#include "portal.h"
#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#if __has_include("local.h")
#include "local.h"
#else
#include "local.example.h"
#endif

namespace {
constexpr int CS = 5, DC = 4, SD_CS = 22;
constexpr int buttons[] = {2, 13, 27, 35, 34, 12};
const SPISettings panel(20000000, MSBFIRST, SPI_MODE0);
xm::Game game;
WiFiClient client;
xm::Profile profile{XM_SSID, XM_WIFI_PASSWORD, XM_SERVER, XM_ACCOUNT, XM_PASSWORD, XM_PORT};
bool configured = false, provisioning = false, waitRelease = false, joining = false;
uint32_t lastAttempt = 0;
alignas(4) uint16_t lcd[160 * 128];

void command(uint8_t cmd, std::initializer_list<uint8_t> data = {}) {
    digitalWrite(DC, LOW);
    SPI.transfer(cmd);
    digitalWrite(DC, HIGH);
    for (uint8_t byte : data)
        SPI.transfer(byte);
}

void beginDisplay() {
    for (int pin : {CS, DC, SD_CS}) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, HIGH);
    }
    // GPIO19 is shared by TFT reset and SD MISO. Use software reset only.
    SPI.begin(18, -1, 23, CS);
    delay(125);
    SPI.beginTransaction(panel);
    digitalWrite(CS, LOW);
    command(0x01);
    delay(150);
    command(0x11);
    delay(150);
    command(0xb1, {1, 44, 45});
    command(0xb2, {1, 44, 45});
    command(0xb3, {1, 44, 45, 1, 44, 45});
    command(0xb4, {7});
    command(0xc0, {0xa2, 2, 0x84});
    command(0xc1, {0xc5});
    command(0xc2, {0x0a, 0});
    command(0xc3, {0x8a, 0x2a});
    command(0xc4, {0x8a, 0xee});
    command(0xc5, {0x0e});
    command(0x20);
    command(0x36, {XM_MADCTL});
    command(0x3a, {5});
    command(0x13);
    delay(10);
    command(0x29);
    delay(100);
    digitalWrite(CS, HIGH);
    SPI.endTransaction();
}

void displayFrame() {
    SPI.beginTransaction(panel);
    digitalWrite(CS, LOW);
    command(0x2a, {0, XM_X_OFFSET, 0, XM_X_OFFSET + 159});
    command(0x2b, {0, XM_Y_OFFSET, 0, XM_Y_OFFSET + 127});
    command(0x2c);
    SPI.writePixels(lcd, sizeof lcd);
    digitalWrite(CS, HIGH);
    SPI.endTransaction();
}

void draw() {
    static bool wasConnected = false;
    bool connected = WiFi.status() == WL_CONNECTED;
    if (connected != wasConnected && game.screen == xm::Title)
        game.dirty = true;
    wasConnected = connected;
    if (!game.dirty)
        return;
    const char *hint = !configured                ? "A 重新配网"
                       : game.screen == xm::Error ? "A 返回   长按B配网"
                       : connected                ? "已联网 上下选择 长按B配网"
                                                  : "未联网 上下选择 长按B配网";
    game.render(lcd, hint);
    game.dirty = false;
    displayFrame();
}

uint8_t readKeys(uint32_t ms) {
    static uint8_t last = 0, held = 0;
    static uint32_t since[6]{};
    for (int i = 0; i < 6; i++) {
        bool pressed =
            i == 4 && XM_A_MV > 0 ? analogReadMilliVolts(34) < XM_A_MV : !digitalRead(buttons[i]);
        uint8_t bit = 1 << i;
        if (pressed != bool(last & bit)) {
            last ^= bit;
            since[i] = ms;
        }
        if (ms - since[i] >= 18)
            held = (held & ~bit) | (last & bit);
    }
    return held;
}

void connectWifi() {
    lastAttempt = millis();
    WiFi.begin(profile.ssid, profile.wifi);
}

void startGame() {
    configured = profile.valid();
    joining = false;
    waitRelease = true;
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    if (!configured) {
        game.fail("尚未配置无线网络");
        return;
    }
    if (WiFi.status() != WL_CONNECTED || WiFi.SSID() != profile.ssid)
        connectWifi();
    game.setup(profile.account, profile.password, false, esp_random());
}

void startPortal() {
    client.stop();
    provisioning = xm::portal::open(profile);
    if (!provisioning) {
        startGame();
        game.fail("热点启动失败");
    }
}

bool requestSetup(uint32_t ms, uint8_t keys) {
    static bool held = false;
    static uint32_t since = 0;
    if (!(keys & xm::B) || (game.screen != xm::Title && game.screen != xm::Error)) {
        held = false;
        return false;
    }
    if (!held) {
        since = ms;
        held = true;
    }
    return ms - since >= 1500;
}

void network(uint32_t ms) {
    static uint32_t start = 0;
    if (game.screen == xm::Connecting) {
        if (!joining) {
            joining = true;
            start = ms;
            if (WiFi.status() != WL_CONNECTED && ms - lastAttempt >= 4000)
                connectWifi();
        }
        if (WiFi.status() != WL_CONNECTED) {
            if (ms - start > 15000) {
                game.fail("无线连接超时");
                joining = false;
            }
            return;
        }
        joining = false;
        if (!client.connect(profile.host, profile.port, 3000)) {
            game.fail("无法连接世界");
            return;
        }
        client.setNoDelay(true);
        game.connected();
    }
    if (!game.active()) {
        if (WiFi.status() != WL_CONNECTED && ms - lastAttempt >= 30000)
            connectWifi();
        if (client)
            client.stop();
        return;
    }
    uint8_t buf[512];
    for (int i = 0; i < 8 && client.available() && game.active(); i++) {
        int n = client.read(buf, sizeof buf);
        if (n <= 0)
            break;
        game.receive(buf, n);
    }
    if (!game.active()) {
        client.stop();
        return;
    }
    if (!client.connected() ||
        (game.used && client.write(game.tx, game.used) != size_t(game.used))) {
        client.stop();
        game.fail("连接中断 请重试");
    }
    game.used = 0;
}
} // namespace

void setup() {
    Serial.begin(115200);
    beginDisplay();
    for (int pin : buttons)
        pinMode(pin, pin >= 34 ? INPUT : INPUT_PULLUP);
    WiFi.persistent(false);
    xm::portal::load(profile);
    if (profile.valid())
        startGame();
    else
        startPortal();
    Serial.printf("Game %u bytes, LCD %u, free heap %u, MADCTL 0x%02X, color-CJK v1\n", sizeof game, sizeof lcd,
                  ESP.getFreeHeap(), unsigned(XM_MADCTL));
}

void loop() {
    uint32_t ms = millis();
    uint8_t keys = readKeys(ms);
    if (provisioning) {
        if (!xm::portal::tick(ms, keys))
            startGame();
        else if (xm::portal::render(lcd))
            displayFrame();
        delay(4);
        return;
    }
    // A key held when the portal closed must not open it again or log in.
    if (waitRelease) {
        waitRelease = keys != 0;
        keys = 0;
    }
    if (requestSetup(ms, keys) || (!configured && (keys & xm::A))) {
        startPortal();
        return;
    }
    if (!configured) {
        draw();
        delay(4);
        return;
    }
    game.tick(ms, keys);
    draw();
    network(ms);
    delay(4);
}
