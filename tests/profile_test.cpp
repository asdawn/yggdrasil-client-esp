#include "profile.h"
#include <cassert>
#include <cstring>
#include <string>

using namespace xm;
int main() {
    Profile empty{}, saved{}, next{};
    const NetworkForm initial{"客厅 & 2.4G", "pw+12345",       "192.168.1.10", "54321",
                              "hero_1",      "Test password+", false};
    assert(!empty.valid());
    assert(!parseNetwork(initial, empty, saved));
    assert(saved.valid());
    assert(saved.ssid == initial.ssid && saved.wifi == initial.wifi);
    assert(saved.port == 54321 && saved.password == initial.password);

    // Never substitute the old key on a different SSID or the old login on another server.
    auto f = initial;
    f.wifi = f.password = "";
    assert(!parseNetwork(f, saved, next));
    assert(next.wifi == initial.wifi && next.password == initial.password);
    f.ssid = "Other";
    assert(parseNetwork(f, saved, next));
    assert(next.ssid == initial.ssid);
    f.open = true;
    assert(!parseNetwork(f, saved, next) && next.wifi[0] == 0);
    f.wifi = "wrong";
    assert(parseNetwork(f, saved, next));
    f = initial;
    f.password = "";
    f.host = "games.lan";
    assert(parseNetwork(f, saved, next));
    f.host = initial.host;
    f.port = "17781";
    assert(parseNetwork(f, saved, next));
    f.port = initial.port;
    f.account = "another";
    assert(parseNetwork(f, saved, next));

    for (auto port : {"0", "65536", "-1", " 10", "22x", ""}) {
        f = initial;
        f.port = port;
        assert(parseNetwork(f, saved, next));
    }
    for (auto host : {"", "localhost", "127.0.0.1", "0.0.0.0", "192.168.1.260", "192.168.1", "a..b",
                      "http://game", "games.lan:1234"}) {
        f = initial;
        f.host = host;
        assert(parseNetwork(f, saved, next));
    }
    f = initial;
    f.ssid = std::string_view("one\0two", 7);
    assert(parseNetwork(f, saved, next));
    f.ssid = "超过三十二个字节的无线名称";
    assert(parseNetwork(f, saved, next));
    f = initial;
    f.wifi = "short";
    assert(parseNetwork(f, saved, next));
    f = initial;
    f.account = "a";
    assert(parseNetwork(f, saved, next));

    std::string ssid(32, 'w'), key(64, 'b'), password(96, '#');
    f = {ssid, key, "games.lan", "65535", "1234567890123456", password, false};
    assert(!parseNetwork(f, empty, next) && next.valid());
    password.push_back('!');
    f.password = password;
    assert(parseNetwork(f, empty, next));
    // Corrupt or truncated storage must never be used as a C string.
    memset(next.ssid, 'x', sizeof next.ssid);
    assert(!next.valid());
    return 0;
}
