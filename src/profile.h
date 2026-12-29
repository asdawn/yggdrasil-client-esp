#pragma once
#include <cstdint>
#include <string_view>

namespace xm {
// Stored as one NVS blob under a versioned key. Change the key with the layout.
struct Profile {
    char ssid[33]{}, wifi[65]{}, host[64]{}, account[17]{}, password[97]{};
    uint16_t port = 0;
    bool valid() const;
};

struct NetworkForm {
    std::string_view ssid, wifi, host, port, account, password;
    bool open;
};

// A null result indicates success. No values, including passwords, are echoed in errors.
const char *parseNetwork(const NetworkForm &form, const Profile &saved, Profile &candidate);
} // namespace xm
