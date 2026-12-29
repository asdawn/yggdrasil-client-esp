#include "profile.h"
#include <cstring>

namespace xm {
namespace {
using View = std::string_view;
bool digit(char c) {
    return c >= '0' && c <= '9';
}
bool letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool serverName(View host) {
    if (host.empty() || host.size() > 63 || host == "localhost")
        return false;
    const bool numeric = host.find_first_not_of("0123456789.") == View::npos;
    int parts = 0;
    while (true) {
        auto dot = host.find('.');
        View part = host.substr(0, dot);
        if (part.empty() || part.front() == '-' || part.back() == '-')
            return false;
        ++parts;
        if (numeric) {
            if (part.size() > 3 || (part.size() > 1 && part.front() == '0'))
                return false;
            int octet = 0;
            for (char c : part)
                octet = octet * 10 + c - '0';
            if (octet > 255 || (parts == 1 && (octet == 0 || octet == 127 || octet >= 224)))
                return false;
        } else {
            for (char c : part)
                if (!digit(c) && !letter(c) && c != '-')
                    return false;
        }
        if (dot == View::npos)
            return !numeric || parts == 4;
        host.remove_prefix(dot + 1);
    }
}

bool validAccount(View user) {
    if (user.size() < 2 || user.size() > 16 || user.front() == ' ' || user.back() == ' ' ||
        user.find("  ") != View::npos)
        return false;
    for (char c : user)
        if (!digit(c) && !letter(c) && c != '-' && c != '_' && c != '.' && c != ' ')
            return false;
    return true;
}

bool validKey(View key) {
    if (key.empty())
        return true;
    if (key.size() == 64)
        return key.find_first_not_of("0123456789abcdefABCDEF") == View::npos;
    return key.size() >= 8 && key.size() <= 63;
}

template <size_t N> bool copy(char (&out)[N], View s) {
    if (s.size() >= N || s.find('\0') != View::npos)
        return false;
    if (!s.empty())
        memcpy(out, s.data(), s.size());
    out[s.size()] = 0;
    return true;
}
} // namespace

bool Profile::valid() const {
    // Check termination before treating any bytes loaded from flash as C strings.
    if (ssid[32] || wifi[64] || host[63] || account[16] || password[96])
        return false;
    return ssid[0] && validKey(wifi) && serverName(host) && port && validAccount(account) &&
           password[0];
}

const char *parseNetwork(const NetworkForm &f, const Profile &saved, Profile &result) {
    Profile next{};
    const bool known = saved.valid();
    if (!copy(next.ssid, f.ssid) || !next.ssid[0])
        return "Wi-Fi 名称需要 1 至 32 字节。";
    if (f.open && !f.wifi.empty())
        return "选择开放网络时请清空 Wi-Fi 密码。";
    View wifi = f.wifi;
    if (!f.open && wifi.empty()) {
        if (!known || f.ssid != saved.ssid || !saved.wifi[0])
            return "请输入此网络的 Wi-Fi 密码，或明确选择开放网络。";
        wifi = saved.wifi;
    }
    if (!copy(next.wifi, wifi) || !validKey(wifi))
        return "Wi-Fi 密码需要 8 至 63 字节，或 64 位十六进制密钥。";
    if (!copy(next.host, f.host) || !serverName(f.host))
        return "请填写服务器的局域网 IPv4 地址或主机名，端口单独填写。";
    if (f.port.empty() || f.port.size() > 5)
        return "端口范围为 1 至 65535。";
    unsigned port = 0;
    for (char c : f.port) {
        if (!digit(c))
            return "端口只能填写数字。";
        port = port * 10 + c - '0';
    }
    if (port == 0 || port > 65535)
        return "端口范围为 1 至 65535。";
    next.port = port;
    if (!copy(next.account, f.account) || !validAccount(f.account))
        return "账号需要 2 至 16 个字符，可用英文字母、数字、单个内空格和 _-.";
    View password = f.password;
    if (password.empty() && known && f.host == saved.host && port == saved.port &&
        f.account == saved.account)
        password = saved.password;
    if (!copy(next.password, password) || !next.password[0])
        return "请输入游戏口令，最长 96 字节。更换服务器、端口或账号后需重新填写。";
    result = next;
    return nullptr;
}
} // namespace xm
