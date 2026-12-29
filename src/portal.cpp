#include "portal.h"
#include "game.h"
#include "portal_page.h"
#include <Arduino.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>

namespace xm::portal {
namespace {
const IPAddress ip(192, 168, 4, 1);
constexpr char url[] = "http://192.168.4.1/";
constexpr char storeName[] = "xiaomiao";
constexpr char storeKey[] = "network-v1";
constexpr uint32_t idleLimit = 300000, joinLimit = 18000;
enum Stage { Ready, Pending, Testing, Failed, StorageError, Saved };
Stage stage;
Profile *current;
Profile candidate;
char ssid[22], key[9], token[33];
uint32_t changed;
bool released, dirty;
WebServer http(ip, 80);
DNSServer dns;

void change(Stage state) {
    stage = state;
    changed = millis();
    dirty = true;
}

bool store() {
    Preferences nvs;
    if (!nvs.begin(storeName, false))
        return false;
    // One write for all six fields, only after DHCP succeeds.
    return nvs.putBytes(storeKey, &candidate, sizeof candidate) == sizeof candidate;
}

String escaped(const char *s) {
    String value(s);
    value.replace("&", "&amp;");
    value.replace("\"", "&quot;");
    value.replace("<", "&lt;");
    value.replace(">", "&gt;");
    value.replace("@", "&#64;");
    return value;
}

bool localHost() {
    String host = http.hostHeader();
    return host == "192.168.4.1" || host == "192.168.4.1:80";
}

void page(const char *error = nullptr) {
    const bool testing = stage == Pending || stage == Testing;
    String html;
    html.reserve(4608);
    html += pageStart;
    if (testing)
        html += "<meta http-equiv=\"refresh\" content=\"2;url=/\">";
    html += pageHeading;
    if (testing) {
        html += "<aside>正在测试 Wi-Fi，请等待约 20 秒。若手机断开热点，请查看掌机屏幕。</aside>";
    } else if (stage == Saved) {
        html += "<aside>Wi-Fi 已连接，设置已保存。请回到掌机，按 A 登录游戏。</aside>";
    } else {
        if (error || stage != Ready) {
            html += "<aside>";
            html += error ? error
                    : stage == StorageError
                        ? "存储失败，请重试。"
                        : "无法连接，请检查名称、密码和 2.4 GHz 信号。原设置已保留。";
            html += "</aside>";
        }
        const Profile &p = stage == Ready ? *current : candidate;
        // Preserve the user's non-secret fields when the form needs correcting.
        auto field = [error](const char *name, const char *fallback) {
            return error ? escaped(http.arg(name).c_str()) : escaped(fallback);
        };
        html += formBody;
        html.replace("@TOKEN@", token);
        html.replace("@PORT@", field("port", String(p.port ? p.port : 54321).c_str()));
        html.replace("@HOST@", field("host", current->valid() || stage != Ready ? p.host : ""));
        html.replace("@USER@", field("account", p.account));
        html.replace("@SSID@", field("ssid", p.ssid));
    }
    html += "</main></body></html>";
    http.sendHeader("Cache-Control", "no-store");
    http.sendHeader("Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; "
                                               "form-action 'self'; frame-ancestors 'none'");
    http.send(error ? 400 : 200, "text/html; charset=utf-8", html);
}

void redirect() {
    http.sendHeader("Location", url);
    http.send(302, "text/plain", "");
}

void submit() {
    if (!localHost() || http.clientContentLength() <= 0 || http.clientContentLength() > 1536 ||
        http.arg("token") != token) {
        http.send(403, "text/plain; charset=utf-8", "请重新打开掌机上的网址。");
        return;
    }
    if (stage == Pending || stage == Testing || stage == Saved) {
        page();
        return;
    }
    auto view = [](const String &s) { return std::string_view(s.c_str(), s.length()); };
    const char *error =
        parseNetwork({view(http.arg("ssid")), view(http.arg("wifi")), view(http.arg("host")),
                      view(http.arg("port")), view(http.arg("account")), view(http.arg("password")),
                      http.arg("open") == "1"},
                     *current, candidate);
    if (error) {
        page(error);
        return;
    }
    change(Pending);
    page();
}

void routes() {
    http.on("/", HTTP_GET, []() {
        if (localHost())
            page();
        else
            redirect();
    });
    http.on("/save", HTTP_POST, submit);
    http.onNotFound(redirect);
}

void retry(Stage reason) {
    WiFi.disconnect();
    WiFi.mode(WIFI_AP);
    dns.start(53, "*", ip);
    change(reason);
}
} // namespace

void load(Profile &profile) {
    Preferences nvs;
    Profile record{};
    if (nvs.begin(storeName, true) && nvs.getBytesLength(storeKey) == sizeof record &&
        nvs.getBytes(storeKey, &record, sizeof record) == sizeof record && record.valid())
        profile = record;
}

bool open(Profile &profile) {
    static bool installed = false;
    if (!installed) {
        routes();
        installed = true;
    }
    current = &profile;
    released = false;
    WiFi.setAutoReconnect(false);
    WiFi.disconnect();
    if (!WiFi.mode(WIFI_AP))
        return false;
    snprintf(ssid, sizeof ssid, "XiaoMiao-%04X", unsigned(ESP.getEfuseMac() >> 32) & 0xffff);
    // Eight digits are the shortest numeric passphrase accepted by WiFi.softAP.
    for (size_t i = 0; i < sizeof key - 1; i++)
        key[i] = char('0' + esp_random() % 10);
    key[sizeof key - 1] = '\0';
    for (int i = 0; i < 4; i++)
        snprintf(token + 8 * i, 9, "%08lx", (unsigned long)esp_random());
    if (!WiFi.softAP(ssid, key, 1, 0, 1) || !WiFi.softAPConfig(ip, ip, IPAddress(255, 255, 255, 0)))
        return false;
    dns.start(53, "*", ip);
    http.begin();
    Serial.printf("Setup AP ready, %u digits\n", unsigned(strlen(key)));
    change(Ready);
    return true;
}

bool tick(uint32_t ms, uint8_t keys) {
    if (!(keys & B))
        released = true;
    const uint32_t elapsed = ms - changed;
    if ((stage == Saved && elapsed >= 3500) ||
        (stage != Saved && ((released && (keys & B)) || elapsed >= idleLimit))) {
        http.stop();
        dns.stop();
        if (stage != Saved)
            WiFi.disconnect();
        WiFi.mode(WIFI_STA);
        WiFi.setAutoReconnect(true);
        candidate = {};
        current = nullptr;
        return false;
    }
    if (stage == Ready || stage == Failed || stage == StorageError)
        dns.processNextRequest();
    if (stage == Pending && elapsed >= 700) {
        // Finish delivering the HTTP response before the radio may switch channels.
        dns.stop();
        WiFi.begin(candidate.ssid, candidate.wifi);
        change(Testing);
    } else if (stage == Testing) {
        if (WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0) &&
            WiFi.SSID() == candidate.ssid) {
            if (store()) {
                *current = candidate;
                change(Saved);
            } else {
                retry(StorageError);
            }
        } else if (elapsed >= joinLimit) {
            retry(Failed);
        }
    }
    http.handleClient();
    return true;
}

bool render(uint16_t *pixels) {
    if (!dirty)
        return false;
    dirty = false;
    const char *status = stage == Saved          ? "已连接 设置已保存"
                         : stage == Failed       ? "连接失败 请重新提交"
                         : stage == StorageError ? "保存失败 请重试"
                         : stage == Ready        ? "手机连接下方热点"
                                                 : "正在测试无线网络";
    renderPortal(pixels, ssid, key, url, status, stage == Saved);
    return true;
}
} // namespace xm::portal
