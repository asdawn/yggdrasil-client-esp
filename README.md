# 遗迹传说 · 学而思小喵机客户端

本地联调请将[设定和服务器](https://github.com/asdawn/yggdrasil-next)克隆到同级目录 `../yggdrasil`。下列命令从本仓库根目录执行。

先用 [桌面模拟器](sim/README.md) 试玩。在仓库根目录运行

```sh
python3 sim/play.py
```

掌机和模拟器共用 `src/session.cpp`、`src/input.cpp`、`src/terrain.cpp` 与 `src/render.cpp`。掌机使用 `src/main.cpp` 驱动屏幕、按键和 Wi-Fi，模拟器由 `sim/bridge.cpp` 接到桌面窗口。游戏通过 NextWire 2 连接仓库的 `next-server`。

## 掌机配置

目标为经典 ESP32、4 MB Flash、横向 160×128 ST7735。单帧占用 40,960 字节，地图和点阵字库放入 Flash。不需要 SD 卡或 PSRAM。

安装 PlatformIO Core，在仓库根目录运行 `pio run -e xiaomiao`。默认固件可以直接用手机配网，无需填写源码。构建产物在 `.pio/build/xiaomiao/`。烧录会覆盖原程序，先备份需要保留的原固件与数据。串口监视波特率为 115200。

量产机可能保留原厂分区表。对于已经运行本客户端、确认使用兼容引导程序、且 `factory` 应用区起点为 `0x10000`、空间足够的设备，只更新应用区。先把命令中的 `COM4` 换成实际串口。备份含有配网信息，须妥善保管。以下命令适用于 esptool 4.x。

```sh
python -m esptool --chip esp32 --port COM4 --baud 115200 write_flash 0x10000 .pio/build/xiaomiao/firmware.bin
python -m esptool --chip esp32 --port COM4 --baud 115200 verify_flash 0x10000 .pio/build/xiaomiao/firmware.bin
```

新板使用标准 PlatformIO 分区时，可用 `pio run -e xiaomiao -t upload --upload-port COM4` 初始化。该命令也会写入引导程序和分区表。

### 生成整机烧录文件

经典 ESP32、4 MB Flash 的小喵机可运行 `pio run -e xiaomiao -t merged`。生成的 `.pio/build/xiaomiao/firmware-merged.bin` 包含引导程序、分区表、OTA 初始化数据和应用，烧录起始地址为 `0x0`。此命令只生成文件，不连接设备。

整包烧录会覆盖原程序和 NVS 配网数据，请先备份。使用 esptool 4.x 时可按以下示例烧录，将 `COM3` 换成设备实际串口。

```sh
python -m esptool --chip esp32 --port COM3 --baud 460800 write_flash 0x0 .pio/build/xiaomiao/firmware-merged.bin
```

普通 `firmware.bin` 只包含应用，不能写到 `0x0`。分发固件前请确认 `src/local.h` 中没有私人网络或账号信息。

### 首次配网和更换网络

配网时请使用掌机屏幕上实时显示的热点名称与密码。

1. 没有有效设置时，掌机启动后会显示热点名称和随机密码。已有设置时，在**标题页或错误页长按 B 约 1.5 秒**，看到配网页后松开。游戏内长按 B 仍然打开菜单。
2. 手机连接屏幕上的 `XiaoMiao-XXXX`，连续输入屏幕显示的两组四位数字，共 8 位，保留开头的 0，中间不输入空格。热点只接收一台设备。若手机提示无互联网，请选择保持连接。
3. 若手机没有自动弹出配网页，用浏览器打开 [http://192.168.4.1/](http://192.168.4.1/)。填写目标 2.4 GHz Wi-Fi 的名称和密码。无密码的网络需要勾选“开放网络”。
4. 填写运行游戏服的电脑在局域网内的地址或主机名、端口（默认 `54321`）、游戏账号和口令。这里不能填 `127.0.0.1`。新账号可先填一组专用测试凭据，联网后在标题页按下方向键选择注册。
5. 点击“测试 Wi-Fi 并保存”。掌机会在约 20 秒内尝试连接并获取 IP。若手机在此期间断开热点，请看掌机屏幕。成功后设置写入内置 Flash 的 NVS，热点自动关闭，掌机返回标题页。之后开机会自动连接 Wi-Fi，按 A 才会连接游戏服。

**连接失败**时保留原配置。可重新连接同名热点提交，或按 B 取消。配网页等待约 5 分钟后关闭。首次配网取消或超时后，按 A 可重新开启。若已显示“已联网”却无法进入世界，请检查游戏服务器地址、端口及监听范围。配网成功仅表示已取得网络地址。

网页不回显已保存的密码。Wi-Fi 名称未变时可留空 Wi-Fi 密码沿用原值。服务器地址、端口和账号均未改变时，也可留空游戏口令。配网页使用本地 HTTP，NVS 没有额外加密，请在可信环境中操作。

如需调整屏幕或按键参数，可复制 `src/local.example.h` 为 `src/local.h`。旧版 `XM_*` 网络配置仍可作为默认值，已保存的有效 NVS 配置优先。写进头文件的口令会进入固件，勿分享带有口令的固件或存储备份。

### 启动游戏服务器

要为掌机启动独立测试世界，在仓库根目录执行以下命令。把示例 IP 改成电脑在可信测试网络中的地址，并与配网页填写的服务器地址一致。

```sh
cd ../yggdrasil/next/src/server
go run ./cmd/next-server -listen 192.168.1.10:54321 \
  -savedb "$HOME/.local/share/yggdrasil/xiaomiao/world" \
  -terrain3d ../../settings/terrain3d/royalia.json -init
```

首次初始化空存档使用 `-init`，以后去掉。协议明文传输口令，请用独立测试账号，避免将服务暴露到公网。掌机标题页上下选择登录或注册，A 确认。新账号用左右选职业，A 创建。名册里选择角色进入游戏，若提示接管，按 A 会让原连接下线，B 取消。

## 屏幕和按键

采用 [小喵机引脚表](https://github.com/pysn2012/xueersi-xiaomiao) 的接线。参考 [小喵机 ST7735 驱动说明](https://github.com/LNC0831/xiaomiao-esp32)，GPIO19 与 SD MISO 共用，固件使用屏幕软件复位，保持 SD 片选为高。

| 功能 | GPIO |
| --- | --- |
| TFT SCK、MOSI、CS、DC | 18、23、5、4 |
| SD CS | 22 |
| 上、下、左、右 | 2、13、27、35 |
| A、B | 34、12 |

方向键与 B 默认低电平按下。A 默认用 ADC 低于 300 mV 判定，配置 `XM_A_MV` 为 0 可改用低电平。各键去抖 18 ms。本批次横屏使用 `XM_MADCTL 0x68`，反装批次可改为 `0xa8`。起点通过 `XM_X_OFFSET`、`XM_Y_OFFSET` 调整。调色板在 RGB565 量化前适当增强饱和度和明暗对比，模拟器与掌机使用同一套颜色。

## 玩法和范围

- 方向键移动，A 确认、交互、追击或拾取，短按 B 返回、停止或使用首个职业技能，长按 B 打开菜单。详细操作见[模拟器说明](sim/README.md)。
- Beta 1（0.1.0-beta.1）左右跨页选择骑士、法师、弓手、神官、刺客、女剑士。骑士和女剑士共用剑系技能。短按 B 仍然只使用首个技能。支持公共地图、附近玩家、自动寻路、桥面分层、野外战斗、药品、主手装备、取柜和猎证提交。菜单里可返回名册或断开连接。
- 客户端显示最多 64 条物品记录、12 个附近玩家、16 只怪物和 12 堆掉落。自定义角色名和消息中超出字库的字显示为问号。独立副本、自由文本输入、商店、工坊和组队界面尚未接入。

### 野外寻宝与迷宫

拾取藏宝图后，长按 B 打开行囊装备。选中图纸可查看地图和坐标，同一地图内按 A 寻路，到达后再次使用图纸挖掘。行囊里的金币每次按 A 可兑换一枚，钱包增加 1,000 AQUA。

发现共享迷宫后，在菜单中选「迷宫入口」前往最近的入口，抵达后按 A 进入。迷宫内可从菜单前往首领或离开迷宫。击败阶层首领，在终点按 A 进入下一层或挑战迷宫之主。世界公告会在画面下方滚动显示。

锁潮神殿内，长按 B 打开菜单，选择「前往九头蛇」。获得祝福后再选「前往囚台」。靠近 Noa Titan 按 A 查看无职规则，再按 A 确认永久转职，按 B 保留祝福。

### 隐藏人物

在选择职业页依次按 `↑↑↓↓←→←→ABAB`。方向键切换人物，按 A 进入取名。再次按 A 使用原名，按下进入字母区，可输入最多 16 位大写字母或数字。按 B 删除，名字为空时按 B 返回。已在名册的人物无法重复选择。

客户端列出十名隐藏人物。实际可创建的角色和自定义名由所连接的服务器决定。仅开放拉丝媞雅拉的服务端仍会限制其他模板。

[拉丝媞雅拉的名册示例](sim/screenshots/lastyara.png) · [隐藏人物列表](sim/screenshots/legends.png)

### 快捷喊话

在地图上**按住 B，立即点 A**，然后松开两键。也可以长按 B，从菜单第三项进入“快捷喊话”。上下选择，按 A 发送，按 B 取消。每次打开默认选中第一句。

| 1 | 2 | 3 | 4 | 5 | 6 |
| --- | --- | --- | --- | --- | --- |
| 救命 | 收到 | 跟我上 | 掩护我 | 撤退 | 再见 |

消息通过公共频道发送，当前服务器会向同服所有已进入游戏的角色广播。地图下方显示最近一条消息和发送者，持续约 3.5 秒。自己的消息在服务器回显后标为“我”。其他客户端发来的长句只显示一行。

[快捷喊话菜单](sim/screenshots/quick-chat.png) · [另一台模拟器收到的消息](sim/screenshots/chat-received.png)

## 更新内置资源

`src/maps.inc` 与 `src/font.inc` 已随源码提供。地图、物品、怪物名或界面文案更新后，用 Python 3.11 以上与 Pillow 在仓库根目录重新生成。

```sh
python3 tools/pack.py
python3 tools/pack.py --check
```

默认读取 `/usr/share/fonts/opentype/noto/NotoSansCJK-Medium.ttc` 的简体中文字体，可用 `--font` 和 `--index` 指定。字库的许可见 [OFL-NotoSansCJK.txt](OFL-NotoSansCJK.txt)。Windows 上使用 Noto Sans SC Medium 单字体文件时，传入 `--font "C:/Windows/Fonts/Noto Sans SC Medium (TrueType).otf" --index 0`。

字库覆盖 GB2312 的 6,763 个汉字，以及源码、地图和服务器角色名中的额外汉字（例如“媞”）。`--check` 核对地图、地形覆盖、物品表、字形覆盖、排序和空白字形。联机时客户端会核对地形摘要，版本不一致时会提示更新地图。

## 角色名渲染测试

验证十名隐藏人物的选择、创建请求，以及服务器返回的 UTF-8 角色名在名册中的每个字是否回退到问号。

```sh
g++ -std=c++17 -Wall -Wextra -Werror -Isrc tests/legends_test.cpp src/input.cpp src/session.cpp src/terrain.cpp src/render.cpp -o /tmp/xm-legends-test
/tmp/xm-legends-test
```

## 满包与暂存测试

验证行囊 48 格、装备 11 格和暂存 48 件同时出现时，仓库页不会挤掉暂存物。选中最后一件暂存物按 A，检查取回请求保留原格位、物品编号和版本。

```sh
g++ -std=c++17 -Wall -Wextra -Werror -Isrc tests/locker_test.cpp src/input.cpp src/session.cpp src/terrain.cpp src/render.cpp -o /tmp/xm-locker-test
/tmp/xm-locker-test
```

## 配网参数测试

在仓库根目录运行以下命令，检查字段长度、服务器地址、旧密码沿用条件及异常存储记录。桌面模拟器仍使用电脑的网络连接，实际热点和无线信号需在掌机上测试。

```sh
g++ -std=c++17 -Wall -Wextra -Werror -Isrc tests/profile_test.cpp src/profile.cpp -o /tmp/xm-profile-test
/tmp/xm-profile-test
```
