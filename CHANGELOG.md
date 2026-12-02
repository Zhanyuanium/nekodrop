# Changelog / 更新日志

> Release channels / 发布通道：
> - **Stable（稳定版 / Latest）**：长期保留、经过稳定基线锁定的版本。当前稳定版为 **`v2.5.0`**（首个稳定基线为 `v0.1.22`）。
> - **Hourly（每时预览版 / Pre-release）**：持续迭代的预览版（客户端默认也会收到；取消勾选「包括预览版」就只收稳定版）；GitHub Releases 仅滚动保留最新 4 个每时版 + 稳定版（最多 5 个 Release），历史 Git Tag 全部保留。

---

## v2.5.8 (Preview / 预览版)

### 中文

- **Apple ID 登录可以自己设置 Client Info 和 User-Agent**（[#166](https://github.com/zheznanohana/nekodrop/issues/166)，参考 [SideStore#1793](https://github.com/SideStore/SideStore/issues/1793)）：Apple 有时会用 HTTP 503、401 或 -22410 拒绝某些客户端身份。设置 → Apple ID 新增「登录请求头（高级）」：可以自己填 X-MMe-Client-Info 和 User-Agent，留空就用默认值（Client Info 自动在几种身份之间切换）。SideStore 用户报告可用的较新 macOS 身份也加进了自动切换列表的最后。登录日志会写明用了哪些自定义值。
- **按需模式归还网卡后，Wi-Fi 的静态 IP 变回了自动获取**（[#225](https://github.com/zheznanohana/nekodrop/issues/225)，感谢 @braless）：Windows 按网卡接口保存静态 IP，网卡还回去时接口可能换了新的，设置就丢了。现在接管前记下静态 IPv4（地址、掩码、网关、DNS），还回去后如果丢了就设回去。「同时上网」模式下，同样的静态设置也会用在 nekodrop 的虚拟网卡上。只处理 IPv4，尚未在真机上验证。

- **Intel BE201 的「同时上网和传文件」现在能用了（实验性）**（[#241](https://github.com/zheznanohana/nekodrop/pull/241)，感谢 @Zhanyuanium）：以前 BE201 被固定在按需模式，选了「同时上网」也会悄悄降级，设置里的 Wi-Fi 面板因此不让连接。现在先让 nekodrop 自己的 Wi-Fi 关联，再创建 AWDL 监听端（监听端先于站点创建会让固件崩溃，见 [docs/BE200.md](docs/BE200.md)）。已知问题：连着 Wi-Fi 时 iPhone 给电脑传大文件会卡住（测试中一次都没传完），需要传大文件请用按需模式；重连的处理见下一条。BE200 仍是按需模式。
- **Intel BE201 的「同时上网和传文件」不再因重连让固件崩溃**：固件在同一次启动里第二次创建 AWDL 监听端，就会在第一个发送命令上崩溃（一台真机上 10 次服务重启有 3 次崩，崩的都是「第一次连接被路由器拒绝、5 秒后重试成功」；网关探测重连、被路由器踢掉后的重连同理）。现在 radio 每次固件启动最多创建一次监听端：Wi-Fi 还没连上时不建；需要重连时 radio 干净退出，由服务按现有的重启逻辑（最多连续重启 5 次，之后才把网卡还给 Windows）换一个全新的 radio 进程。同一台真机上 12 次服务重启全部正常（其中 6 次第一次连接被拒后自行重试成功），2 次强制重连都在约 13 秒后重新连上。代价：重连需要重启固件，Wi-Fi 和 AirDrop 会中断约 13–25 秒；Wi-Fi 一直连不上期间没有 AirDrop；监听端创建后不再支持在线切换 AWDL 信道。重连后 AirDrop 传文件与重连前一致（iMac、iPhone 12、iPhone Duo 各测一次）；iPhone Duo 往电脑传在同时上网下本来就不通（按需模式正常），这次没有改动它。固件为什么不能重建监听端仍未查清，详见 [docs/BE200.md](docs/BE200.md)。
- **高吞吐模式在没有 A-MPDU 发送的网卡（BE200、BE201）上不再半生效**：radio 本来就不会收到 --he80，但 awdld 仍会向对端宣告 HE80 并把 MTU 提到 1500。现在两边一致，都不启用（只涉及用户态 radio；走内核驱动 nekodrop-wlan.sys 时行为不变）。
- **设置页把当前网卡用不上的实验性选项置灰**：服务在状态里列出当前网卡生效的选项，其余（例如 BE201 的高吞吐模式、非 Intel 网卡的数据面加速和 Wi-Fi 6 上网）置灰并说明。已存的设置值不变，换回支持的网卡后继续生效。

### English

- **Apple ID sign-in: set the Client Info and User-Agent yourself** ([#166](https://github.com/zheznanohana/nekodrop/issues/166), after [SideStore#1793](https://github.com/SideStore/SideStore/issues/1793)): Apple sometimes refuses a client identity with HTTP 503, 401 or -22410. Settings > Apple ID gets "Sign-in headers (advanced)": set X-MMe-Client-Info and User-Agent, or leave them empty for the defaults (the Client Info then switches between several identities by itself). The newer macOS identity SideStore users report working joins the end of that list. The sign-in log says which custom values were used.
- **On demand: a static IP on Wi-Fi went back to automatic after the card was handed back** ([#225](https://github.com/zheznanohana/nekodrop/issues/225), thanks @braless): Windows keeps a static IP per interface, and the interface can come back as a new one. The static IPv4 setup (address, mask, gateway, DNS) is now kept before the card is taken and set again if it was lost. In Concurrent mode the same setup is used on nekodrop's virtual adapter. IPv4 only; not yet tested on hardware.

- **Intel BE201: Wi-Fi and AirDrop together now works (experimental)** ([#241](https://github.com/zheznanohana/nekodrop/pull/241), thanks @Zhanyuanium): the BE201 was pinned to on demand, so choosing "together" silently ran on demand and the Wi-Fi panel refused to connect. nekodrop's own Wi-Fi now associates first and the AWDL listener is created after it (a listener created before the station crashes the firmware, see [docs/BE200.md](docs/BE200.md)). Known problem: a large file from an iPhone stalls while Wi-Fi is connected (none finished in testing), so use on demand when you need big transfers; reconnects are covered by the next entry. The BE200 stays on demand.
- **Intel BE201 Concurrent no longer crashes the firmware on a reconnect**: creating the AWDL listener a second time within one firmware boot makes the firmware assert on the first TX command (3 of 10 service restarts on one real PC, every one after a first join the router refused and a retry 5 s later that succeeded; a gateway-probe rejoin or an AP disconnect did the same). The radio now creates the listener at most once per firmware boot: not while Wi-Fi has not connected yet, and when a reconnect would need a second one it exits cleanly and the service starts a fresh radio process like after any exit (the card goes back to Windows only after 5 restarts in a row). On the same PC 12 of 12 service restarts ended normally (6 of them after a refused first join that the retry fixed in place), and 2 forced rejoins each ended in a fresh process that joined again about 13 s later. Costs: a reconnect restarts the firmware, so Wi-Fi and AirDrop are gone for about 13 to 25 s; there is no AirDrop while Wi-Fi keeps failing to join; and the AWDL channel can no longer be changed live once the listener exists. AirDrop transfers after a reconnect behave as before it (one iMac, one iPhone 12 and one iPhone Duo tried); sending from the iPhone Duo to the PC already failed in Concurrent (it works on demand), and this change does not touch that. Why the firmware cannot rebuild the listener is still unknown, see [docs/BE200.md](docs/BE200.md).
- **High-throughput mode no longer applies half-way on cards without A-MPDU sending (BE200, BE201)**: the radio never got --he80, but awdld still advertised HE80 to peers and raised the MTU to 1500. Both sides now leave it off (user-mode radio only; with the nekodrop-wlan.sys kernel driver nothing changes).
- **Settings greys out the experimental options the current card does not act on**: the service lists the options that take effect on this card, and the rest (for example high-throughput on the BE201, or data-plane acceleration and Wi-Fi 6 on non-Intel cards) are greyed with a note. Stored values are kept and apply again on a card that supports them.

---

## v2.5.7 (Preview / 预览版)

### 中文

- **新增 Realtek RTL8922AE（`10EC:8922`，Wi-Fi 7）实验性按需模式支持**（[#233](https://github.com/zheznanohana/nekodrop/pull/233)，感谢 @dddd-zdf）：新增用户态驱动 `nekodrop-radio-rtw89.exe`，包含固件加载、PHY 表与射频校准、收发、分地区功率表和 5 GHz 蓝牙共存。作者在真机上与 iPhone 双向传输成功；目前电脑发 iPhone 明显慢（约 0.4 MB/s，iPhone 发电脑约 2 MB/s）。只在这张卡上生效。
- **从托盘退出 nekodrop 时把 Wi-Fi 还给 Windows**（[#237](https://github.com/zheznanohana/nekodrop/pull/237)，感谢 @dddd-zdf）：以前托盘「退出」只关掉界面，后台服务还占着网卡，「同时上网」模式下网卡一直不还。现在退出时会把网卡还给 Windows 并暂停服务，再次打开 nekodrop 时恢复；按需模式下还会恢复接管前 Windows 的 Wi-Fi 开关状态。「同时上网」模式尚未在真机上验证。
- **AX200 等网卡接管时报 code 12、之后连 Intel 驱动也起不来**（[#236](https://github.com/zheznanohana/nekodrop/issues/236)，感谢 @eliemiya）：nekodrop 的驱动没有申请 MSI 中断，Windows 只好给网卡分配传统线中断，个别主板没有把它接到 Wi-Fi 插槽，就会报「找不到足够的可用资源」（code 12），而且还回 Intel 驱动后也要重启才恢复。现在和 Intel 驱动一样申请 MSI，拿不到时 Windows 会自动退回原来的方式。尚未在出问题的机器上验证。
- **从 Edge 分享链接给 nekodrop 时，分享面板和 Edge 可能一起卡住**（[#167](https://github.com/zheznanohana/nekodrop/issues/167)，感谢 @mea0080）：读取分享内容改为在后台线程进行、最多等 20 秒，并且无论成败都会通知分享面板结束。
- **蓝牙广播意外停止后自动恢复**（[#233](https://github.com/zheznanohana/nekodrop/pull/233)）：AirDrop 的蓝牙广播状态不再是「已开始」时会重新启动。

### English

- **Experimental on-demand support for Realtek RTL8922AE (`10EC:8922`, Wi-Fi 7)** ([#233](https://github.com/zheznanohana/nekodrop/pull/233), thanks @dddd-zdf): a new user-mode radio, `nekodrop-radio-rtw89.exe`, with firmware download, PHY tables and RF calibration, TX/RX, regulatory power limits and 5 GHz Bluetooth coexistence. Two-way transfers with an iPhone worked on the author's hardware; sending to the iPhone is slow for now (about 0.4 MB/s, about 2 MB/s the other way). Applies to this card only.
- **Quitting from the tray gives Wi-Fi back to Windows** ([#237](https://github.com/zheznanohana/nekodrop/pull/237), thanks @dddd-zdf): Quit used to close only the window while the service kept the card, and in Concurrent mode it never gave it back. Quit now hands the card back and pauses the service until nekodrop is opened again; in On demand it also restores Windows' Wi-Fi switch as it was. Concurrent mode has not been tested on hardware.
- **AX200 and other cards: code 12 when taken, and the Intel driver stuck afterwards** ([#236](https://github.com/zheznanohana/nekodrop/issues/236), thanks @eliemiya): nekodrop's driver did not ask for an MSI interrupt, so Windows gave the card a line-based one, which some boards do not route to the Wi-Fi slot: "not enough free resources" (code 12), and the Intel driver needed a restart afterwards. It now asks for MSI like the Intel driver; Windows falls back where MSI cannot be had. Not yet tested on an affected PC.
- **Sharing a link from Edge to nekodrop could freeze the share sheet and Edge** ([#167](https://github.com/zheznanohana/nekodrop/issues/167), thanks @mea0080): the shared data is read on a worker thread for at most 20 s, and the sheet is always told the share finished.
- **A stalled Bluetooth beacon restarts itself** ([#233](https://github.com/zheznanohana/nekodrop/pull/233)): the AirDrop BLE publisher is restarted when its status is no longer Started.

---

## v2.5.6 (Preview / 预览版)

### 中文

- **同一台 iPhone 在雷达上出现两行**（[#235](https://github.com/zheznanohana/nekodrop/pull/235)，感谢 @Zhanyuanium）：iPhone 先发来接收请求、之后才被发现时，雷达上会多出一行重复的设备。现在请求按发送方的地址（其他协议按设备 id）对上真实的设备行，只显示一行；两台同名但不是同一台的设备也不会再被并成一台。LocalSend、Quick Share、华为分享和互传联盟行为不变。
- **重启电脑后互相发现不了，要等好几分钟**（[#186](https://github.com/zheznanohana/nekodrop/issues/186)，感谢 @lukaschan 的日志）：radio 启动时会回到上次记住的 44 信道，如果 iPhone 已经不在 44，电脑要等满 5 分钟没信号才回到每台 iPhone 都会经过的 149。现在启动后在 44 上**一帧 AirDrop 信号都没听到**时，90 秒就回 149；启动后听到过对端的情况仍按原来的 5 分钟。对所有网卡生效。

### English

- **The same iPhone showed twice on the radar** ([#235](https://github.com/zheznanohana/nekodrop/pull/235), thanks @Zhanyuanium): when an iPhone's request arrived before the iPhone itself was discovered, the radar showed a second row for it. Requests are now matched to the device row by the sender's address (or the engine's device id for other protocols), so it shows once, and two different devices with the same name are no longer merged. LocalSend, Quick Share, Huawei Share and Android Share behave as before.
- **After a reboot the PC and iPhone took minutes to find each other** ([#186](https://github.com/zheznanohana/nekodrop/issues/186), thanks @lukaschan for the logs): the radio starts on the remembered channel 44, and if the iPhone had moved on, the PC waited five silent minutes before going back to 149, which every iPhone visits. A start that hears no AirDrop frame at all on 44 now goes back to 149 after 90 seconds; once a peer was heard there, the five minutes stay. Applies to every card.

---

## v2.5.5 (Preview / 预览版)

### 中文

- **华为分享：平板点了接受后马上显示"对方取消发送"**（[#172](https://github.com/zheznanohana/nekodrop/issues/172)，感谢 @XKaiZzzz 复测）：电脑同时有多块网卡（比如有线 + Wi-Fi）时，华为分享告诉平板的本机地址和实际连接用的地址可能不一样，平板接受后一校验就断开。现在发送用的三条连接都固定从告诉平板的那个地址发出；万一还是中断，`engine.log` 里会记下停在哪一步（`huawei: send stopped: ...`），方便继续排查（[#228](https://github.com/zheznanohana/nekodrop/pull/228)，感谢 @Futaoj）。
- **向 iPhone 发送时偶尔立刻失败、手机上没有任何弹窗**（[#193](https://github.com/zheznanohana/nekodrop/issues/193)）：iPhone 刚被蓝牙唤醒的一两秒里，会先接受连接又马上断开。以前这一下就直接判定失败，现在在对方点接受之前遇到这种断开会自动重试（最多 3 次，仍在原来的 12 秒窗口内），已经开始传输后的断开不会重试（[#229](https://github.com/zheznanohana/nekodrop/pull/229)，感谢 @Benson5650）。
- **按需模式下网卡迟迟不还给 Windows**（[#212](https://github.com/zheznanohana/nekodrop/pull/212)，感谢 @LiGonghao3）：附近有设备一直在发蓝牙广播时，每次广播都会把"空闲计时"清零，网卡就一直不归还。现在广播只负责叫醒，不再续命；归还后如果广播一直不停，最多压 2 分钟就允许再次唤醒；Windows 的 Wi-Fi 接口晚出现时也会复查。对所有网卡的按需模式生效。
- **Intel AX201 SoF/HR2（`7AF0`，子系统 `00748086`）**（[#230](https://github.com/zheznanohana/nekodrop/pull/230)，感谢 @ZyphrZero）：按完整子系统 ID 识别这款网卡，修正它的固件 LTR 延迟字段，并在发送队列满时多记一行诊断。贡献者实测默认 149 / 80 MHz 会停发；电脑走有线、[手动打开 149 / 20 MHz](docs/AX201-SOF.md#channel-149-20-mhz) 后双向大文件都成功。这个开关默认关闭，其他网卡不受影响。
- **互传联盟：认识只发 v1 广播的手机**（[#221](https://github.com/zheznanohana/nekodrop/issues/221)、[#223](https://github.com/zheznanohana/nekodrop/pull/223)，感谢 @sh17632）：蔚来等只用 v1 协议的手机现在会出现在雷达里，标为「仅接收」（暂时还不能往它们发）。只在手机离得够近时才连一次读身份，尚未在 v1 手机上实测，欢迎 #221 的朋友帮忙验证。
- 文档：诊断与反馈 wiki 解释了报告里 `ports:` 和 `station: TX Block Ack ...` 这两行的意思（[#224](https://github.com/zheznanohana/nekodrop/pull/224)，感谢 @sh17632）。

### English

- **Huawei Share: the tablet showed "sender cancelled" right after accepting** ([#172](https://github.com/zheznanohana/nekodrop/issues/172), thanks @XKaiZzzz for retesting): on a PC with several network adapters (Ethernet + Wi-Fi, say), the address Huawei Share announced could differ from the one the connection actually came from, and the tablet dropped the transfer when it checked. The three send connections now leave from the announced address, and if a send still stops, `engine.log` records the last step reached (`huawei: send stopped: ...`) ([#228](https://github.com/zheznanohana/nekodrop/pull/228), thanks @Futaoj).
- **Sending to an iPhone sometimes failed at once with no prompt on the phone** ([#193](https://github.com/zheznanohana/nekodrop/issues/193)): for a second or two after Bluetooth wakes it, the iPhone may accept the connection and close it right away. That used to fail the send; such drops before the phone accepts are now retried (up to 3 times, within the existing 12 s window). Drops after the transfer has started are never retried ([#229](https://github.com/zheznanohana/nekodrop/pull/229), thanks @Benson5650).
- **On-demand mode kept the card from Windows for too long** ([#212](https://github.com/zheznanohana/nekodrop/pull/212), thanks @LiGonghao3): with a nearby device advertising over Bluetooth, every advertisement reset the idle timer, so the card was never handed back. Advertisements now only wake the radio; after a hand-back, continuous advertising is held off for at most 2 minutes, and a Windows Wi-Fi interface that appears late is checked again. Applies to on-demand mode on every card.
- **Intel AX201 SoF/HR2 (`7AF0`, subsystem `00748086`)** ([#230](https://github.com/zheznanohana/nekodrop/pull/230), thanks @ZyphrZero): the card is identified by its full subsystem ID, its firmware LTR delay field is corrected, and a full send queue logs one diagnostic line. The contributor saw sending stall at the default 149 / 80 MHz; with the PC on Ethernet and [149 / 20 MHz enabled manually](docs/AX201-SOF.md#channel-149-20-mhz), large transfers worked both ways. The switch is off by default and no other card is affected.
- **Android Share: phones that only send v1 advertisements** ([#221](https://github.com/zheznanohana/nekodrop/issues/221), [#223](https://github.com/zheznanohana/nekodrop/pull/223), thanks @sh17632): v1-only phones (NIO and others) now appear on the radar, marked "Receive only" (sending to them is not supported yet). The PC connects once to read the identity only when the phone is close. Not yet tested with a v1 phone; testers from #221 welcome.
- Docs: the Diagnostics and Feedback wiki explains the `ports:` and `station: TX Block Ack ...` lines in the report ([#224](https://github.com/zheznanohana/nekodrop/pull/224), thanks @sh17632).

这些改动只在 CI、本地自测和贡献者的测试中验证过，没有在真机上完整测试 / These changes have been checked in CI, local self-tests and the contributors' tests only, not fully on real hardware.

---

## v2.5.4 (Preview / 预览版)

### 中文

- **MT7925 向 iPhone 发大文件时卡住、越传越慢或中途失败**（[#193](https://github.com/zheznanohana/nekodrop/issues/193)，感谢 @XKaiZzzz 提供日志）：iPhone 回来的某种 Block Ack 会让网卡冻结这台手机的发送队列。以前只有积压很多帧时才会去清理，少量重传就一直卡着，直到 TLS 断开；清掉的帧还被当成已经送达。现在积压不多时也会及时清理、并按原顺序把没送达的帧重新发出去，不用重启网卡（[#210](https://github.com/zheznanohana/nekodrop/pull/210)，感谢 @Benson5650）。另外修正了 MT7925 接收时把硬件标记为丢弃的帧当正常帧处理、以及发命令前没及时归还接收缓冲区的问题（[#211](https://github.com/zheznanohana/nekodrop/pull/211)，感谢 @CaoLiang114）。
- **2.5.3 华为分享发送一点就失败、平板没有任何提示**（[#172](https://github.com/zheznanohana/nekodrop/issues/172)，感谢 @XKaiZzzz 复测）：2.5.2 把加密库挪到了共用目录，但每次发送启动的子进程没去那里找，一启动就因为缺少 cryptography 退出。现在子进程和主进程用同样的查找顺序，打包时也会单独检查发送子进程能不能启动（[#219](https://github.com/zheznanohana/nekodrop/pull/219)，感谢 @Futaoj）。
- **华为分享 / 快速分享里中文设备名显示成乱码**（[#208](https://github.com/zheznanohana/nekodrop/issues/208)，感谢 @zskingzhaosheng 反馈）：现在设备名和含中文的文件路径都按 UTF-8 传递。
- **电脑跟着 iPhone 切到 44 信道后，就再也发现不了它（重启后也一样）**（[#186](https://github.com/zheznanohana/nekodrop/issues/186)，感谢 @lukaschan 提供日志）：电脑只有听到对方说"换信道"才会换，iPhone 离开 44 后电脑就一直等在那儿。现在在 44 上连续 5 分钟听不到任何 AirDrop 信号、也没有传输时，会回到每台 iPhone 都会经过的 149，在那里还能再跟着它换回 44。只在之前确实见过 iPhone 使用 149 的环境里才会这样做。
- **升级时偶尔多出一个 nekodrop-tap 网卡**（[#213](https://github.com/zheznanohana/nekodrop/pull/213)，感谢 @LiGonghao3）：升级时会多等几秒让已有的 nekodrop 网卡出现，不再急着新建一个。
- **安装包再瘦身约 8.5 MB 以上**（感谢 @sh17632）：不再附带已放弃的内核驱动 `kdriver\`，升级时删掉旧版本留下的那份（[#214](https://github.com/zheznanohana/nekodrop/pull/214)）；去掉客户端不支持的 7 种语言的 WPF 资源（[#222](https://github.com/zheznanohana/nekodrop/pull/222)）。
- 文档和自测（感谢 @sh17632）：FAQ 新增「电脑只在 iPhone 发送的那一刻看到它」（[#218](https://github.com/zheznanohana/nekodrop/pull/218)）；补充 awdld 的 `-a` 参数说明和 usage（[#215](https://github.com/zheznanohana/nekodrop/pull/215)、[#216](https://github.com/zheznanohana/nekodrop/pull/216)）；新增 ADDBA 请求的自测（[#217](https://github.com/zheznanohana/nekodrop/pull/217)）。RTL8852CE 的日志现在会记下收到多少组播数据帧，方便排查（[#205](https://github.com/zheznanohana/nekodrop/issues/205)）。

### English

- **MT7925: big files to an iPhone stalled, slowed down or failed halfway** ([#193](https://github.com/zheznanohana/nekodrop/issues/193), thanks @XKaiZzzz for the logs): a kind of Block Ack from the iPhone freezes the card's send queue for that phone. It was only cleared when many frames were waiting, so a few retransmissions stayed stuck until TLS gave up, and the cleared frames were counted as delivered. Stalls are now cleared even with few frames waiting, and the undelivered frames are sent again in order, without restarting the card ([#210](https://github.com/zheznanohana/nekodrop/pull/210), thanks @Benson5650). Received frames the hardware marked as dropped are no longer handed on, and receive buffers are returned before a command is sent ([#211](https://github.com/zheznanohana/nekodrop/pull/211), thanks @CaoLiang114).
- **2.5.3: sending with Huawei Share failed at once and the tablet showed nothing** ([#172](https://github.com/zheznanohana/nekodrop/issues/172), thanks @XKaiZzzz for retesting): 2.5.2 moved the crypto libraries to a shared folder, but the process started for each send did not look there and exited without `cryptography`. It now looks in the same places as the main worker, and the build checks that the send process starts ([#219](https://github.com/zheznanohana/nekodrop/pull/219), thanks @Futaoj).
- **Chinese device names were garbled in Huawei Share and Quick Share** ([#208](https://github.com/zheznanohana/nekodrop/issues/208), thanks @zskingzhaosheng): names and non-ASCII file paths now pass as UTF-8.
- **After following an iPhone to channel 44, the PC never found it again, even after a reboot** ([#186](https://github.com/zheznanohana/nekodrop/issues/186), thanks @lukaschan for the logs): the PC only moves when it hears the phone name another channel, so once the phone left 44 the PC waited there for good. After five minutes on 44 with no AirDrop frame and no transfer, it now goes back to 149, which every iPhone visits, and can follow the phone to 44 again from there. Only where a phone has been seen using 149.
- **Upgrades sometimes added a second nekodrop-tap adapter** ([#213](https://github.com/zheznanohana/nekodrop/pull/213), thanks @LiGonghao3): the installer now waits a few seconds for the existing adapter before creating a new one.
- **A smaller install, by more than 8.5 MB** (thanks @sh17632): the abandoned kernel driver `kdriver\` is no longer shipped and an old copy is removed on upgrade ([#214](https://github.com/zheznanohana/nekodrop/pull/214)); WPF resources for 7 languages the client does not support are dropped ([#222](https://github.com/zheznanohana/nekodrop/pull/222)).
- Docs and self-tests (thanks @sh17632): a FAQ entry for "the PC only sees the iPhone while it is sending" ([#218](https://github.com/zheznanohana/nekodrop/pull/218)); awdld's `-a` documented and in its usage line ([#215](https://github.com/zheznanohana/nekodrop/pull/215), [#216](https://github.com/zheznanohana/nekodrop/pull/216)); a self-test for the ADDBA request ([#217](https://github.com/zheznanohana/nekodrop/pull/217)). The RTL8852CE log now counts group-addressed data frames, to tell where they are lost ([#205](https://github.com/zheznanohana/nekodrop/issues/205)).

这些改动只在 CI、本地自测和贡献者的离线测试中验证过，没有在真机上完整测试 / These changes have been checked in CI, local self-tests and the contributors' offline tests only, not fully on real hardware.

---

## v2.5.3 (Preview / 预览版)

### 中文

- **iPhone 设成「仅限联系人」时，电脑一直显示「正在寻找」却不说原因**（[#205](https://github.com/zheznanohana/nekodrop/issues/205)，感谢 @fxzxken 提供日志）：电脑其实找到了这台 iPhone，但它只告诉认识的设备自己的名字，所以不会出现在列表里。引擎知道原因，界面却没有显示。现在雷达下方会提示「附近有 Apple 设备只接收联系人的文件，请把它的隔空投送设为所有人（10 分钟）」。
- **诊断报告没有完全隐藏用户名和设备名**（[#205](https://github.com/zheznanohana/nekodrop/issues/205)）：用户文件夹名带空格时只隐藏了一半，引擎日志里 JSON 格式的路径和 8.3 短文件名完全没隐藏；附近设备的名字（通常带主人名字）也照原样写进了报告。现在整个文件夹名、账户名和设备名都会替换掉。**以前贴过诊断报告的用户，如果介意，可以检查并删掉附件。**
- **托盘图标可选彩色或单色（Windows 11 默认单色猫头）**（[#207](https://github.com/zheznanohana/nekodrop/issues/207)，感谢 @mhh996378373 建议）：和系统自带的托盘图标一样，任务栏是深色时为白色，浅色时为黑色，切换主题时自动跟着变。可以在 设置 → 常规 →「托盘图标」里选彩色或单色；默认 Windows 11 用单色、Windows 10 用彩色。

### English

- **With an iPhone set to Contacts Only, the PC kept "looking" and never said why** ([#205](https://github.com/zheznanohana/nekodrop/issues/205), thanks @fxzxken for the logs): the PC did find the iPhone, but it gives its name only to devices it knows, so it is never listed. The engine knew; the window did not say. The radar now asks to set that device's AirDrop to Everyone for 10 Minutes.
- **The diagnostic report did not fully hide user and device names** ([#205](https://github.com/zheznanohana/nekodrop/issues/205)): a user folder with a space was hidden only up to the space, the JSON-escaped paths and 8.3 short names in the engine log not at all, and nearby devices' names (usually their owners') were written as they are. The whole folder name, the account name and device names are now replaced. **If you have posted a report before, you may want to check it and remove the attachment.**
- **Tray icon in colour or one colour (Windows 11 defaults to a one-colour cat)** ([#207](https://github.com/zheznanohana/nekodrop/issues/207), thanks @mhh996378373 for the idea): like the system's own tray icons, white on a dark taskbar and black on a light one, following theme changes. Settings > General > Tray icon picks colour or one colour; by default Windows 11 gets the one-colour cat and Windows 10 the coloured icon.

这些改动只在 CI 和本地自测中验证过，没有在真机上测试 / These changes have been checked in CI and local self-tests only, not on real hardware.

---

## v2.5.2 (Preview / 预览版)

### 中文

- **安装包和内存瘦身**（[#185](https://github.com/zheznanohana/nekodrop/issues/185)，感谢 @fysdm）：
  - 服务和客户端共用一份 .NET 8 运行时，不再各自打包一份压缩的单文件程序；Windows 可以直接映射共用的程序集，不必解压进私有内存（[#191](https://github.com/zheznanohana/nekodrop/pull/191)）。
  - 快速分享和华为分享共用一份 cryptography/cffi/pycparser（[#188](https://github.com/zheznanohana/nekodrop/pull/188)），内置 Python 去掉了没用到的 sqlite3 等约 2.4 MB 文件（[#189](https://github.com/zheznanohana/nekodrop/pull/189)），签名工具只在安装时使用、不再留在安装目录（[#187](https://github.com/zheznanohana/nekodrop/pull/187)）。升级时会清理旧版本留下的这些文件。
  - 主面板隐藏后空闲一段时间（没有传输、没有打开的对话框），会释放窗口以归还内存，再次打开时重建（[#190](https://github.com/zheznanohana/nekodrop/pull/190)）。
- **执行过「恢复 Windows Wi-Fi」后，再升级安装报错**（[#199](https://github.com/zheznanohana/nekodrop/pull/199)，感谢 @LiGonghao3）：恢复脚本会把 nekodrop 服务设为禁用，之前升级时安装器强行启动它而失败。现在保持禁用、安装完成，并提示如何在 Windows「服务」里重新启用。顺带修复了重装到带空格的目录时服务路径缺少引号的问题。
- **新增可选：让 Clash 客户端跟随 nekodrop 的 Wi-Fi**（[#196](https://github.com/zheznanohana/nekodrop/pull/196)，感谢 @Futaoj）：「同时上网」模式下 Clash TUN 可能选错出口网卡，网卡还给 Windows 后又一直绑着旧网卡。安装时勾选「在 Clash 客户端中跟随 nekodrop Wi-Fi」后，会自动切换 FlClash、Clash Verge Rev 或 mihomo 的出口网卡，还回网卡时恢复原设置。**默认关闭**，开始菜单里也可以单独开关。它与服务、客户端共用运行时，安装包只多约 0.8 MB。

### English

- **A smaller install and less memory** ([#185](https://github.com/zheznanohana/nekodrop/issues/185), thanks @fysdm):
  - The service and the client share one .NET 8 runtime instead of each shipping a compressed single-file bundle, so Windows maps the shared assemblies instead of unpacking them into private memory ([#191](https://github.com/zheznanohana/nekodrop/pull/191)).
  - Quick Share and Huawei Share share one copy of cryptography/cffi/pycparser ([#188](https://github.com/zheznanohana/nekodrop/pull/188)), the embedded Python drops about 2.4 MB of unused files such as sqlite3 ([#189](https://github.com/zheznanohana/nekodrop/pull/189)), and the signing tools are used during setup only and no longer left in the install folder ([#187](https://github.com/zheznanohana/nekodrop/pull/187)). Updates remove what older versions left behind.
  - Once the hidden main panel has been idle (no transfer, no open dialog), its window is released to give memory back and rebuilt when opened again ([#190](https://github.com/zheznanohana/nekodrop/pull/190)).
- **Updating failed after "restore Windows Wi-Fi"** ([#199](https://github.com/zheznanohana/nekodrop/pull/199), thanks @LiGonghao3): the restore script disables the nekodrop service, and the installer then failed trying to start it. It now leaves the service disabled, finishes, and says how to enable it again in Windows Services. Also fixes a service path that lost its quotes when installed to a folder with spaces.
- **New, optional: Clash clients follow nekodrop's Wi-Fi** ([#196](https://github.com/zheznanohana/nekodrop/pull/196), thanks @Futaoj): in Concurrent mode Clash TUN could pick the wrong uplink, and stay bound to it after Windows took the card back. With "Follow nekodrop Wi-Fi in Clash clients" ticked in setup, FlClash, Clash Verge Rev or mihomo get their outbound interface switched automatically and restored when the card is handed back. **Off by default**; Start menu shortcuts turn it on or off. It shares the runtime with the service and client, adding about 0.8 MB.

这些改动只在 CI 和本地自测中验证过，没有在真机上完整测试安装和升级 / These changes have been checked in CI and local self-tests only, not with a full install and update on real hardware.

---

## v2.5.1 (Preview / 预览版)

### 中文

- **修复电脑往华为平板/手机发送时，对方一点「接收」电脑就显示失败**（[#172](https://github.com/zheznanohana/nekodrop/issues/172)，[#201](https://github.com/zheznanohana/nekodrop/pull/201)，感谢 @Futaoj 修复、@XKaiZzzz 反复提供日志）：发送前要把连接切到非阻塞模式，Windows 上这一步一直失败，连接随即断开，日志里只剩 `BrokenPipeError`。连不上对方时的原因（错误类型、地址类型，不含地址本身）现在也会写进日志。
- **修复安卓互传（MTA）接收中断后，下载目录里留下不完整的文件**（[#200](https://github.com/zheznanohana/nekodrop/pull/200)，感谢 @Futaoj）：文件先写到临时文件，收完并核对长度后再改成正式文件名。传输中断或取消时不再留下看起来完整、其实只收了一半的文件，也不会占用原文件名。
- **诊断：不再误报 AirDrop 接收端口全被占用**（[#197](https://github.com/zheznanohana/nekodrop/pull/197)，感谢 @Futaoj）：接收端会在 27 个端口里依次尝试，只有一部分被 Hyper-V/WinNAT 保留时，服务日志和诊断报告不再说「手机无法发送」，只说明占用了几个。
- **诊断：更准确地识别网卡**（[#198](https://github.com/zheznanohana/nekodrop/pull/198)，感谢 @Futaoj）：能认出 PCI ID 为 `14C3:6639` 的 MT7927（目前不支持），不再把 5G 蜂窝模块当成 Wi-Fi 网卡，诊断报告和安装器使用同一份支持列表（包括实验性支持的 BE200）。
- AMD RZ717（MT7925）经用户实测双向 AirDrop 正常（[#195](https://github.com/zheznanohana/nekodrop/issues/195)，感谢 @habadake）。

### English

- **Fix sending to a Huawei tablet or phone failing the moment it accepts** ([#172](https://github.com/zheznanohana/nekodrop/issues/172), [#201](https://github.com/zheznanohana/nekodrop/pull/201), thanks @Futaoj for the fix and @XKaiZzzz for the logs): the connection is switched to non-blocking mode before sending, and on Windows that step always failed, so the connection dropped and the log only showed `BrokenPipeError`. When the receiver can't be reached, the reason (error type and kind of address, never the address) is now logged.
- **Fix an interrupted Android Share (MTA) receive leaving a partial file in Downloads** ([#200](https://github.com/zheznanohana/nekodrop/pull/200), thanks @Futaoj): each file is written to a temporary file and renamed once its length checks out. A cancelled or broken transfer no longer leaves a half-received file that looks complete or takes the file's name.
- **Diagnostics: no more false "all AirDrop ports are taken" warning** ([#197](https://github.com/zheznanohana/nekodrop/pull/197), thanks @Futaoj): the receiver tries 27 ports in turn. When Hyper-V/WinNAT reserves only some of them, the service log and the report say how many, instead of saying phones can't send.
- **Diagnostics: better card detection** ([#198](https://github.com/zheznanohana/nekodrop/pull/198), thanks @Futaoj): the MT7927 with PCI ID `14C3:6639` is recognized (not supported yet), 5G cellular modems are no longer listed as Wi-Fi cards, and the report uses the installer's support list (including the experimental BE200).
- AMD RZ717 (MT7925) is confirmed working both ways by a user ([#195](https://github.com/zheznanohana/nekodrop/issues/195), thanks @habadake).

华为分享和 MTA 的修复只在本地回环和自测中验证过，没有在华为/安卓真机上测试 / The Huawei Share and MTA fixes have only been checked with loopback tests and self-tests, not on Huawei or Android devices.

---

## v2.5.0 (Stable / 稳定版)

### 中文

- 修复电脑上没有厂商 Wi-Fi 驱动时网卡还不回 Windows、只提示「run give-card.ps1」的 bug：现在会去驱动库里找厂商驱动，真的没有就直接说明要装驱动
- 修复 Windows 10 上「恢复 Windows Wi-Fi」和卸载找不到厂商驱动、删不掉 nekodrop 旧驱动的 bug
- 新增 AMD RZ717（MediaTek MT7925，14C3:0717）支持（[#195](https://github.com/zheznanohana/nekodrop/issues/195)）
- 诊断报告列出驱动库里这张网卡的厂商驱动
- MT7922 因内存完整性启动失败时，日志里给出提示（[#192](https://github.com/zheznanohana/nekodrop/issues/192)）
- 华为分享发送连不上对方时，日志写明原因（[#172](https://github.com/zheznanohana/nekodrop/issues/172)）

### English

- Fix the card not going back to Windows when the PC has no vendor Wi-Fi driver (it only said "run give-card.ps1"): the driver store is searched, and when there is no driver at all nekodrop says to install one
- Fix "restore Windows Wi-Fi" and uninstall on Windows 10 not finding the vendor driver or removing nekodrop's old driver packages
- Add AMD RZ717 (MediaTek MT7925, 14C3:0717) support ([#195](https://github.com/zheznanohana/nekodrop/issues/195))
- The diagnostic report lists the card's vendor driver packages in the driver store
- When MT7922 bring-up fails under Memory Integrity, the log says so ([#192](https://github.com/zheznanohana/nekodrop/issues/192))
- When Huawei Share cannot connect to the receiver, the log says why ([#172](https://github.com/zheznanohana/nekodrop/issues/172))

RZ717 和 Windows 10 驱动库部分没有在真机上测过 / RZ717 and the Windows 10 driver-store path are not yet run on real hardware.

---

## v2.4.11 (Preview / 预览版)

### 中文

- **Windows 分享里的链接、文字和图片也能用 nekodrop 发送**（[#167](https://github.com/zheznanohana/nekodrop/issues/167)，感谢 @mea0080 提议、@Benson5650 提供思路）：以前分享入口只接收文件，在 Edge 里右键 →「分享」选 nekodrop 什么也不会发生。现在链接存成一个 .txt（网页标题和网址），文字存成 .txt，图片按原格式存成文件，再按原来的方式发送。分享文件的行为不变。临时文件放在 `%TEMP%
ekodrop-share`，一天后清理。升级后首次启动会重新注册分享入口。
- **诊断：华为分享拒绝设备时写明地址类型**（[#146](https://github.com/zheznanohana/nekodrop/issues/146)）：发送方的地址不是私有局域网地址（如 `100.64.x.x` 运营商/校园网地址或公网地址），或不在选中的局域网里时，以前日志只有 `discovery_address ValueError`。现在会写明是哪一类，不含地址本身。

### English

- **Links, text and pictures from Windows' Share sheet can be sent with nekodrop** ([#167](https://github.com/zheznanohana/nekodrop/issues/167), thanks @mea0080 for the idea and @Benson5650 for the approach): the share target took only files, so Edge's right-click → Share → nekodrop did nothing. A link is now written to a .txt (page title and URL), text to a .txt, and a picture to a file in its own format, then sent the usual way. Sharing files works as before. The files go to `%TEMP%
ekodrop-share` and are cleared after a day. The share target is registered again on the first start after the update.
- **Diagnostics: Huawei Share says what kind of address it refused** ([#146](https://github.com/zheznanohana/nekodrop/issues/146)): when a sender is not on a private LAN address (a `100.64.x.x` carrier/campus address or a public one) or not on the selected LAN, the log said only `discovery_address ValueError`. It now names the kind, without the address.

---

## v2.4.10 (Preview / 预览版)

### 中文

- **iPhone 在 44 / 149 信道间来回报告时，电脑跟着换信道，把正在等待的传输弄丢**（[#122](https://github.com/zheznanohana/nekodrop/issues/122)）：iPhone 的 AWDL 本来就轮流使用 44 和 149，电脑在当前信道上一直能听到它，但只要它连续 15 秒报告另一个信道，电脑就重启无线跳过去。结果 iPhone 显示「等待中」而电脑没有弹出接收提醒，换过去后还要等几十秒才重新找到对方。现在只要当前信道上还持续收到 AWDL 帧就不跳；当前信道安静 10 秒、或对方连续 2 分钟都在另一个信道时才跳。
- **MT7925 空闲时 CPU 占用高**（[#181](https://github.com/zheznanohana/nekodrop/pull/181)，感谢 @Benson5650）：没有传输时，radio 和 awdld 各自一直占着一个线程忙等。现在空闲时会休眠，作者实测待机 CPU 从约 7.3% 降到约 0.14%；主面板或发送窗口打开、或正在传输和切信道时仍保持快速响应。省电轮询只对 MT7925 生效。
- **新增 Intel BE201（`8086:A840`，Wi-Fi 7，CNVi）实验性支持，按需模式**（[#165](https://github.com/zheznanohana/nekodrop/issues/165)，感谢 @Zhanyuanium，[#182](https://github.com/zheznanohana/nekodrop/pull/182)）：沿用 AX203 的集成 CNVi 启动流程和 BE200 的 FM 射频 / MLD 路径，固件为 linux-firmware 的 `iwlwifi-bz-b0-fm-c0-100`（内嵌 PNVM）。只有 `A840` 走新路径，其他网卡不受影响。同一 ID 的 BE211（WH 射频）固件不同，安装器会按设备名拒绝。已在一台真机上验证与 iPhone、Mac 双向 AirDrop 可用（发送约 2–4 MB/s，接收最高约 8 MB/s，MLD 路径还没有 A-MPDU）；同时连 Wi-Fi 还没有试，欢迎提交诊断报告。

### English

- **The PC followed the iPhone back and forth between channels 44 and 149 and lost a pending transfer** ([#122](https://github.com/zheznanohana/nekodrop/issues/122)): an iPhone's AWDL visits both 44 and 149, and the PC kept hearing it on its own channel, yet whenever the iPhone named the other channel for 15 s the PC restarted its radio to follow. The iPhone then showed "Waiting" with no prompt on the PC, and after the move it took tens of seconds to find the iPhone again. The PC now stays while AWDL frames keep arriving on its channel, and hops only once its channel has been quiet for 10 s or the peer has named the other channel for 2 minutes.
- **High idle CPU on MT7925** ([#181](https://github.com/zheznanohana/nekodrop/pull/181), thanks @Benson5650): with no transfer, the radio and awdld each kept a thread busy. They now sleep when idle (measured idle CPU fell from about 7.3% to about 0.14%) and stay fully responsive while the main panel or share sheet is open, during transfers and around channel switches. The idle polling change applies to MT7925 only.
- **Experimental Intel BE201 (`8086:A840`, Wi-Fi 7, CNVi), on demand** ([#165](https://github.com/zheznanohana/nekodrop/issues/165), thanks @Zhanyuanium, [#182](https://github.com/zheznanohana/nekodrop/pull/182)): the AX203's integrated-CNVi boot with the BE200's FM radio / MLD path, using linux-firmware's `iwlwifi-bz-b0-fm-c0-100` (PNVM embedded). Only `A840` takes the new path; other cards are unchanged. BE211 (WH radio) shares the ID but needs other firmware, so the installer refuses it by device name. AirDrop verified both ways with an iPhone and a Mac on one real PC (sending about 2–4 MB/s, receiving up to about 8 MB/s; the MLD path has no A-MPDU yet); Concurrent has not been tried; diagnostic reports welcome.

---

## v2.4.9 (Preview / 预览版)

### 中文

- **网络模式菜单点一下就关、切换时界面卡住**（[#173](https://github.com/zheznanohana/nekodrop/pull/173)，感谢 @Futaoj）：主界面的模式菜单现在点选后保持打开，立即显示选中的模式，底部实时显示服务的进度、就绪、回退或失败。切换请求在后台发送，旧的 AirDrop 引擎也在后台退出，界面不再卡最多 3 秒。托盘、设置、雷达和 Wi-Fi 窗口共用同一个待定选择，以最后一次为准。
- **任务栏在屏幕顶部时，面板仍从底部弹出**（[#176](https://github.com/zheznanohana/nekodrop/issues/176)）：主面板现在贴着任务栏所在的一侧弹出（顶部、底部、左右两侧，包括自动隐藏的任务栏），动画方向也跟着变；托盘右键菜单在任务栏在顶部时向下展开。
- **AWDL 地址每次启动都变，Mac 上出现多个同名电脑、电脑之间互传连不上**（[#168](https://github.com/zheznanohana/nekodrop/pull/168)，感谢 @sh17632，[#142](https://github.com/zheznanohana/nekodrop/issues/142)）：现在同一次开机内 AWDL 地址保持不变，对方的邻居表和 mDNS 缓存不会指向已经失效的地址；重启 Windows 后地址会换，不会被长期追踪。
- **Hyper-V/WinNAT 占用了 AirDrop 端口时没有提示**（[#174](https://github.com/zheznanohana/nekodrop/pull/174)，感谢 @sh17632，[#170](https://github.com/zheznanohana/nekodrop/issues/170)）：服务启动时（在后台）检查系统保留的端口段，命中 AirDrop 的 8770–8779 时在日志和诊断报告里写明原因和管理员命令。不会自动改系统配置。
- **Intel 网卡可锁定内存不足时，DMA 传输环启动失败**（[#175](https://github.com/zheznanohana/nekodrop/pull/175)，感谢 @sh17632，#170）：剩余内存不够一整步时，先用剩下的（至少 4 MiB）再试一次才放弃。
- **保存无线配置失败时后台服务崩溃**（[#179](https://github.com/zheznanohana/nekodrop/pull/179)，感谢 @LiGonghao3）：配置文件暂时写不进去（拒绝访问或 I/O 错误）时只记日志，服务继续运行，下次再保存。
- **诊断：TX Block Ack 协商失败时记录双方的请求/应答次数**（[#177](https://github.com/zheznanohana/nekodrop/pull/177)，感谢 @sh17632，[#88](https://github.com/zheznanohana/nekodrop/issues/88)）。

### English

- **The network mode menu closed on every click and the UI froze while switching** ([#173](https://github.com/zheznanohana/nekodrop/pull/173), thanks @Futaoj): the main window's mode menu now stays open, shows the chosen mode at once, and its footer follows the service's progress, readiness, fallback or failure. Mode changes are sent in the background and the old AirDrop engine exits off the UI thread, so the window no longer stalls for up to 3 s. The tray, settings, radar and Wi-Fi window share one pending choice; the newest wins.
- **The panel opened from the bottom with the taskbar at the top** ([#176](https://github.com/zheznanohana/nekodrop/issues/176)): the main panel now opens next to the taskbar's side (top, bottom, left or right, auto-hide included) and animates from that side; the tray menu opens downwards under a top taskbar.
- **A new AWDL address on every start: Macs listed the PC several times and PC-to-PC transfers failed** ([#168](https://github.com/zheznanohana/nekodrop/pull/168), thanks @sh17632, [#142](https://github.com/zheznanohana/nekodrop/issues/142)): the AWDL address now stays the same for one Windows boot, so peers' neighbour and mDNS caches stay valid; it changes after a reboot, so the PC cannot be followed for long.
- **No hint when Hyper-V/WinNAT reserved AirDrop's ports** ([#174](https://github.com/zheznanohana/nekodrop/pull/174), thanks @sh17632, [#170](https://github.com/zheznanohana/nekodrop/issues/170)): the service checks Windows' excluded port ranges at start (in the background) and, when one covers 8770–8779, says why and gives the administrator commands in the log and the diagnostic report. It changes nothing on its own.
- **Intel DMA ring start-up failed when little memory could be locked** ([#175](https://github.com/zheznanohana/nekodrop/pull/175), thanks @sh17632, #170): when less than a full step is left, the radio takes what remains (at least 4 MiB) and tries once more before giving up.
- **The service crashed when the config file could not be saved** ([#179](https://github.com/zheznanohana/nekodrop/pull/179), thanks @LiGonghao3): an access-denied or I/O error while saving is now logged and the service keeps running; the next save tries again.
- **Diagnostics: TX Block Ack failures now log both sides' request/answer counts** ([#177](https://github.com/zheznanohana/nekodrop/pull/177), thanks @sh17632, [#88](https://github.com/zheznanohana/nekodrop/issues/88)).

---

## v2.4.8 (Preview / 预览版)

### 中文

- **Apple ID 登录到最后一步报「key.pk8.der: 拒绝访问 (os error 5)」**（[#166](https://github.com/zheznanohana/nekodrop/issues/166)）：登录成功、证书也签好了，保存身份时却失败，每次重试都一样。原因是保存前要把身份文件夹限制为只有当前用户和系统能读，之前按 Windows 用户名授权；如果用户名和电脑名相同（或和别的账户、组重名），权限就给错了对象，你自己反而被锁在文件夹外。现在按账户 SID 授权，万一还写不进去就恢复文件夹的默认权限再保存。再登录一次即可，已经被锁住的文件夹也会自动修好。
- **接收大文件时，链路短暂停顿 30 秒就整个作废**（[#169](https://github.com/zheznanohana/nekodrop/pull/169)，感谢 @sh17632）：一个 184 MB 的上传收到一大半后静默了 30 秒，接收端就放弃了，已收到的全部丢掉。现在等待改为 120 秒，AWDL 链路偶尔卡一下不再毁掉整个大文件。

### English

- **Apple ID sign-in failed at the very end with "key.pk8.der: Access is denied (os error 5)"** ([#166](https://github.com/zheznanohana/nekodrop/issues/166)): the sign-in and the certificate went through, then saving the identity failed, every time. Before saving, the identity folder is limited to the current user and SYSTEM; that used to be granted by the Windows user name, and when the user name equals the computer name (or another account's or group's), the grant went to the wrong principal and locked the user out. It is now granted by the account's SID, and if the folder still can't be written its default permissions are restored before saving. Signing in again is enough; an already locked folder is repaired.
- **A large incoming file was thrown away after a 30 s stall** ([#169](https://github.com/zheznanohana/nekodrop/pull/169), thanks @sh17632): a 184 MB upload went quiet for 30 s most of the way through, and the receiver gave up and dropped everything it had. The receiver now waits 120 s, so a brief AWDL hiccup no longer ruins a big transfer.

---

## v2.4.7 (Preview / 预览版)

### 中文

- **MT7925 暂停/恢复 AirDrop 时不再断网**（[#163](https://github.com/zheznanohana/nekodrop/pull/163)，感谢 @Futaoj）：以前暂停 AirDrop 会把网卡交还 Windows，重新联网要十几秒；现在同时连 Wi-Fi 模式下暂停只停 AirDrop，Wi-Fi 一直在线，恢复也只要几十毫秒。选「按需」才会把网卡交还 Windows。
- **电脑上插着 USB 无线网卡等其他网卡时，同时连 Wi-Fi 模式连不上网**（#163）：现在按 PCI 设备找 Windows 的 Wi-Fi 接口，按设备身份找 nekodrop 自己的 TAP 适配器，不再被其他虚拟网卡或 USB 网卡的名字、MAC 地址弄混；还原已保存的 Wi-Fi 时也只还原到这张网卡上。
- **AWDL 网卡偶尔初始化失败，iPhone 发现不了电脑**（[#164](https://github.com/zheznanohana/nekodrop/pull/164)，感谢 @CaoLiang114）：Windows 给新建的 awdl0 接口挂 IPv6 协议栈时可能晚一点，期间返回错误 1168，之前直接失败。现在整个 IPv6 配置在 10 秒内重试，并记录日志。
- **网卡只能连 5 GHz、而 Windows 连的是只有 2.4 GHz 的网络时，电脑直接断网**（[#162](https://github.com/zheznanohana/nekodrop/issues/162)）：MT7922 等网卡在同时连 Wi-Fi 模式下只能连 5 GHz。如果找不到同名的 5 GHz 热点，现在会把网卡交还 Windows、改用按需模式，主界面显示原因，电脑保持联网。

### English

- **MT7925 stays online when AirDrop is paused or resumed** ([#163](https://github.com/zheznanohana/nekodrop/pull/163), thanks @Futaoj): pausing used to hand the card back to Windows, and getting online again took over ten seconds. In Concurrent mode pausing now stops only AirDrop and the Wi-Fi station stays up; resuming takes tens of milliseconds. Choosing On demand hands the card back.
- **Concurrent mode offline with a second (e.g. USB) Wi-Fi adapter present** (#163): Windows' Wi-Fi interface is now found by the card's PCI instance and nekodrop's TAP adapter by device identity, so other virtual or USB adapters' names and MAC addresses no longer confuse it; saved networks are restored to this card's interface only.
- **The AWDL interface sometimes failed to come up, so the iPhone couldn't see the PC** ([#164](https://github.com/zheznanohana/nekodrop/pull/164), thanks @CaoLiang114): Windows can attach IPv6 to the new awdl0 adapter a moment late and answer error 1168 meanwhile, which used to fail at once. The whole IPv6 setup now retries for up to 10 s, with log lines.
- **A 5 GHz-only card left the PC offline on a 2.4 GHz-only network** ([#162](https://github.com/zheznanohana/nekodrop/issues/162)): in Concurrent mode cards such as the MT7922 join 5 GHz only. When Windows' network has no 5 GHz access point, nekodrop now gives the card back to Windows and runs AirDrop on demand, shows why in the main window, and the PC stays online.

---

## v2.4.6 (Preview / 预览版)

### 中文

- **安装包开始做代码签名**：发布版的安装程序由 [SignPath Foundation](https://signpath.org) 签名（目前用测试证书，正式证书到位后切换）。以后推送版本 tag 就会自动构建、签名并发布。
- **Apple ID 登录：等待 Apple 签发证书时断网不再导致登录失败**（[#155](https://github.com/zheznanohana/nekodrop/issues/155)）：此前在等待证书签发的这一两分钟里网络中断一下，整个登录就失败了，需要从头再来。现在取证书遇到网络错误或 Apple 服务器 5xx 时，会每 15 秒再试一次，最多再试 4 次。
- **网卡交还 Windows 后保存的 Wi-Fi 密码丢失**（[#157](https://github.com/zheznanohana/nekodrop/issues/157)）：恢复已保存网络时，Windows 有时拒收加密保存的密码（错误 50，KEY_MISMATCH），这个网络就恢复不回来，只能重新输入密码。现在会在服务里把密码解密后重新交给 Windows，由 Windows 重新加密保存。
- **iPhone 能看到电脑、却怎么也传不过去**（[#30](https://github.com/zheznanohana/nekodrop/issues/30)）：电脑发往 iPhone 的数据，目标 MAC 是从 iPhone 的 IPv6 本地链路地址推出来的；如果 iPhone 实际用的 AWDL MAC 跟地址对不上，这些数据就全被丢掉，表现是互相能发现，但每次连接都超时。现在会记住 iPhone 实际发包用的 MAC，回包发到那里，并在日志里记一行。
- **按需模式下 iPhone 在旁边时网卡一直不还给 Windows**（[#153](https://github.com/zheznanohana/nekodrop/issues/153)、[#157](https://github.com/zheznanohana/nekodrop/issues/157)）：iPhone 的 AWDL 开着时会不停发 mDNS 等组播包，之前这些包被当成正在传输，空闲计时一直被重置。现在只有发给本机的数据才算传输。

### English

- **The installer is now code-signed**: release installers are signed through [SignPath Foundation](https://signpath.org) (a test certificate for now, the real one once it is issued). Pushing a version tag now builds, signs and publishes the release on its own.
- **Apple ID sign-in no longer fails over a network blip while Apple signs the certificate** ([#155](https://github.com/zheznanohana/nekodrop/issues/155)): a short drop during the minute or two of waiting used to end the sign-in, and it had to start over. Fetching the certificate now retries network errors and 5xx answers every 15 s, up to 4 more times.
- **Saved Wi-Fi passwords lost after the card goes back to Windows** ([#157](https://github.com/zheznanohana/nekodrop/issues/157)): when restoring saved networks, Windows sometimes refused a network's protected key (error 50, KEY_MISMATCH), and the password had to be typed again. The service now decrypts the key and hands it to Windows, which encrypts it again.
- **An iPhone that sees the PC but can't send anything** ([#30](https://github.com/zheznanohana/nekodrop/issues/30)): the destination MAC for frames to an iPhone was taken from its IPv6 link-local address, so when the AWDL MAC the iPhone actually uses didn't match it, every frame was dropped: the two found each other, but every connection timed out. The MAC each iPhone really sends from is now learned and replies go there, with one log line when it differs.
- **On demand kept the card from Windows while an iPhone was nearby** ([#153](https://github.com/zheznanohana/nekodrop/issues/153), [#157](https://github.com/zheznanohana/nekodrop/issues/157)): an iPhone with AWDL up keeps sending mDNS and other multicast, which was taken as a transfer and kept resetting the idle timer. Only data addressed to this PC counts now.

---

## v2.4.5 (Preview / 预览版)

> v2.4.4 未单独发布，内容并入本版。 / v2.4.4 was not released on its own; its changes are in this release.

### 中文

- **Intel BE200**（[#153](https://github.com/zheznanohana/nekodrop/issues/153)，感谢 [@hongshisama](https://github.com/hongshisama) 的第一份 BE200 真卡日志）：
  - 按需模式下 iPhone 发给电脑只有约 6 KB/s：和 AX203 一样，BE200 固件的接收聚合会话会卡住。现在整个 Bz 系列都拒绝对方的聚合请求，改为单帧接收。
  - 同时模式下建立上网连接会让固件崩溃：修好之前，BE200 改为按需方式运行（选「同时」也按需工作）。
  - 固件出错后切换模式也无法恢复、只能重启服务：现在切换模式就能重新开始。
- **MT7925（E138）启动更稳**：下载 ROM 补丁前先检查整张分段表，查询网卡能力时只认对应的数据回复（[#150](https://github.com/zheznanohana/nekodrop/pull/150)、[#152](https://github.com/zheznanohana/nekodrop/pull/152)，感谢 [@Futaoj](https://github.com/Futaoj)）。只影响 MT7925，尚待实机验证。
- **代理软件（FlClash / mihomo）排障说明**：只靠 nekodrop 上网时如何把出口设为 nekodrop 网卡（[#151](https://github.com/zheznanohana/nekodrop/pull/151)，感谢 [@Futaoj](https://github.com/Futaoj)）。
- **AX210 / AX211 并发模式下 AirDrop 反复中断**（[#122](https://github.com/zheznanohana/nekodrop/issues/122)）：iPhone 的 AWDL 信道在 44 和 149 之间来回切时，服务每切一次就重启一次 radio，传输中途断掉、端口 8771 也会短暂绑定失败。现在对端信道要稳定 15 秒、radio 启动满 45 秒后才会跟着换信道。
- **Arrow Lake（`8086:7740`）上的 Intel AX211 可以用了（实验性）**（[#30](https://github.com/zheznanohana/nekodrop/issues/30)）：这一代 CNVi 的 Bz MAC 配 GF 射频，以前只移植了 HR（AX203），现在加上 `iwlwifi-bz-b0-gf-a0-100` 固件和 PNVM。同一 ID 下的 Intel Wi-Fi 7（CNVi）网卡仍不支持，安装器会直接说明。
- **诊断报告里纯数字的 Wi-Fi 名称不再误伤日期**：SSID 是「202」这类数字或符号时，以前会把日志里的日期、时间一起换成占位符，现在只替换引号里或行尾冒号后的名称；其他 SSID 只在前后不是字母数字时替换。
- **一键回退在安全模式下可用**（[#72](https://github.com/zheznanohana/nekodrop/issues/72)）：`restore.cmd` 改用 `fltmc` 判断管理员权限，没有参数时不再给 PowerShell 传空的 `-ArgumentList`；`restore.ps1` 在找不到网卡时也会删掉 nekodrop 的驱动包。
- **RTL8852CE：4 GiB 以下内存不够时 radio 起不来**（[#148](https://github.com/zheznanohana/nekodrop/issues/148)）：低地址 DMA 页改为成批申请（256 MiB 起逐步减半到 4 MiB），凑够为止，同时给系统保留 256 MiB 空闲内存，最多试 2 次，和 MediaTek 后端的做法一致。
- **华为分享**（[#146](https://github.com/zheznanohana/nekodrop/issues/146)）：被拒绝的发现记录现在会在日志里写明原因（业务类型、IP 是否一致等，不含地址），方便判断对方是不是华为分享设备。Quick Share 选择本机地址时跳过 Hyper-V、VMware、VirtualBox、WSL 虚拟网卡。
- **Intel 联网 Block Ack、MediaTek DMA 与发送修复**（[#149](https://github.com/zheznanohana/nekodrop/pull/149)，感谢 [@Benson5650](https://github.com/Benson5650)）：Intel 后端没有可用聚合队列时不再协商发送聚合，AP 已答应的会补发 DELBA；MediaTek 大内存电脑上 4 GiB 以下 DMA 页的搜索更可靠；MT7925 等待 MCU 回复期间的 TX-free 报告走正常处理路径，队列卡住时重启 radio；MediaTek 联网 QoS 帧统一走固件速率路径；并发模式切信道前先暂停联网发送并等待发完。对 MT7902（[#94](https://github.com/zheznanohana/nekodrop/issues/94)）和 MT7922（[#66](https://github.com/zheznanohana/nekodrop/issues/66)）的断流问题可能有帮助，等待实机反馈。
- **受限 TEMP 目录下蓝牙信标编译失败**（[#140](https://github.com/zheznanohana/nekodrop/pull/140)，感谢 [@CaoLiang114](https://github.com/CaoLiang114)）：信标辅助代码改在本用户 Local AppData 下的临时目录编译，`TEMP` 指向 `C:\WINDOWS\TEMP` 时也能正常广播。
- **已登录的校园网不再反复弹出登录页**（[#147](https://github.com/zheznanohana/nekodrop/pull/147)，感谢 [@Futaoj](https://github.com/Futaoj)）：改为在 Wi-Fi 窗口里提供「打开登录页」按钮，只有点了才打开浏览器；连接状态读取 Windows 对 nekodrop 网卡的判断。

### English

- **Intel BE200** ([#153](https://github.com/zheznanohana/nekodrop/issues/153), thanks to [@hongshisama](https://github.com/hongshisama) for the first BE200 hardware log):
  - iPhone to PC crawled at about 6 KB/s on demand: as on AX203, the BE200 firmware's receive aggregation sessions stall. Every Bz card now declines the peer's aggregation requests and receives single frames.
  - Setting up the Concurrent station crashed the firmware: until that is fixed, BE200 runs on demand (Concurrent works on demand).
  - After a firmware error, changing the mode did not recover and only restarting the service did: changing the mode now starts again.
- **MT7925 (E138) start-up:** the ROM patch section table is checked as a whole before download, and the NIC capability query waits for its own data reply ([#150](https://github.com/zheznanohana/nekodrop/pull/150), [#152](https://github.com/zheznanohana/nekodrop/pull/152), thanks to [@Futaoj](https://github.com/Futaoj)). MT7925 only; awaiting hardware confirmation.
- **Proxy clients (FlClash / mihomo):** how to make nekodrop's adapter the outbound interface when it is the only uplink ([#151](https://github.com/zheznanohana/nekodrop/pull/151), thanks to [@Futaoj](https://github.com/Futaoj)).
- **AirDrop kept dropping on AX210 / AX211 in Concurrent mode** ([#122](https://github.com/zheznanohana/nekodrop/issues/122)): when the iPhone's AWDL channel flipped between 44 and 149, the service restarted the radio on every flip, cutting transfers and briefly failing the bind on port 8771. It now follows a peer channel only after it has held for 15 s and the radio has been up for 45 s.
- **Intel AX211 on Arrow Lake (`8086:7740`) works, experimentally** ([#30](https://github.com/zheznanohana/nekodrop/issues/30)): this CNVi generation pairs the Bz MAC with the GF radio, and only HR (AX203) was ported. The `iwlwifi-bz-b0-gf-a0-100` firmware and its PNVM are now included. Intel Wi-Fi 7 (CNVi) cards on the same id are still unsupported, and the installer says so.
- **The diagnostic report no longer masks dates for numeric Wi-Fi names**: an SSID such as "202" used to replace parts of dates and times in the log. Numeric or punctuation-only names are now replaced only between quotes or after a colon at the end of a line, and other names only where no letter or digit touches them.
- **One-click restore works in Safe Mode** ([#72](https://github.com/zheznanohana/nekodrop/issues/72)): `restore.cmd` checks for admin rights with `fltmc` and no longer passes an empty `-ArgumentList`; `restore.ps1` removes nekodrop's driver packages even when no card is found.
- **RTL8852CE radio failing to start when memory below 4 GiB is scarce** ([#148](https://github.com/zheznanohana/nekodrop/issues/148)): low DMA pages are now taken in batches (256 MiB halving down to 4 MiB) until there are enough, keeping 256 MiB free for Windows, with up to 2 attempts, as the MediaTek backends do.
- **Huawei Share** ([#146](https://github.com/zheznanohana/nekodrop/issues/146)): refused discovery records now log why (business type, whether the IP matches; no addresses), to tell whether the other device speaks Huawei Share at all. Quick Share skips Hyper-V, VMware, VirtualBox and WSL adapters when picking the local address.
- **Intel station Block Ack, MediaTek DMA and TX fixes** ([#149](https://github.com/zheznanohana/nekodrop/pull/149), thanks [@Benson5650](https://github.com/Benson5650)): the Intel backend no longer negotiates TX aggregation without a free aggregation queue and sends a DELBA if the AP already agreed; MediaTek's search for pages below 4 GiB is reliable on high-RAM PCs; MT7925 TX-free reports that arrive while waiting for an MCU reply go through the normal handler, and a stuck queue restarts the radio; MediaTek station QoS data takes the firmware-rate path; Concurrent mode pauses station TX and lets it drain before leaving the AP channel. This may help the MT7902 ([#94](https://github.com/zheznanohana/nekodrop/issues/94)) and MT7922 ([#66](https://github.com/zheznanohana/nekodrop/issues/66)) stalls; waiting for reports from real hardware.
- **Bluetooth beacon failing to compile with a restricted TEMP** ([#140](https://github.com/zheznanohana/nekodrop/pull/140), thanks [@CaoLiang114](https://github.com/CaoLiang114)): the beacon helpers compile in a per-run folder under Local AppData, so advertising works when `TEMP` points at `C:\WINDOWS\TEMP`.
- **No more repeated sign-in pages on an already signed-in campus network** ([#147](https://github.com/zheznanohana/nekodrop/pull/147), thanks [@Futaoj](https://github.com/Futaoj)): the Wi-Fi window offers an **Open sign-in page** button and the browser opens only on a click; connectivity comes from Windows' status for the nekodrop adapter.

---

## v2.4.3 (Preview / 预览版)

### 中文

- **新增华为分享（Huawei Share，实验性）**：在「设置 → 互传与中继」开启，默认关闭。和华为、鸿蒙手机及平板在同一局域网里双向收发文件，手机不需要另装应用；首次传输请在手机的华为分享中选择「所有人可见」，之后「仅分享过的设备可见」也可以。协议部分直接使用 [anDrop](https://github.com/TakeruF/androp)（GPL-3.0，作者在华为 Pura 70 / 鸿蒙 7 上实测双向传输）的华为分享代码，原样打包，由 nekodrop 新写的 Windows 适配层在独立进程里运行；感谢 anDrop 的作者。适配中修正了三处只在 Windows 上出现的问题（接收时对只读文件 fsync 失败、发送前文件快照永远判为"已改动"、子进程导入 asyncio 崩溃），anDrop 的协议测试在 Windows 上 61 项通过 60 项（剩下 1 项需要创建符号链接的权限）。**尚未在 Windows 上用华为设备实机验证**，有华为或鸿蒙设备的朋友欢迎反馈。新增防火墙规则：UDP 5684、TCP 38790–38819（仅本地子网）。
- 内部：Quick Share 和华为分享共用同一套局域网工作进程框架。

### English

- **New: Huawei Share (experimental)**, in Settings → Sharing & Relay, off by default. Send and receive files with Huawei and HarmonyOS phones and tablets on the same LAN, no phone app needed; set Huawei Share on the phone to Everyone for the first transfer, after that "Devices shared with" works too. The protocol code is [anDrop](https://github.com/TakeruF/androp)'s Huawei Share implementation (GPL-3.0; its author tested both directions on a Huawei Pura 70 with HarmonyOS 7), shipped unchanged and run in its own process by a new Windows adaptation in nekodrop; thanks to anDrop's author. The adaptation fixes three Windows-only problems (fsync on a read-only handle when receiving, the pre-send snapshot always seeing the file as changed, the send worker crashing on importing asyncio); anDrop's protocol tests pass 60 of 61 on Windows (the last one needs the right to create symlinks). **Not yet tested with a Huawei device on Windows**; reports from Huawei/HarmonyOS owners are welcome. New firewall rules: UDP 5684 and TCP 38790–38819, local subnet only.
- Internal: Quick Share and Huawei Share share one LAN worker framework.

---

## v2.4.2 (Stable / 稳定版)

### 中文

- **修复 Intel 网卡并发模式下长时间挂机后打不开网页（"找不到服务器 IP 地址"）**：radio 一直没把固件的组播过滤指向所连接的 AP，AP 发来的大部分组播帧（IPv6 路由通告、mDNS 等）都被固件丢掉了，只有 AWDL 监听处于混杂模式时才偶尔能收到一些。时间一长，Windows 从路由通告拿到的 IPv6 地址和 IPv6 DNS 就会过期；如果路由器的 IPv4 DNS 也不可用，网页就全部打不开，重连一次又暂时恢复。现在 Wi-Fi 连上后，组播过滤会指向这个 AP（和 Linux iwlwifi 的做法一致）。作者本机实测：收到的组播帧从每分钟约 4 个增加到约 56 个，周期性路由通告恢复正常。
- **数据面加速（实验性）收包重排不再永久丢包**：某个优先级（TID）的序号一旦跳回窗口之外（AP 重新编号，或在 AirDrop 信道上漏收了 DELBA），以前要等序号绕完一圈（4096 帧）才会恢复，对流量很少的 TID 来说可能是几个小时。现在会重新对齐窗口；一个会话空闲 5 秒以上，也会从下一帧重新开始。MT792x 的重排逻辑同步修复。
- 诊断：解密失败的帧会记录密钥索引和目标地址；健康日志新增收包重排的重复帧数和重新对齐次数。

### English

- **Fix web pages failing to load after a long idle on Intel cards in Concurrent mode ("server IP address could not be found")**: the radio never pointed the firmware's multicast filter at the joined AP, so most of the AP's group frames (IPv6 router advertisements, mDNS) were dropped and only some got through while the AWDL listener happened to be promiscuous. Over time Windows' IPv6 address and the IPv6 DNS server from the router advertisements expired, and when the router's IPv4 DNS was unusable too, nothing resolved until a reconnect. The filter now names the AP, as Linux iwlwifi does. On the author's PC multicast frames went from about 4 to about 56 a minute and periodic router advertisements arrive again.
- **Data-plane acceleration (experimental) receive reordering no longer drops a TID for good**: a frame far behind the window (the AP renumbered, or a DELBA was missed on the AWDL channel) used to be discarded as a duplicate for the next 4096 frames, hours on a quiet TID; the window now realigns, and a session idle for over 5 s restarts at its next frame. The MT792x reorder buffer gets the same fix.
- Diagnostics: undecryptable frames log their key id and destination; the health line counts reorder duplicates and realignments.

---

## v2.4.1 (Stable / 稳定版)

### 中文

- **Intel AX210 / AX211 / AX411 电脑 → iPhone 大幅提速**：A-MPDU 聚合发送此前在这一代网卡上从未真正生效（对端答应了聚合，但一个 Block Ack 都没收到，每帧单独等 ACK），根因是聚合发送环只有 128 项，固件攒不出聚合帧。现改为 256 项（与固件上限一致）。两台 AX211 真机实测：电脑 → iPhone 从 0.3–4 MB/s 提升到约 20 MB/s 和 **58 MB/s**。感谢 [@sh17632](https://github.com/sh17632) 定位并提交修复（[#133](https://github.com/zheznanohana/nekodrop/pull/133)，相关 [#132](https://github.com/zheznanohana/nekodrop/issues/132)、[#136](https://github.com/zheznanohana/nekodrop/issues/136)、[#109](https://github.com/zheznanohana/nekodrop/issues/109)）。只影响 AX210 家族的聚合发送环；其他 Intel 网卡原本就是 256，不受影响。内存紧张时聚合环分配失败会像以前一样退回单帧发送。
- **修复长时间挂机后断网、且一直恢复不了**（并发模式）：① Windows 睡眠唤醒后，服务会自动重启 radio（此前网卡已经丢了固件状态，radio 却还认为在连着，Wi-Fi 和 AirDrop 一直没反应，只能重启电脑）；② 网关以前回过 ping 的话，重新加入网络或重启 radio 之后会继续检测（此前重连后这个记录就被清掉，链路如果重连后还是坏的，就再也不会被发现）；③ radio 连续 20 秒收不到 AP 的任何帧就主动探测，60 秒仍没有就重新加入（例如路由器夜里自动换了信道，或在 AirDrop 信道上漏收了断开通知）。为 AirDrop 让出信道期间不计时。
- **MT7922 / MT792x：丢弃自己发出的 AWDL 帧**（[#137](https://github.com/zheznanohana/nekodrop/issues/137)）：网卡收到自己发出的帧时，此前会当成对端：节点同步到自己，并把自己的信道当成对端信道上报，每次都会触发完整的 WFSYS 重置。现在直接丢弃，并在 `rx:` 日志行里计数（`our own echoes`）。
- **MT7902 / MT7925 并发模式连上 Wi-Fi 约 1.5 秒后断流**：后端不支持聚合发送时不再向 AP 发起发送聚合协商；AP 已经答应但本地建不起来时补发 DELBA 撤销会话；单播 QoS 帧与广播帧统一序号和发送路径，加入网络时清零（[#139](https://github.com/zheznanohana/nekodrop/pull/139)，感谢 [@Futaoj](https://github.com/Futaoj)）。
- **MT7902 / MT7925 刚开机时 radio 起不来**（`DMA memory below 4 GiB: only N pages`）：查找 4 GiB 以下内存页时，搜索上限提高到可用内存的 85%，批次自适应，最多试 3 次（[#138](https://github.com/zheznanohana/nekodrop/pull/138)，感谢 [@Futaoj](https://github.com/Futaoj)）。
- **Intel Wi-Fi 联网数据面更稳**：Block Ack 拆除后，等待发送的队列会按顺序发完，不再让主循环空转；健康日志新增发送等待深度、丢弃数和重排超时计数（[#129](https://github.com/zheznanohana/nekodrop/pull/129)，感谢 [@GGBond-cer](https://github.com/GGBond-cer)）。
- **安装器**：从 PowerShell 7 启动时重置 PSModulePath，修复驱动签名和卸载证书失败；重装到新目录时同步更新服务的程序路径（[#131](https://github.com/zheznanohana/nekodrop/pull/131)，感谢 [@GGBond-cer](https://github.com/GGBond-cer)）。
- **自己编译的 awdld 不支持 `-H/-M` 时自动退回普通方式启动**，不再表现为"AirDrop 全坏"（[#134](https://github.com/zheznanohana/nekodrop/pull/134)，感谢 [@sh17632](https://github.com/sh17632)）。
- 设置里 Quick Share 一栏改成和其他互传选项一样的「实验性」标签样式。
- **使用说明新增「设备列表里看不到对方」排查顺序**：电脑能看到手机、手机也能发给电脑，但手机列表里没有电脑时，先重启那台苹果设备，再试关开蓝牙／Wi-Fi 等（[#135](https://github.com/zheznanohana/nekodrop/pull/135)，感谢 [@sh17632](https://github.com/sh17632)）。

### English

- **Much faster PC → iPhone on Intel AX210 / AX211 / AX411:** A-MPDU sending never actually worked on this family (the peer agreed to aggregation but no Block Ack ever came back, so every frame waited for its own ACK). The aggregation ring had only 128 entries, too shallow for the firmware to build an aggregate; it now has 256, the firmware maximum. On two AX211 machines PC → iPhone went from 0.3–4 MB/s to about 20 MB/s and **58 MB/s**. Thanks to [@sh17632](https://github.com/sh17632) for finding and fixing it ([#133](https://github.com/zheznanohana/nekodrop/pull/133); see also [#132](https://github.com/zheznanohana/nekodrop/issues/132), [#136](https://github.com/zheznanohana/nekodrop/issues/136), [#109](https://github.com/zheznanohana/nekodrop/issues/109)). Only the AX210 family's aggregation ring changes; other Intel cards already used 256. If memory is too tight for the larger ring, sending falls back to single frames as before.
- **Fix Wi-Fi going away after a long idle and never coming back** (Concurrent mode): (1) after Windows wakes from sleep the service restarts the radio, which used to keep believing it was connected while the card had lost its firmware state; (2) a gateway that once answered pings stays judged after a rejoin or radio restart, so a link that comes back broken is caught; (3) the radio probes the access point after 20 s without a single frame from it and rejoins after 60 s (an AP that moved channel overnight, or a deauthentication missed while on the AWDL channel). Time spent yielding to AirDrop does not count.
- **MT7922 / MT792x: drop our own AWDL frames heard back** ([#137](https://github.com/zheznanohana/nekodrop/issues/137)). Taken as a peer, they made the node sync to itself and report its own channel as the peer's, triggering a full WFSYS reset each time. They are now counted (`our own echoes` in the `rx:` line) and ignored.
- **MT7902 / MT7925 Concurrent mode lost all traffic about 1.5 s after joining:** no TX Block Ack request when the backend cannot aggregate, a DELBA when the AP accepted one we cannot set up, and one sequence counter and path for unicast QoS and broadcast data, reset on join ([#139](https://github.com/zheznanohana/nekodrop/pull/139), thanks [@Futaoj](https://github.com/Futaoj)).
- **MT7902 / MT7925 radio failing to start right after boot** (`DMA memory below 4 GiB: only N pages`): the search for low pages now scans up to 85% of available memory with adaptive batches and up to 3 attempts ([#138](https://github.com/zheznanohana/nekodrop/pull/138), thanks [@Futaoj](https://github.com/Futaoj)).
- **Steadier Intel station data path:** after Block Ack teardown the waiting TX queue drains in order instead of spinning the main loop, and the health line reports TX wait depth, drops and reorder timeouts ([#129](https://github.com/zheznanohana/nekodrop/pull/129), thanks [@GGBond-cer](https://github.com/GGBond-cer)).
- **Installer:** reset PSModulePath when started from PowerShell 7 (driver signing and certificate removal failed), and point the existing service at the new folder on reinstall ([#131](https://github.com/zheznanohana/nekodrop/pull/131), thanks [@GGBond-cer](https://github.com/GGBond-cer)).
- **A self-built awdld without `-H/-M` now starts on a single channel** instead of making AirDrop look completely broken ([#134](https://github.com/zheznanohana/nekodrop/pull/134), thanks [@sh17632](https://github.com/sh17632)).
- The Quick Share row in Settings now uses the same "experimental" badge layout as the other sharing options.
- **New troubleshooting steps for "a device does not appear in the list"** in the usage guide: when the PC sees the phone and the phone can send to the PC but never lists the PC, restart the Apple device first ([#135](https://github.com/zheznanohana/nekodrop/pull/135), thanks [@sh17632](https://github.com/sh17632)).

---

## v2.4.0 (Preview / 预览版)

### 中文

- **Android 快速分享（Quick Share，实验性）**：在「设置 → 分享与中继」开启；默认关闭。Windows 和 Android 接入同一局域网，在手机系统的快速分享中将接收范围设为「所有人」，即可尝试双向传文件，无需额外安装 Android 应用。接收时核对两端的配对码，再手动接受。不支持 Wi-Fi Direct、联系人模式或跨网中继。加密回环传输已通过；仍需不同 Android 机型真机互测，欢迎在 [#128](https://github.com/zheznanohana/nekodrop/issues/128) 提供机型、Android 版本及测试方向。
- **新增五种界面语言**：法语、西班牙语、韩语、日语、繁体中文。桌面应用可跟随系统或手动切换，安装程序也提供这五种语言。
- **改进并发模式的 Wi-Fi 自动重连**：正常连接不中断。需要重连时，优先选择信号可用的、用户曾手动选并连通或最近连通的已保存网络；同名双频网络优先选信号够用的 5 GHz，找不到可用的 5 GHz 时回退到 2.4 GHz。失败的接入点短暂跳过。连接历史在网关可达后才更新。
- **诊断报告新增 Windows 睡眠／唤醒时间线**，可用变慢时的时间对照。自动重连逻辑已做离线测试，闲置降速场景仍待真机验证。
- 修正 AirDrop mDNS 在本机 AWDL 接口上的回环过滤（[#126](https://github.com/zheznanohana/nekodrop/pull/126)），恢复 Windows WLAN 时避免重复发起连接（[#127](https://github.com/zheznanohana/nekodrop/pull/127)）。

### English

- **Android Quick Share (experimental):** enable it in Settings → Sharing & Relay. It is off by default. Connect both devices to the same LAN and set the Android system Quick Share visibility to Everyone to try sending files in both directions. No extra Android app is needed. Verify the pairing code on both devices before accepting. Wi-Fi Direct, contacts mode and cross-network relay are not supported. Encrypted loopback passed; Android device testing is still needed. Please report the phone model, Android version and transfer direction in [#128](https://github.com/zheznanohana/nekodrop/issues/128).
- **Five new UI languages:** French, Spanish, Korean, Japanese, and Traditional Chinese. The desktop app can follow Windows or use a language you choose; these languages are also available in setup.
- **Improve Wi-Fi reconnection in Concurrent mode**: keep working connections. When reconnecting, prefer viable saved networks that the user successfully selected or that recently worked. Within the same SSID, prefer a usable 5 GHz access point, fall back to 2.4 GHz, and briefly skip failed access points. Connection history is updated only after the gateway responds.
- **Add recent Windows sleep/wake transitions to the diagnostic report.** The reconnection policy has offline tests; the reported post-idle slowdown still needs hardware retesting.
- Filter local AWDL mDNS loopback in AirDrop ([#126](https://github.com/zheznanohana/nekodrop/pull/126)) and avoid a duplicate connection request when handing Wi-Fi back to Windows ([#127](https://github.com/zheznanohana/nekodrop/pull/127)).

---

## v2.3.11 (Preview / 预览版)

### 中文

- **新增纯用户态 MediaTek MT7925 (`14C3:7925`) 5 GHz AirDrop 与 5 GHz 并发 Wi-Fi 支持（PR #123，感谢 [@Benson5650](https://github.com/Benson5650)）**：
  - 零内核驱动、免测试签名，已在开启 VBS + HVCI 的 Windows 11 真机验证（`SUBSYS_60001A3B`，支持 5 GHz 双向大文件高速收发、A-MPDU 发送、HE80/A-MSDU 接收、跨信道时隙跟踪以及 5 GHz 并发上网）；所有新路径严格按 `is_mt7925()` 隔离，不影响现有 MT7902 / MT7921 / MT7922 / Intel / Realtek。
- **新增电脑端「二次点击取消传输」与 AirDrop 接收中途取消**：
  - 传输进行中（覆盖发送中 / 接收中、雷达视图 / 列表视图、主窗口 / 发送窗口，以及 AirDrop / 互传联盟 / LocalSend 三协议）：第 1 次点击设备图标变为红叉并提示「再点取消」，第 2 次点击立即取消；3 秒不操作、点击窗口空白处、按 `Esc` 或右键自动退回正常进度环，既防误触又无需额外按钮。
  - 补齐 AirDrop 接收端 `{"do": "cancel"}` 取消能力：中途取消立即断开上传 socket 并丢弃未完成临时文件，绝不落盘残缺文件。
- **修复 Intel AX211/AX210 在 RX Block Ack 关混杂模式后丢弃单播 AWDL 帧（[#30](https://github.com/zheznanohana/nekodrop/issues/30)、[#118](https://github.com/zheznanohana/nekodrop/pull/118)、[#122](https://github.com/zheznanohana/nekodrop/issues/122)）**：
  - 当 `BaFilter` 关闭 `IN_PROMISC` 且未开启 TX 聚合时，此前监听 MAC 上下文仍把 `bssid_addr` 留在广播地址且未设基础 ACK 速率，导致 AX211/AX210 固件滤掉对端单播帧（mDNS 单播回复、TCP ACK、ICMP，引发双向不可见或传输卡停）。现同步切到 `kAwdlBssid` 并设置基础 ACK 速率，同时保留 `IN_PROMISC=0` 以维持 50+ MiB/s 硬件 RX Block ACK 接收。
- **A-MPDU 发送卡死改为退避重试而非永久禁用（PR #121，感谢 [@sh17632](https://github.com/sh17632)）**：
  - 第 1 次无 BA 退避 60 秒，第 2 次及以后退避 5 分钟，不再永久锁死单帧队列；后续任意一次成功产生 Block Ack 的大文件发送完成即清零计数。

### English

- **Add pure user-mode MediaTek MT7925 (`14C3:7925`) 5 GHz AirDrop and 5 GHz Concurrent Wi-Fi support (PR #123, thanks [@Benson5650](https://github.com/Benson5650)):**
  - Zero kernel drivers, no test signing required, verified on Windows 11 with VBS + HVCI enabled (`SUBSYS_60001A3B`: bidirectional 5 GHz AirDrop, VHT80 TX A-MPDU, optional HE80 RX A-MSDU, cross-channel AWDL slot-following, and 5 GHz Concurrent Wi-Fi). Strictly gated on `is_mt7925()` to preserve MT7902 and all other cards.
- **Add two-click armed transfer cancellation on PC and AirDrop receive-side abort:**
  - Works for both sending and receiving across Radar/List views, Main/Send windows, and all three protocols (AirDrop, MTA, LocalSend): 1st click arms a red `×` ("Click again to cancel") while transfer continues; 2nd click cancels; 3 s timeout, clicking outside, `Esc`, or right-click disarms cleanly back to live progress.
  - AirDrop receiver now handles `{"do": "cancel"}` by aborting the active `/Upload` socket, discarding incomplete temporary files, and emitting `lost (reason='cancelled')`.
- **Fix Intel AX211/AX210 dropping unicast AWDL frames when `BaFilter` clears `IN_PROMISC` without TX aggregation ([#30](https://github.com/zheznanohana/nekodrop/issues/30), [#118](https://github.com/zheznanohana/nekodrop/pull/118), [#122](https://github.com/zheznanohana/nekodrop/issues/122)):**
  - Sets `bssid_addr = kAwdlBssid` and basic ACK rates whenever `!_promisc && _ba_station` on the listener MAC context, restoring unicast mDNS/TCP/ICMP reception while keeping `IN_PROMISC=0` so hardware RX Block ACKs stay at full 50+ MiB/s.
- **Back off A-MPDU stalls (60 s / 5 min) instead of permanently disabling aggregation for the session, resetting the stall count after a successful Block Ack send (PR #121, thanks [@sh17632](https://github.com/sh17632)).**

---

## v2.3.10 (Preview / 预览版)

### 中文

- **修复开启「互传联盟（MTA）」时 AirDrop 双向传输变慢（BT-Coex 共存抢占）**：
  - 在 Intel AX201 等 Wi-Fi / 蓝牙共用射频网卡上，互传联盟持续运行的 BLE 主动扫描（`Active`）与外设广播会在 AirDrop 传大文件期间抢占 BT-Coex 时间片（AX201 实测发送从 ~50 MiB/s 降至 43–45 MiB/s、接收降至 35 MiB/s）。
  - 现改为在 AirDrop 收发期间自动暂停互传联盟 BLE 扫描与外设广播（保留已发现设备且不打断进行中的安卓接收或 AirDrop→MTA 中继），传输结束立即恢复。
- **彻底修复关闭/还卡后 Windows Wi-Fi 假连接、弹窗重输密码或降速（PR #119，感谢 [@GGBond-cer](https://github.com/GGBond-cer)）**：
  - 还卡前并发释放 `nekodrop` TAP 虚拟网卡残留的 IPv4 地址与默认路由，避免 Windows Wi-Fi 回退到 169.254 APIPA 假连接。
  - 通过标准输入发送 `quit` 让 Intel radio 优雅执行 `IwxDevice::stop()`（停止 DMA 并复位固件），避免强杀进程把网卡留在降速状态。
  - 修复 `WlanConnect` 在 Windows 正在关联时重复触发导致的断连竞态，并在快速路径未连通 IPv4 时自动执行带会话代次保护的 PnP 设备重启兜底。
- **修复折叠托盘内右键菜单悬停导致托盘自动收起（PR #124，感谢 [@FaithAluten](https://github.com/FaithAluten)）**：
  - 菜单从 Windows 11/10 折叠托盘打开时启用 `WS_EX_NOACTIVATE` 并监视折叠托盘可见性，悬停「联网方式」等菜单项不再抢占焦点导致托盘消失。
- **增强 AWDL 诊断日志与抓包信道元数据（PR #120，感谢 [@sh17632](https://github.com/sh17632)）**：
  - 记录每个对端 TLV 18 信道序列变更（`event: peer-sequence`），并为可选 pcap 抓包的 Radiotap 头补充频率与信道标志字段。

### English

- **Fix AirDrop bidirectional throughput drop when Android MTA is enabled (BT-Coex contention):**
  - On combo Wi-Fi+BT adapters (e.g. Intel AX201), MTA's continuous BLE Active scanner and peripheral advertising contended with AWDL for BT-Coex airtime during large AirDrop transfers (measured drop from ~50 MiB/s to 43–45 MiB/s TX and ~35 MiB/s RX on AX201).
  - `MtaEngine` now automatically yields BLE active scanning and idle peripheral advertising while an AirDrop transfer is active (preserving discovered MTA peers and leaving active MTA receives / AirDrop→MTA relays untouched), resuming immediately after the transfer finishes.
- **Fix Windows Wi-Fi hand-back getting stuck without Internet, prompting for password, or running degraded (PR #119, thanks [@GGBond-cer](https://github.com/GGBond-cer)):**
  - Releases stale IPv4 addresses and default routes from the `nekodrop` TAP adapter concurrently with driver hand-back so Windows Wi-Fi acquires a real DHCP lease instead of APIPA.
  - Sends `quit` to `iwxradio` so `IwxDevice::stop()` cleanly halts DMA and resets firmware instead of hard-killing the radio.
  - Avoids cancelling in-progress Windows associations with redundant `WlanConnect` calls, verifies usable IPv4 connectivity, and falls back to an epoch-guarded PnP device restart when needed.
- **Fix Windows tray overflow flyout closing when hovering the context menu (PR #124, thanks [@FaithAluten](https://github.com/FaithAluten)):**
  - Uses `WS_EX_NOACTIVATE` only when opened from the Win11/Win10 overflow flyout and tracks flyout visibility so hovering menu items no longer steals focus and dismisses the tray.
- **Log peer AWDL TLV 18 channel sequences and include channel frequency in Radiotap captures (PR #120, thanks [@sh17632](https://github.com/sh17632)).**

---

## v2.3.9 (Preview / 预览版)

### 中文

- **修复 Windows 内置原厂驱动（如 `C:\Windows\INF\netwtw10.inf`）在还卡时被误拒、导致退出或 TKIP 降级后断网（[#116](https://github.com/zheznanohana/nekodrop/issues/116)）**：
  - 此前 `EnsureVendorDriver()` 的文件名校验只允许 `oemNN.inf`，会把 Windows 自带的内置无线驱动（`netwtw10.inf` / `netwtw14.inf` 等）当成不受信任路径拒绝绑定。现改为允许 `%SystemRoot%\INF` 下的安全标准 `.inf` 文件名（仍严格禁止目录穿越、符号链接与 nekodrop 自身代理 INF）。
- **新增「按需模式空闲超时时长」自定义（[#96](https://github.com/zheznanohana/nekodrop/issues/96)）**：
  - 在 *设置 → 网络与接收* 新增 `15s / 30s / 60s / 90s` 分段选择（默认仍为 `90s`），方便按需模式用户防止误触隔空投送菜单后长时间断网。
- **合并 6 个稳定性与安全加固 PR（感谢 [@Futaoj](https://github.com/Futaoj)）**：
  - **PR #113（防 DMA 释放顺序竞态与蓝屏风险）**：在 `iwxradio` 与 `mtkradio` 中调整成员析构顺序，确保先关闭 `RegProxy`（触发 UMDF 紧急停 DMA）再释放物理 DMA 页；并为 `MtkDevice::rx_ring_pop()` 增加环长上界防止异常描述符死循环。
  - **PR #114（服务停止与启动竞态加固）**：`Supervisor.Dispose()` 统一经由 `Stop()` 串行收尾，服务停止期间取消在途 radio 启动，避免竞态残留 `awdld.exe`。
  - **PR #112（修复静默自动更新重启旧版客户端）**：把静默更新后的客户端启动移至 `CurStepChanged(ssPostInstall)` 中 `install.ps1` 成功拷贝新文件之后执行。
  - **PR #111（`awdld` OWL RX A-MSDU 栈边界与内存安全加固）**：将未做边界检查的 16 项栈数组升级为带上下界校验的 512 项 `struct awdl_rx_frames`，精确分配以太网帧缓冲、补齐 `malloc` 空指针检查与局部失败时的无条件释放。
  - **PR #110（mDNS IPv6 单播跳数 255 与突发查询保护）**：按 RFC 6762 §11 设置 `IPV6_UNICAST_HOPS = 255`，并用 64 项独立缓存把单播 QU 回复从全局组播限流解耦。
  - **PR #106（MediaTek 固件 ROM Patch 分段预校验）**：在向 MCU 下载前完整校验描述符表与每段偏移边界（含 `mtk_patch_test` 单测）。

### English

- **Fix Windows in-box Wi-Fi drivers (e.g. `C:\Windows\INF\netwtw10.inf`) being rejected on card give-back ([#116](https://github.com/zheznanohana/nekodrop/issues/116)):**
  - `EnsureVendorDriver()` previously required `^oem\d+\.inf$`, rejecting built-in Windows drivers like `netwtw10.inf` / `netwtw14.inf` when returning the card on stop or TKIP fallback. Now accepts standard `.inf` basenames directly inside `%SystemRoot%\INF` while retaining path-containment, reparse-point, and proxy-INF checks.
- **Add configurable On-Demand idle timeout ([#96](https://github.com/zheznanohana/nekodrop/issues/96)):**
  - Added a `15s / 30s / 60s / 90s` selector (default `90s`) under *Settings → Network and receiving* so accidental AirDrop wake-ups do not hold the Wi-Fi card for 90 s.
- **Merged 6 stability and safety hardening PRs (thanks [@Futaoj](https://github.com/Futaoj)):**
  - **PR #113:** Close `RegProxy` (emergency DMA stop) before freeing `_dma` pools in both `iwxradio` and `mtkradio`, and bound `MtkDevice::rx_ring_pop()` scan loops.
  - **PR #114:** Serialize `Supervisor.Dispose()` through `Stop()` and abort in-flight launches cleanly when stopping.
  - **PR #112:** Launch silent auto-updates inside `CurStepChanged(ssPostInstall)` after `install.ps1` finishes copying new binaries.
  - **PR #111:** Guard `awdld` OWL RX A-MSDU output with a 512-entry bounded `struct awdl_rx_frames`, exact Ethernet allocations, `malloc` NULL checks, and unconditional cleanup on partial decode failure.
  - **PR #110:** Set `IPV6_UNICAST_HOPS = 255` (RFC 6762 §11) and decouple QU unicast mDNS replies from global multicast throttling with a bounded 64-entry cache.
  - **PR #106:** Validate MediaTek ROM patch section tables and bounds before MCU download (`mtk_patch.h` + `mtk_patch_test`).

---

## v2.3.8 (Preview / 预览版)

### 中文

- **合并 PR #104（[@Futaoj](https://github.com/Futaoj)）：AWDL 接收帧软件 CRC-32 提速 4.3–4.6×**：
  - 将 `strip_valid_fcs` 中的逐字节 IEEE CRC-32 查表升级为 slicing-by-8（`iwxradio/src/awdl_fcs.h`，由 `iwxradio` 与 `mtradio` 共用），不对齐输入安全，微基准吞吐由 ~660–820 MB/s 提升至 ~2.8–3.8 GB/s，降低高吞吐接收时的 CPU 占用，并补充非对齐与全部尾部长度回归单测。
- **合并 PR #105（[@Futaoj](https://github.com/Futaoj)）：大幅缩短 iPhone 省略 HTTP 结束块时的收尾等待（500 ms → 40 ms）**：
  - 部分 iPhone 发送视频或 Live Photo 时在完整传输 CPIO + DVZip / gzip 数据后保持连接不发零长度结束块；现仅在确认流完整后对下一 chunk 头首字节使用 40 ms 超时（收到首字节即恢复正常超时），小文件接收收尾由 ~508 ms 降至 ~45 ms，并新增完整边界回归测试。

### English

- **Merged PR #104 ([@Futaoj](https://github.com/Futaoj)): 4.3–4.6× faster software CRC-32 for AWDL RX FCS checks:**
  - Replaced byte-at-a-time IEEE CRC-32 in `strip_valid_fcs` with unaligned-safe slicing-by-8 (`iwxradio/src/awdl_fcs.h`, shared by `iwxradio` and `mtradio`), lifting microbenchmark throughput from ~660–820 MB/s to ~2.8–3.8 GB/s with full regression coverage.
- **Merged PR #105 ([@Futaoj](https://github.com/Futaoj)): Cut final wait for complete iPhone uploads missing the HTTP zero chunk (500 ms → 40 ms):**
  - After a complete CPIO + DVZip/gzip archive finishes at a chunk boundary, applies a 40 ms wait strictly to the first byte of the next chunk header (restoring normal timeout on partial headers or incomplete streams), cutting tail completion from ~508 ms to ~45 ms with full regression tests.

---

## v2.3.7 (Preview / 预览版)

### 中文

- **修复非 MLD Intel 网卡（AX211 / AX210 / AX201 / AX200 / 9560）连接 WPA3 路由器触发固件崩溃、导致 AirDrop 双端不可见（[#30](https://github.com/zheznanohana/nekodrop/issues/30)）**：
  - 此前 `sta_set_mfp()` 向非 MLD 固件发送了带 `bit 9` 的 `ADD_STA` 命令，在 AX211（`51F1`）等固件上立即引发 `LMAC error 0x00002b00` 致命断言，服务被迫还原驱动并退出 AirDrop。现改为遵循 Linux `iwlwifi` 做法，在 `ADD_STA_KEY` 中通过 `STA_KEY_MFP`（`BIT(15)`）启用 PMF，不再发送无效的 `ADD_STA` 修改命令。只经过编译和自测，待 WPA3 真机验证。
- **真正修好「同时连 Wi-Fi 时沿用电脑原来的 MAC 地址」并消除 15–20 秒启动卡顿（[#96](https://github.com/zheznanohana/nekodrop/issues/96)）**：
  - 定位到 `v2.3.5`–`v2.3.6` 写注册表 `NetworkAddress` 的方式会被 OpenVPN `tap-windows6` 驱动拒绝所有不含本地管理位（`0x02`）的真实出厂网卡 MAC，导致每次启动白等 10+ 秒后仍回退为 TAP 虚拟地址。
  - 现改为在 `sta.conf` 中传入原 Windows 无线网卡 MAC，并在无线电进程（`iwxradio` / `mtradio` / `mtkradio` 共用 `sta_mac_nat.h`）的 TAP 边界做透明二层与控制面 MAC 转换（Ethernet + ARP + DHCPv4 `chaddr` / Option 61 + IPv6 NDP），零重启延迟，路由器 802.11 站点表、ARP 表与 DHCP 固定 IP / 设备名均直接看到电脑原本的 MAC 地址（已通过离线单测，待真机验证）。
- **新增「按需模式传完文件后立即归还网卡」开关（默认关闭，[#96](https://github.com/zheznanohana/nekodrop/issues/96)）**：
  - 在 *设置 → 网络与接收* 新增开关：开启后，按需模式收发完成约 5 秒即归还网卡给 Windows（并在 15 秒内忽略旁边亮屏设备的被动蓝牙唤醒），无需干等默认 90 秒空闲超时。
- **完善 Apple ID 登录 `-22410` 错误提示（[#98](https://github.com/zheznanohana/nekodrop/issues/98)）**：
  - 明确说明开启 **高级数据保护（ADP）** 或 FIDO 硬件安全密钥均会触发 Apple 传统 GSA 协议拒绝（`-22410`），引导使用「从 Mac 导入」。

### English

- **Fix WPA3 / PMF firmware crash (`LMAC error 0x00002b00`) on non-MLD Intel cards (AX211 / AX210 / AX201 / AX200 / 9560) ([#30](https://github.com/zheznanohana/nekodrop/issues/30)):**
  - `sta_set_mfp()` previously sent an `ADD_STA` modify command with bit 9 set, immediately triggering a fatal `LMAC 0x00002b00` assert on non-MLD Intel firmware whenever joining a WPA3/PMF-required router, forcing the service to abort and leave AirDrop dead. Now follows Linux `iwlwifi` by enabling MFP via `STA_KEY_MFP` (`BIT(15)`) in `ADD_STA_KEY` instead. Compiled and self-tested; awaiting live WPA3 hardware confirmation.
- **Fix "Keep this PC's MAC address in Concurrent mode" for factory OUI MACs and remove the 15–20 s startup stall ([#96](https://github.com/zheznanohana/nekodrop/issues/96)):**
  - `tap-windows6` rejects any `NetworkAddress` registry override without the locally-administered bit (`0x02`), which rejected every real factory Wi-Fi MAC and made startup stall 10+ s before silently falling back to the TAP MAC.
  - Replaced registry overrides with transparent TAP-boundary MAC translation (`sta_mac_nat.h`, shared by Intel/MediaTek stations) covering 802.11, ARP, DHCPv4 (`chaddr` + Option 61), and IPv6 NDP with full checksum recalculation and zero adapter-restart delay. Unit-tested; awaiting live hardware confirmation.
- **Add opt-in "Release Wi-Fi card right after transfer (On demand)" toggle (default off, [#96](https://github.com/zheznanohana/nekodrop/issues/96)):**
  - When enabled in *Settings → Network and receiving*, On-Demand mode returns the Wi-Fi card to Windows ~5 s after a transfer finishes (with a 15 s passive-BLE cooldown so a nearby unlocked iPad does not re-take it immediately) instead of waiting the default 90 s idle timeout.
- **Clarify Apple ID `-22410` sign-in error hint ([#98](https://github.com/zheznanohana/nekodrop/issues/98)):**
  - Explicitly notes that both **Advanced Data Protection (ADP)** and FIDO/hardware security keys cause Apple's legacy GSA protocol to reject sign-in (`-22410`), guiding users to "Import from a Mac".

---

## v2.3.6 (Stable / 稳定版)

### 中文

- **LocalSend 发送失败**：发给 LocalSend 设备时会报「An error occurred while sending the request」。原因是 LocalSend 接收方要求发送方出示自己的证书，nekodrop 没带，对方就断开了连接。现在会带上证书，已在一加手机上的官方 LocalSend 实测发送成功。发送失败时的提示也改成了人话；如果对方没有回应，会自动换 HTTP / HTTPS 再试一次。
- **中继设置页**：还没有规则时，「还没有规则」几个字和中间的方框叠在一起，已修好。

### English

- **Sending to LocalSend failed** with "An error occurred while sending the request": LocalSend receivers demand the sender's own certificate and dropped the connection without one. nekodrop now presents it; tested sending to the official LocalSend app on a OnePlus phone. Failures now read as a plain sentence, and a receiver that does not answer is tried once more over the other of HTTP / HTTPS.
- **Relay settings:** with no rules, "No rules yet" no longer overlaps the box in the middle.

---

## v2.3.5 (Preview / 预览版)

### 中文

- **AX203 开了「实验性 Wi-Fi 6 上网」后发不出文件、网卡反复重启**：v2.3.4 里 AX203 传文件时会暂时让出上网连接，但在 Wi-Fi 6 连接上，传完恢复连接时固件会卡死并崩溃，导致发给 iPhone / iPad 失败（"no answer"）、网卡反复重启。这一版在 Wi-Fi 6 连接上不再让出连接，Wi-Fi 5 连接保持 v2.3.4 的做法不变。只影响开了实验性 Wi-Fi 6 的 AX203（[#96](https://github.com/zheznanohana/nekodrop/issues/96)，感谢 [@Aobing-code](https://github.com/Aobing-code) 的测试和日志）。只经过编译和自测，还没有真机验证。
- **LocalSend 互传（实验性，默认关闭）**：*设置 → 互传与中继* 新增「启用 LocalSend 互传」。打开后可以和装了 [LocalSend](https://localsend.org/) 的设备互传（安卓、iPhone、Mac、Windows、Linux），需要在同一个 Wi-Fi 或局域网里。设备出现在雷达上，收发和 AirDrop 用同一套界面。按 LocalSend 协议 v2 实现，使用 TCP / UDP 53317 端口，安装时会加上局域网防火墙规则。暂不支持对方要求 PIN 码。
- **中继改为按规则转发**：以前是「苹果发来的转给附近随便一台安卓，反过来也一样」，附近有多台设备时会转错，而且中继一开就会自动接收任何人的文件。现在在 *设置 → 互传与中继* 里添加规则，每条写明「谁发来的文件，转给谁」，iPhone、安卓、LocalSend 可以任意组合，也能一次添加双向规则。上方的流向图画出每台设备的文件转到哪里。只有规则里的来源会被自动接收并转发，其他人发来的照常接收。**从旧版升级后需要先添加规则，中继才会工作。**
- **路由器是 WPA/WPA2 混合加密时连不上网**（[#97](https://github.com/zheznanohana/nekodrop/issues/97)）：这类路由器的广播组密钥用 TKIP，nekodrop 自己的上网连接不支持，以前会每 5 秒重试一次，电脑一直断网。现在会说明原因（WPA/WPA2 混合、仅 TKIP、WEP 或旧版 WPA），把网卡还给 Windows 继续上网，AirDrop 改为按需使用；这个网络会被记住一周，期间不再尝试接管。把路由器改成 WPA2-PSK（AES）后，在托盘菜单重新选一次「同时」模式即可。
- **Windows 11 25H2 上安装失败**（[#73](https://github.com/zheznanohana/nekodrop/issues/73)）：给驱动 DLL 签名时，PowerShell 不是返回失败、而是直接报错「不支持哈希算法」，安装器没接住，跳过了改用 signtool 签名的备用方案，安装中止。现在两种失败都会改用 signtool，先从安装包里恢复原始文件再签名并验证。感谢 [@CarzyBilly](https://github.com/CarzyBilly) 的定位和补丁。
- **MT7902 内存不足时反复重启**（[#94](https://github.com/zheznanohana/nekodrop/issues/94)）：网卡需要的 4 GiB 以下内存一时不够时，本该等 5、10、20 秒再重试，但附近手机每次唤醒 AirDrop 都会绕过等待立即重试，一秒内重试好几次，反而更难凑够内存。现在唤醒会尊重等待时间；连续失败把网卡还给 Windows 后，60 秒内不会被自动唤醒重启。
- **发送窗口可以一键清空**：待发送文件旁边新增「清空」按钮，清掉已选的文件（不会删除电脑上的文件）（[#100](https://github.com/zheznanohana/nekodrop/pull/100)，感谢 [@GGBond-cer](https://github.com/GGBond-cer)）。
- **「不支持该类型文件」提示卡片**：背景改为不透明，多显示器时不会超出屏幕；新增可发送文件类型说明（[docs/FILE-TYPES.zh-CN.md](docs/FILE-TYPES.zh-CN.md)）（[#99](https://github.com/zheznanohana/nekodrop/pull/99)，感谢 [@GGBond-cer](https://github.com/GGBond-cer)）。
- **同时连 Wi-Fi 时沿用电脑原来的 MAC 地址**（[#96](https://github.com/zheznanohana/nekodrop/issues/96)）：以前路由器看到的是 nekodrop 虚拟网卡的地址，像一台新设备。现在默认沿用 Windows 无线网卡原来的地址，DHCP 固定 IP、MAC 过滤和设备名照常生效；*设置 → 网络与接收* 里可以关掉。

### English

- **AX203 with Experimental Wi-Fi 6 on: sending fails and the radio keeps restarting:** v2.3.4 lets the AX203 step away from its Wi-Fi connection during a transfer, but on a Wi-Fi 6 link the firmware hung and crashed when the link came back, so sending to an iPhone / iPad failed ("no answer") and the radio restarted over and over. On a Wi-Fi 6 link the connection is no longer paused; Wi-Fi 5 links keep the v2.3.4 behavior. Only affects AX203 with experimental Wi-Fi 6 on ([#96](https://github.com/zheznanohana/nekodrop/issues/96), thanks to [@Aobing-code](https://github.com/Aobing-code) for testing and logs). Build and self-tests only, not yet verified on hardware.
- **LocalSend (experimental, off by default):** A new **Enable LocalSend** switch in *Settings → Sharing & relay*. Send to and receive from devices running [LocalSend](https://localsend.org/) (Android, iPhone, Mac, Windows, Linux) on the same Wi-Fi or local network; they show up on the radar and use the same send and receive screens as AirDrop. Implements LocalSend protocol v2 on TCP / UDP port 53317, with local-network firewall rules added by the installer. Receivers that ask for a PIN are not supported yet.
- **Relay now works by rules:** It used to pass Apple files to whichever Android device was nearby and the other way round, which picked the wrong device when several were around, and it accepted anyone's files while on. Now you add rules in *Settings → Sharing & relay*, each saying whose files go on to which device, in any mix of iPhone, Android and LocalSend, optionally both ways at once; a diagram shows where each device's files go. Only the sources in the rules are accepted and passed on automatically; anyone else's files are received as usual. **After upgrading, add rules before the relay works.**
- **No internet on a WPA/WPA2 mixed router** ([#97](https://github.com/zheznanohana/nekodrop/issues/97)): such routers keep TKIP as their broadcast (group) cipher, which nekodrop's own connection does not support; it used to retry every 5 s and leave the PC offline. Now it says why (WPA/WPA2 mixed, TKIP only, WEP or the original WPA), gives the card back to Windows so the PC stays online, and runs AirDrop on demand; the network is remembered for a week. After setting the router to WPA2-PSK (AES), choose Concurrent again in the tray menu.
- **Install failing on Windows 11 25H2** ([#73](https://github.com/zheznanohana/nekodrop/issues/73)): signing the driver DLL, PowerShell threw "hash algorithm not supported" instead of returning a failure, the installer did not catch it, and skipped its signtool fallback. Both kinds of failure now go to signtool, which signs the shipped copy of the file and verifies it. Thanks to [@CarzyBilly](https://github.com/CarzyBilly) for tracking it down and the patch.
- **MT7902 restarting over and over when memory is short** ([#94](https://github.com/zheznanohana/nekodrop/issues/94)): when the card's memory below 4 GiB ran short, the radio was meant to wait 5, 10, then 20 s before trying again, but every AirDrop wake-up from a phone nearby skipped the wait and retried at once, several times a second, which made the shortage worse. Wake-ups now respect the wait, and after the card is given back for repeated failures they do not restart it for 60 s.
- **Clear the send window in one click:** a new **Clear** button next to the staged files removes them all (nothing on disk is deleted) ([#100](https://github.com/zheznanohana/nekodrop/pull/100), thanks to [@GGBond-cer](https://github.com/GGBond-cer)).
- **"File type cannot be sent" card:** now opaque and kept on the right monitor, plus a guide to which files can be sent ([docs/FILE-TYPES.md](docs/FILE-TYPES.md)) ([#99](https://github.com/zheznanohana/nekodrop/pull/99), thanks to [@GGBond-cer](https://github.com/GGBond-cer)).
- **Concurrent mode keeps this PC's MAC address** ([#96](https://github.com/zheznanohana/nekodrop/issues/96)): routers used to see the nekodrop adapter's own address, like a new device. Now it uses the address Windows' Wi-Fi adapter had, so DHCP reservations, MAC filters and device names still apply; it can be turned off in *Settings → Network*.

---

## v2.3.4 (Preview / 预览版)

### 中文

- **iPad / iPhone 发给电脑时卡住或收不到**：开了高吞吐模式后，iPad 和新版 iOS 会把数据打包成一种特殊格式发过来，nekodrop 一直没能正确拆开，数据被直接丢掉，表现为接收窗口迟迟不弹出、电脑连不上 iPhone、传输卡住或 408 超时。v2.2.14 曾经修过一次，但判断条件写错了，其实没有生效。这一版改正了解包；如果还有解不开的数据帧，日志会记录它开头的原始字节，方便继续排查。还需要遇到问题的用户复测确认（[#30](https://github.com/zheznanohana/nekodrop/issues/30)；可能也影响 [#54](https://github.com/zheznanohana/nekodrop/issues/54)、[#66](https://github.com/zheznanohana/nekodrop/issues/66)、[#88](https://github.com/zheznanohana/nekodrop/issues/88)）。
- **AX203 同时连 Wi-Fi 时接收慢**：合并 [#95](https://github.com/zheznanohana/nekodrop/pull/95)（感谢 [@lincoo2019](https://github.com/lincoo2019) 的实机定位）。iPhone 传文件期间，nekodrop 会短暂让出上网连接（每次最多 20 秒），并改用不聚合的方式接收。实测同一个 174 MB 文件从 1.6 KB/s 提到 8.2 MB/s。只对 AX203 生效，BE200 和其他网卡不变。
- **实验性 Wi-Fi 6 上网（默认关闭）**：*设置 → 实验性功能* 新增「实验性 Wi-Fi 6 上网」。打开后，nekodrop 自己连的 Wi-Fi 遇到 Wi-Fi 6 路由器时会用 Wi-Fi 6（802.11ax）连接，不支持的路由器照旧用 Wi-Fi 5。仅限 Intel 网卡（9560 除外）。这一版只在编译和自测里验证过，还没有真机测试；连不上或断流请关掉它，并附上诊断报告反馈。
- **MT7902**：发送卡住时，日志会多记录发送队列和接收报告的计数，方便排查 iPhone 出现后电脑反复重启网卡的问题（[#94](https://github.com/zheznanohana/nekodrop/issues/94)）。只加日志，行为不变。

### English

- **iPad / iPhone to PC stalls or never arrives:** With high-throughput mode on, iPads and recent iOS versions wrap their data in a format nekodrop failed to unpack, so it was dropped: the accept window came late or not at all, the PC could not reach the iPhone, and transfers stalled or ended in a 408 timeout. v2.2.14 tried to fix this, but its check was wrong and never took effect. This release corrects the unwrapping, and logs the first bytes of any data frame it still cannot read. Still to be confirmed by the users who hit it ([#30](https://github.com/zheznanohana/nekodrop/issues/30); possibly also [#54](https://github.com/zheznanohana/nekodrop/issues/54), [#66](https://github.com/zheznanohana/nekodrop/issues/66), [#88](https://github.com/zheznanohana/nekodrop/issues/88)).
- **AX203 receiving slowly in Concurrent mode:** Merged [#95](https://github.com/zheznanohana/nekodrop/pull/95) (thanks to [@lincoo2019](https://github.com/lincoo2019) for tracking it down on hardware). While an iPhone is sending, nekodrop briefly steps away from its Wi-Fi connection (at most 20 s at a time) and receives unaggregated. The same 174 MB file went from 1.6 KB/s to 8.2 MB/s. AX203 only; BE200 and other cards are unchanged.
- **Experimental Wi-Fi 6 internet (off by default):** A new **Experimental Wi-Fi 6 internet** switch in *Settings → Experimental*. When on, nekodrop's own Wi-Fi connection joins a Wi-Fi 6 router with Wi-Fi 6 (802.11ax); other routers are joined with Wi-Fi 5 as before. Intel cards only (not the 9560). Checked only by the build and self-tests so far, not yet on hardware; if the network won't connect or drops, turn it off and send a diagnostic report.
- **MT7902:** When sending stalls, the log now records the send-queue and receive-report counters, to track down the radio restarting over and over once an iPhone appears ([#94](https://github.com/zheznanohana/nekodrop/issues/94)). Logging only; no behavior change.

---

## v2.3.3 (Preview / 预览版)

### 中文

- **新增安卓互传联盟支持（MTA v2 LAN，实验性，默认关闭）**：
  - 设置页新增「安卓互传（实验性，默认关闭）」开关，纯用户态、零新增运行时依赖，支持与同一局域网 Wi-Fi 下的互传联盟 v2 机型（一加 / OPPO / 小米 / vivo / 荣耀 / 真我等）双向收发文件：BLE 雷达自动发现、流式 `ZIP_STORED` 实时解包保存、并行 Slicing-by-8 CRC32 校验，并在安装时自动配置局域网防火墙规则。
  - **速度说明**：单网卡处于「并发模式（Concurrent）」时，安卓 → 电脑接收可跑满高速聚合，电脑 → 安卓上传受单卡分时及部分路由器 TX 聚合兼容限制约 ~2 MB/s；如需电脑向安卓高速传输大文件（50–80 MB/s），可切换至「按需模式（On Demand）」或使用有线/副网卡。
- **新增跨生态中转模式（Apple AirDrop ⇄ 安卓互传，默认关闭）**：
  - 开启后以本机作为桥接中转，支持在 iPhone / Mac（AirDrop）与安卓手机（互传联盟）之间自动转发文件。
- **新增 BLE 隐私脱敏诊断扫描器**：
  - 设置页内置一键 BLE 诊断扫描，自动脱敏 MAC 地址等隐私字段，便于不同品牌安卓机型排查互传广播兼容性。
- **Intel 并发模式 STA 数据面增强（随 `DataPlaneAccel` 默认关闭）**：
  - 为 Intel 并发模式新增 Station QoS Data（`0x88`）与 TID 0 TX Block Ack（A-MPDU）协商框架及 `txRate` 速率日志；遇到不响应 `ADDBA` 的路由器时自动平滑回退，关闭开关时零影响。

### English

- **Experimental Android Mutual Transmission Alliance support (MTA v2 over LAN, default off):**
  - Added an opt-in **Android Share (Experimental)** toggle in Settings (pure user-mode, zero new runtime dependencies) for bidirectional file transfers with MTA v2 Android devices (OnePlus / OPPO / Xiaomi / vivo / Honor / realme, etc.) on the same Wi-Fi LAN: BLE radar discovery, streaming `ZIP_STORED` unpack, parallel Slicing-by-8 CRC32 verification, and automatic LAN firewall rules during installation.
  - **Speed note:** In single-card **Concurrent** mode, Android → PC downloads run fast with RX aggregation, while PC → Android uploads are capped around ~2 MB/s on routers that ignore STA TX `ADDBA` requests; switch to **On Demand** mode (or use Ethernet / a secondary NIC) for full 50–80 MB/s PC → Android upload speeds.
- **Cross-ecosystem Relay Mode (Apple AirDrop ⇄ Android MTA, default off):**
  - Optional bridge mode using the Windows PC to relay files between Apple AirDrop devices and Android MTA devices.
- **Privacy-redacted BLE diagnostic scanner:**
  - Built-in one-click BLE scanner in Settings with automatic MAC/PII redaction to help diagnose vendor-specific MTA advertising packets.
- **Intel Concurrent STA TX data-plane foundation (gated behind `DataPlaneAccel`, default off):**
  - Added Station QoS Data (`0x88`) and TID 0 TX Block Ack (A-MPDU) negotiation plus `txRate` telemetry, with automatic clean fallback when an AP does not answer `ADDBA`.

---

## v2.3.2 (Preview / 预览版)

### 中文

- **合并 PR #93（@GGBond-cer，经安全与协议审查修订）**：
  - **实验性 Concurrent Wi-Fi 数据面加速（默认关闭）**：新增设置开关 `DataPlaneAccel`（「实验性数据面加速（默认关闭）」），开启后在 Intel 并发模式下启用主机侧 64 槽位 **STA RX Block Ack 重排**（`iwx_rx_ba.h`，下行 ~20 → ~45 Mbps）与**双线程异步 TAP 写入器**（多线程下行实测 156–200 Mbps）；合入时修复了原 PR 中 802.11ac VHT 能力位误报 160 MHz、无条件通告 7935 B A-MSDU、TAP 统计无锁数据竞争及取消等待死锁问题，关闭时零影响。
  - **发送文件夹明确提示卡片**：新增 `SendRules` 预检与应用内 `WarningWindow` 卡片，拦截文件夹/缺失文件并给出「进文件夹选文件 / 压缩为 ZIP / 分批发送」三种替代方案，取代旧版 `发送失败 · not_a_file` 弹窗。
  - **还卡后自动重连 Windows Wi-Fi**：停止服务/还卡给原厂驱动后自动请求 Windows 重连默认已保存 Wi-Fi（若用户在 nekodrop 中主动断开则保持断开）。

### English

- **Merged PR #93 (@GGBond-cer, with review fixes):**
  - **Experimental Concurrent Wi-Fi data-plane acceleration (default off):** single `DataPlaneAccel` toggle enabling host-side 64-slot **STA RX Block Ack reordering** (`iwx_rx_ba.h`, ~20 → ~45 Mbps) and **two async TAP writer threads** (156–200 Mbps multi-connection); fixed the VHT 160 MHz capability bit bug, unconditional 7935-byte A-MSDU bit, lock-free TAP stats race, and unbounded `CancelIoEx` wait before merging.
  - **Clear folder-send warning card:** preflight `SendRules` + in-app `WarningWindow` explaining why folders cannot be sent directly and offering concrete alternatives instead of bare `not_a_file`.
  - **Automatic Windows Wi-Fi reconnect on card give-back:** asks Windows to rejoin the default saved Wi-Fi profile when returning the adapter to its vendor driver.

---

## v2.3.1 (Stable / 稳定版)

### 中文

> 综合 `v2.2.14`–`v2.2.17` 全部实测验证改动的新稳定基线版本（替代 `v2.2.13`）。注：历史上曾短暂发布后回退的 `v2.3.0` Tag 予以保留不覆盖，因此正式稳定版编号为 **`v2.3.1`**，方便所有用户无缝升级。

- **彻底修复亮屏 iPhone 被后台/挂机 BLE 唤醒拉断网**：
  - 移除设置中的「待机 BLE 广播（`BleStandby`）」开关与后台 60 秒循环重脉冲（AirDrop BLE `0x05 0x12` 本质是发件方唤醒包，待机收件无需发送；后台定时重脉冲会反复把亮屏 iPhone 拉离路由器信道）；
  - 移除发送窗口空闲挂机时 `peer_gone` 每 35 秒自动重脉冲，仅在打开发送窗口、连发预唤醒（`post_send`）及发送遇 `WinError 10061` 重试时触发精准唤醒，彻底杜绝干扰手机正常 Wi-Fi。
- **传输提速与连发稳定性（AX201 实测连发 45.5 MB/s、零失败）**：
  - 修复连发文件报 `WinError 10061` 发送失败（发送完成主动预唤醒 + 遇 10061 自动 12 秒内静默重试）；
  - 单播速率阶梯（`RateLadder`）窗口减半至 16 帧，80 MHz 近距离高信号（`>= -54 / -46 dBm`）直接 VHT80 2SS 起步，TX A-MPDU 在收到 6 个大包（~9 KB）时立即触发，空闲保活 2.5 s（保留完整 `DELBA` 清理）；
  - 修复 Intel 接收文件 30% 停滞 / HTTP 408（#91）：新增单播数据帧重传降速（降 2 档 → Legacy 24 Mb/s）及连续 4 帧失败/超时放弃立即降档。
- **硬件与跨设备兼容性大幅增强**：
  - **Intel AX203（`8086:7740`，Arrow Lake）** 正式支持并经实测双向收发正常（#84 / PR #90），严格隔离 Bz 与非 Bz 路径保护 AX200/AX201/AX210/AX211 零回归；
  - **Intel 9462（1×1 SISO）** 自动识别单天线并关闭 2SS（#79）；
  - **MT7922 / RZ616**：合入 PR #86（`MCU_UNI_CMD_SNIFFER 0x24` 修复并发扫描 0 beacon）、活跃传输期间后台扫描让渡至 15 秒（#54/#66/#87），以及 `<4 GiB` DMA 自适应分批重试与紧凑环回退（#87）；
  - **`awdld` 协议兼容**：新增 `+HTC` 剥离与 Apple RFC 1042 封装 802.3 A-MSDU 解包，修复 iOS / iPadOS 26.x 大包 `PID 0x05ec`/`0x05df` 丢帧（#30/#66/#87/#88）；
  - **合并 PR #92（@sh17632）**：支持可选环境变量 `NEKODROP_PIN_CHANNEL=<信道>` 用于固定信道/黑苹果 macOS 场景（#67）；
  - **UI 与 Apple ID**：修复深色模式状态胶囊文字对比度；Apple ID 登录返回 `-22410` 时提示 FIDO 安全密钥改用「从 Mac 导入」（#89）。

### English

> New **Stable** baseline superseding `v2.2.13`, consolidating all live-verified fixes from `v2.2.14`–`v2.2.17` plus the BLE interference fix. (Versioned `v2.3.1` to preserve the historical `v2.3.0` tag untouched and guarantee seamless upgrades for everyone.)

- **Stop pulling unlocked iPhones off Wi-Fi:**
  - Removed the `BleStandby` UI toggle and its 60 s background BLE re-pulse loop (AirDrop BLE `0x05 0x12` is a sender wake packet, not needed for receiving in standby, and periodic rising edges repeatedly pulled nearby unlocked iPhones off their router channel);
  - Removed idle `peer_gone` every-35 s BLE re-pulses while leaving intentional wake pulses for Send open, `post_send` back-to-back readiness, and `WinError 10061` send retries.
- **Speed & back-to-back reliability (verified 45.5 MB/s back-to-back, 0 failures on AX201):**
  - Fixed back-to-back send `WinError 10061` failures (`post_send` wake + 12 s auto-retry);
  - Faster cold-start TX ramp (16-frame `RateLadder`, RSSI-seeded VHT80 2SS start at strong close-range RSSI, immediate TX A-MPDU entry at 6 payload frames / ~9 KB, 2.5 s idle DELBA grace);
  - Fixed Intel RX 30% stall / HTTP 408 (#91) with per-retry TX rate fallback and immediate step-down on 4 consecutive failures or abandoned frames.
- **Hardware & protocol compatibility:**
  - Verified **Intel AX203 (`8086:7740`)** support with strict non-Bz fast-path isolation (#84 / PR #90) and **Intel 9462** 1×1 SISO detection (#79);
  - **MT7922 / RZ616:** PR #86 (`MCU_UNI_CMD_SNIFFER 0x24`), 15 s background scan yield (#54/#66/#87), and `<4 GiB` DMA adaptive batch retry + compact-ring fallback (#87);
  - **`awdld`:** `+HTC` stripping & RFC 1042 802.3 A-MSDU unwrapping (#30/#66/#87/#88);
  - **PR #92 (@sh17632):** opt-in `NEKODROP_PIN_CHANNEL=<n>` (#67);
  - **UI & Apple ID:** dark-mode status pill text contrast fix and localized `-22410` FIDO security-key guidance (#89).

---

## v2.2.17 (Preview / 预览版)

### 中文

- **修复 Intel 接收文件 30% 停滞 / HTTP 408（#91）**：新增单播数据帧重传降速（第 2 次重试降两档、第 3 次起回退至稳健的 Legacy 24 Mb/s），同时在连续 4 帧首传失败或出现帧超时放弃时立刻触发 `RateLadder` 降档，避免弱信号/干扰波动时 TCP ACK 死磕高阶 VHT80 MCS 8 导致传输卡死超时。
- **首传极速冷启动优化（类 Apple 预热）**：80 MHz 下若对端近距离信号足够强（`awdl_dbm >= -54 dBm` 直接从 VHT80 2SS MCS 4 起步，`>= -46 dBm` 从 MCS 7 起步，弱信号或 20/40 MHz 仍保持保守起步）；同时将 TX A-MPDU 聚合触发门槛下调至 **6 个大包（~9 KB，约 1–2 ms 立即触发，不再空等 100 ms 窗口）**，空闲保活微调至 2.5 s（仍完整发送 `DELBA` 清理）。
- **合并 PR #92（@sh17632）**：新增可选环境变量 `NEKODROP_PIN_CHANNEL=<信道>`，支持将 Intel 射频钉在指定监听信道（默认不设时行为完全不变），方便黑苹果/第三方无线驱动 macOS 场景与固定信道排查（#67）。
- **MT7922 / RZ616 `<4 GiB` DMA 分配加固（#87）**：AWE 低地址物理页探测新增自适应分批减半与 3 轮重试，并在 `<4 GiB` 内存紧张时自动回退至紧凑环配置（256 RX / 128 TX，仅需 720 页而非 1250 页），显著降低大内存机器重启后报 `only N lockable pages below 4 GiB` 的概率。
- **AX203 正式标记为已实测验证（#84 / PR #90）**：社区实测原版 v2.2.15 在 Arrow Lake AX203（`8086:7740`）上双向发现与收发均正常；同步在安装器支持网卡提示中补充列出 `AX203`。
- **Apple ID FIDO 安全密钥登录提示（#89）**：当 Apple ID 登录返回 `-22410` 时，客户端直接补充中文/英文提示说明 Apple 传统 GSA 协议不支持硬件安全密钥，引导改用「从 Mac 导入」。

### English

- **Fix Intel RX mid-transfer stall / HTTP 408 (#91):** added per-retry unicast data rate fallback (drop 2 steps on retry 1, fall back to robust Legacy 24 Mb/s on retry 2+) and immediate `RateLadder` step-down after 4 consecutive first-attempt failures or any abandoned frame, preventing TCP ACKs from getting stuck retrying at VHT80 2SS MCS 8 during SNR dips.
- **First-transfer instant max speed:** on 80 MHz, seed `RateLadder` initial step from peer AWDL RSSI (`>= -54 dBm` -> VHT80 2SS MCS 4; `>= -46 dBm` -> VHT80 2SS MCS 7; weak signal or 20/40 MHz stays conservative), and enter TX A-MPDU immediately once **6 payload frames (~9 KB)** arrive instead of waiting 100 ms; extended idle DELBA grace modestly from 1.5 s to 2.5 s.
- **Merged PR #92 (@sh17632):** opt-in `NEKODROP_PIN_CHANNEL=<n>` environment variable in `iwxradio` to keep the radio pinned to a specific peer listen channel (zero impact when unset; helps hackintosh / third-party macOS Wi-Fi drivers and channel debugging, #67).
- **MT7922 `<4 GiB` DMA hardening (#87):** adaptive batch halving + 3-attempt retry in `mtkradio`'s AWE allocator, plus automatic compact-ring fallback (256 RX / 128 TX, requiring 720 pages instead of 1250) when `<4 GiB` pages are tight.
- **AX203 marked verified (#84 / PR #90):** promoted Arrow Lake AX203 (`8086:7740`) to `tested = true` following community bidirectional verification on v2.2.15, and listed `AX203` in `install.ps1`'s supported-card message.
- **Apple ID FIDO security key hint (#89):** show a clear localized hint on `-22410` sign-in failures explaining that Apple's legacy GSA protocol does not support hardware security keys and directing users to "Import from a Mac".

---

## v2.2.16 (Preview / 预览版)

### 中文

- **修复连发文件报 `WinError 10061` 发送失败**：每次发送完成后立即主动触发一次 BLE 唤醒重脉冲（趁用户选下一个文件时提前唤醒 iPhone 已关闭的 8770 端口）；若连发撞上对端刚关端口（`10061`），自动重脉冲并每 1.5 秒静默重试（最多 12 秒）等待对端重开端口，不再直接秒报发送失败；真正失败时立即释放设备保活。
- **更激进的发送速率爬升曲线**：单播速率阶梯（`RateLadder`）升档窗口从 32 帧减半至 **16 帧**（爬升速度翻倍），TX A-MPDU 聚合触发阈值从 250 ms / 24 帧收紧至 **100 ms / 12 帧（~18 KB）**，小/中文件也能瞬间切入 80 MHz 聚帧高速发送。

### English

- **Fix back-to-back send `WinError 10061` failure:** proactively trigger a BLE wake re-pulse right after `sent` finishes (waking iOS `sharingd`'s closed port 8770 before the next send); if a back-to-back send hits `WinError 10061` before `/Ask`, trigger BLE re-pulse and retry every 1.5 s for up to 12 s instead of failing immediately, and release the peer hold immediately on genuine failure.
- **Faster TX ramp-up curve:** halved `RateLadder` step-up window from 32 to **16 frames** (2× faster climb to VHT80 2SS MCS 8) and tightened `BaTxBulk` A-MPDU entry from 250 ms / 24 frames to **100 ms / 12 frames (~18 KB)** so small and medium files enter A-MPDU almost immediately.

---

## v2.2.15 (Preview / 预览版)

### 中文

- **修复发完文件立刻断联**：批量发送结束后不再立即撤销设备保活，改为顺延 10 秒宽限期等待 mDNS 刷新，避免刚传完 0.15 秒就误报 `peer_gone`。
- **修复待机蓝牙广播下的重连慢 / 重脉冲失效**：统一全进程为**唯一一个** WinRT BLE 广播器（杜绝 `Receiving` 与 `Looking` 同时跑两个广播互相掩盖 2.5 秒静默间隔的问题）；打开发送窗口接入待机广播时立刻执行一次完整的 2.5 秒停播再重启（`OFF → ON` 上升沿），并在发送窗口打开期间暂停 60 秒后台定时重脉冲。

### English

- **Fix immediate disconnect after sending:** keep the peer alive for a 10 s grace window after a transfer completes instead of dropping the hold immediately, preventing false `peer_gone` right after large sends.
- **Fix slow rediscovery under Standby BLE:** coordinate a single process-wide WinRT BLE publisher so `repulse()` always creates a genuine 2.5 s silent gap over the air; attaching `Looking` to an existing standby beacon immediately triggers a fresh 2.5 s `OFF → ON` rising edge and pauses the 60 s background standby timer while the send window is open.

---

## v2.2.14 (Preview / 预览版)

### 中文

- **MT7922 / RZ616 并发扫描修复**：合并 [#86](https://github.com/zheznanohana/nekodrop/pull/86)（感谢 `@YiHoooong`），在 Connac2 固件开启 `MCU_UNI_CMD_SNIFFER (0x24)` 解决并发扫描 0 beacon 问题；同时在有 AirDrop 流量或活跃对端同步期间将后台扫描让渡 15 秒，避免中断传输触发 408 超时。([#54](https://github.com/zheznanohana/nekodrop/issues/54)、[#66](https://github.com/zheznanohana/nekodrop/issues/66)、[#87](https://github.com/zheznanohana/nekodrop/issues/87))
- **Intel AX203（8086:7740）实验性支持（完全隔离至 Bz 路径）**：基于 [#83](https://github.com/zheznanohana/nekodrop/pull/83) / [#85](https://github.com/zheznanohana/nekodrop/pull/85) 重新合入，并修复了 `keep_on_channel()` 在非 Bz 网卡上返回 `true` 导致主循环 CPU 空转的严重问题，补齐 Bz 监听链路的 `IWX_LINK_CONTEXT_MODIFY_QOS_PARAMS` EDCA 应用标志，同时将 `RxReorder`、STA Block Ack 和中断掩码严格限定在 Bz 分支内，确保 AX200/AX201/AX210/AX211 路径与 v2.2.13 完全一致，且独立 BE200（`8086:272B`）不再触碰 CNVi AUX 寄存器。([#84](https://github.com/zheznanohana/nekodrop/issues/84)、[#53](https://github.com/zheznanohana/nekodrop/issues/53))
- **新版 iOS / iPadOS 26.2 数据帧解包**：在 `awdld` 接收路径支持 `+HTC` 控制字段剥离及 Apple RFC 1042 封装的 802.3 A-MSDU 子帧解包（修复 `PID 0x05ec` / `0x05df` / `0x04c5` 大量 `unhandled frame` 丢帧问题）。([#30](https://github.com/zheznanohana/nekodrop/issues/30)、[#66](https://github.com/zheznanohana/nekodrop/issues/66)、[#87](https://github.com/zheznanohana/nekodrop/issues/87))
- **Intel 9462 与待机蓝牙唤醒**：1×1 网卡（如 9462 `8086:06F0`）建 BA 站不再强制置 `MIMO2`；待机蓝牙广播每 60 秒以完整 2.5 秒停顿重脉冲，并保留打开发送窗口时的独立新唤醒边沿，在遇到对端 8770 端口拒连（`WinError 10061`）时也会按冷却时间自动重脉冲唤醒。([#79](https://github.com/zheznanohana/nekodrop/issues/79))

### English

- **MT7922 / RZ616 concurrent scan fix:** merged [PR #86](https://github.com/zheznanohana/nekodrop/pull/86) (thanks `@YiHoooong`) enabling `MCU_UNI_CMD_SNIFFER (0x24)` to fix 0-beacon scans, and extended background-scan yielding to 15 s around active AirDrop traffic or fresh peer sync. ([#54](https://github.com/zheznanohana/nekodrop/issues/54), [#66](https://github.com/zheznanohana/nekodrop/issues/66), [#87](https://github.com/zheznanohana/nekodrop/issues/87))
- **Intel AX203 (8086:7740) experimental support (strictly Bz-isolated):** re-applied from [#83](https://github.com/zheznanohana/nekodrop/pull/83) / [#85](https://github.com/zheznanohana/nekodrop/pull/85) with critical isolation fixes: fixed `keep_on_channel()` busy-spinning non-Bz cards at 100% CPU, added missing `IWX_LINK_CONTEXT_MODIFY_QOS_PARAMS` for Bz listener EDCA, gated `RxReorder`, STA Block Ack, and Bz interrupt masks strictly to Bz so AX200/AX201/AX210/AX211 stay identical to v2.2.13, and guarded CNVi AUX access for discrete BE200 (`8086:272B`). ([#84](https://github.com/zheznanohana/nekodrop/issues/84), [#53](https://github.com/zheznanohana/nekodrop/issues/53))
- **iOS / iPadOS 26.2 frame parsing:** added `+HTC` stripping and RFC 1042-encapsulated 802.3 A-MSDU unwrapping in `awdld` (`PID 0x05ec` / `0x05df` / `0x04c5` unhandled frame drops). ([#30](https://github.com/zheznanohana/nekodrop/issues/30), [#66](https://github.com/zheznanohana/nekodrop/issues/66), [#87](https://github.com/zheznanohana/nekodrop/issues/87))
- **Intel 9462 & Standby BLE wake:** 1×1 cards (e.g. 9462 `8086:06F0`) no longer force `MIMO2` on BA stations; Standby BLE re-pulses every 60 s with a full 2.5 s stop gap while keeping independent fresh wake edges on send-window open and throttled re-pulses on `WinError 10061` refusal. ([#79](https://github.com/zheznanohana/nekodrop/issues/79))

---

## v2.2.13 (Preview / 预览版)

### 中文

- 深色主题下，窗口顶部的「已就绪，可收发」和其他状态文字会随主题变色，不再显示成难以辨认的黑字。 ([#80](https://github.com/zheznanohana/nekodrop/issues/80))

### English

- Fixed the title-bar status text staying black in dark mode. ([#80](https://github.com/zheznanohana/nekodrop/issues/80))

---

## v2.2.12 (Preview / 预览版) — 2026-11-26

### 中文

- **Apple ID 登录 `-27952` 与 `HTTP 503` 多配置回退与诊断（[#42](https://github.com/zheznanohana/nekodrop/issues/42)）**：
  - 保留 `iCloud/7.21` 默认配置不变；当账号收到 `-27952`（或回退阶段收到 `HTTP 503 / 403`、`-80045` 等头部/平台拒绝）时，按 Windows 平台优先顺序自动步进切换已校验的客户端标识：`7.21` → `icloud-15`（真实 `AuthKitWin/1` + `iCloud/15.3.149`）→ `itunes`（`iTunes/12.12.4.1`）→ `macos-akd`（`Mac OS X` + `akd/1.0`），并持久化有效配置名至 `client.txt`（兼容迁移旧 `15.10`）；
  - 回退配置下不再原地空等 45 秒，遇到 `HTTP 503` 快速切换下一配置，并在 `appleid.log` 中安全记录非 plist 响应的状态码、`Content-Type` 与前 120 字节错误摘要（不含任何凭据）。
- **安装器 `.cat` 签名 `0xC0000225` 回退与升级失败服务恢复（[#73](https://github.com/zheznanohana/nekodrop/issues/73)）**：
  - `installer/install.ps1` 在 `Set-AuthenticodeSignature` 对 `winawdl_regproxy.cat` / `winawdl_regproxy.dll` 签名失败（如 Windows 11 25H2 Build `26200.9974` 返回 `0xC0000225`）时，自动回退调用内置 `shell\signtool.exe` 签名并用 `Get-AuthenticodeSignature` / `signtool verify /pa` 验证；
  - 升级停止旧版 `NekoDropService` 前记录其运行状态，若后续步骤异常失败，自动尝试重启服务，避免原有可用服务停留在 `Stopped`。
- **界面优化与实验性开关**：
  - **雷达实时速度单行完整显示**：加宽节点状态行并禁止折行（悬停可看完整文案），微调上方节点最小轨道间距，避免第二行速度文字被中心电脑图标遮挡；
  - **待机 BLE 广播开关**：在 **设置 → 网卡与高级 → 实验性功能** 新增 **「待机 BLE 广播（后台持续可被发现）」** 开关（默认关闭，切换后自动重启引擎并下发 `NEKODROP_BLE_STANDBY`）。
- **MediaTek 驱动共享 32-bit KMDF 公共缓冲区辅助模块（[#74](https://github.com/zheznanohana/nekodrop/pull/74)，感谢 `@Yanlyn`）**：
  - 新增 `driver/common/` 共享分配器头文件与 `CTest` 单元测试。

### English

- **Apple ID `-27952` / `HTTP 503` multi-profile fallback & diagnostics ([#42](https://github.com/zheznanohana/nekodrop/issues/42)):**
  - Keeps `iCloud/7.21` unchanged by default; on `-27952` (or header/platform refusals such as `HTTP 503 / 403` and `-80045` on fallback), steps through Windows-first verified client profiles (`7.21` → `icloud-15` with `AuthKitWin/1` → `itunes` → `macos-akd`), persisting the working profile in `client.txt` (migrating legacy `15.10`);
  - Fails fast on fallback `HTTP 503` instead of sleeping 45 s per header and logs safe diagnostic snippets (status, `Content-Type`, 120-char excerpt, no secrets) on non-plist responses.
- **Installer `.cat` signing fallback & service recovery ([#73](https://github.com/zheznanohana/nekodrop/issues/73)):**
  - Falls back to bundled `shell\signtool.exe` (followed by signature verification) when `Set-AuthenticodeSignature` fails on `winawdl_regproxy.cat` / `.dll` (seen on Windows 11 25H2 build `26200.9974` with `0xC0000225`);
  - Records whether `NekoDropService` was running before stopping it and attempts to restart the service in `trap` if setup fails later.
- **UI refinements & experimental toggle:**
  - **Single-line radar transfer speed:** Widened node status text with `NoWrap` + tooltip and slightly raised `minOrbit` clearance so live speed stays readable clear of the center PC icon;
  - **Standby BLE beacon toggle:** Added **Standby BLE beacon (stay discoverable in background)** under **Settings → Card and advanced → Experimental** (`NEKODROP_BLE_STANDBY`, off by default, restarts engine on change).
- **Shared 32-bit KMDF common-buffer allocator for MediaTek queues ([#74](https://github.com/zheznanohana/nekodrop/pull/74), thanks `@Yanlyn`):**
  - Added `driver/common/` headers and `CTest` unit tests.

---

## v2.2.11 (Preview / 预览版) — 2026-11-26

### 中文

- **P0 严重修复：MediaTek MT7921 / RZ608（`14C3:7961`、`14C3:0608`）安全模式与 DMA 退出保护（[#72](https://github.com/zheznanohana/nekodrop/issues/72)）**：
  - **MT7921 强制按需模式（On-Demand Only）**：在 MT7921 真机重启稳定性充分验证之前，将 `14C3:7961` 与 `14C3:0608` 切换为仅按需接管（开机不自动接管、空闲自动交还原厂 `mtkwl6ex` 驱动、服务停止/系统关机时必定归还原厂驱动），避免系统重启后卡死在接管/蓝屏循环；已验证的 MT7922 / RZ616（`14C3:0616`、`14C3:7922`）保持支持 5 GHz 同时模式；
  - **加固 MT7921/MT7922 DMA 停止与关机时序**：`NekoDropService` 给 `nekodrop-radio-mtk.exe` 的优雅退出等待从 `2 秒` 延长至 `6 秒`；`mtkradio` 在收到 `quit`/关机信号时立即中断阻塞的 MCU 等待并在 join 工作线程前直接执行完整 `dma_disable(force=true)` + `wfsys_reset()`，确保 WFDMA 彻底停止（`TX/RX_DMA_BUSY == 0`）后再释放 AWE 物理内存页；
  - **增强 RegProxy 崩溃兜底 `close_ops`**：若进程异常终止，`RpEvtFileCleanup` 会自动关闭 WFDMA 与 PCIe MAC 中断、停用 TX/RX DMA、复位 WFDMA 逻辑并将 `WFSYS_SW_RST_B` 保持在复位态（正常 `close()` 完成后清除该兜底规则，保持 ROM 就绪态）。
- **MediaTek MT7921 切信道超时与收包卡死修复（[#72](https://github.com/zheznanohana/nekodrop/issues/72)）**：
  - 将 MT7921（`0x7961`）运行时 `CHANNEL_SWITCH` 超时从 `500 ms` 提升至 `1500 ms`（避免跨 80 MHz 子带校准时提前超时并触发重叠切换），并将 `SET_CHAN_DOMAIN` 5 GHz 带宽上限按芯片区分（MT7921 设为 80 MHz，MT7922 保持 160 MHz）；
  - 修复 `move_to()` 切信道失败一次后将 `move_failed` 反转清零、导致永久放弃回切 AWDL 信道的缺陷，改为带退避的持续重试；
  - 每次 `CHANNEL_SWITCH` 失败时同步重下发 `MCU_CE_CMD_SET_RX_FILTER`（按 Linux `mt7921_mcu_set_rxfilter` 改为 `wait_resp=false`，启动同时提速约 1 秒）并清零 `MT_ARB_SCR_RX_DISABLE`，防止接收通道被锁死；
  - 修正固件就绪日志芯片名显示（`0x7961` 正确输出 `MT7921 firmware booted and ready!`）。

### English

- **P0 Critical Safety Fix: MediaTek MT7921 / RZ608 (`14C3:7961`, `14C3:0608`) boot safety & DMA teardown hardening ([#72](https://github.com/zheznanohana/nekodrop/issues/72)):**
  - **MT7921 forced On-Demand only:** Switched `14C3:7961` and `14C3:0608` to On-Demand mode (`SupportsConcurrentWifi = false`) until reboot safety is verified on real hardware — Windows keeps the vendor `mtkwl6ex` driver at boot and while idle, and `Supervisor.Dispose()` always hands the card back on shutdown. Verified MT7922 / RZ616 (`14C3:0616`, `14C3:7922`) keep 5 GHz Concurrent mode;
  - **Hardened MT7921/MT7922 DMA shutdown sequence:** Increased `NekoDropService`'s graceful `"quit"` wait for `mtkradio` from `2 s` to `6 s`; `mtkradio` now aborts in-flight MCU waits immediately on shutdown and executes full `dma_disable(force=true)` + `wfsys_reset()` before joining worker threads or releasing AWE physical pages;
  - **Crash-safe RegProxy `close_ops`:** Added PCIe MAC interrupt disable, WFDMA logic reset, and `WFSYS_SW_RST_B` reset assertion to RegProxy's handle-cleanup ops (cleared on normal `dev.close()` after clean reset).
- **MediaTek MT7921 channel-switch timeout & RX freeze fixes ([#72](https://github.com/zheznanohana/nekodrop/issues/72)):**
  - Raised MT7921 (`0x7961`) runtime `CHANNEL_SWITCH` timeout from `500 ms` to `1500 ms` (preventing premature timeouts when calibrating a new 80 MHz subband) and set MT7921 `SET_CHAN_DOMAIN` 5 GHz max width to 80 MHz;
  - Fixed `move_to()` toggling `move_failed` back to `false` after a failed retune (which permanently abandoned returning to the AWDL channel), replacing it with bounded periodic retries;
  - Re-apply `MCU_CE_CMD_SET_RX_FILTER` (`wait_resp=false`, matching Linux `mt7921_mcu_set_rxfilter` and saving ~1 s at startup) and clear `MT_ARB_SCR_RX_DISABLE` whenever a channel switch fails;
  - Fixed firmware-ready log to print `MT7921` for `0x7961` instead of hardcoded `MT7922`.

---

## v2.2.10 (Preview / 预览版) — 2026-11-26

### 中文

- **发送/接收实时传输速率显示（带设置开关）**：
  - 在雷达视图与设备列表中，发送和接收进度旁按 250 ms 平滑窗口实时显示传输速率（如 `发送中 42% · 48.5 MB/s` / `接收中 60% · 46.2 MB/s`，自动在 `KB/s` 与 `MB/s` 间切换，窄雷达节点支持自动折行）；
  - 在 **设置 → 常规** 新增 **「传输时显示实时速率」** 开关（默认开启）。
- **发完大文件后 iPhone 消失自动重唤醒修复**：
  - 发送大文件进行中持续为目标对端保活，避免超过 20 秒的传输期间撞上 `PEER_SILENCE_SECONDS` 误判掉线；
  - 当已知对端在传输结束后撤掉 mDNS（`peer_gone`）且窗口仍处于查找状态时，自动触发一次 BLE 广播重脉冲（暂停 2.5 秒后以新广播事件重启，并在「所有人」模式下刷新随机哈希），让 iOS `sharingd` 无需息屏再亮屏即可重新响应并回到列表（15 秒冷却防抖）。
- **更新完成后启动方式可选（[#71](https://github.com/zheznanohana/nekodrop/pull/71)，感谢 `@GGBond-cer`）**：
  - 在 **设置 → 关于与更新** 新增 **「更新完成后启动」** 选项，可选择打开 **主面板**（默认）或静默启动到 **托盘**；
  - 安装脚本同步加入 `RestartApplications=no`，避免静默更新时 Inno Setup Restart Manager 与单实例交接竞态。

### English

- **Live AirDrop transfer speed display (with Settings toggle):**
  - Displays smoothed (250 ms window) real-time throughput (`KB/s` / `MB/s`) next to both send and receive progress in Radar and List views (with centered wrapping on narrow radar nodes);
  - Added **Show live transfer speed** toggle under **Settings → General** (on by default).
- **Post-transfer peer re-wake & active-transfer keepalive:**
  - Keeps the peer alive in `Looking` throughout active bulk uploads so transfers exceeding 20 s do not trigger premature `PEER_SILENCE_SECONDS` expiry;
  - Automatically re-pulses the Windows BLE AirDrop beacon (2.5 s pause + fresh `Start`, refreshing random bytes when not using Apple ID hashes, 15 s cooldown) whenever a known peer withdraws mDNS (`peer_gone`) while still looking, so iOS `sharingd` re-opens `_airdrop._tcp` without locking/unlocking the iPhone screen.
- **Choose main panel or tray after update ([#71](https://github.com/zheznanohana/nekodrop/pull/71), thanks `@GGBond-cer`):**
  - Added **After an update** (**Main panel** / **Tray**) under **Settings → About & updates**, passing `/SHOWAPP` to Inno Setup and setting `RestartApplications=no` to avoid Restart Manager race conditions.

---

## v2.2.9 (Preview / 预览版) — 2026-11-26

### 中文

- **吞吐性能里程碑（AX201 实测双向 50+ MiB/s，约 53 MB/s，0 丢包 / 0 警告）**：
  - 无线与数据面联合优化：零管道无锁共享内存数据面（4+4 MiB SHM + 手动复位事件）、8 KiB 接收 DMA 缓冲区、`ev_win.c` 公平轮询与 `pcap_dispatch` 32 帧批处理（消除接收侧 TCP ACK 饥饿）、8 MiB Wintun 环、流式 DVZip→CPIO 解包与 4 MiB 异步缓冲写入；
  - 修复 Intel AX201（22000 家族）开启高吞吐模式（HE80）时 `TLC_MNG_CONFIG_CMD` 触发 `UMAC SYSASSERT` 的问题，并同步修复 Gen3（AX210 / AX211 / AX411 / BE200）8 KiB 接收 DMA 需同时置位 `RB_SIZE_4K | RB_SIZE_EXT_8K` 的掩码缺陷。
- **MediaTek MT7922 / RZ616 深度修复（[#66](https://github.com/zheznanohana/nekodrop/issues/66)、[#54](https://github.com/zheznanohana/nekodrop/issues/54)）**：
  - 修复并发扫描 0 信标 / 找不到 Wi-Fi 的问题：将无效的 `MT7921_FILTER_BCN_PRBRESP` 位替换为与 Linux `mt7921_mcu_set_beacon_filter(false)` 一致的 `MCU_CE_CMD_SET_RX_FILTER` `mode=2 / FIF_BIT_CLR` 显式清位；
  - 修复 MT7922 单播数据发送卡死：首次向对端发送单播 QoS Data 帧时自动注册对端 WTBL 并启用 Connac2 固件速率自适应（RA），将重传上限 `REM_TX_COUNT` 从 `7` 提升至 `15`，避免广播 WCID 0 固定 54 Mbps 丢包；
  - 修复 RX A-MSDU 解包与环形缓冲区溢出保护：在 `MT_RXD4_NORMAL_PAYLOAD_FORMAT != 0` 时剥离 Connac2 头部 2 字节填充并在 `mtk_main.cpp` 中将 A-MSDU 拆分为标准 QoS Data MPDU 送给 `awdld`，同时拦截已处理的 Category 3 Block Ack / BAR 帧以消除 `awdld` 无关告警，并在日志中新增帧类型与发送统计。
- **Intel BE200（Wi-Fi 7）Bring-up 加固与诊断增强（[#53](https://github.com/zheznanohana/nekodrop/issues/53)）**：
  - Bz 架构 TX/RX 环描述符与字节计数表（`bc_tbl`）改为 4096 字节页对齐，MLD 模式跳过旧版 `IWX_TIME_QUOTA_CMD`；
  - 在 `start_monitor()` 各初始化命令后逐项检查 `CSR_INT` / `MSIX_HW_CAUSES` / `MSIX_FH_CAUSES`，并从 `ALIVE v4/v5/v7` 读取并完整转储双 LMAC（`LMAC0` + `LMAC1`）与 `UMAC` 错误表。
- **Hyper-V / WinNAT 保留端口冲突回退与诊断（[#30](https://github.com/zheznanohana/nekodrop/issues/30)）**：
  - 当 Hyper-V / WSL2 / Docker 占用覆盖 `8771-8779` 的 100 端口排除段导致 `WinError 10013` 时，AirDrop 接收端自动回退至 `18771-18779` 与 `28771-28779` 端口段（同步放行对应的链路本地入站防火墙规则）；
  - 诊断报告 `report.ps1` 新增 IPv6 TCP 排除端口段输出（`netsh interface ipv6 show excludedportrange protocol=tcp`）。
- **Apple ID 登录日志脱敏导出与标准错误捕获（[#42](https://github.com/zheznanohana/nekodrop/issues/42)）**：
  - 修复 `AppleId.cs` 异步排空并记录 `appleid.exe` / `appleid-anisette.exe` 的 `stderr` 输出与退出码至 `appleid.log`；
  - 在「Apple ID 登录弹窗」和「设置 → Apple ID」页新增「导出登录日志…」按钮（自动脱敏邮箱、用户名、电脑名与认证头），同时由 `report.ps1` 自动收录脱敏后的 `appleid.log`。
- **实验性功能：待机 BLE 广播（[#69](https://github.com/zheznanohana/nekodrop/pull/69)，感谢 `@sh17632`）**：
  - 新增环境变量开关 `NEKODROP_BLE_STANDBY=1`（默认关闭），开启后可在待机时维持低占空比 BLE AirDrop 广播以便快速唤醒。
- **客户端自动接收状态同步**：修复自动接收文件时主界面雷达与传输列表进度不同步的问题。

### English

- **Throughput milestone (50+ MiB/s / ~53 MB/s bidirectional on Intel AX201, 0 drops / 0 warnings):**
  - Lock-free zero-pipe SHM data plane (4+4 MiB SHM + manual-reset event), 8 KiB RX DMA buffers, fair polling in `ev_win.c` + 32-frame batching in `pcap_dispatch` (eliminating RX-side TCP ACK starvation), 8 MiB Wintun ring, streaming DVZip→CPIO extraction, and 4 MiB async buffered file writer;
  - Fixed AX201 (22000 family) `UMAC SYSASSERT` on `TLC_MNG_CONFIG_CMD` under HE80 mode, and fixed Gen3 (AX210 / AX211 / AX411 / BE200) 8 KiB RX DMA to set `RB_SIZE_4K | RB_SIZE_EXT_8K` matching Linux `ctxt-info-v2.c`.
- **MediaTek MT7922 / RZ616 fixes ([#66](https://github.com/zheznanohana/nekodrop/issues/66), [#54](https://github.com/zheznanohana/nekodrop/issues/54)):**
  - Fixed 0-beacon scan failures by replacing invalid `MT7921_FILTER_BCN_PRBRESP` with Linux-matching `MCU_CE_CMD_SET_RX_FILTER` `mode=2` (`MT7921_FIF_BIT_CLR`) explicit flag clearing;
  - Fixed unicast TX stalls by auto-registering peer WTBL entries on first unicast QoS Data frame so Connac2 firmware Rate Adaptation drives retries (raising `REM_TX_COUNT` from 7 to 15) instead of fixed 54 Mbps on broadcast WCID 0;
  - Added Connac2 2-byte A-MSDU pad stripping (`MT_RXD4_NORMAL_PAYLOAD_FORMAT`), RX A-MSDU de-aggregation into standard QoS Data MPDUs for `awdld`, RX reassembly overflow drop guard, suppression of already-handled Category 3 Block Ack / BAR forwarding, and richer scan/TX counters.
- **Intel BE200 (Wi-Fi 7) bring-up hardening & diagnostics ([#53](https://github.com/zheznanohana/nekodrop/issues/53)):**
  - Page-aligned (4096 B) Bz ring descriptors and `bc_tbl`, skipped legacy `IWX_TIME_QUOTA_CMD` on MLD firmware, added per-command `CSR_INT` / `MSIX` fault checks in `start_monitor()`, and dumped both LMAC0 and LMAC1 (`lmac_data[1]`) plus UMAC error tables.
- **Hyper-V / WinNAT excluded port fallback & diagnostics ([#30](https://github.com/zheznanohana/nekodrop/issues/30)):**
  - Added separated fallback port ranges `18771-18779` and `28771-28779` (in both `engine.py` and the link-local Windows Firewall rule) so a 100-port Hyper-V exclusion block over `8771-8779` (`WinError 10013`) no longer prevents the AirDrop receiver from starting;
  - Added `netsh interface ipv6 show excludedportrange protocol=tcp` output to `report.ps1`.
- **Apple ID sign-in log capture & redacted export ([#42](https://github.com/zheznanohana/nekodrop/issues/42)):**
  - Concurrently drains and logs `appleid.exe` / `appleid-anisette.exe` `stderr` and exit codes into `appleid.log`;
  - Added an **Export sign-in log…** button in both the Apple ID sign-in dialog and Settings → Apple ID (automatically redacting e-mails, usernames, computer names, and auth headers), and included redacted `appleid.log` in `report.ps1`.
- **Experimental standby BLE beacon ([#69](https://github.com/zheznanohana/nekodrop/pull/69), thanks `@sh17632`):**
  - Opt-in via `NEKODROP_BLE_STANDBY=1` (off by default) to keep low-duty-cycle BLE AirDrop advertising active while on standby.
- **Client UI:** Synced auto-accepted incoming transfers with the radar and transfer list progress views.

---

## v2.2.8 (Stable / 稳定版) — 2026-11-25

### 中文

- **MediaTek MT7922 / RZ616 信道切换超时修复、HE80 2SS LWTBL 与扫描优化（[#65](https://github.com/zheznanohana/nekodrop/pull/65)，感谢 `@YiHoooong`）**：
  - 将 `mtkradio` 运行时信道切换超时 `move_timeout_ms` 从 `60 ms` 提升至 `500 ms`（适配 MT7922 5 GHz 125–453 ms 切道耗时），并在 `CHANNEL_SWITCH` 失败路径下始终恢复 `MT_WF_RFCR_BAND0` 接收过滤器，避免 AWDL 永久失聪（`0 awdl`）；
  - 为 MT7922 启用 Wi-Fi 6（HE80 2SS）BSS 与对端 LWTBL（`STA_REC_PHY` / `STA_REC_HE` / `STA_REC_HE_V2` / `STA_REC_RA` / `STA_REC_STATE`），并在 HW TX BA 数据帧上放开固件速率自适应（RA）；
  - 并发扫描切道改用 `CH_SWITCH_SCAN_BYPASS_DPD` 跳过冗余 DPD 校准以降低扫描耗时，并同步下发带 `FIF_BCN_PRBRESP_PROMISC` 的 `MCU_CE_CMD_SET_RX_FILTER` 修复扫描期间漏收信标/探测响应的问题。
- **实验性功能：高吞吐模式（Wi-Fi 6 HE80 + MTU 1500）（参考 [`YiHoooong/owly`](https://github.com/YiHoooong/owly/tree/feat/windows-mtkradio)）**：
  - 在「设置 → 高级 → 实验性」新增 **高吞吐模式（Wi-Fi 6 HE80 + MTU 1500）** 开关（默认关闭）；
  - 开启后 `awdld` 在 5 GHz 80 MHz 下通过 AWDL Data Path State TLV 12 广播 Wi-Fi 6（HE80）能力（`-H`），并将 `awdl0` Wintun MTU 从 `1450` 提升至 `1500`（`-M 1500`），配合 `awdld` 已有 TCP GRO 合并与 MT7922 / Intel AX 网卡进一步提升双向吞吐。

### English

- **MediaTek MT7922 / RZ616 channel-switch timeout fix, HE80 2SS LWTBL & scan improvements ([#65](https://github.com/zheznanohana/nekodrop/pull/65), thanks `@YiHoooong`):**
  - Raised `mtkradio` `move_timeout_ms` from `60 ms` to `500 ms` for real MT7922 5 GHz switch times (125–453 ms) and always calls `restore_rx_filter()` on `CHANNEL_SWITCH` failure so `MT_WF_RFCR_BAND0` never stays permanently deaf;
  - Enabled Connac2 Wi-Fi 6 (HE80 2SS) BSS and peer LWTBL (`STA_REC_PHY`, `STA_REC_HE`, `STA_REC_HE_V2`, `STA_REC_RA`, `STA_REC_STATE`) with firmware Rate Adaptation on HW TX BA frames;
  - Uses `CH_SWITCH_SCAN_BYPASS_DPD` during off-channel scan dwells to cut scan latency, and sends `MCU_CE_CMD_SET_RX_FILTER` synchronously with `MT7921_FILTER_BCN_PRBRESP` before `restore_rx_filter()`.
- **Experimental: High-throughput mode (Wi-Fi 6 HE80 + MTU 1500) (inspired by [`YiHoooong/owly`](https://github.com/YiHoooong/owly/tree/feat/windows-mtkradio)):**
  - Added an opt-in **High-throughput mode (Wi-Fi 6 HE80 + MTU 1500)** toggle under Settings → Experimental (off by default);
  - Passes `-H -M 1500` to `awdld`, advertising Apple AWDL Wi-Fi 6 (HE80) in Data Path State TLV 12 on 5 GHz 80 MHz and raising `awdl0` Wintun MTU from `1450` to `1500`.

---

## v2.2.7 (Stable / 稳定版) — 2026-11-25

### 中文

- **更新器实时下载速率显示（[#64](https://github.com/zheznanohana/nekodrop/pull/64)，感谢 `@GGBond-cer`）**：
  - 设置页检查并下载更新时，在进度百分比旁以约 500 ms 间隔实时显示当前下载速率（自动在 `KB/s` 与 `MB/s` 间切换），并在下载完成时汇报平均速率。
- **更新器动态系统代理、浏览器同源 Web 回退与手动下载兜底（[#62](https://github.com/zheznanohana/nekodrop/issues/62)）**：
  - 不再复用启动时固化的静态 `HttpClient`，改为每次检查与下载时实时读取当前 Windows 系统代理（含开机自启后才开启 Clash / v2rayN / VPN 代理的场景，以及 `HTTPS_PROXY` / PAC / TUN 模式）；
  - 当 `api.github.com` 失败、超时或被限流时，自动回退到与浏览器相同的 `github.com/zheznanohana/nekodrop/releases/latest` 及 `releases.atom` 网页通道，并在校验发布页公布的 64 位 SHA-256 摘要后直接支持一键更新；
  - 无论检查更新失败、API 限流还是下载失败，设置页状态栏均始终展示「打开下载页」兜底按钮，一键跳转到 GitHub Releases 手动下载。

### English

- **Live update download speed in Settings ([#64](https://github.com/zheznanohana/nekodrop/pull/64), thanks `@GGBond-cer`):**
  - Displays live download throughput (`KB/s` / `MB/s`, sampled every ~500 ms) next to the download percentage in Settings, plus the overall average on completion.
- **Dynamic system proxy, browser-style web fallback, and manual Releases fallback in Updater ([#62](https://github.com/zheznanohana/nekodrop/issues/62)):**
  - Replaced the long-lived static `HttpClient` with fresh per-operation `SocketsHttpHandler` clients that dynamically resolve the current Windows user proxy (`HKCU\...\Internet Settings`, plus `HttpClient.DefaultProxy` for env vars / PAC / TUN VPNs) so enabling a VPN after boot works immediately;
  - Automatically falls back to browser-accessible `github.com` release endpoints (`/releases/latest` and `releases.atom`) whenever `api.github.com` fails, times out, or is rate-limited, still verifying the published 64-hex SHA-256 digest before running any installer;
  - Always surfaces the "Open Releases" fallback button in Settings on update check or download failures.

---

## v2.2.6 (Stable / 稳定版) — 2026-11-25

### 中文

- **并发模式 Wi-Fi 站点关联（Association Request）合规性与首连稳定性修复（[#60](https://github.com/zheznanohana/nekodrop/issues/60)）**：
  - 修复启动后首次接入 Wi-Fi 时 `_state_since` 尚未对齐当前时钟导致跳过等待信标（`Listening`）、在未读取路由器能力前直接发起认证的问题；
  - 关联请求帧补齐 IEEE 802.11 规范字段：对加密网络设置 Capability Info 的 `Privacy`（`0x0010`）位并按路由器信标对齐 `Short Slot Time`（`0x0400`），过滤 Supported / Extended Rates 中的 BSS Membership Selectors（避免在未携带 HE/EHT IE 时误宣称 Wi-Fi 6/7 成员资格），并在路由器广播 WMM 时携带标准 WMM Information Element（802.11n/ac HT/VHT 必需）；
  - 当路由器拒绝关联（如 `status 45`）时，在日志中输出无隐私泄露的信标安全上下文（`ap_capab`、`rsn_caps`、`wmm`、`akm`、`pmf`、`ap_rsn` 十六进制），便于精确定位特殊路由器兼容问题。

### English

- **Concurrent-mode Wi-Fi station Association Request compliance & first-join beacon wait fix ([#60](https://github.com/zheznanohana/nekodrop/issues/60)):**
  - Anchored `_state_since` on the first `tick()` after `start()` and reset `_beacon_seen`, preventing the initial Wi-Fi join at startup from timing out `State::Listening` immediately and authenticating before any AP beacon is parsed;
  - Made `send_assoc()` conform to IEEE 802.11 / 802.11n/ac expectations: sets the `Privacy` (`0x0010`) capability bit on protected networks, mirrors `Short Slot Time` (`0x0400`) from the AP beacon, filters out BSS membership selectors (`> 54 Mb/s`, such as HT/VHT/HE/EHT/SAE-H2E) from Supported/Extended Rates so the station never claims HE/EHT membership without HE/EHT IEs, and appends the standard WMM Information Element whenever the AP advertises WMM;
  - Logs non-sensitive AP security context (`ap_capab`, `rsn_caps`, `wmm`, `akm`, `pmf`, raw `ap_rsn` hex) whenever an AP refuses association (e.g., `status 45`) to speed up router-specific diagnosis.

---

## v2.2.5 (Stable / 稳定版) — 2026-11-25

### 中文

- **Realtek RTL8852CE 切 5 GHz 80 MHz 信道彻底修复（[#32](https://github.com/zheznanohana/nekodrop/issues/32)）**：
  - 定位到 `winawdl_radio` 在进入会话前将日志级别提高到 `Warn`，导致此前用 `logger->info()` 输出的 `event: peer-channel` 与 `peer sequence` 被全部静默丢弃，RTL8852CE 一直锁死在 2.4 GHz 信道 6（20 MHz）无法切至 5 GHz 信道 44 / 149（80 MHz）；
  - 改为 `logger->warn()` 并在解析 TLV 18 前剔除尾部 4 字节 FCS，RTL8852CE 现可正常识别 iPhone 5 GHz 信道、记住信道并在按需唤醒时直接启动在 5 GHz 80 MHz，大幅提升传输速率与发现速度。
- **MediaTek MT7922 / MT7921 归还网卡前执行优雅 WFSYS 复位（[#54](https://github.com/zheznanohana/nekodrop/issues/54)）**：
  - 此前关闭 AirDrop 时服务直接强杀 `nekodrop-radio-mtk.exe`，导致 `MtkDevice::close()` 中的 `wfsys_reset()` 从未执行，Linux 固件残留在网卡芯片 RAM 中，Windows 重新绑定 MediaTek 官方驱动后偶发「Wi-Fi 不可用 / 找不到网络」；
  - 现支持通过标准输入发送 `quit` 命令优雅退出（最长等待 2 秒），在把网卡交还给 Windows 前完整执行 `dma_disable()` 与 `wfsys_reset()` 恢复至干净 ROM 状态。

### English

- **Fixed Realtek RTL8852CE 5 GHz 80 MHz channel switching ([#32](https://github.com/zheznanohana/nekodrop/issues/32)):**
  - `winawdl_radio` raises its logger level to `Warn` before entering `serve_client()`, silently dropping the `logger->info()` lines for `event: peer-channel` and `peer sequence` and leaving RTL8852CE stuck on 2.4 GHz channel 6 (20 MHz);
  - Switched both notifications to `logger->warn()` and stripped trailing 4-byte FCS before walking AWDL TLV 18, allowing RTL8852CE to move to 5 GHz channel 44 / 149 (80 MHz) and remember it across OnDemand wakes.
- **Graceful WFSYS reset before MediaTek MT7922 / MT7921 driver handback ([#54](https://github.com/zheznanohana/nekodrop/issues/54)):**
  - Previously `KillDaemons()` terminated `nekodrop-radio-mtk.exe` immediately without running `MtkDevice::close()` / `wfsys_reset()`, leaving Linux firmware resident in chip RAM and occasionally causing Windows' MediaTek driver to report "Wi-Fi unavailable / no networks found";
  - `Supervisor` now sends `quit` over stdin and waits up to 2 s for `mtkradio` to run `dma_disable()` + `wfsys_reset()` cleanly before handing the card back to Windows.

---

## v2.2.4 (Stable / 稳定版) — 2026-11-25

### 中文

- **AirDrop `/Discover` & `/Ask` 协议头与混合链接分享修复**：
  - 为 `/Discover` 与 `/Ask` 的二进制 plist 响应补齐 `Content-Type: application/octet-stream` 头，并在 `/Discover` 响应中返回规范的 `StatusCode`（所有人 `100` / 联系人匹配 `200`）；
  - 纯链接分享（无文件上传）在回复 `/Ask 200` 时携带 `Connection: close` 避免连接悬挂 30 秒超时；针对 B 站等同时携带 `Files` 与 `Items` 的混合分享，若手机端后续发起附属封面 `/Upload`，服务端正常接收并回复 `200 OK`（且不重复弹出多余通知），缓解手机端显示「失败」的问题。
- **低占空比 AWDL（2/16 槽位）与 mDNS QU 单播回复优化（[#30](https://github.com/zheznanohana/nekodrop/issues/30)、[#51](https://github.com/zheznanohana/nekodrop/issues/51)）**：
  - `mdns.py` 支持 RFC 6762 `QU`（单播响应请求）标志：当苹果设备带 `QU` 位查询 `_airdrop._tcp.local` 或主机地址时，除组播外额外向查询端直发单播响应（走 AWDL 802.11 L2 ACK + 重传队列），显著提升对端仅在 2/16 槽位在信道时的发现与解析成功率；
  - `iwxradio` 将单播重传窗口从 `400 ms` 放宽至 `600 ms`（覆盖超过两个完整的 16 槽位 AWDL 周期），并在 `sender.py` 超时日志中标明具体阶段与端口（`tcp:<port>` / `tls:<port>` / `http:<port>`）便于进一步排查。

### English

- **AirDrop `/Discover` & `/Ask` HTTP headers and mixed link/file share handling:**
  - Added `Content-Type: application/octet-stream` to `/Discover` and `/Ask` binary plist responses and included `StatusCode` (`100` for Everyone / `200` for contact match) in `/Discover`;
  - Close pure link-only `/Ask` connections cleanly (`Connection: close`) instead of idling 30 s to timeout; for mixed `Files + Items` app shares (e.g. Bilibili), cleanly accept any follow-up sidecar `/Upload` with `200 OK` without firing a duplicate toast.
- **Low-duty AWDL (2/16 slots) & mDNS QU unicast reply improvements ([#30](https://github.com/zheznanohana/nekodrop/issues/30), [#51](https://github.com/zheznanohana/nekodrop/issues/51)):**
  - Added RFC 6762 `QU` unicast-response support in `mdns.py` so queries from Apple peers with the `QU` bit set receive a L2-ACKed unicast reply in addition to multicast;
  - Extended `iwxradio` unicast resend window from `400 ms` to `600 ms` (> 2 full 16-slot AWDL cycles) and tagged `sender.py` `Unreachable` timeouts with exact phase and port (`tcp:<port>` / `tls:<port>` / `http:<port>`).

---

## v2.2.3 (Stable / 稳定版) — 2026-11-25

### 中文

- **苹果 JPEG 2000（`.jp2`）封面图原生解码**：引入纯托管 .NET 的 `CoreJ2K.Windows` 解码器，解决 Windows WIC 不支持苹果 AirDrop `FileIcon`（`.jp2`）导致 B 站、视频和询问通知不显示封面图的问题。
- **YouTube 16:9 无黑边封面 & B 站 / YouTube 视频标题显示**：
  - YouTube 封面改用纯 16:9 接口（优先 `maxresdefault.jpg`，回退 `mqdefault.jpg`），消除此前 `hqdefault.jpg`（4:3）在通知顶部的黑边；
  - 收到 YouTube / B 站链接时自动获取视频标题与高清宽屏封面（YouTube oEmbed + `16:9` 封面 / B 站页面 OpenGraph 标题与宽屏封面，3.5 秒超时静默降级至本地 `.jp2` 封面），在系统通知与传输历史中直接显示标题与无黑边封面图。

### English

- **Native Apple JPEG 2000 (`.jp2`) `FileIcon` decoding:** Added pure-managed `CoreJ2K.Windows` to decode Apple's `.jp2` AirDrop preview icons (unsupported by Windows WIC), enabling hero cover previews for Bilibili shares, videos, and Ask prompts.
- **16:9 letterbox-free YouTube covers & video titles:**
  - Switched YouTube cover fetching to pure 16:9 thumbnails (`maxresdefault.jpg` with `mqdefault.jpg` fallback), removing the black bars from 4:3 `hqdefault.jpg`;
  - Automatically fetch video titles and HD widescreen covers for YouTube (oEmbed + 16:9) and Bilibili (OpenGraph, with automatic fallback to decoded local `.jp2` `FileIcon` if offline), displaying them in both toast notifications and transfer history.

---

## v2.2.2 (Preview / 预览版) — 2026-11-25

### 中文

- **通知封面大图预览（B 站 / YouTube / 询问通知 / 视频）**：
  - 提取 AirDrop `/Ask` 中的 `FileIcon` 预览图（支持 JPEG / PNG，自动通过 WIC 转换苹果 JPEG 2000 缩略图）：询问通知在点击接受前就能看到预览图；B 站分享、视频及 HEIC 照片在完成通知里也会显示封面大图。
  - 收到 YouTube 链接（`youtube.com/watch`、`youtu.be`、`shorts` 等）且发送方未附带 `FileIcon` 时，自动拉取视频封面图（`i.ytimg.com`，2.5 秒超时静默降级）并在通知中预览。

### English

- **Hero cover previews for Bilibili, YouTube, Ask prompts, and videos:**
  - Extract `FileIcon` preview thumbnails directly from AirDrop `/Ask` payloads (JPEG / PNG, plus WIC conversion for Apple JPEG 2000 thumbnails) so Ask notifications show a preview before accepting, and Bilibili links, videos, and HEIC photos display cover art in completion notifications.
  - For YouTube links (`youtube.com/watch`, `youtu.be`, `shorts`, etc.) without an attached `FileIcon`, automatically fetch the video's static cover thumbnail from `i.ytimg.com` (2.5 s timeout, silent fallback if offline).

---

## v2.2.1 (Preview / 预览版) — 2026-11-25

### 中文

- **自动同意接收（关闭 / 仅限联系人 / 全部）**：
  - 设置 → 网络与接收新增 **自动同意接收** 三档切换：关闭（每次询问）、仅限联系人（对自己的设备和 Apple ID 通讯录免询问，由引擎校验联系人哈希）、全部（免询问直接接收所有文件与链接，并弹出带预览图/复制/打开按钮的完成通知）。
  - 主面板状态胶囊下拉菜单和右键托盘菜单同步提供快捷 **自动同意接收** 开关；询问通知新增 **总是接受** 按钮。
- **App 链接分享增强（B 站等）**：
  - 扩展 `airdrop/transfer.py`、`receiver.py`、`engine.py` 与客户端 `.txt` 链接识别：当 App 同时附带封面图和链接（如 B 站分享）或发送含 URL 的纯文本 `.txt` 时，自动提取安全 `http(s)://` 链接并弹出 **打开链接 / 复制链接** 通知。
- **Apple ID 登录 503 修复（[#42](https://github.com/zheznanohana/nekodrop/issues/42)）**：
  - 扩展 `scripts/patch-appleid.py`：首轮密码认证遇到 HTTP 503 / 连接中断自动重试（最多 3 次）；二步验证 `/validate` 遇到 HTTP 502/503/504 时自动尝试 Apple AuthKit 备用验证端点 `/auth/verify/trusteddevice/securitycode` 并退避重试。
- **AX211 / 高碎片内存环境（WSL / Hyper-V / VMware）启动与端口修复（[#30](https://github.com/zheznanohana/nekodrop/issues/30)）**：
  - 修复 `iwxradio` DMA 扩容预算重复扣减已锁定内存导致空闲 3 GiB 以上仍提前停止扫描的问题，并支持 64 MiB 细粒度尾批扩容（始终为 Windows 保留至少 1 GiB 或 25% 可用内存，切分完立即 `trim()` 归还 99% 以上内存）。
  - 修复 Windows Hyper-V / WSL 保留端口范围触发 `WinError 10013 (EACCES)` 时 AirDrop 接收端未切换到备用端口（8772–8779）的问题。

### English

- **Auto-accept modes (Off / Contacts / Everyone):**
  - Added a 3-way **Auto-accept incoming** control in *Settings → Network*: Off (always ask), Contacts (auto-accept your own Apple ID devices & contacts verified by the engine), or Everyone (skip Ask prompts and show a single rich completion toast).
  - Added a quick **Auto-accept** toggle in the status pill popover and tray menu, plus an **Always accept** button on Ask notifications.
- **App link sharing (Bilibili, etc.):**
  - Extended `airdrop/transfer.py`, `receiver.py`, `engine.py`, and client `.txt` detection to safely extract `http(s)://` URLs from mixed file+item asks and small `.txt` shares, showing **Open link / Copy link** notifications.
- **Apple ID HTTP 503 resilience ([#42](https://github.com/zheznanohana/nekodrop/issues/42)):**
  - Extended `scripts/patch-appleid.py` to retry transient 503/unreachable errors on the initial password round and fall back to Apple's `/auth/verify/trusteddevice/securitycode` endpoint when `/GsService2/validate` returns 502/503/504.
- **AX211 / fragmented-RAM (WSL / Hyper-V / VMware) DMA & port fixes ([#30](https://github.com/zheznanohana/nekodrop/issues/30)):**
  - Fixed `iwxradio`'s DMA pool grow budget double-counting already-locked pages (which stopped scanning at 2 GiB with >3 GiB still free) and enabled partial final batches down to 64 MiB while always keeping at least 1 GiB or 25% of pre-lock free RAM for Windows.
  - Fixed `_bind_spare` in the AirDrop engine to also fall back to spare ports 8772–8779 on Windows `WinError 10013` (`EACCES`, caused by Hyper-V / WSL excluded port ranges), not only `EADDRINUSE`.

---

## v2.2.0 (Preview / 预览版) — 2026-11-25

### 中文

- **传输历史**：
  - 主面板底部升级为 `最近收到 / 最近发送` 切换，右侧新增 **全部历史** 入口，打开独立历史窗口（支持按全部 / 收到 / 发送筛选、搜索、一键复制、打开、再次发送与清空），记录持久化保存在 `%LocalAppData%\nekodrop\history.json`（最多保留 200 条）。
  - 修复此前客户端读取引擎 `stored` 事件字段名不匹配（`files` vs `names`）导致主面板「最近收到」始终为空的问题。
- **通知栏「复制到剪贴板」与大图预览**（交互思路参考 [DropBridge](https://github.com/ndpyzwy-0w0/DropBridge)）：
  - 收到图片时，Windows 系统通知支持大图预览（Hero Image）以及 **复制到剪贴板** / **打开文件夹** 按钮；复制图片时同时写入位图（`Bitmap`，微信/QQ 可直接粘贴图片）与文件列表（`FileDrop`，资源管理器可直接粘贴文件），多文件接收支持整批复制到剪贴板。
  - 收到链接时，通知支持一键 **打开链接** / **复制链接**。
  - `nekodrop:copy` 协议仅允许访问历史记录或接收目录内的文件，避免外部链接滥用。
- **App 链接分享增强（B 站等）**：
  - 扩展 `airdrop/transfer.py`、`receiver.py` 与 `engine.py`：除纯 URL 外，也能从带标题文案的分享内容（如 B 站 App 分享文本+链接）及字典条目中安全提取 `http(s)://` 链接并保存为 `.url`，询问弹窗和雷达气泡会直接显示链接域名（如 `1 个链接 (b23.tv)`）。
- **HEIC / 实况照片自动转换与格式选项**（实况图/HEIC 自动生成 JPG 副本思路参考 [DropBridge](https://github.com/ndpyzwy-0w0/DropBridge)）：
  - 设置 → 网络与接收新增 **接收与自动转换** 卡片：支持切换 **照片与视频格式**（`兼容 (JPG)` 让 iPhone 发送前自动转码 / `原格式 (HEIC)` 保留原始 HEIC 与 HEVC），并新增 **收到 HEIC / 实况照片时自动生成 JPG** 开关（通过 Windows WIC 在同目录生成 `.jpg` 副本并保留原文件，同时合并实况照片的 `.HEIC + .MOV` 为单条历史记录和单条通知）。
- **文档**：合并 [@Yanlyn](https://github.com/Yanlyn) 的 [#58](https://github.com/zheznanohana/nekodrop/pull/58)（Windows + Intel AX201 校园网 eduroam PEAP/MSCHAPv2 基线记录）。

### English

- **Transfer history:**
  - Upgraded the bottom section of the main panel to a **Received / Sent** switcher with an **All history** button opening a dedicated History window (filter by All / Received / Sent, search, copy to clipboard, open, resend, and clear), persisted to `%LocalAppData%\nekodrop\history.json` (up to 200 entries).
  - Fixed a field-name mismatch (`files` vs `names`) when reading the engine's `stored` event that left the main panel's "Recently received" list empty.
- **Toast "Copy to clipboard" & hero image preview** (UX inspired by [DropBridge](https://github.com/ndpyzwy-0w0/DropBridge)):
  - Received photos now show a hero preview in Windows notifications with **Copy to clipboard** (writing both `Bitmap` for chat apps and `FileDrop` for Explorer) and **Open folder** buttons; multi-file batches copy the entire batch.
  - Received web links show **Open link** and **Copy link** buttons.
  - `nekodrop:copy` restricts protocol access to recorded transfers or files inside the configured SaveFolder.
- **App link sharing (Bilibili, etc.):**
  - Extended `airdrop/transfer.py`, `receiver.py`, and `engine.py` to safely extract `http(s)://` URLs even when apps wrap links with title text or omit `TransferType.links` on file-less asks, and display the link host (e.g., `1 link(s) (b23.tv)`) in Ask notifications.
- **HEIC / Live Photo auto-conversion & media format toggle** (sibling JPG copy UX inspired by [DropBridge](https://github.com/ndpyzwy-0w0/DropBridge)):
  - Added a **Receiving & conversion** card in *Settings → Network*: choose **Compatible (JPG)** vs **Original (HEIC)** media negotiation, and toggle **Auto-create JPG for HEIC / Live Photos** (generates a sibling `.jpg` via Windows WIC while keeping originals intact, and merges Live Photo `.HEIC + .MOV` pairs into a single history entry and notification).
- **Docs:** Merged [#58](https://github.com/zheznanohana/nekodrop/pull/58) from [@Yanlyn](https://github.com/Yanlyn) (eduroam PEAP/MSCHAPv2 baseline on Windows + Intel AX201).

---

## v2.1.6 (Preview / 预览版)

### 中文

- BE200 / Killer BE1750x：启动 AirDrop 监听时，让固件自己管理接收缓冲，并去掉只在连上路由器后才需要的组播设置。针对 [#53](https://github.com/zheznanohana/nekodrop/issues/53) 刚启动就掉线的问题。
- BE200 / Killer BE1750x：按固件要求更新 AirDrop 设备地址，等网卡接受后才用新地址收发。
- AX211：先给需要连续内存的固件和队列留位置，再分配单页缓冲，减少内存碎片导致的启动失败。 [#30](https://github.com/zheznanohana/nekodrop/issues/30)
- AX201：修正并发模式下部分 5 GHz 信道的 80 MHz 设置，包括信道 140。 [#50](https://github.com/zheznanohana/nekodrop/issues/50)

### English

- BE200 / Killer BE1750x: let firmware manage receive buffering when AirDrop starts listening, and omit multicast configuration meant for an associated Wi‑Fi connection. Addresses the immediate startup failure in [#53](https://github.com/zheznanohana/nekodrop/issues/53).
- BE200 / Killer BE1750x: switch to the new AirDrop address only after the firmware accepts it.
- AX211: reserve contiguous memory for firmware and queues before allocating single-page buffers. [#30](https://github.com/zheznanohana/nekodrop/issues/30)
- AX201: correct 80 MHz setup for additional 5 GHz channels in Concurrent mode, including channel 140. [#50](https://github.com/zheznanohana/nekodrop/issues/50)

---

## v2.1.5 (Preview / 预览版)

### 中文

- Intel 网卡启动时如果遇到固件崩溃，nekodrop 会把网卡交还给 Windows 驱动，省去一轮轮的重启。想再试，可以在窗口里点「重试」。[#50](https://github.com/zheznanohana/nekodrop/issues/50) · [#53](https://github.com/zheznanohana/nekodrop/issues/53)

### English

- If Intel Wi-Fi firmware crashes during startup, nekodrop hands the card back to the Windows driver instead of restarting it repeatedly. Select **Retry** in the window to try again. [#50](https://github.com/zheznanohana/nekodrop/issues/50) · [#53](https://github.com/zheznanohana/nekodrop/issues/53)

---

## v2.1.4 (Preview / 预览版) — 2026-11-25

### 中文

- **隐藏 Wi-Fi**：在「已保存的网络」里点「连接」就能重连，省去重输网络名和密码。Windows 里的手动连接设置照旧。
- **MT7921 / MT7922**：边联网边用 AirDrop 时，后台 Wi-Fi 扫描会给收发文件让路。扫描过程中也会定期切回 AirDrop 信道。
- **Apple ID**：提交验证码遇到 HTTP 502、503 或 504 时，会自动重试，最多三次。
- **Intel BE200 / Killer BE1750x**：修复了导致 AirDrop 反复显示「准备中」的启动超时。
- **MT7902**：网卡所需内存暂时不足时，程序会等一会儿再重试，避免连续重启。
- **Intel 网卡**：发送队列会跳过已送达或超过重试期限的帧，让新数据继续发出去。
- **macOS 设备发现**：修正了 Mac 查询接收端地址时的回复，返回可用的 IPv6 地址。
- **蓝牙**：Windows 启动蓝牙广播失败时，发送窗口会提示检查蓝牙，或者在对方设备上打开 AirDrop 分享面板。

### English

- **Hidden Wi-Fi:** Select **Connect** next to a saved network to rejoin it without typing the name or password again. Windows networks set to connect manually keep that setting.
- **MT7921 / MT7922:** Background Wi-Fi scans now yield to AirDrop transfers in Concurrent mode. Scans also return to the AirDrop channel regularly.
- **Apple ID:** Verification code submissions now retry up to three times if Apple returns HTTP 502, 503, or 504.
- **Intel BE200 / Killer BE1750x:** Fixed a startup timeout that kept AirDrop stuck on “Getting ready.”
- **MT7902:** When the card runs short of the memory it needs, nekodrop waits before trying again to avoid back-to-back restarts.
- **Intel Wi-Fi:** The send queue now skips frames that have already arrived or run out of retries, so fresh data can keep moving.
- **macOS discovery:** Mac address queries for the receiver now get a corrected reply with its usable IPv6 address.
- **Bluetooth:** If Windows fails to start Bluetooth advertising, the send window suggests checking Bluetooth or opening the AirDrop share sheet on the other device.

感谢 / Thanks [@sh17632](https://github.com/sh17632) for [#55](https://github.com/zheznanohana/nekodrop/pull/55).

---

## v2.1.3 (Stable / 稳定版) — 2026-11-24

### 中文
- 修复 Apple ID「退出 / 删除身份」后本机状态未清理干净的 bug：结束可能残留的 `appleid` / `appleid-anisette` 进程，一并清理 `WirDrop\device.txt`、`HKCU\Software\WirDrop` 注册表项及 32 位 `appleid-anisette.exe` 在 `VirtualStore` 中留下的 CoreADI 注册缓存（保留已解压的 `WirDrop\icloud` 避免重复下载 160 MB），并在卸载注销（`--unregister`）时同步清理；避免残留或时钟失步的旧设备凭据导致重登持续报 `-22421`
- 汇总并稳定化自 `v2.1.1` 以来的更新（含 `v2.1.2`）：MediaTek MT7922 / MT7921（按需 + 5 GHz 同时连 Wi-Fi）、MT7902 同时连 Wi-Fi、Intel BE200 实验性支持、Apple ID `-27952` 自动重试、`Block Ack` 诊断日志
- 实机验证：Intel AX201（5 GHz 44 信道同卡并发上网，发往 iPhone 846 MB 文件均速 **35.0 MB/s**）与 Apple ID「仅限联系人」登录及证书签发已真机验证可用；BE200、MT7921 及联发科同时连 Wi-Fi 模式仍待真机确认

### English
- Fix Apple ID "Sign out / remove" leaving stale per-PC Anisette state behind: stops any lingering `appleid` / `appleid-anisette` helpers and also cleans up `WirDrop\device.txt`, `HKCU\Software\WirDrop`, and the 32-bit `appleid-anisette.exe` CoreADI cache under `VirtualStore` (while keeping the unpacked `WirDrop\icloud` runtime to avoid re-downloading 160 MB), with the same cleanup on `--unregister` during uninstall; prevents stale or clock-skewed provisioning state from causing repeated `-22421` sign-in failures
- Includes all changes since `v2.1.1` (promoted from `v2.1.2`): MediaTek MT7922 / MT7921 (on demand and 5 GHz Concurrent), Concurrent mode on MT7902, experimental Intel BE200, Apple ID `-27952` retry, and `Block Ack` notification diagnostics
- Verified on hardware: Intel AX201 (Concurrent on 5 GHz channel 44, **35.0 MB/s** average sending an 846 MB file to iPhone) and Apple ID Contacts Only sign-in / certificate issuance confirmed working; BE200, MT7921 and MediaTek Concurrent mode still await hardware confirmation

---

## v2.1.2 (Preview / 预览版) — 2026-11-24

### 中文
- 新增 MediaTek MT7922 / MT7921（AMD RZ616 / RZ608）支持，按需和同时连 Wi-Fi（仅 5 GHz）（[#40](https://github.com/zheznanohana/nekodrop/pull/40)，感谢 @YiHoooong）
- 新增 MediaTek MT7902 同时连 Wi-Fi 模式（[#47](https://github.com/zheznanohana/nekodrop/pull/47)，感谢 @DaiJiequn）
- 新增 Intel BE200（Wi-Fi 7）实验性支持，同时连 Wi-Fi 和按需
- 修复部分 Apple ID 登录报 -27952 的 bug：自动换新版客户端标识重试一次（[#42](https://github.com/zheznanohana/nekodrop/issues/42)、[#45](https://github.com/zheznanohana/nekodrop/issues/45)）
- AX210 / AX201：日志记录 Block Ack 通知的去向，排查发送退回单帧的问题（[#39](https://github.com/zheznanohana/nekodrop/issues/39)、[#43](https://github.com/zheznanohana/nekodrop/issues/43)）
- 以上只在 CI 上编译测试；BE200、MT7921 和两张联发科卡的同时连 Wi-Fi 还没有真机验证

### English
- New: MediaTek MT7922 / MT7921 (AMD RZ616 / RZ608), on demand and Concurrent (5 GHz only) ([#40](https://github.com/zheznanohana/nekodrop/pull/40), thanks @YiHoooong)
- New: Concurrent mode for MediaTek MT7902 ([#47](https://github.com/zheznanohana/nekodrop/pull/47), thanks @DaiJiequn)
- New: experimental Intel BE200 (Wi-Fi 7), Concurrent and on demand
- Fix Apple ID sign-in failing with -27952 for some accounts: retries once with a newer client identity ([#42](https://github.com/zheznanohana/nekodrop/issues/42), [#45](https://github.com/zheznanohana/nekodrop/issues/45))
- AX210 / AX201: the log says where Block Ack notifications go, to find why sending falls back to single frames ([#39](https://github.com/zheznanohana/nekodrop/issues/39), [#43](https://github.com/zheznanohana/nekodrop/issues/43))
- Built and tested on CI only; BE200, MT7921 and Concurrent on both MediaTek cards are not yet verified on hardware

---

## v2.1.1 (Stable / 稳定版) — 2026-11-24

### 中文
- 修复删掉用户目录的 Downloads 文件夹后 AirDrop 引擎反复崩溃的 bug（[#45](https://github.com/zheznanohana/nekodrop/issues/45)）
- 修复 Explorer 占用右键菜单组件时升级安装失败的 bug；修复安装失败提示是乱码的 bug
- 修复右键「用 nekodrop 发送」和通知里「接受」按钮可能没反应的 bug（[#45](https://github.com/zheznanohana/nekodrop/issues/45)）
- 修复从资源管理器往面板拖文件时面板自己收起的 bug（[#45](https://github.com/zheznanohana/nekodrop/issues/45)）
- 新增「总是接受的设备」的「添加」按钮（[#45](https://github.com/zheznanohana/nekodrop/issues/45)）
- 修复网速较慢时 iCloud 组件下载失败的 bug，下载时显示进度条，一个下载源不通时自动换下一个（[#42](https://github.com/zheznanohana/nekodrop/issues/42)）
- 安装最后一步显示滚动进度条，不再像卡住（[#45](https://github.com/zheznanohana/nekodrop/issues/45)）
- 新增升级后自动删除下载的安装包（[#44](https://github.com/zheznanohana/nekodrop/pull/44)，感谢 @GGBond-cer）
- RTL8852CE：日志记录 iPhone 的信道序列，排查停在 6 信道的问题（[#32](https://github.com/zheznanohana/nekodrop/issues/32)）
- 以上修复只在 CI 上编译测试，还没有真机验证

### English
- Fix the AirDrop engine crashing over and over when the profile has no Downloads folder ([#45](https://github.com/zheznanohana/nekodrop/issues/45))
- Fix updates failing when Explorer holds the right-click menu component; fix the garbled text of the install error
- Fix Explorer's "Send with nekodrop" and the notification's Accept button sometimes doing nothing ([#45](https://github.com/zheznanohana/nekodrop/issues/45))
- Fix the panel closing while files are dragged to it from Explorer ([#45](https://github.com/zheznanohana/nekodrop/issues/45))
- New: an Add button for "Always accept from" ([#45](https://github.com/zheznanohana/nekodrop/issues/45))
- Fix the iCloud component download failing on slower connections, with a progress bar and more download sources ([#42](https://github.com/zheznanohana/nekodrop/issues/42))
- The installer's last step shows a moving bar instead of looking stuck ([#45](https://github.com/zheznanohana/nekodrop/issues/45))
- New: delete the downloaded installer after an update ([#44](https://github.com/zheznanohana/nekodrop/pull/44), thanks @GGBond-cer)
- RTL8852CE: the log records the iPhone's channel sequence, to find why it stays on channel 6 ([#32](https://github.com/zheznanohana/nekodrop/issues/32))
- Built and tested on CI only; not yet verified on real hardware

---

## v2.1.0 (Stable / 稳定版) — 2026-11-24

### 中文
- **新增「仅限联系人」（实验性，默认关闭）**：设置里新的「Apple ID」标签页，顶部有总开关；打开后可选「所有人」或「仅限联系人」。身份两种获得方式：在电脑上用 Apple ID 登录（基于 WirDrop 的 appleid，自动续期、读取 iCloud 通讯录），或导入从 Mac 导出的证书（airdrop-keychain-extractor）加 .vcf 通讯录。有身份时，TLS 用 Apple 签发的证书，/Discover 和 /Ask 带上确认记录，蓝牙信标带上你的哈希前缀，开「仅限联系人」的 iPhone 也能看到这台电脑、收到你发的文件。维护者已真机确认可用
- 点主界面左上角的 AirDrop 标志切换接收模式：接收关闭 / 仅限联系人 / 所有人（和 iPhone 一样）；关闭时标志变灰
- README 更新：新功能说明和截图（含 Apple ID 设置页、发送动画逐帧）
- 安装包附带 appleid.exe / appleid-anisette.exe（从 WirDrop 源码编译，MIT）

### English
- **New: Contacts Only (experimental, off by default)**: a new Apple ID tab in Settings with a switch at the top; on, it lets you choose Everyone or Contacts Only. The identity comes from signing in to an Apple ID on this PC (WirDrop's appleid: renewed on its own, reads the iCloud contacts) or from a certificate exported from a Mac (airdrop-keychain-extractor) plus a .vcf of contacts. With one, TLS uses the Apple-issued certificate, /Discover and /Ask carry the validation record, and the Bluetooth beacon carries your hash prefixes, so iPhones set to Contacts Only see this PC and take what you send. Confirmed working by the maintainer
- Click the AirDrop mark at the top left of the main window to switch receiving: Off / Contacts Only / Everyone, as on an iPhone; the mark turns grey when off
- README: the new features and screenshots (the Apple ID page, sending frame by frame)
- The installer ships appleid.exe / appleid-anisette.exe (built from WirDrop's source, MIT)

---

## v2.0.2 (Stable / 稳定版) — 2026-11-24

> 取代 2.0.0（已撤回）和 2.0.1（安装程序的中文提示是乱码，已撤回）。自 v0.1.35 稳定版以来的界面改动见下方 v0.1.36–v2.0.0。 / Replaces 2.0.0 (withdrawn) and 2.0.1 (garbled Chinese text in the installer, withdrawn). Interface changes since the v0.1.35 stable release are in v0.1.36–v2.0.0 below.

### 中文
- 主窗口改为托盘旁的弹出面板：贴屏幕右下角，点外面自动收起，单击托盘图标开 / 关，双击不会一闪就没
- 修复右上角出现两套最小化 / 最大化 / 关闭按钮
- 修复窗口比屏幕高时底部显示不全；设备名和状态不再被裁切
- 雷达放大，设备不再压住「本机」；删除雷达上的箭头
- 接收时「本机」外圈显示进度，保存完成后变绿打勾；接受 / 拒绝气泡保留，接受后收起
- 新增动效（Windows Fluent 原生缓动曲线）：面板滑入滑出、设备出现时淡入放大、设备增减时平滑移位、请求气泡弹出、雷达 / 列表切换过渡；发送时蓝色波纹送出，进度环匀速（线性）走满，完成时蓝环渐变为绿环、对号一笔画出、图标轻弹并送出绿色波纹；接收完成时「本机」同样变绿弹出对号
- 修复雷达上的发送进度环没有跟随真实进度（一直是转圈的等待弧）
- 修复收起面板后进行中的内容全部消失：面板收起后继续查找 90 秒，有发送或请求进行中就一直保持，重新打开时设备、发送进度和结果都还在
- 修复 AX210 上 A-MPDU 收不到 Block Ack 退回单帧后发送卡住、iPad 无响应（[#39](https://github.com/zheznanohana/nekodrop/issues/39)）：退回时主动发 DELBA 结束对方的聚合会话；同一次 radio 运行中第二次出现就不再尝试聚合。未在真机验证，需要 AX210 用户确认
- 新增自定义全局快捷键：设置 → 常规里点一下快捷键再按下新的组合键（Esc 取消，可恢复默认 Win+Shift+D）；被其他程序占用时会提示

### English
- The main window is now a flyout by the tray: bottom-right corner, closes when you click elsewhere, the tray icon toggles it, and a double click no longer closes it at once
- Fixed a second set of minimize / maximize / close buttons in the corner
- Fixed windows taller than the screen being cut off; device names and states are no longer clipped
- A larger radar, devices no longer cover "This PC"; the arrows on the radar are gone
- While receiving, a progress ring around "This PC", then green with a check mark once saved; the accept / decline bubble stays and closes after accepting
- New motion on Windows' Fluent curves: the panel slides in and out, devices fade and grow in and glide when one comes or goes, the request bubble pops open, radar / list cross-fade; sending sends a blue wave off, the ring fills at a steady (linear) pace, and on arrival it turns green, a check is drawn in one stroke, the icon pops and a green wave leaves it; "This PC" does the same when files arrive
- Fixed the send ring on the radar not following the real progress (it kept turning as if waiting)
- Fixed everything under way disappearing when the panel closed: looking goes on for 90 s after it closes, and for as long as a send or a request is under way, so devices, a send's progress and its outcome are still there when it opens again
- Fixed sending stalling on an AX210 after A-MPDU fell back to single frames for lack of Block Acks, with the iPad never answering ([#39](https://github.com/zheznanohana/nekodrop/issues/39)): the fallback now ends the peer's Block Ack session (DELBA), and a second stall in the same radio run stops aggregation. Not verified on hardware yet; needs an AX210 owner to confirm
- New: record your own global shortcut in Settings → General (click it, press the keys; Esc cancels; Default restores Win+Shift+D); you are told when another program holds it

---

## v2.0.0 (Hourly / Pre-release, withdrawn / 已撤回) — 2026-11-24

> 已撤回，由 2.0.2 取代（双标题栏按钮、窗口显示不全）。 / Withdrawn, replaced by 2.0.2 (two sets of title buttons, windows cut off).

### 中文
- 新增有人发文件时，在对方图标旁直接接受 / 拒绝，并显示接收进度
- 新增雷达上的箭头：等待、发送中、已发送、被拒绝一目了然
- 新增雷达呼吸效果
- 新增「本机」图标可选台式机 / 笔记本（默认自动）
- 新增 Windows「共享」菜单：资源管理器和其他应用的分享面板里可直接选 nekodrop
- 优化 Wi-Fi 窗口：正在使用的网络整块高亮

### English
- New: accept or decline right beside the sender's icon, with the receiving progress
- New: arrows on the radar for waiting, sending, sent and declined
- New: a breathing radar
- New: this PC as a desktop or a laptop (automatic by default)
- New: nekodrop in the Windows Share sheet (Explorer and other apps)
- Better Wi-Fi window: the network in use is highlighted

---

## v0.1.39 (Hourly / Pre-release, withdrawn / 已撤回) — 2026-11-24

### 中文
- 全新界面：自绘标题栏、雷达 / 列表切换、四个标签页的设置、新的 Wi-Fi 窗口和托盘菜单（[#36](https://github.com/zheznanohana/nekodrop/issues/36)）
- 新增全局快捷键 Win+Shift+D：选中文件时直接发送，否则打开主窗口
- 新增主题色切换：多彩、跟随系统，或蓝、靛、青、玫红
- 新增标题栏状态面板：允许接收、切换联网方式
- 新增文件可逐个移除、新版本横幅、各种状态下的操作按钮（重试、启动服务、前往设置等）

### English
- New interface: own title bars, radar / list view, settings in four tabs, new Wi-Fi window and tray menu ([#36](https://github.com/zheznanohana/nekodrop/issues/36))
- New global shortcut Win+Shift+D: sends the files selected in Explorer, or opens the main window
- New accent colour choice: colourful, same as Windows, or blue, indigo, teal, rose
- New status panel in the title bar: allow receiving, switch the network mode
- New: remove files one by one, an update bar, and actions for each state (retry, start the service, choose the card…)

---

## v0.1.38 (Hourly / Pre-release) — 2026-11-24

### 中文
- 修复 Realtek RTL8852CE 一直停在 2.4 GHz、传输很慢的 bug（[#32](https://github.com/zheznanohana/nekodrop/issues/32)）
- 修复 Realtek / MediaTek 网卡传输中途搬信道断开的 bug
- 更正文档：AX210 独立网卡早已可用

### English
- Fixed the Realtek RTL8852CE staying on 2.4 GHz and transferring slowly ([#32](https://github.com/zheznanohana/nekodrop/issues/32))
- Fixed Realtek / MediaTek cards changing channel in the middle of a transfer
- Docs: the discrete AX210 has worked for a while

> 只在 CI 上测过，没有真机验证。 / CI-tested only, not on hardware.

---

## v0.1.37 (Hourly / Pre-release) — 2026-11-24

### 中文
- **新增 MediaTek MT7902 支持（[#34](https://github.com/zheznanohana/nekodrop/pull/34)，感谢 DaiJiequn）**：`nekodrop-radio-mt.exe` 是从 Linux mt76/mt7921 移植的用户态驱动，和 Intel、Realtek 一样通过 register proxy 驱动网卡。这张卡没有 station 模式，所以按「按需」运行：平时 Windows 正常用 Wi-Fi，有 AirDrop 时才接管。作者在一张卡上实测 iPhone ↔ 电脑双向可用，接收约 15 MB/s、发送约 5 MB/s。已知问题：2.4 GHz 上需要 ACK 的帧发不出去，所以 2.4 GHz 上不等 ACK（AirDrop 本身会转到 5 GHz）。目前只测过一张 MT7902。
- **修复 iPhone 刚发现电脑、电脑又从列表里消失（[#32](https://github.com/zheznanohana/nekodrop/issues/32)、[#35](https://github.com/zheznanohana/nekodrop/issues/35)）**：网卡启动时，托盘程序先启动 AirDrop 引擎，过一两秒 `awdl0` 才建好。托盘程序每 5 秒检查一次 `awdl0`，把「之前没有、现在有了」当成「换了一个」，于是把刚开始工作的引擎杀掉重启。这正好发生在 iPhone 刚发现电脑的那几秒：引擎退出时发出 mDNS 下线包，iPhone 把电脑删掉，要关掉分享面板重开才能再看到。两份日志里都能看到：`awdl0` 建好约 4 秒后引擎重新打出 `ready`。引擎自己每秒都会检查 `awdl0`，出现后会自己开始接收，所以现在不再重启它。**只编译测试过，没有真机验证。**
- **网卡找不到连续 DMA 内存时，等一会儿再重试（[#30](https://github.com/zheznanohana/nekodrop/issues/30)）**：以前每 2.7 秒重试一次，6 次都失败后就把网卡还给 Windows；而同一台电脑过 16 秒或 90 秒再启动时都成功了。现在依次等 5、10、20、30、30 秒再重试。**只编译测试过，没有真机验证。**
- **蓝牙与 Wi-Fi 均衡共存转正，Intel 网卡始终打开（[#26](https://github.com/zheznanohana/nekodrop/pull/26)、[#4](https://github.com/zheznanohana/nekodrop/issues/4)、[#35](https://github.com/zheznanohana/nekodrop/issues/35)）**：电脑靠网卡自带的蓝牙发出信标叫醒附近的 iPhone。AX200 上打开后，设备从一两分钟找不到变成几秒内出现（感谢 XXD051030）；AX211 上打开后也没有人报告变差。设置里的开关已删除，旧配置里的值会被忽略。
- **恢复「Wi-Fi 和 AirDrop 不在同一信道时按苹果的方式分时」开关的说明文字**：0.1.35 去掉 A-MPDU 开关时误删了它的文案，设置里显示的是键名本身。[#35](https://github.com/zheznanohana/nekodrop/issues/35) 的 AX211 上，nekodrop 连的 Wi-Fi 在 56、AirDrop 在 149 时，不开它一个 AirDrop 帧都收不到，开了就正常；README 常见问题里写明了什么时候该打开。它仍是实验性开关，默认关闭（AX200 上传输速度时快时慢）。
- **修复卸载后残留快捷方式、安装目录和「添加/删除程序」里的条目（[#38](https://github.com/zheznanohana/nekodrop/pull/38)，感谢 GGBond-cer）**：卸载脚本结束安装目录里的进程时，把 Inno Setup 自己的卸载程序也结束了，它就没法完成后面的清理。

### English
- **New: MediaTek MT7902 support ([#34](https://github.com/zheznanohana/nekodrop/pull/34), thanks to DaiJiequn)**: `nekodrop-radio-mt.exe` is a user-mode port of Linux mt76/mt7921 that drives the card through the register proxy, as the Intel and Realtek radios do. The card has no station mode, so it runs on demand: Windows keeps its Wi-Fi, and nekodrop takes the card only for AirDrop. Tested by the author on one card: iPhone ↔ PC both ways, about 15 MB/s receiving and 5 MB/s sending. Known limit: on 2.4 GHz, frames that need an ACK never complete, so it sends without ACK there (AirDrop itself moves to 5 GHz). Only one MT7902 has been tested.
- **Fixed the PC dropping out of the iPhone's list right after the iPhone found it ([#32](https://github.com/zheznanohana/nekodrop/issues/32), [#35](https://github.com/zheznanohana/nekodrop/issues/35))**: when the card starts, the tray app starts the AirDrop engine a second or two before `awdl0` exists. Its 5-second check took "no awdl0, now awdl0" for a new interface and restarted the engine that had just begun working, exactly while the iPhone was finding the PC: the engine's mDNS goodbye made the iPhone drop it until the share sheet was reopened. Both logs show the engine printing `ready` again about 4 s after `awdl0` appeared. The engine checks `awdl0` every second and starts receiving on its own, so it is no longer restarted then. **CI-tested only, not on hardware.**
- **When the card finds no contiguous DMA memory, the restart waits ([#30](https://github.com/zheznanohana/nekodrop/issues/30))**: six restarts 2.7 s apart all failed and the card went back to Windows, while a start 16 s or 90 s later worked on the same PC. It now waits 5, 10, 20, 30 and 30 s. **CI-tested only, not on hardware.**
- **Balanced Bluetooth coexistence graduates and is always on for Intel cards ([#26](https://github.com/zheznanohana/nekodrop/pull/26), [#4](https://github.com/zheznanohana/nekodrop/issues/4), [#35](https://github.com/zheznanohana/nekodrop/issues/35))**: the PC wakes nearby iPhones with a beacon from the card's own Bluetooth. On AX200, devices appeared within seconds instead of minutes (thanks to XXD051030); on AX211 nobody reported it worse. The switch is gone; an old config's value is ignored.
- **The "Apple-style time sharing when Wi-Fi and AirDrop use different channels" switch has its text back**: it was removed by mistake with the A-MPDU switch in 0.1.35, so the checkbox showed its key. On [#35](https://github.com/zheznanohana/nekodrop/issues/35)'s AX211, with nekodrop's Wi-Fi on 56 and AirDrop on 149, the PC heard no AirDrop frame without it and worked with it; the README troubleshooting table says when to turn it on. It stays experimental and off by default (speeds went both up and down on an AX200).
- **Fixed the uninstaller leaving shortcuts, the install folder and the Add/Remove Programs entry behind ([#38](https://github.com/zheznanohana/nekodrop/pull/38), thanks to GGBond-cer)**: the script's sweep of processes running from the install folder also killed Inno Setup's own uninstaller, which then could not finish.

---

## v0.1.36 (Hourly / Pre-release) — 2026-11-23

### 中文
- **修复网卡重启后 AirDrop 数据全部被丢掉（[#30](https://github.com/zheznanohana/nekodrop/issues/30)）**：radio 每次重启（切信道、连 Wi-Fi）时 awdld 也会重启，新的 awdld 创建 `awdl0` 虚拟网卡时，旧的那个可能还没完全删掉，Wintun 返回 error 183（已存在）。awdld 于是在没有 `awdl0` 的情况下继续运行，日志里是 `no host interface, AWDL data will be dropped`：iPhone 能看到电脑，但 AirDrop 一个数据帧都过不去，直到下一次重启。现在遇到 183 会每 0.25 秒重试，最多等 10 秒。**只编译测试过，没有真机验证。**
- **修复 Realtek RTL8852CE 上 iPhone 打开 AirDrop 时不会唤醒网卡（[#32](https://github.com/zheznanohana/nekodrop/issues/32)）**：RTL8852CE 不能和 Wi-Fi 同时工作，选了「同时」模式时实际按「按需」运行，但服务告诉客户端的还是「同时」，客户端的蓝牙唤醒只在「按需」时才触发，所以从来不会唤醒。现在服务会另外报告实际运行的模式。**只编译测试过，没有真机验证。**
- **蓝牙信标被系统中止时写明原因并重试（[#30](https://github.com/zheznanohana/nekodrop/issues/30)、[#32](https://github.com/zheznanohana/nekodrop/issues/32)）**：日志里 `Bluetooth did not start advertising, status Aborted` 时，电脑叫不醒附近的 iPhone，iPhone 只有自己打开分享面板时才会出现在列表里。现在会再试两次，仍然失败时日志会带上 Windows 给的原因（例如 `RadioNotAvailable`、`ResourceInUse`），方便定位。
- README 常见问题：同时模式下没有 Windows 无线网卡，个别要检测无线网卡的软件（例如某游戏的二维码登录）用不了，请切到「按需」（[#33](https://github.com/zheznanohana/nekodrop/issues/33)）。

### English
- **Fixed all AirDrop data being dropped after the radio restarts ([#30](https://github.com/zheznanohana/nekodrop/issues/30))**: awdld restarts with the radio (a channel move, a Wi-Fi join), and the new one could ask Wintun for `awdl0` while the old adapter was still going away: error 183 (already exists). awdld then ran on without `awdl0` (`no host interface, AWDL data will be dropped`): the iPhone saw the PC but no AirDrop data got through until the next restart. It now retries every 0.25 s for up to 10 s. **CI-tested only, not on hardware.**
- **Fixed a nearby iPhone's AirDrop never waking a Realtek RTL8852CE ([#32](https://github.com/zheznanohana/nekodrop/issues/32))**: that card cannot keep Wi-Fi beside AirDrop, so with *together* chosen it runs on demand; but the service kept reporting *together*, and the client only wakes the card on demand. The service now also reports the mode the card actually runs. **CI-tested only, not on hardware.**
- **When Windows aborts the Bluetooth beacon, the reason is logged and the start retried ([#30](https://github.com/zheznanohana/nekodrop/issues/30), [#32](https://github.com/zheznanohana/nekodrop/issues/32))**: with `Bluetooth did not start advertising, status Aborted` the PC cannot wake iPhones nearby, which then show up only while their own share sheet is open. It is now tried twice more, and a failure carries Windows' reason (such as `RadioNotAvailable` or `ResourceInUse`).
- README troubleshooting: *together* mode has no Windows Wi-Fi adapter, so an app that looks for one (such as a game's QR-code login) fails there; use *on demand* for it ([#33](https://github.com/zheznanohana/nekodrop/issues/33)).

---

## v0.1.35 (Stable / 稳定版) — 2026-11-23

> 自 v0.1.33 稳定版以来：A-MPDU 聚合发送转正、始终打开；修复连 iPhone 热点要试好几次（v0.1.34）。A-MPDU 有 AX201 和 AX200 的真机数据；连热点的修复只在 CI 上测过。 / Since the v0.1.33 stable release: A-MPDU sending graduates and is always on; joining an iPhone hotspot no longer takes several tries (v0.1.34). A-MPDU has hardware data from an AX201 and an AX200; the hotspot fix is CI-tested only.

### 中文
- **A-MPDU 聚合发送转正，始终打开（[#4](https://github.com/zheznanohana/nekodrop/issues/4)）**：设置里的「聚合发送（A-MPDU）」开关删除，发给 iPhone 时总是把多帧聚合发出。依据是两张网卡的真机数据、且没有人报告它让情况变差：AX201 上 30.8 MB/s（0.1.30），AX200 上 9–25 MiB/s（感谢 GGBond-cer 的大量测试）。DMA 内存不够或走内核驱动路径时仍按单帧发送，和以前一样。AX210、AX211 和 Realtek 网卡还没有 A-MPDU 的实测数据，遇到发送变慢或失败请附诊断报告反馈。旧配置里的开关值会被忽略。
- **修复连 iPhone 热点要试好几次（[#27](https://github.com/zheznanohana/nekodrop/issues/27)，0.1.34）**：见下方 v0.1.34。
- README 精简，并写明已在真机上确认可用的网卡和速度。

### English
- **A-MPDU sending graduates and is always on ([#4](https://github.com/zheznanohana/nekodrop/issues/4))**: the "Aggregated sending (A-MPDU)" switch is gone; sends to an iPhone are always aggregated. Two cards measured it with nobody reporting it worse: 30.8 MB/s on an AX201 (0.1.30) and 9–25 MiB/s on an AX200 (thanks to GGBond-cer's many tests). Without DMA room, or on the kernel-driver path, sending stays on single frames as before. The AX210, AX211 and Realtek cards have no A-MPDU measurements yet: if sending gets slower or fails, please post a diagnostic report. An old config's switch value is ignored.
- **Fixed joining an iPhone hotspot taking several tries ([#27](https://github.com/zheznanohana/nekodrop/issues/27), 0.1.34)**: see v0.1.34 below.
- A shorter README that says which cards and speeds are confirmed on hardware.

---

## v0.1.34 (Hourly / Pre-release) — 2026-11-22

### 中文
- **修复连 iPhone 热点要试好几次才连上（[#27](https://github.com/zheznanohana/nekodrop/issues/27)）**：iPhone 热点重新打开后可能换一个 BSSID（无线 MAC 地址）。nekodrop 一直拿上一次扫描记下的旧地址去认证，那个地址已经没人应答：认证帧一个确认都没收到，也从没听到它的信标。直到后台下一次扫描碰巧扫到新地址才连上。现在扫描结果超过 20 秒时，连接前会先按网络名重新扫一次；连接失败、而扫描结果已经旧了时，也会自动重扫再连。认证失败时，radio 日志会注明有没有听到过这个接入点的信标。**只编译测试过，没有真机验证。**

### English
- **Fixed joining an iPhone hotspot taking several tries ([#27](https://github.com/zheznanohana/nekodrop/issues/27))**: an iPhone hotspot can come back with a new BSSID. nekodrop kept authenticating to the address from the previous scan, which nobody answered (no frame acknowledged, no beacon ever heard), until a later background scan happened to catch the new one. When the scan is more than 20 s old, nekodrop now scans for the network by name before joining, and does so again after a failed join. The radio's authentication failure line now says when no beacon was heard from the access point. **Built and tested on CI only; not verified on hardware.**

---

## v0.1.33 (Stable / 稳定版) — 2026-11-22

> 自 v0.1.30 稳定版以来的变化见下方 v0.1.31–v0.1.33。真机已确认：AX211 上 iPhone → 电脑接收恢复（[#9](https://github.com/zheznanohana/nekodrop/issues/9)，`FCS removed`）。其余改动和两个新实验开关（默认关闭）尚无真机数据。 / Changes since the v0.1.30 stable release are in v0.1.31–v0.1.33 below. Confirmed on hardware: iPhone → PC receiving works again on AX211 ([#9](https://github.com/zheznanohana/nekodrop/issues/9), `FCS removed`). The other changes and the two new experimental switches (off by default) have no hardware data yet.

### 中文
- **新的实验性开关「蓝牙与 Wi-Fi 均衡共存（Intel）」（默认关闭，[#26](https://github.com/zheznanohana/nekodrop/pull/26)，感谢 [@XXD051030](https://github.com/XXD051030)）**：电脑发送时，靠网卡自带的蓝牙发出 AirDrop 信标，附近的 iPhone 和 Mac 听到后才会出现在列表里。radio 一直让固件「Wi-Fi 优先」，AWDL 监听时这个信标几乎发不出去，所以找设备经常要等一两分钟甚至找不到（[#4](https://github.com/zheznanohana/nekodrop/issues/4)）。打开后固件均衡分配（和 ForbiddenItlwm 的 `itlawdlbtcoex=1` 相同）：在一台 AX200 上、没开分享面板的情况下，Mac 9 次都在 2.3 秒内出现，iPhone 9 次里出现 8 次，中位数约 5 秒。只作用于 Intel 用户态 radio；关闭时启动参数和发给固件的命令与之前完全一样。服务日志会写一行 `bluetooth coexistence: mode N`。

### English
- **New experimental switch "Balanced Bluetooth coexistence (Intel)" (off by default, [#26](https://github.com/zheznanohana/nekodrop/pull/26), thanks to [@XXD051030](https://github.com/XXD051030))**: to send, the PC wakes nearby iPhones and Macs with an AirDrop Bluetooth beacon from the card's own Bluetooth. The radio always set the firmware to "Wi-Fi first", so while AWDL listened that beacon barely got out and finding devices often took a minute or two, or never happened ([#4](https://github.com/zheznanohana/nekodrop/issues/4)). With the switch on the firmware balances the two (as ForbiddenItlwm's `itlawdlbtcoex=1`): on one AX200, with no share sheet open, the Mac appeared within 2.3 s in 9 of 9 tries and the iPhone in 8 of 9, median about 5 s. Intel user-mode radio only; off, the launch arguments and firmware commands are exactly as before. The service log gets a `bluetooth coexistence: mode N` line.

---

## v0.1.32 (Hourly / Pre-release) — 2026-11-22

### 中文
- **新的实验性开关「Wi-Fi 和 AirDrop 不在同一信道时按苹果的方式分时」（默认关闭，[#4](https://github.com/zheznanohana/nekodrop/issues/4)）**：nekodrop 连的 5 GHz Wi-Fi 和 AirDrop 不在同一个信道时（#4 是 Wi-Fi 在 40、AirDrop 在 149），网卡固件会按自己的时钟在两个信道之间来回切，跟 iPhone 的 AWDL 时隙完全对不上。电脑不在 149 的时间和 iPhone 不在 149 的时间叠在一起，有效传输时间只剩大约三分之一，这和 #4 实测的 8.7–11.2 MiB/s 对得上（同一信道时是 30 MB/s）。打开后照 macOS 的做法：把路由器写进 AirDrop 广告的 16 个时隙里（空闲时第 6、7、14、15 个；传输时按路由器流量给 1–6 个），这些时隙里电脑不发 AirDrop 同步帧、A-MPDU 也暂停，让 iPhone 知道电脑什么时候在路由器那边。只在 awdld 的 AW 计数和 iPhone 同步时改写，否则不动。移植自 [ForbiddenItlwm PR #30](https://github.com/retropineaple/ForbiddenItlwm/pull/30)；PR #30 本身也还没测出提速效果，**这次同样没有真机数据**。服务日志每 5 秒会有一行 `coex plan:` 统计。
- **修复卸载后安装目录删不掉、引擎重启后留下孤儿进程（[#22](https://github.com/zheznanohana/nekodrop/issues/22)，感谢 GGBond-cer 找到根因）**：AirDrop 引擎发送时启动的蓝牙信标脚本（`airdrop-beacon.ps1`，`powershell.exe`）把安装目录下的 `airdrop\` 当作工作目录占着，而且引擎重启时不会跟着退出，越积越多。卸载脚本按路径和进程名都找不到它们，`airdrop\` 就删不掉。现在：信标脚本启动后立刻离开安装目录，并在启动它的引擎退出后几秒内自己退出；安装和卸载时也会结束命令行里带安装目录的进程。

### English
- **New experimental switch "Apple-style time sharing when Wi-Fi and AirDrop use different channels" (off by default, [#4](https://github.com/zheznanohana/nekodrop/issues/4))**: with nekodrop's 5 GHz Wi-Fi on another channel than AirDrop (#4: Wi-Fi on 40, AirDrop on 149), the firmware switches between the two on its own clock, unaligned with the iPhone's AWDL entries. The PC's time away from 149 and the iPhone's add up, leaving about a third of the air for the transfer, which matches #4's 8.7–11.2 MiB/s (30 MB/s on one channel). With the switch on, as macOS does, the router goes into AirDrop's 16 advertised entries (6, 7, 14 and 15 when idle; 1 to 6 while transferring, by the router's traffic), and the PC sends no AWDL sync frames and pauses A-MPDU sending in them, so the iPhone knows when the PC is with the router. Frames are rewritten only while awdld's AW counter is in step with the iPhone's. Ported from [ForbiddenItlwm PR #30](https://github.com/retropineaple/ForbiddenItlwm/pull/30), whose speed benefit is itself not yet measured; **no hardware data for this either**. The service log gets a `coex plan:` line every 5 s.
- **Fixed the install folder surviving an uninstall, and orphan processes after engine restarts ([#22](https://github.com/zheznanohana/nekodrop/issues/22), root cause found by GGBond-cer)**: the Bluetooth beacon script the AirDrop engine starts when sending (`airdrop-beacon.ps1`, `powershell.exe`) kept the install folder's `airdrop\` as its working directory and outlived engine restarts, piling up. The uninstaller found them neither by path nor by name, so `airdrop\` could not be removed. The beacon script now leaves the install folder at once and exits within seconds of the engine that started it; install and uninstall also end any process whose command line names the install folder.

---

## v0.1.31 (Hourly / Pre-release) — 2026-11-22

### 中文
- **修复 AX211 / AX411 / Killer 1690 上 iPhone、Mac 看不到这台电脑（[#24](https://github.com/zheznanohana/nekodrop/issues/24)、[#25](https://github.com/zheznanohana/nekodrop/issues/25)）**：radio 让固件在每个收到的帧后面附上 FCS（校验和），而 RxFrame 约定交给 awdld 的帧不带 FCS。AX210 系列这几张卡的固件确实会附上，awdld（OWL）看到 AWDL 动作帧最后一个 TLV 后面多出 4 个字节，就在记下“收到过 MIF”之前把整帧丢掉，于是 iPhone 一直是 `not valid yet`：电脑不会跟随它的同步，也不会被它列为接收方。发送不受影响，所以“能发不能收”。现在 radio 只在帧尾 4 字节确实等于这个帧的 CRC-32 时才把它去掉（不带 FCS 的帧被误判的概率是 2⁻³²），对所有网卡都安全。
- **修复 A-MPDU 第一次发送成功后，第二次发送失败、iPhone 从列表消失（[#4](https://github.com/zheznanohana/nekodrop/issues/4)，AX200 实测）**：发送结束后 Block Ack 会话一直停在 `agreed`。这期间监听只收组播帧，iPhone 结束会话时发来的单播 DELBA 被固件丢掉，下一次发送仍按旧会话发 A-MPDU，iPhone 不再接收，于是连接被拒（`WinError 10061`），随后 `peer_gone`，只有重启 radio 才能恢复。现在批量发送结束、队列清空 1.5 秒后，电脑主动发 DELBA 结束会话、恢复完整接收，下一次发送重新协商（约 0.3 秒）。
- **诊断**：radio 的 `rx:` 统计行新增 `FCS removed`、`MIF bad tail`（awdld 仍会丢掉的 MIF）、`MIF without version`（缺少 awdld 需要的版本 TLV）三项计数，前 3 个尾部异常的 MIF 会记下最后 16 个字节。
- **还没有在 AX211 真机上验证**，请 #24、#25 的用户帮忙测试。

### English
- **Fixed iPhone/Mac never listing the PC on AX211 / AX411 / Killer 1690 ([#24](https://github.com/zheznanohana/nekodrop/issues/24), [#25](https://github.com/zheznanohana/nekodrop/issues/25))**: the radio asks the firmware to append the FCS to received frames, while RxFrame promises awdld frames without it. These AX210-family cards do append it, and awdld (OWL) drops an AWDL action frame with 4 bytes after its last TLV before it records the MIF, so the iPhone stayed `not valid yet`: the PC never followed its sync and was never listed as a receiver. Sending was unaffected. The radio now removes the last 4 bytes only when they are the frame's valid CRC-32 (a frame without an FCS matches by chance with odds of 2^-32), which is safe on every card.
- **Fixed the second A-MPDU send failing and the iPhone vanishing after a successful first one ([#4](https://github.com/zheznanohana/nekodrop/issues/4), measured on an AX200)**: the Block Ack session stayed `agreed` after the send. Meanwhile the listener takes group frames only, so the iPhone's unicast DELBA was dropped by the firmware, and the next send still went out as A-MPDUs the iPhone no longer accepted: connection refused (`WinError 10061`), then `peer_gone` until the radio restarted. The PC now ends the session itself with a DELBA 1.5 s after a bulk send ends and its queue drains, restoring full receive; the next send negotiates again (~0.3 s).
- **Diagnostics**: the radio's `rx:` line adds `FCS removed`, `MIF bad tail` (MIFs awdld would still drop) and `MIF without version` (no version TLV, which awdld needs); the first 3 MIFs with a bad tail log their last 16 bytes.
- **Not yet verified on an AX211**; the reporters of #24 and #25 are asked to test it.

---

## v0.1.30 (Stable / 稳定版) — 2026-11-22

### 中文
- **🚀 传输速度十倍级跃升（AX201 并发模式实测验证）**：
  - **PC → iPhone 实测达到 `30.8 MB/s`**（104.8 MB 文件仅用 **3.4 秒**传完，对比此前单帧发送的 1–3 MB/s 提升 **10× 以上**）。开启实验性 A-MPDU 后 **0.304 秒**完成 Block Ack 握手，单次聚合高达 **63 帧**、确认率 **99.69%**（81,451 / 81,707），稳定跑满 **VHT 80 MHz 双流（2SS）MCS 9 + LDPC + SGI（866.7 Mbps）**。
  - **iPhone → PC 实测平均 `13.5 MB/s`（后半段峰值 ~30 MB/s）**，104.8 MB 安装包 **8.1 秒**收完落盘。
- **重点修复实验性 A-MPDU 协商与聚合路径（[#4](https://github.com/zheznanohana/nekodrop/issues/4)、[#9](https://github.com/zheznanohana/nekodrop/issues/9)）**：
  - 修复 0.1.28 导致 TX AddBA 一直停在 `asking`（`asks 80, agreed 0`）的回归：此前在 `asking` 阶段就切到组播过滤，把 iPhone 返回的单播 ADDBA Response 丢掉了。现在 `asking` 阶段保持混杂与管理帧接收，仅在 `agg_enable(true)` 拿到对端同意后原子切换到 ForbiddenItlwm 的 BA 监听状态（AWDL BSSID + 基础 ACK 速率 + 组播过滤），退出时立即恢复。
  - 修复 A-MPDU 响应路径（`handle_tx_resp`）在 `frame_count > 1` 时提前回收队列索引的隐患（改为仅由 `IWX_BA_NOTIF` 回收），并清零 26 字节 QoS 帧头后的 2 字节对齐填充。
  - 更激进的 A-MPDU 触发与协商：250 ms 内收到 24 帧大包即触发（此前为 1 s / 200 帧），每 100 ms 发一次 ADDBA（最多 20 次 / 5 s 超时即干净回退单帧，60 s 后允许再试），`asking` 期间不再开启发送门控（避免 `gate holds` 堆积与阻塞管理帧），回退时同步 `TXPATH_FLUSH` 清空聚合队列避免与单帧队列乱序竞争，同时开启 20/40/80 MHz SGI 与尊重对端协商窗口大小。
- **整体发送提速（A-MPDU 关/开均生效）**：Intel 无线发送窗口从 48 提到 64（`--tx-window 64`）；单帧速率阶梯改为 32 帧窗口（爬升快 2 倍）、上限新增 VHT 80 MHz 2SS MCS 8，并启用 VHT LDPC + SGI；主循环每轮读取管道帧数上限从 64 提到 128；`--fast-unlock` 在信道允许发送后立刻停掉剩余扫描。
- **诊断报告保留每次发送的 A-MPDU 快照（[#4](https://github.com/zheznanohana/nekodrop/issues/4)）**：在每次批量发送结束、回退或收到 DELBA 时立即写入一条 `aggregate:` 快照，诊断报告的 Bring-up 表优先展示活跃期（`asking`/`agreed`）记录而不再被末尾 `idle` 覆盖。

### English
- **🚀 10x+ Transfer Speed Leap (verified on AX201 Concurrent mode)**:
  - **PC → iPhone measured at `30.8 MB/s`** (104.8 MB transferred in **3.4 s**, up **10x+** from 1–3 MB/s single-frame TX). With experimental A-MPDU enabled, Block Ack negotiation completes in **0.304 s**, reaching **63-frame** aggregates with **99.69%** ACK rate (81,451 / 81,707) at full **VHT 80 MHz 2SS MCS 9 + LDPC + SGI (866.7 Mbps)**.
  - **iPhone → PC measured at `13.5 MB/s` average (~30 MB/s peak)**, receiving the 104.8 MB installer in **8.1 s**.
- **Major fix and tuning for experimental A-MPDU TX ([#4](https://github.com/zheznanohana/nekodrop/issues/4), [#9](https://github.com/zheznanohana/nekodrop/issues/9))**:
  - Fixed the 0.1.28 regression where TX AddBA stayed stuck in `asking` (`asks 80, agreed 0`): switching to group-only filtering during `asking` caused the firmware to drop unicast ADDBA Response management frames. Promiscuous/management receive now stays open throughout `asking`, switching atomically to ForbiddenItlwm's BA listener state (AWDL BSSID + basic ACK rates + group-only filter) inside `agg_enable(true)` only after the peer agrees, and restoring immediately on teardown.
  - Fixed `handle_tx_resp` for the aggregation queue so multi-frame A-MPDU responses (`frame_count > 1`) are reclaimed solely by `IWX_BA_NOTIF` (matching Linux iwlwifi / ForbiddenItlwm), and zeroed the 2-byte alignment padding after 26-byte QoS headers.
  - More aggressive A-MPDU trigger and bounded fallback: triggers at 24 payload frames in 250 ms (down from 200 in 1 s), asks every 100 ms up to 20 asks / 5 s before cleanly falling back with a 60 s cooldown, stops applying the send gate during `asking` (and never gates management frames), calls `TXPATH_FLUSH` on fallback to avoid reordering against the single-frame queue, enables 20/40/80 MHz SGI in TLC, and honors the peer's negotiated BA window.
- **Faster sending overall (with or without A-MPDU)**: Intel `--tx-window` raised from 48 to 64; single-frame rate ladder steps up over 32-frame windows (2x faster ramp), adds VHT 80 MHz 2SS MCS 8, and enables VHT LDPC + SGI; radio main loop drains up to 128 pipe frames per tick; `--fast-unlock` cancels remaining scans as soon as transmitting is allowed.
- **Per-send A-MPDU snapshots in diagnostics ([#4](https://github.com/zheznanohana/nekodrop/issues/4))**: logs an immediate `aggregate:` snapshot at the end of every bulk send, fallback, or DELBA, and `report.ps1` prefers the last active (`asking`/`agreed`) snapshot over a trailing `idle` line.

---

## v0.1.29 (Hourly / Pre-release) — 2026-11-22

### 中文
- **内置支持 Realtek RTL8852CE（`10EC:C852`）**：和 Intel 网卡一样按 PCI ID 自动识别、自动接管，不需要开关。用的是 winawdl 的 radio（基于 raph559/devourer 的 Windows PCIe 后端），打包为 `radio\nekodrop-radio-rtl.exe`。这张卡的驱动不支持同时连 Wi-Fi，所以按需模式运行。**还没有真机数据**。
- **自动识别失败时可以手动选择网卡**：*设置 → 网卡* 会列出本机的 Intel/Realtek 网卡和可选型号（Intel AX201/9560、AX200、AX210、AX211/AX411、Realtek RTL8852CE）。手动选择只对驱动包里列出的硬件 ID 有效。
- **网卡后端模块化**：服务端按 `IRadioBackend` 启动各个网卡的 radio；适配新网卡的接口和步骤写在 [docs/ADDING-A-CARD.md](docs/ADDING-A-CARD.md)，里面也列了下一批候选网卡和各自可以移植的驱动来源。

### English
- **Realtek RTL8852CE (`10EC:C852`) built in**: recognized and taken by its PCI ID like the Intel cards, no switch. It runs winawdl's radio on raph559/devourer's Windows PCIe backend, shipped as `radio\nekodrop-radio-rtl.exe`. Its driver has no station, so it runs on demand. **No hardware data yet**.
- **Manual card choice when detection fails**: *Settings > Wi-Fi card* lists the PC's Intel/Realtek network controllers and the models (Intel AX201/9560, AX200, AX210, AX211/AX411, Realtek RTL8852CE). Only for hardware IDs the driver package lists.
- **Pluggable radio backends**: the service starts each card's radio through `IRadioBackend`; the interfaces and checklist for the next card family are in [docs/ADDING-A-CARD.md](docs/ADDING-A-CARD.md), with the candidates and the drivers they could be ported from.

---

## v0.1.28 (Hourly / Pre-release) — 2026-11-22

### 中文
- **修复：连接 Wi-Fi 认证失败后网卡固件崩溃（[#21](https://github.com/zheznanohana/nekodrop/issues/21)）**：移除 station 前没有先取消会话保护、清空它的发送队列，结果移除命令超时，固件随之崩溃（LMAC 0x125F），#21 里连续发生了 3 次。现在按 OpenBSD/itlwm 的顺序断开：取消会话保护 → drain + TXPATH_FLUSH → 移除 station → binding → MAC → PHY。
- **实验性 A-MPDU：会话期间改用 ForbiddenItlwm 的监听配置（[#4](https://github.com/zheznanohana/nekodrop/issues/4)、[#9](https://github.com/zheznanohana/nekodrop/issues/9)）**：发送命令、QoS 帧、station、队列和速率控制都已经和 ForbiddenItlwm 逐字节一致，只剩会话期间的监听 MAC 不同。现在在 Block Ack 会话期间（混杂模式关闭时）改用 AWDL BSSID、基础 ACK 速率和只收组播的过滤器，和 ForbiddenItlwm 在 Mac → iPhone 跑到 23 MB/s 时的配置一样。发现阶段不变。A-MPDU 仍默认关闭，**还没有真机数据**。

### English
- **Fix: firmware crash after a failed Wi-Fi authentication ([#21](https://github.com/zheznanohana/nekodrop/issues/21))**: the station was removed without cancelling its session protection or flushing its queue; REMOVE_STA timed out and the firmware asserted (LMAC 0x125F), three times in a row in #21. Teardown now follows OpenBSD/itlwm: cancel session protection, drain + TXPATH_FLUSH, then station, binding, MAC, PHY.
- **Experimental A-MPDU: ForbiddenItlwm's listener state during the session ([#4](https://github.com/zheznanohana/nekodrop/issues/4), [#9](https://github.com/zheznanohana/nekodrop/issues/9))**: the TX command, QoS frame, peer station, queue and rate control already matched ForbiddenItlwm byte for byte; only the listener's MAC context differed. While the Block Ack session runs (promiscuous receive off) it now carries AWDL's BSSID, the basic ACK rates and a group-only filter, as ForbiddenItlwm does where Mac -> iPhone reaches 23 MB/s. Discovery is unchanged. A-MPDU stays off by default; **no hardware data yet**.

---

## v0.1.27 (Hourly / Pre-release) — 2026-11-22

### 中文
- **修复：传输途中被切信道打断（[#9](https://github.com/zheznanohana/nekodrop/issues/9)）**：iPhone 公告别的信道后，服务会等到 10 秒没有数据再切过去，但以前最多只等 120 秒，等满就不管有没有数据直接切。#9 里一个 537 MB 的发送在信道 44 上跑得好好的（1.8 MB/s），120 秒后被切到 149，在 37.7% 处以 TLS EOF 断开。现在只要还有数据就一直等；iPhone 又报回当前信道时取消切换；同时只保留一个切换任务。
- **修复：更新时 `libcrypto-3.dll` 复制失败（[#22](https://github.com/zheznanohana/nekodrop/issues/22)）**：安装脚本结束 `nekodrop.exe` 时，它启动的 AirDrop 引擎（`python.exe`）还占着文件。现在会等服务真正停下，结束所有从安装目录运行的进程，复制失败会重试，最后失败时会说明是哪个进程占着。
- **卸载不再静默留下残留（[#22](https://github.com/zheznanohana/nekodrop/issues/22)）**：每一步的失败都会记进 `%ProgramData%\nekodrop-uninstall.log`；会删除 `nekodrop` TAP 网卡（保留 TAP 驱动）和 `%LocalAppData%\nekodrop`；服务程序缺失时改用 `restore.ps1` 归还网卡。
- 构建时会用 PowerShell 5.1 解析所有安装器脚本，语法错误会让构建失败。

### English
- **Fix: sends cut by a channel move ([#9](https://github.com/zheznanohana/nekodrop/issues/9))**: after the iPhone named another channel, the service waited for 10 s without data but gave up after 120 s and moved anyway. In #9 a 537 MB send running at 1.8 MB/s on channel 44 was moved to 149 after 120 s and died with TLS EOF at 37.7%. Now it waits as long as data flows, cancels the move when the iPhone names our channel again, and runs one mover at a time.
- **Fix: updates failing to copy `libcrypto-3.dll` ([#22](https://github.com/zheznanohana/nekodrop/issues/22))**: the setup killed `nekodrop.exe` but not the AirDrop engine (`python.exe`) it starts, which kept the file open. Now it waits for the service to stop, stops everything running from the install folder, retries the copy and names what still holds it.
- **Uninstall no longer fails silently ([#22](https://github.com/zheznanohana/nekodrop/issues/22))**: each failed step goes to `%ProgramData%\nekodrop-uninstall.log`; it removes the `nekodrop` TAP adapter (not the TAP driver) and `%LocalAppData%\nekodrop`, and gives the card back with `restore.ps1` when the service exe is missing.
- The build parses every installer script under PowerShell 5.1 and fails on a syntax error.

---

## v0.1.26 (Hourly / Pre-release) — 2026-11-22

本版来自「nekodrop 自主进化」第 6 轮：Gemini 提案 → Claude 实现 → Codex QA 通过，风险等级 EXPERIMENTAL。 / From self-evolution round 6: proposal by Gemini, implementation by Claude, Codex QA passed, risk EXPERIMENTAL.

### 中文
- **新的实验性开关「更快解锁被动 5 GHz 信道」（默认关闭，[#11](https://github.com/zheznanohana/nekodrop/issues/11)）**：网卡不接受国家码时（#11 的 AX210 + TW），5 GHz AirDrop 信道一开始是被动的，在听到 iPhone 或附近路由器之前电脑一帧都不发，#11 里每次重启要等约 60 秒。打开后会在 1.5、12、30 秒各扫一次 11 个常用信道（原来是 10 秒扫一次全部信道），让网卡按自己的规则从附近路由器学到国家码。被拒绝的国家码会在 iPhone 报出同一国家时再问一次。不会在被动信道上强行发射。关闭时扫描时机和以前完全一样。**还没有真机数据**，有用户证明没问题后会改成始终打开。
- **发送统计改正**：`tx: N submitted` 只统计 AirDrop 的帧，发给路由器的帧移到 `wifi:` 那一行。以前在「同时联网」模式下 submitted 比 done 多出一大截，看上去像丢包，其实不是。
- **发现耗时诊断**：radio 日志新增「第一次收到 AWDL 帧 / MIF / 发给本机的帧用了多少秒」，诊断报告里有对应的时间表（[#4](https://github.com/zheznanohana/nekodrop/issues/4)、[#11](https://github.com/zheznanohana/nekodrop/issues/11)）。
- 诊断报告不再把「更快发送」显示成关闭（0.1.25 起它始终打开）。

### English
- **New experimental switch "Faster unlock of a passive 5 GHz channel" (off by default, [#11](https://github.com/zheznanohana/nekodrop/issues/11))**: where the card refuses the country (#11: AX210, TW), the 5 GHz AirDrop channel starts passive and the PC sends nothing until it hears an iPhone or a router; #11 waited ~60 s after each restart. With the switch on, the radio scans the eleven common channels at 1.5, 12 and 30 s (instead of all channels once at 10 s) so the card learns the country from nearby routers by its own rules, and asks again for a refused country when an iPhone names it. It never transmits on a passive channel. Off, the scan timing is exactly as before. **No hardware data yet**; it becomes always-on once users confirm it causes no problems.
- **TX counters fixed**: `tx: N submitted` counts AirDrop frames only; frames to the access point moved to the `wifi:` line. Under Concurrent the gap between submitted and done looked like loss and was not.
- **Discovery timing**: the radio logs how many seconds until the first AWDL frame, MIF and frame addressed to us, with a timing table in the diagnostic report ([#4](https://github.com/zheznanohana/nekodrop/issues/4), [#11](https://github.com/zheznanohana/nekodrop/issues/11)).
- The diagnostic report no longer shows faster sending as off (it is always on since 0.1.25).

---

## v0.1.25 (Hourly / Pre-release) — 2026-11-22

### 中文
- **「更快发送到 iPhone」改为始终打开，设置里的开关已删除**：同时在途的 AWDL 帧从 8 个提高到 48 个。这个开关从 0.1.9 起就有，至今没有任何网卡报告它让情况变差：AX211 上 537 MB 以 3.4 MB/s 完整传完、没有放弃的帧（[#9](https://github.com/zheznanohana/nekodrop/issues/9)），AX210 略快（[#14](https://github.com/zheznanohana/nekodrop/issues/14)），AX200 速度不变（[#4](https://github.com/zheznanohana/nekodrop/issues/4)）。之前没开过的用户升级后就会用上它。
- 「聚合发送（A-MPDU）」仍有问题（固件只发单帧），保留开关，默认关闭。

### English
- **"Faster sending to iPhone" is always on and its switch is gone**: up to 48 AWDL frames in flight instead of 8. It was a switch since 0.1.9 and no card reported it making things worse: AX211 sent 537 MB at 3.4 MB/s with no frames given up ([#9](https://github.com/zheznanohana/nekodrop/issues/9)), AX210 a little faster ([#14](https://github.com/zheznanohana/nekodrop/issues/14)), AX200 the same speed ([#4](https://github.com/zheznanohana/nekodrop/issues/4)). Users who never turned it on get it after updating.
- Aggregated sending (A-MPDU) still has problems (the firmware sends single frames only), so it keeps its switch, off by default.

---

## v0.1.24 (Hourly / Pre-release) — 2026-11-22

### 中文
- **修复：开启实验性 A-MPDU 后找不到 iPhone（0.1.22 起的回归，[#4](https://github.com/zheznanohana/nekodrop/issues/4)）**：0.1.22 在 A-MPDU 模式下把监听的 BSSID 改成了 AWDL BSSID 并加了 ACK 速率，0.1.23 又在会话期间把接收过滤收窄到只收组播。AX200 实测 0.1.23 开 A-MPDU 后 3 分半钟都没发现设备（PSF 计数停住、`0 addressed to us`），而 0.1.20 同样开着 A-MPDU 还能发现。现在 MAC 上下文恢复到 0.1.20 的样子。默认路径（A-MPDU 关闭）从没用过这两处改动，不受影响。
- **修复：「按需」模式下在 nekodrop 里连接 Wi-Fi 会白白重启无线（[#11](https://github.com/zheznanohana/nekodrop/issues/11)）**：只有「同时联网和 AirDrop」模式会在 AirDrop 旁边连 Wi-Fi。以前在其他模式下点连接，服务会重启 radio 但什么也连不上，每点一次 AirDrop 发现就从头开始。现在会直接提示需要切换模式。
- **设置窗口标题显示版本号**（[#11](https://github.com/zheznanohana/nekodrop/issues/11)）。
- 另外包含 0.1.23 之后合入的：AirDrop 引擎发送优化（64 KiB DVZip 块、自适应不压缩直传、2 MiB 套接字缓冲、`TCP_NODELAY`），安装器按厂商识别网卡、`restore.ps1` 不再假设 Intel。

### English
- **Fix: no devices found with experimental A-MPDU on (regression since 0.1.22, [#4](https://github.com/zheznanohana/nekodrop/issues/4))**: 0.1.22 gave the A-MPDU listener AWDL's BSSID and ACK rates, and 0.1.23 narrowed its receive filter to group frames during a session. On an AX200, 0.1.23 found nothing for 3.5 minutes with A-MPDU on (PSF count frozen, `0 addressed to us`) while 0.1.20 still found the iPhone. The MAC context is back to 0.1.20's. The default path (A-MPDU off) never used either change.
- **Fix: joining Wi-Fi in nekodrop outside Concurrent mode restarted the radio for nothing ([#11](https://github.com/zheznanohana/nekodrop/issues/11))**: only "Wi-Fi and AirDrop together" runs Wi-Fi beside AirDrop. In the other modes, choosing a network restarted the radio and joined nothing, resetting discovery each time. The Wi-Fi window now says which mode is needed.
- **The settings window title shows the version** ([#11](https://github.com/zheznanohana/nekodrop/issues/11)).
- Also includes what landed after 0.1.23: AirDrop engine send tuning (64 KiB DVZip chunks with an adaptive stored bypass, 2 MiB socket buffers, `TCP_NODELAY`), vendor-aware card classification in the installer and a vendor-agnostic `restore.ps1`.

---

## v0.1.23 (Hourly / Pre-release) — 2026-11-22

### 中文
- **底层传输提速（Intel 实验性 A-MPDU TX + 全网卡通用 Named Pipe 批处理）**：
  - 修复 `IwxDevice::transmit_agg()` 每帧同步敲门铃的问题：改为批量入队（`kick = false`）+ 整批单次 `kick_agg()`，消除每帧 20–40 µs 的同步 UMDF IOCTL 开销（避免饿死固件 SCD 聚合调度器）。
  - `agg_setup()` 补充 TLC `LDPC` 与双天线 `STBC` 标志（VHT 80 MHz MCS 9 必需），对齐上游 `ForbiddenItlwm`。
  - 开启 `--aggregate` 并关闭混杂模式时将监听过滤掩码严格收缩为 `IWX_MAC_FILTER_ACCEPT_GRP`，避免干扰硬件 Block Ack 记账（默认非聚合路径 100% 不变）。
  - 聚合队列在途上限提升至 `min(128, ring - 16)`（22000 族 128 帧 / AX210 族 112 帧），并在收到对端 DELBA 时先发 `IWX_TXPATH_FLUSH` 冲刷 `sta_id=3` 防止 SSN 错位。
  - `PipeServer` 新增 RX 帧批量合并写入（`queue_send` / `flush_send`，单批达 32 KiB 或每轮 `dev.poll()` 结束统一一次 `WriteFile`），并将管道缓冲扩至 256 KiB，大幅降低高吞吐下的系统调用开销（适用于所有网卡与模式）。
- **多厂商驱动层基础（`driver/regproxy`）**：
  - `regproxy.c` 升级为自动选择**最大的** Memory BAR（≥ 8 KiB），使单一驱动原生兼容 Intel（BAR0 8 KiB）、Realtek RTL8852CE/BE（BAR2 1 MiB）与 MediaTek MT7921/MT7922（BAR0 1 MiB），Intel 行为完全不变。
- **文档与兼容矩阵**：
  - 新增本更新日志 `CHANGELOG.md`，以及独立的中英双语跨品牌网卡兼容性文档 [`docs/COMPATIBILITY.zh-CN.md`](docs/COMPATIBILITY.zh-CN.md) / [`docs/COMPATIBILITY.md`](docs/COMPATIBILITY.md)。

### English
- **Radio throughput improvements (Intel experimental A-MPDU TX + universal Named Pipe RX batching)**:
  - Batched A-MPDU doorbells (`transmit_agg(..., kick=false)` + one `kick_agg()` per batch), removing synchronous per-frame UMDF IOCTL overhead that could starve the firmware's SCD aggregator.
  - Enabled TLC `LDPC` (required for VHT 80 MHz MCS 9) and two-chain `STBC` flags in `agg_setup()`, matching upstream `ForbiddenItlwm`.
  - Narrowed non-promiscuous listener `filter_flags` to `IWX_MAC_FILTER_ACCEPT_GRP` when `--aggregate` is active (default non-aggregate path is 100% untouched).
  - Raised A-MPDU in-flight cap to `min(128, ring - 16)` and added `IWX_TXPATH_FLUSH` (`agg_flush()`) on DELBA before renegotiating to prevent SSN desync.
  - Added batched RX pipe writes (`PipeServer::queue_send` / `flush_send`, 32 KiB auto-flush + post-`dev.poll()` flush) and raised the Named Pipe buffer to 256 KiB for all cards and modes.
- **Multi-vendor register proxy (`driver/regproxy`)**:
  - Updated `regproxy.c` to select the largest memory BAR (≥ 8 KiB), supporting Intel (8 KiB BAR0), Realtek RTL8852CE/BE (1 MiB BAR2), and MediaTek MT7921/MT7922 (1 MiB BAR0) with zero change on Intel hardware.
- **Documentation**:
  - Added `CHANGELOG.md` and standalone multi-vendor compatibility matrices [`docs/COMPATIBILITY.md`](docs/COMPATIBILITY.md) / [`docs/COMPATIBILITY.zh-CN.md`](docs/COMPATIBILITY.zh-CN.md).

---

## v0.1.22 (Stable / 首个稳定版) — 2026-11-22

> SHA-256: `5d7545d61b8c546828bba2ad4fe13bd101cacfeaa7cf9b3853cf004eac9e77cf`

### 中文
- **客户端 UI（#11）**：修复 Windows 深色模式下主窗口与发送窗口附近设备名黑字看不清；修复对端 `model` 为空时 iPad / Mac 仍显示手机图标。
- **实验性 A-MPDU 发送（#4）**：开启 `--aggregate` 时为监听 MAC 设置 AWDL BSSID 与基础 ACK 速率；收紧 TLC 高 MCS 掩码；新增聚合单帧状态诊断日志及无 Block Ack 自动回退普通单帧队列保护（`iwx_selftest` 覆盖）。
- **模块化多网卡架构**：新增 `iwxradio/src/radio_backend.h` 后端能力契约与编译期校验，移除 `KernelDevice` 的 Intel 空桩，新增 `radio_backend_test.h` 离线测试。

### English
- **Client UI (#11)**: Fixed black device names in Windows dark mode in Main/Send windows; fixed iPad/Mac icon fallback when `model` is null.
- **Experimental A-MPDU sending (#4)**: Set AWDL BSSID and basic ACK rates on the `--aggregate` listener MAC; restricted TLC to high MCS; added per-single status/rate logging and automatic no-Block-Ack fallback (`iwx_selftest`).
- **Modular radio HAL**: Introduced `iwxradio/src/radio_backend.h` capability contract + compile-time checks, removed Intel stubs from `KernelDevice`, added `radio_backend_test.h`.

---

## v0.1.21 — 2026-11-22

> SHA-256: `58c72b9a0fe73dbe481edfbfbdf4a6a6b7ddbe1e49436cbec6e83801bdb1cd41`

- 新增 `app/service/CardCatalog.cs` 统一网卡档案与能力抽象，解耦 `Card.cs` / `Supervisor.cs` 的 Intel 硬编码，并将 `NekoDropService.exe --selftest` 接入每次 CI 构建。 / Introduced `CardCatalog.cs` multi-vendor adapter profiles & capability abstractions, decoupling `Card.cs` and `Supervisor.cs`, wired `NekoDropService.exe --selftest` into CI.

---

## v0.1.20 — 2026-11-22

> SHA-256: `16a19a5dd1790e7ef35601bb77fb4b6ff21caece31bc44c00e2ccbb5163c2e25`

- 修复 `#4` 代理环境下检查更新触发 GitHub API HTTP 403 限流（新增本地 `ETag` / `304` 缓存、15s 超时、`releases.atom` 回退及设置页「打开下载页」按钮）。 / Fixed #4 update check HTTP 403 rate-limit behind proxies (local `ETag` cache, 15s timeout, `releases.atom` fallback, Open Releases button).
- `installer/report.ps1` 新增全品牌无线网卡识别分类与 `-SelfTest`，新增 `docs/HARDWARE.md` 多网卡架构文档。 / Added multi-vendor Wi-Fi classification & `-SelfTest` to `installer/report.ps1`, plus `docs/HARDWARE.md`.

---

## v0.1.19 — 2026-11-22

> SHA-256: `6bba6037bb649b57c11aa3edeec5614a04864fbf798d3b28e647f3325ab12f4f`（已在 #11 AX210 真机验证）

- 修复 `#11`：`nekodrop` TAP 网卡跃点由 `75` 提升至 `500`，不再抢占笔记本有线以太网默认路由；修复被动信道 30 秒误判重启循环。 / Fixed #11: raised TAP metric `75 → 500` so Ethernet keeps routing priority; fixed 30s passive-channel bounce loop (hardware-verified on AX210).

---

## v0.1.18 — 2026-11-21

> SHA-256: `3c02105f7b4f7d3607e19cc46b9e217e0d08a4643f35852f8c7a3e7f3a1f58d1`（冷启动已在 #4 AX200 真机验证）

- 修复 `#4` 冷启动卡住 6 分钟问题（冷启动 `radio ready` 实测降至 2.1 秒）；修复 `#20` Win10 残留幽灵 `Not Present` TAP 适配器；确认 `#18` Win10 22H2 双向可用。 / Fixed #4 6-minute cold-boot stall (verified 2.1s on AX200); fixed #20 Win10 phantom TAP adapter; confirmed #18 Win10 22H2 working.

---

## v0.1.0 – v0.1.17 (2026-11-17 – 2026-11-21)

- 初始发布与早期实机验证里程碑：Intel AX201 / AX200 / AX210 / AX211 双向 AirDrop + Wi-Fi 共存、Windows 10 UMDF 2.31 兼容（#3/#12/#18）、AX210 族 PNVM DMA 预留与 `nic_config` 修复（#2/#7/#8）、128 项 TX 环与自动扩展 AWE 池（#11）、一键诊断报告 `report.ps1`（v0.1.7）、实验性高速发送 `--tx-window 48`（#9 实测提速 +41%）与实验性 A-MPDU 发送初版（v0.1.15）。
