// SPDX-License-Identifier: GPL-2.0-only
/*
 * iwx_radio: the radio daemon for Intel AX201-class cards.
 *
 * It speaks winawdl's radio link (radio_link.h) on \\.\pipe\winawdl-radio,
 * so winawdl's AWDL daemon (awdld, OWL on Windows), its AirDrop engine and its
 * app run on top unchanged; only the Realtek radio (devourer) is replaced by
 * the user-mode Intel driver in iwx.cpp. Built as winawdl_radio.exe it drops
 * into winawdl's layout.
 *
 * Usage: winawdl_radio <channel> [--width 20|40|80] [--country XX]
 *          [--mac-type listener|ibss|sta] [--firmware DIR]
 *          [--data-rate 6|12|24|36|48|54|MCS0..MCS15] [--verbose]
 *          [--tx-window N] [--aggregate] [--fast-unlock] [--coex-plan] [--family qu|ax200|ax210|so|be200]
 *          [--bt-coex 1|2|3] [--sta-yield] [--sta-yield-short] [--bz-block-ack]
 * winawdl's own options (--retries, --capture, --no-block-ack,
 * --no-aggregate, --no-quick-submit) are accepted and ignored.
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <timeapi.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "awdl_policy.h"
#include "coex_plan.h"
#include "sta_yield.h"
#include "iwx_input.h"
#include "awdl_schedule.h"
#include "iwx.h"
#include "wifi_scan_policy.h"
#include "wifi_sta.h"
#include "pipe_server.h"
#include "radio_backend.h"

#include <optional>
#include "radio_link.h"

/* allow_peer_channel: NEKODROP_PIN_CHANNEL=<n> keeps the service on channel n
 * even when a peer advertises a different channel sequence.  A macOS peer
 * publishes its station channel (often 5 GHz) in the sequence while its AWDL
 * listener stays on the coexist channel, so following the sequence blindly
 * moves the radio away from the only channel that peer can actually hear. */
static bool allow_peer_channel(unsigned channel) {
  static const unsigned pin = [] {
    const char *value = std::getenv("NEKODROP_PIN_CHANNEL");
    const int parsed = value ? std::atoi(value) : 0;
    return parsed > 0 ? static_cast<unsigned>(parsed) : 0u;
  }();
  return pin == 0 || pin == channel;
}

namespace {

std::atomic<bool> g_stop{false};

bool stopping() { return g_stop.load(); }

BOOL WINAPI on_console(DWORD) {
  g_stop = true;
  return TRUE;
}

void log_line(const std::string &line) {
  SYSTEMTIME t;
  GetLocalTime(&t);
  std::fprintf(stderr, "%02u:%02u:%02u.%03u radio: %s\n", t.wHour, t.wMinute, t.wSecond,
               t.wMilliseconds, line.c_str());
  std::fflush(stderr);
}

struct Options {
  uint8_t channel = 0;
  unsigned width = 0; /* 0: 80 on 5 GHz, 20 on 2.4 GHz, as winawdl */
  RadioOpenOptions dev; /* any backend's open() takes these */
  TxRate data_rate{TxRate::Legacy, 48, 0}; /* 24 Mb/s */
  bool fixed_rate = false;  /* --data-rate given: no rate ladder */
  bool no_block_ack = false; /* decline every peer's receive Block Ack */
  /* --bz-block-ack: accept receive Block Ack on Bz cards (declined by default). */
  bool bz_block_ack = false;
  std::string sta_config; /* --sta-config: join this network beside AWDL */
  /* Test mode: serve the pipe without touching the card, and report what the
   * client sends. Checks the radio link against awdld with no hardware. */
  bool no_card = false;
  /* --pcap FILE: every received frame, with radiotap, for Wireshark. */
  std::string pcap;
  /* --tx-window N (experimental "faster sending"): AWDL unicast frames kept in
   * flight, 8 by default; above 8 the doorbell is also rung once per batch. */
  unsigned tx_window = 8;
  /* --aggregate (experimental "A-MPDU sending"): Block Ack and firmware
   * aggregation to the iPhone, with ForbiddenItlwm's peer-schedule pause. */
  bool aggregate = false;
  /* --he80 (experimental "high-throughput mode"): Wi-Fi 6 HE80 TX TLC +
   * 8 KiB RX DMA buffers + ADDBA RX A-MSDU negotiation. */
  bool he80 = false;
  /* --fast-unlock (experimental "fast passive-channel unlock", #11): on a
   * passive 5 GHz AWDL channel, discovery scans at 1.5, 12 and 30 s over the
   * non-DFS channels instead of the one full scan at 10 s, and the country
   * the firmware really holds as the starting point (radio_backend.h). Off:
   * the radio behaves exactly as before. */
  bool fast_unlock = false;
  /* --coex-plan (experimental, ForbiddenItlwm PR #30): with the station on
   * another 5 GHz channel than AWDL, name the router in some of our 16
   * entries, stay silent and hold aggregate sending in them (coex_plan.h). */
  bool coex_plan = false;
  /* --sta-yield: pause the station link during AWDL transfers (sta_yield.h).
   * On by default: with the station on another channel the firmware keeps
   * leaving the AWDL channel and the iPhone's unicast frames are lost, which
   * drops a transfer from 3 MB/s to KB/s (hardware, AX203, 2026-11-27).
   * --no-sta-yield turns it off. */
  bool sta_yield = true; /* LINK_CONFIG or PM yield on supported cards */
  /* A pause lasts until AWDL is idle for 30 s (at most 120 s between visits
   * to the access point), so it covers a whole AirDrop session: ask, the
   * user's accept, upload. --sta-yield-short: 5 s idle, 20 s pauses. */
  bool sta_yield_hold = false; /* review of #95: short pauses by default, --sta-yield-hold for long */
};

bool parse_rate(const std::string &s, TxRate &rate) {
  if (s.size() > 3 && (s[0] == 'M' || s[0] == 'm') && (s[1] == 'C' || s[1] == 'c')) {
    rate.kind = TxRate::Ht;
    rate.mcs = static_cast<unsigned>(std::atoi(s.c_str() + 3));
    return rate.mcs <= 15;
  }
  const double mbps = std::atof(s.c_str());
  if (mbps <= 0) return false; /* "auto", "client": keep the default */
  rate.kind = TxRate::Legacy;
  rate.mbps_x2 = static_cast<unsigned>(mbps * 2 + 0.5);
  return true;
}

std::string exe_dir() {
  char path[MAX_PATH] = {};
  GetModuleFileNameA(nullptr, path, MAX_PATH);
  std::string s = path;
  const size_t slash = s.find_last_of("\\/");
  return slash == std::string::npos ? "." : s.substr(0, slash);
}

bool parse_options(int argc, char **argv, Options &o) {
  o.dev.firmware_dir = exe_dir() + "\\firmware";
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    const auto value = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--width") o.width = static_cast<unsigned>(std::atoi(value().c_str()));
    else if (a == "--country") o.dev.country = value();
    else if (a == "--firmware") o.dev.firmware_dir = value();
    else if (a == "--mac-type") {
      const std::string t = value();
      if (t == "listener") o.dev.mac_type = RadioMacType::Listener;
      else if (t == "ibss") o.dev.mac_type = RadioMacType::Ibss;
      else if (t == "sta") o.dev.mac_type = RadioMacType::Sta;
      else return false;
    } else if (a == "--data-rate") o.fixed_rate = parse_rate(value(), o.data_rate);
    else if (a == "--verbose") o.dev.verbose = true;
    else if (a == "--no-card") o.no_card = true;
    else if (a == "--pcap") o.pcap = value();
    else if (a == "--sta-config") o.sta_config = value();
    else if (a == "--retries" || a == "--capture") value();
    else if (a == "--no-block-ack") o.no_block_ack = true;
    else if (a == "--bz-block-ack") o.bz_block_ack = true;
    else if (a == "--aggregate") o.aggregate = o.dev.aggregate = true;
    else if (a == "--he80") o.he80 = o.dev.he80 = true;
    else if (a == "--fast-unlock") o.fast_unlock = true;
    else if (a == "--coex-plan") o.coex_plan = true;
    else if (a == "--no-sta-yield") o.sta_yield = false;
    else if (a == "--sta-yield") o.sta_yield = true;
    else if (a == "--sta-yield-short") o.sta_yield_hold = false;
    else if (a == "--sta-yield-hold") o.sta_yield_hold = true;
    else if (a == "--family") {
      o.dev.family_device = cards::family_device(value());
      if (!o.dev.family_device) return false;
    }
    else if (a == "--tx-window") {
      const int n = std::atoi(value().c_str());
      if (n < 1 || n > 64) return false;
      o.tx_window = static_cast<unsigned>(n);
    }
    else if (a == "--bt-coex") {
      const int n = std::atoi(value().c_str());
      if (n < 1 || n > 3) return false;
      o.dev.bt_coex = static_cast<uint32_t>(n);
    }
    else if (a == "--no-aggregate" || a == "--no-quick-submit") {}
    else if (!a.empty() && std::isdigit(static_cast<unsigned char>(a[0])) && !o.channel)
      o.channel = static_cast<uint8_t>(std::atoi(a.c_str()));
    else return false;
  }
  if (!o.channel) return false;
  if (!o.width) o.width = o.channel <= 14 ? 20 : 80;
  if (o.width != 20 && o.width != 40 && o.width != 80) return false;
  if (o.dev.country.size() != 2) return false;
  for (auto &c : o.dev.country) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return true;
}

/* The fields of a radiotap header this daemon reads: total length, the rate
 * and the MCS index if given. Walks only the standard fields up to MCS. */
/* A pcap file of 802.11 frames with radiotap headers (link type 127). */
class PcapWriter {
public:
  bool open(const std::string &path) {
    _f = std::fopen(path.c_str(), "wb");
    if (!_f) return false;
    const uint32_t magic = 0xa1b2c3d4, snap = 65535, link = 127;
    const uint16_t major = 2, minor = 4;
    const int32_t zone = 0;
    const uint32_t sigfigs = 0;
    std::fwrite(&magic, 4, 1, _f);
    std::fwrite(&major, 2, 1, _f);
    std::fwrite(&minor, 2, 1, _f);
    std::fwrite(&zone, 4, 1, _f);
    std::fwrite(&sigfigs, 4, 1, _f);
    std::fwrite(&snap, 4, 1, _f);
    std::fwrite(&link, 4, 1, _f);
    return true;
  }
  void write(const uint8_t *radiotap, size_t rlen, const uint8_t *frame, size_t flen) {
    if (!_f) return;
    FILETIME ft;
    GetSystemTimePreciseAsFileTime(&ft);
    const uint64_t t = ((uint64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime) / 10 - 11644473600000000ull;
    const uint32_t hdr[4] = {static_cast<uint32_t>(t / 1000000), static_cast<uint32_t>(t % 1000000),
                             static_cast<uint32_t>(rlen + flen), static_cast<uint32_t>(rlen + flen)};
    std::fwrite(hdr, sizeof(hdr), 1, _f);
    std::fwrite(radiotap, 1, rlen, _f);
    std::fwrite(frame, 1, flen, _f);
    if (++_n % 64 == 0) std::fflush(_f);
  }
  ~PcapWriter() {
    if (_f) std::fclose(_f);
  }

private:
  FILE *_f = nullptr;
  uint64_t _n = 0;
};

struct RadiotapInfo {
  size_t length = 0;
  bool has_rate = false, has_mcs = false;
  unsigned rate_x2 = 0, mcs = 0;
};

bool parse_radiotap(const uint8_t *p, size_t len, RadiotapInfo &info) {
  if (len < 8 || p[0] != 0) return false;
  info.length = p[2] | size_t(p[3]) << 8;
  if (info.length < 8 || info.length > len) return false;
  uint32_t present;
  std::memcpy(&present, p + 4, 4);
  size_t off = 8;
  uint32_t word = present;
  while (word & 0x80000000u) { /* extended bitmaps: skip them */
    if (off + 4 > info.length) return false;
    std::memcpy(&word, p + off, 4);
    off += 4;
  }
  static const struct { uint8_t align, size; } fields[] = {
      {8, 8}, {1, 1}, {1, 1}, {2, 4}, {2, 2}, {1, 1}, {1, 1}, {2, 2}, {2, 2}, {2, 2},
      {1, 1}, {1, 1}, {1, 1}, {1, 1}, {2, 2}, {2, 2}, {1, 1}, {1, 1}, {4, 8}, {1, 3}};
  for (unsigned bit = 0; bit < 20; bit++) {
    if (!(present & (1u << bit))) continue;
    off = (off + fields[bit].align - 1) & ~size_t(fields[bit].align - 1);
    if (off + fields[bit].size > info.length) return true;
    if (bit == 2) {
      info.has_rate = true;
      info.rate_x2 = p[off];
    } else if (bit == 19) {
      info.has_mcs = (p[off] & 0x02) != 0; /* MCS index known */
      info.mcs = p[off + 2];
    }
    off += fields[bit].size;
  }
  return true;
}

constexpr uint16_t kStaEthernet = 0x100; /* inbox: a frame from the TAP adapter */
constexpr uint16_t kScanRequest = 0x101; /* inbox: "scan" on stdin (the service's Wi-Fi list) */
constexpr uint16_t kRejoinRequest = 0x102; /* inbox: "rejoin" on stdin (the service's gateway probe failed) */

/* Networks heard in beacons and probe responses, for the client's Wi-Fi list. */
struct BssSeen {
  std::string ssid;
  uint8_t channel = 0;
  int8_t dbm = -127;
  std::string security; /* open, wep, wpa2-psk, wpa3-sae, wpa2/3-psk, owe, 802.1x */
  uint64_t seen_ms = 0;
};

std::string bss_security(const uint8_t *ies, size_t len, uint16_t capability) {
  bool psk = false, sae = false, dot1x = false, rsn = false, owe = false;
  for (size_t i = 0; i + 2 <= len;) {
    const uint8_t id = ies[i], n = ies[i + 1];
    if (i + 2 + n > len) break;
    if (id == 48 && n >= 8) {
      rsn = true;
      const uint8_t *r = ies + i + 2;
      size_t o = 2 + 4;
      const unsigned pc = r[o] | r[o + 1] << 8;
      o += 2 + 4u * pc;
      if (o + 2 <= n) {
        const unsigned ac = r[o] | r[o + 1] << 8;
        o += 2;
        for (unsigned k = 0; k < ac && o + 4 <= n; k++, o += 4) {
          if (r[o] != 0x00 || r[o + 1] != 0x0f || r[o + 2] != 0xac) continue;
          if (r[o + 3] == 2 || r[o + 3] == 6) psk = true;
          else if (r[o + 3] == 8) sae = true;
          else if (r[o + 3] == 18) owe = true;
          else if (r[o + 3] == 1 || r[o + 3] == 5) dot1x = true;
        }
      }
    }
    i += 2 + n;
  }
  if (rsn) {
    if (psk && sae) return "wpa2/3-psk";
    if (sae) return "wpa3-sae";
    if (psk) return "wpa2-psk";
    if (dot1x) return "802.1x";
    if (owe) return "owe";
    return "rsn";
  }
  return (capability & 0x0010) ? "wep" : "open";
}

const uint8_t kScanChannels[] = {1,   2,   3,   4,   5,   6,   7,   8,   9,   10,  11,  12,  13,
                                 36,  40,  44,  48,  52,  56,  60,  64,  100, 104, 108, 112, 116,
                                 120, 124, 128, 132, 136, 140, 144, 149, 153, 157, 161, 165};

struct Request {
  uint16_t type;
  std::vector<uint8_t> payload;
};

class Mailbox {
public:
  Mailbox() : _wake(CreateEventA(nullptr, FALSE, FALSE, nullptr)) {}
  ~Mailbox() {
    if (_wake) CloseHandle(_wake);
  }
  Mailbox(const Mailbox &) = delete;
  Mailbox &operator=(const Mailbox &) = delete;

  void push(Request r) {
    {
      std::lock_guard<std::mutex> l(_m);
      _q.push_back(std::move(r));
    }
    if (_wake) SetEvent(_wake);
  }
  bool pop(Request &r) {
    std::lock_guard<std::mutex> l(_m);
    if (_q.empty()) return false;
    r = std::move(_q.front());
    _q.pop_front();
    return true;
  }
  size_t size() {
    std::lock_guard<std::mutex> l(_m);
    return _q.size();
  }
  HANDLE wake_event() const { return _wake; }

private:
  std::mutex _m;
  std::deque<Request> _q;
  HANDLE _wake = nullptr;
};

} // namespace

int main(int argc, char **argv) {
  Options opt;
  if (!parse_options(argc, argv, opt)) {
    std::fprintf(stderr,
                 "usage: %s <channel> [--width 20|40|80] [--country XX]\n"
                 "          [--mac-type listener|ibss|sta] [--firmware DIR]\n"
                 "          [--data-rate 6|12|24|36|48|54|MCS0..MCS15] [--verbose]\n",
                 argv[0]);
    return 2;
  }
  SetConsoleCtrlHandler(on_console, TRUE);
  timeBeginPeriod(1);

  PipeServer pipe(RADIO_LINK_PIPE_NAME, stopping);
  if (!pipe.valid()) {
    log_line("cannot create " + std::string(RADIO_LINK_PIPE_NAME) + " (error " +
             std::to_string(GetLastError()) + "): is another radio running?");
    return 1;
  }

  Mailbox inbox;
  iwx_listener::InitialAddress initial_address;
  std::atomic<bool> ready{false}, failed{false};
  std::atomic<bool> client_connected{false};
  uint8_t bssid_filter[6] = {};
  std::atomic<bool> have_filter{false};
  std::mutex filter_mutex;

  /* The device thread owns the card: bring-up, receive polling, sending. */
  /* The service asks for Wi-Fi scans on stdin. */
  std::thread stdin_thread([&] {
    char line[128];
    while (!stopping() && std::fgets(line, sizeof(line), stdin)) {
      if (std::strncmp(line, "quit", 4) == 0) {
        /* Let the device thread run dev.stop(): IwxDevice::stop() resets the
         * firmware and DMA. Killing the process skips it and can leave the
         * card in a degraded AWDL state after Windows takes it back. */
        g_stop = true;
        break;
      }
      if (std::strncmp(line, "rejoin", 6) == 0) {
        inbox.push({kRejoinRequest, {}});
        continue;
      }
      if (std::strncmp(line, "scan", 4) != 0) continue;
      /* "scan" or "scan <SSID in hex>" (a directed scan, for hidden networks) */
      std::vector<uint8_t> ssid;
      for (const char *h = line + 4; *h == ' ' || std::isxdigit(static_cast<unsigned char>(*h));) {
        if (*h == ' ') { h++; continue; }
        if (!std::isxdigit(static_cast<unsigned char>(h[1]))) break;
        char b[3] = {h[0], h[1], 0};
        if (ssid.size() < 32) ssid.push_back(static_cast<uint8_t>(std::strtoul(b, nullptr, 16)));
        h += 2;
      }
      inbox.push({kScanRequest, ssid});
    }
  });
  stdin_thread.detach();

  std::thread device_thread([&] {
    if (opt.no_card) {
      ready = true;
      log_line("test mode: no card; counting what the client sends");
      uint64_t tx = 0, action = 0, data = 0, other = 0, last = GetTickCount64();
      Request req;
      while (!stopping()) {
        while (inbox.pop(req)) {
          if (req.type == RADIO_LINK_TX) {
            RadiotapInfo rt;
            if (!parse_radiotap(req.payload.data(), req.payload.size(), rt)) {
              log_line("TX with a malformed radiotap header");
              continue;
            }
            const uint8_t fc = req.payload.size() > rt.length ? req.payload[rt.length] : 0;
            tx++;
            if (fc == 0xd0) action++;
            else if ((fc & 0x0c) == 0x08) data++;
            else other++;
          } else if (req.payload.size() == 6) {
            char b[64];
            std::snprintf(b, sizeof(b), "%s %02x:%02x:%02x:%02x:%02x:%02x",
                          req.type == RADIO_LINK_SET_ADDRESS ? "address" : "bssid filter",
                          req.payload[0], req.payload[1], req.payload[2], req.payload[3],
                          req.payload[4], req.payload[5]);
            log_line(b);
          } else if (req.type == RADIO_LINK_SET_CHANNEL && req.payload.size() == 1) {
            log_line("channel " + std::to_string(req.payload[0]));
          }
        }
        if (GetTickCount64() - last >= 2000) {
          last = GetTickCount64();
          log_line("client sent " + std::to_string(tx) + " frames: " + std::to_string(action) +
                   " action, " + std::to_string(data) + " data, " + std::to_string(other) +
                   " other");
        }
        Sleep(5);
      }
      return;
    }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    /* Run the AWDL engine on the user-mode Intel hardware backend. */
    const auto run = [&](auto &dev) {
    /* What this backend can do (radio_backend.h), instead of asking whether
     * it is IwxDevice: every call outside the core listener sits under
     * `if constexpr` on its capability, so a backend implements only what it
     * declares (no stubs). Nested lambdas read Dev::kCapabilities directly. */
    using Dev = std::decay_t<decltype(dev)>;
    constexpr RadioCapabilities caps = Dev::kCapabilities;
    static_assert(radio::check_backend_contract<Dev>(), "radio backend contract");
    std::string error;
    if (!dev.open(opt.dev, error)) {
      log_line("bring-up failed: " + error);
      failed = true;
      g_stop = true;
      return;
    }
    /* One informational line for reports; it matches no pattern report.ps1
     * or Supervisor.cs reacts to (iwx_selftest checks the wording). */
    log_line(radio::format_capabilities_summary(caps));
    /* The station drives the backend through StaDevice (sta_device.h); the
     * wrapper is only named, never built, for a backend without a station. */
    using StaDev = std::conditional_t<caps.supports_station, StaDeviceOf<Dev>, int>;
    std::optional<StaDev> sta_dev;
    std::unique_ptr<WifiStation> sta;
    StaConfig sta_cfg;
    if (!opt.sta_config.empty()) {
      std::string err;
      if constexpr (caps.supports_station) {
        if (sta_cfg.load(opt.sta_config, err)) {
          if constexpr (std::is_same_v<Dev, IwxDevice>) {
            if (!sta_cfg.block_ack.has_value()) sta_cfg.block_ack = dev.uses_mld_listener();
            if (dev.sta_tx_agg_disabled())
              log_line("station: TX Block Ack with the access point: off on this Bz card (it asserts the firmware, SW_ERR_BZ)");
          }
          sta_dev.emplace(dev);
          sta = std::make_unique<WifiStation>(*sta_dev, log_line);
        }
        else log_line("station config: " + err);
      } else {
        log_line(radio::station_policy_message(caps));
      }
      /* The file holds the Wi-Fi password: gone once read. */
      DeleteFileA(opt.sta_config.c_str());
    }
    PcapWriter capture;
    const bool capture_on = !opt.pcap.empty() && capture.open(opt.pcap);
    if (!opt.pcap.empty()) log_line(capture_on ? "capturing to " + opt.pcap : "cannot write " + opt.pcap);
    uint8_t dev_address[6] = {};
    bool mac_rotated = false;
    bool beacon_heard = false;
    uint64_t tx_held_passive = 0;
    uint8_t peer_seq[16] = {};
    unsigned peer5g = 0;
    awdl::PeerCountry peer_country;
    std::string want_country, have_country = opt.dev.country;
    /* Experimental fast unlock: start from what the firmware holds, not from
     * --country. Where the firmware refused it (#11: "00"), have_country ==
     * --country hid both the firmware's later notice of that country ("event:
     * country") and a peer naming it (no set_country retry). */
    if constexpr (caps.supports_country_notice) {
      if (opt.fast_unlock) have_country = radio::held_country(dev.current_country());
    }
    uint64_t rx_all = 0, rx_awdl = 0, rx_to_us = 0;
    /* Data-type frames handed up by the backend (before the A-MPDU reorder is
     * visible here they are already reordered); the split tells a receive
     * stall inside the radio/reorder from one above. */
    uint64_t rx_data = 0;
    /* AWDL action frames by subtype: a peer turns valid in awdld only after a
     * MIF (master indication), so PSF-only traffic explains "not valid yet"
     * (#16, AX211). */
    uint64_t rx_psf = 0, rx_mif = 0;
    /* Frames that came with their FCS (stripped here), and MIFs awdld would
     * still reject: bytes after the last TLV it cannot trim, or no version
     * TLV (#24/#25: an AX211/AX411 peer stayed "not valid yet"). */
    uint64_t rx_fcs = 0, rx_mif_tail = 0, rx_mif_nover = 0;
    /* --coex-plan: the peer's schedule (fed from its sync frames whether or
     * not A-MPDU is on), our router entries, and what the plan did. */
    struct Plan {
      awdl_sched::PeerSchedule sched{};
      uint8_t peer[6] = {}, away[16] = {}, router_ch = 0;
      bool have_peer = false, active = false;
      awdl_plan::InfraMeter meter;
      uint64_t last_data_us = 0, tick_us = 0;
      uint64_t rewritten = 0, silenced = 0, unaligned = 0, stale = 0;
      uint32_t changes = 0;
    } plan;
    uint32_t rx_data_to_us = 0;
    /* AWDL unicast data frames both ways, and the station's pause during
     * AWDL transfers (sta_yield.h). */
    uint64_t awdl_start_data = 0, awdl_keepalive_data = 0, yield_tick_us = 0;
    sta_yield::Controller yield;
    /* Whether the access point itself is carrying traffic (sta_yield.h), which
     * on the BE211 decides how much of the air AWDL may take. */
    sta_yield::ApWatch ap_watch;
    uint64_t input_frames = 0;
    sta_yield::ApWatch input_watch(be201::kInputBurstFrames, sta_yield::kClickWindowUS, be201::kInteractiveHoldUS);
    sta_yield::ApWatch rx_input_watch(be201::kInputBurstFrames, sta_yield::kClickWindowUS, be201::kInteractiveHoldUS);
    be201::TxInputFilter tx_input_filter;
    be201::RxBacklogFilter rx_backlog;
    sta_yield::ApWatch click_watch(sta_yield::kClickBytes, sta_yield::kClickWindowUS, sta_yield::kClickHoldUS);
    bool ap_busy_logged = false;
    bool yield_announced = false;
    bool yield_he_noted = false;
    int8_t awdl_dbm = -127;
    /* Discovery timing (#4: ~99 s to see the iPhone, #11: ~2 min): one line
     * when the first AWDL frame, the first MIF and the first frame addressed
     * to us arrive, counted from when listening started. Diagnostic only. */
    uint64_t listen_ms = GetTickCount64();
    const auto milestone = [&](const char *what, const std::string &detail) {
      log_line(radio::format_discovery_milestone(what, GetTickCount64() - listen_ms, detail));
    };
    be201::BaRxEventQueue<awdl::AddbaRequest> ba_rx_events;
    uint64_t last_rx_ucast_us = 0, rx_ba_open_us = 0;
    uint8_t rx_ba_peer[6] = {};
    bool have_rx_ba_peer = false;
    awdl::BaRxOwner ba_owner;
    uint64_t ba_kept_out = 0;
    /* BE201 requires weight 24 from one peer in one direction (TX or RX)
     * within 1 s. Frames >= 1000 B count once, >= 1350 B twice (12 full-MTU
     * frames). Keep the confirmed peer active for the 1.8 s hold. */
    bool be201_tx = false;
    be201::ActivePeerTracker active_peers;
    be201::RxBulkTrack rx_bulk;
    be201::PeerYieldStarter be201_yield_starter;
    /* Experimental A-MPDU sending to one peer (ForbiddenItlwm's
     * -itlawdlcoexbatx, awdlCoexBaHandle and awdlCoexDataPump): a bulk send to
     * a peer gets its firmware station, an aggregation queue and our ADDBA
     * request; once it agrees, its data goes out as QoS frames on TID 0 and
     * the firmware aggregates them. While the peer's own schedule has it off
     * our channel, its queue is paused and other frames for it wait. */
    struct Agg {
      enum Step { Off, Asking, Agreed } step = Off;
      bool on = false;
      uint8_t dest[6] = {}, peer[6] = {}, sched_peer[6] = {};
      bool have_dest = false, have_sched_peer = false;
      bool switch_pending = false;
      uint32_t dest_frames = 0, epoch = 0;
      awdl::BaTxBulk bulk;
      uint8_t token = 0x5a;
      unsigned asks = 0, resume_failures = 0, stalls = 0, wh_stalls = 0;
      uint16_t peer_window = awdl::kBaWindowMax;
      uint64_t ask_started_us = 0, last_ask_us = 0, rest_until_us = 0, last_agg_us = 0,
               confirmed_bulk_us = 0, retry_us = 0, agreed_us = 0;
      bool addba_submitted = false, answered = false, refused = false, delba = false, direct = false;
      unsigned bulk_wait_count = 0;
      std::deque<be201::WaitFrame> wait; /* frames for the peer, in order, for the aggregate queue */
      awdl_sched::PeerSchedule sched{};
      awdl_sched::PeerPauseState pause{};
      awdl_sched::PeerBulkState peer_bulk{};
      uint64_t sched_rx_us = 0, gate_since_us = 0, gate_limit_us = 0;
      uint8_t gate_kind = 0;
      uint64_t asks_total = 0, agreements = 0, refusals = 0, delbas = 0, setup_failures = 0, pause_errors = 0,
               gate_holds = 0, sync_frames = 0, dropped = 0;
      uint64_t agree_frames = 0, agree_notifs = 0, agree_singles = 0;
      /* A send on a kept session (keep_ba_session): its counters at the start. */
      be201::KeptSend kept;
      be201::TxActivity activity;
    } agg;
    be201::TxDemand demand;
    uint64_t stopped_us = 0;
    bool retry_vht = false;
    be201::CompletionWatch progress;
    agg.sched.reset();
    agg.sched.assumeZero = true; /* upstream's default (iface161) */
    plan.sched.assumeZero = true;
    /* The A-MPDU queue as seen from code that runs on every backend: one
     * without supports_aggregate never turns agg.on and has no queue. */
    const auto agg_ready = [&]() -> bool {
      if constexpr (Dev::kCapabilities.supports_aggregate) return dev.agg_ready();
      else return false;
    };
    const auto agg_queued = [&]() -> unsigned {
      if constexpr (Dev::kCapabilities.supports_aggregate) return dev.agg_queued();
      else return 0u;
    };
    const auto active_xfer_peer = [&](uint64_t t) -> const uint8_t * {
      return be201::select_active_xfer_peer(be201_tx, agg.on && agg.step == Agg::Agreed, agg.peer,
                                            !agg.wait.empty() || agg_queued() > 0, agg.last_agg_us,
                                            agg.confirmed_bulk_us, active_peers, t);
    };
    /* A-MPDU frames go out with no rate from us: the firmware picks one rate for
     * the whole chain from the TLC_MNG_CONFIG_CMD v6 table that agg_enable installs
     * as soon as the peer agrees to Block Ack. With no rate table (or with CMD_RATE
     * on every MPDU) it sent each MPDU on its own instead (measured on the BE211,
     * 2026-12-13: 140 frames, 0 Block Acks, largest 0, 140 singles). transmit_agg
     * keeps the optional rate argument for a port with its own rate control. */
    const auto agg_transmit = [&](const std::vector<uint8_t> &qos, const TxRate &r) -> int {
      (void)r;
      return dev.transmit_agg(qos.data(), qos.size(), false);
    };
    /* The card's channel flags; a backend that does not enforce passive
     * channels reads every channel as active (radio::channel_allows_tx). */
    const auto chan_flags = [&](uint8_t ch) -> uint32_t {
      if constexpr (Dev::kCapabilities.enforces_passive_channel) {
        return dev.channel_flags(ch);
      } else {
        (void)ch;
        return radio::kChannelActiveFlag;
      }
    };
    const auto now_us = [] {
      static LARGE_INTEGER f = [] {
        LARGE_INTEGER v;
        QueryPerformanceFrequency(&v);
        return v;
      }();
      LARGE_INTEGER t;
      QueryPerformanceCounter(&t);
      /* Quotient and remainder: counter * 1000000 overflows after ~21 days of
       * uptime at 10 MHz (Codex review #13). */
      const uint64_t c = static_cast<uint64_t>(t.QuadPart), hz = static_cast<uint64_t>(f.QuadPart);
      return c / hz * 1000000ull + c % hz * 1000000ull / hz;
    };
    std::map<std::string, BssSeen> bss_seen;
    /* Bz schedules nothing per station: an AWDL peer listens for us right
     * after it transmits, and frames sent at other times go unacknowledged.
     * Remember when each peer (frame address 2) was last heard, and hold
     * unicast and multicast until then (2026-11-25). */
    bool bz_card = false;
    if constexpr (std::is_same_v<Dev, IwxDevice>) bz_card = dev.bz_card();
    /* An agreed TX Block Ack session is kept between sends where the card
     * needs it (BE200, and the BE201 TX A-MPDU path). */
    bool keep_ba_session = false;
    if constexpr (std::is_same_v<Dev, IwxDevice>) {
      keep_ba_session = dev.card().mld_agg_keep_session;
      be201_tx = dev.be201_txagg();
      if (be201_tx) keep_ba_session = true;
    }
    /* PR #95's AX203 fixes (declined receive Block Ack, station pause during
     * transfers) are measured on AX203 only; BE200 keeps its old behavior. */
    bool ax203 = false;
    bool late_card = false;
    bool ma = false;
    if constexpr (std::is_same_v<Dev, IwxDevice>) {
      ax203 = dev.ax203_card();
      late_card = dev.late_listener();
      ma = dev.ma_card();
    }
    /* Ma shares the MLD PM yield of the FM/Sc radios: its station must not walk
     * off the AWDL channel during a transfer (Concurrent mode drops to KB/s). */
    const bool pm_yield = late_card || ma;
    const bool yield_capable = ax203 || pm_yield;
    bool vht_1ss = false, wh = false, be201_card = false, be200_shared = false;
    if constexpr (std::is_same_v<Dev, IwxDevice>) {
      vht_1ss = dev.vht_single_stream();
      be201_card = dev.card().be201_interactive_yield;
      wh = dev.card().wh; /* BE211 retry and PM yield policy is independent of NSS. */
      /* BE200 beside a Wi-Fi station only: On-Demand has nothing to share. */
      be200_shared = dev.card().be200_shared_tx && sta && opt.sta_yield && !opt.sta_yield_hold;
    }
    const bool be201_interactive = be201_card && !opt.sta_yield_hold;
    yield.fresh_start_after_resume = be201_card;
    if (be201_card) yield.busy_frames = be201::kYieldStartFrames;
    /* Ma keeps Block Ack: declined, the iPhone sent no data frame at all
     * (hardware, 7E40, 2026-12-01). */
    bool decline_ba = opt.no_block_ack || (bz_card && !ma && !opt.bz_block_ack);
    if constexpr (std::is_same_v<Dev, IwxDevice>) decline_ba |= dev.card().single_frame_awdl_rx();
    unsigned ma_ba_logged = 0; /* Ma (experimental): the first ADDBA/DELBA frames, in full */
    struct PeerHeard {
      uint8_t addr[6] = {};
      uint64_t us = 0;
    };
    PeerHeard peers[16];
    unsigned peers_at = 0;
    uint64_t peer_any_us = 0;
    constexpr uint64_t kPeerWindowUS = 100000, kPeerHoldUS = 2000000;
    const auto note_peer = [&](const uint8_t *a, uint64_t t) {
      for (auto &p : peers)
        if (p.us && std::memcmp(p.addr, a, 6) == 0) {
          p.us = t;
          peer_any_us = t;
          return;
        }
      PeerHeard &p = peers[peers_at++ % (sizeof(peers) / sizeof(peers[0]))];
      std::memcpy(p.addr, a, 6);
      p.us = t;
      peer_any_us = t;
    };
    const auto peer_age = [&](const uint8_t *a, uint64_t t) -> uint64_t {
      for (const auto &p : peers)
        if (p.us && std::memcmp(p.addr, a, 6) == 0) return t - p.us;
      return UINT64_MAX;
    };
    bool scan_wanted = false, scan_started = false;
    std::vector<uint8_t> scan_ssid;
    uint64_t scan_started_ms = 0;
    /* What each peer advertises in its 16-entry channel sequence (TLV 18),
     * logged when it changes. A macOS listener pinned to another channel
     * advertises its station channel rather than the one it listens on, so a
     * "device X is not visible" report needs this before anything else. */
    struct SeqSeen {
      uint8_t mac[6] = {};
      uint8_t seq[16] = {};
      bool used = false;
    };
    SeqSeen seq_seen[4];
    const auto note_sequence = [&](const uint8_t *from, const uint8_t *frame, size_t len) {
      uint8_t seq[16];
      if (!awdl::peer_sequence(frame, len, seq)) return;
      SeqSeen *slot = nullptr;
      for (auto &s : seq_seen) {
        if (s.used && std::memcmp(s.mac, from, 6) == 0) { slot = &s; break; }
        if (!s.used && !slot) slot = &s;
      }
      if (!slot) return;
      if (slot->used && std::memcmp(slot->seq, seq, 16) == 0) return;
      const bool had = slot->used;
      slot->used = true;
      std::memcpy(slot->mac, from, 6);
      std::memcpy(slot->seq, seq, 16);
      std::string list;
      for (unsigned k = 0; k < 16; k++) list += (k ? "," : "") + std::to_string(seq[k]);
      char b[24];
      std::snprintf(b, sizeof(b), "%02x:%02x:%02x:%02x:%02x:%02x", from[0], from[1], from[2], from[3],
                    from[4], from[5]);
      log_line(std::string("event: peer-sequence ") + b + " " + list + (had ? " (changed)" : ""));
    };
    dev.set_rx_handler([&](const RxFrame &in) {
      rx_all++;
      /* RxFrame promises no FCS; some firmware appends it anyway. */
      RxFrame f = in;
      if (const size_t n = awdl::strip_valid_fcs(f.data, f.len); n != f.len) {
        f.len = n;
        if (++rx_fcs == 1) log_line("rx: frames arrive with their FCS; removing it");
      }
      if (bz_card && f.len >= 16 && !(f.data[10] & 1) &&
          std::memcmp(f.data + 10, dev_address, 6) != 0)
        note_peer(f.data + 10, now_us());
      if (f.len >= 2 && (f.data[0] & 0x0c) == 0x08) rx_data++;
      if (f.len >= 36 && (f.data[0] == 0x80 || f.data[0] == 0x50)) { /* beacon, probe response */
        char key[18];
        std::snprintf(key, sizeof(key), "%02x:%02x:%02x:%02x:%02x:%02x", f.data[16], f.data[17], f.data[18],
                      f.data[19], f.data[20], f.data[21]);
        if (!bss_seen.count(key) && bss_seen.size() >= 256) {
          /* Full: the entry heard longest ago goes (Codex review #31). */
          auto oldest = bss_seen.begin();
          for (auto it = bss_seen.begin(); it != bss_seen.end(); ++it)
            if (it->second.seen_ms < oldest->second.seen_ms) oldest = it;
          bss_seen.erase(oldest);
        }
        {
          BssSeen &b = bss_seen[key];
          const uint8_t *ies = f.data + 36;
          const size_t ies_len = f.len - 36;
          uint8_t ch = f.channel;
          for (size_t i = 0; i + 2 <= ies_len;) {
            const uint8_t id = ies[i], n = ies[i + 1];
            if (i + 2 + n > ies_len) break;
            if (id == 0) wifi_scan::note_ssid(b.ssid, ies + i + 2, n);
            else if ((id == 3 || id == 61) && n >= 1 && ies[i + 2]) ch = ies[i + 2];
            i += 2 + n;
          }
          b.channel = ch;
          b.dbm = f.dbm;
          b.security = bss_security(ies, ies_len, static_cast<uint16_t>(f.data[34] | f.data[35] << 8));
          b.seen_ms = GetTickCount64();
        }
      }
      /* Beacon hint: a beacon heard in our 80 MHz block lifts "passive". Checked
       * before the station takes its AP's beacons: with Wi-Fi joined on the
       * AWDL channel those are the only beacons there, and AWDL would stay
       * held forever (2026-11-17). */
      if (f.len >= 36 && (f.data[0] == 0x80 || f.data[0] == 0x50) && !beacon_heard) {
        const unsigned a = awdl::block80_first(f.channel), b = awdl::block80_first(dev.channel());
        if ((a && a == b) || f.channel == dev.channel()) {
          beacon_heard = true;
          log_line("beacon heard on channel " + std::to_string(f.channel) + ": transmitting allowed here");
        }
      }
      if (sta && sta->owns(f)) {
        sta->on_frame(f);
        return;
      }
      if (agg.on && f.len >= 16 && !(f.data[10] & 1) && std::memcmp(f.data + 10, dev_address, 6) != 0 &&
          f.channel == dev.channel()) {
        /* The peer's schedule, from its sync frames: the Block Ack peer once
         * there is one, else the first peer heard (upstream's selection). */
        const uint8_t *from = f.data + 10;
        const uint64_t heard = now_us();
        const bool is_sched = agg.have_sched_peer && std::memcmp(from, agg.sched_peer, 6) == 0;
        const bool want = agg.step != Agg::Off ? std::memcmp(from, agg.peer, 6) == 0
                                               : is_sched || !agg.sched.fresh(heard);
        if (want && awdl::is_awdl_action(f.data, f.len)) {
          awdl_sched::PeerSyncInfo info{};
          bool bad = false;
          if (awdl_sched::peerSyncFromAction(f.data, f.len, &info, &bad)) {
            if (!is_sched) {
              agg.sched.reset();
              std::memcpy(agg.sched_peer, from, 6);
              agg.have_sched_peer = true;
            }
            agg.sched.notePeerFrame(heard);
            agg.sched.note(info, heard, dev.channel());
            agg.sync_frames++;
          } else if (is_sched) {
            if (bad) agg.sched.invalidate();
            else agg.sched.notePeerFrame(heard);
          }
        } else if (is_sched) {
          agg.sched_rx_us = heard;
          agg.sched.notePeerFrame(heard);
        }
      }
      if (opt.coex_plan && f.len >= 16 && !(f.data[10] & 1) && std::memcmp(f.data + 10, dev_address, 6) != 0 &&
          f.channel == dev.channel() && awdl::is_awdl_action(f.data, f.len)) {
        const uint8_t *from = f.data + 10;
        const uint64_t heard = now_us();
        const bool is_peer = plan.have_peer && std::memcmp(from, plan.peer, 6) == 0;
        if (is_peer || !plan.sched.fresh(heard)) {
          awdl_sched::PeerSyncInfo info{};
          if (awdl_sched::peerSyncFromAction(f.data, f.len, &info)) {
            if (!is_peer) {
              plan.sched.reset();
              std::memcpy(plan.peer, from, 6);
              plan.have_peer = true;
            }
            plan.sched.notePeerFrame(heard);
            plan.sched.note(info, heard, dev.channel());
          } else if (is_peer) {
            plan.sched.notePeerFrame(heard);
          }
        }
      }
      if (awdl::is_awdl_action(f.data, f.len)) {
        if (++rx_awdl == 1)
          milestone("AWDL action frame",
                    " (channel " + std::to_string(f.channel) + ", " + std::to_string(f.dbm) + " dBm)");
        /* Peer hint: an Apple device sending AWDL on our channel has the channel
         * open in its own country. Needed where the firmware refuses the
         * country (MCC status 4, "00" world domain: all of 5 GHz passive) and
         * no access point beacons near the AWDL channel (#11, AX210, TW). */
        if (!beacon_heard && f.channel == dev.channel() && dev.channel() > 14) {
          beacon_heard = true;
          log_line("AWDL peer heard on channel " + std::to_string(f.channel) + ": transmitting allowed here");
        }
        if (f.len > 30) {
          if (f.data[30] == 0) rx_psf++;      /* periodic synchronization */
          else if (f.data[30] == 3 && ++rx_mif == 1) milestone("AWDL MIF", ""); /* master indication */
          if (f.data[30] == 3) {
            const awdl::AwdlTlvFit fit = awdl::awdl_tlv_fit(f.data, f.len);
            if (!fit.has_version) rx_mif_nover++;
            if (fit.left && !fit.left_zero && ++rx_mif_tail <= 3) {
              std::string tail;
              const size_t from = f.len > 16 ? f.len - 16 : 0;
              for (size_t i = from; i < f.len; i++) {
                char h[4];
                std::snprintf(h, sizeof(h), "%02x", f.data[i]);
                tail += h;
              }
              log_line("rx: MIF of " + std::to_string(f.len) + " bytes has " + std::to_string(fit.left) +
                       " bytes after its last TLV (awdld drops it); last bytes " + tail);
            }
          }
        }
        const uint64_t t_act = now_us();
        const uint8_t *xfer_peer = active_xfer_peer(t_act);
        const bool is_active_peer = !xfer_peer || (f.len >= 16 && std::memcmp(f.data + 10, xfer_peer, 6) == 0);
        if (is_active_peer) awdl_dbm = f.dbm;
        /* The sequence itself, not just the peer channel derived from it. */
        note_sequence(f.data + 10, f.data, f.len);
        uint8_t seq[16];
        if (is_active_peer && awdl::peer_sequence(f.data, f.len, seq) && std::memcmp(seq, peer_seq, 16) != 0) {
          std::memcpy(peer_seq, seq, 16);
          const unsigned ch = awdl::peer_channel(seq);
          if (ch && ch != peer5g && allow_peer_channel(ch)) {
            peer5g = ch;
            log_line("event: peer-channel " + std::to_string(ch));
          }
        }
        char c[3];
        if (awdl::peer_country(f.data, f.len, c) && peer_country.note(c)) {
          log_line("event: peer-country " + std::string(peer_country.confirmed));
          want_country = peer_country.confirmed; /* applied from the main loop */
        }
      }
      if (f.len >= 10 && std::memcmp(f.data + 4, dev_address, 6) == 0) {
        if (++rx_to_us == 1) milestone("frame addressed to us", "");
        if ((f.data[0] & 0x0c) == 0x08) {
          rx_data_to_us++;
          const uint64_t t_rx = now_us();
          if (be201_card) {
            if (f.len >= 16)
              be201_yield_starter.note(f.data + 10, t_rx, false, be201::yield_start_weight(true, pm_yield, false, f.len));
          } else {
            awdl_start_data += be201::yield_start_weight(false, pm_yield, false, f.len);
          }
          awdl_keepalive_data += be201::yield_keepalive_weight(be201_card, pm_yield, false, f.len);

          plan.last_data_us = t_rx;
          if (const unsigned w = be201::bulk_frame_weight(be201_tx, f.len)) {
            rx_bulk.note(f.data + 10, t_rx, be201::bulk_burst_threshold(be201_tx), w);
            active_peers.note(f.data + 10, t_rx, be201_tx, false, w);
          }
          if ((!bz_card || be201_tx) && f.len >= 16) {
            if constexpr (std::is_same_v<Dev, IwxDevice>) {
              dev.note_rx_data_from(f.data + 10, t_rx);
            } else if (!bz_card && have_rx_ba_peer && std::memcmp(f.data + 10, rx_ba_peer, 6) == 0) {
              last_rx_ucast_us = t_rx;
            }
            if (!bz_card) ba_owner.data(f.data + 10, t_rx);
          }
        }
        awdl::AddbaRequest req;
        bool sender = false;
        uint8_t tid = 0;
        awdl::AddbaAnswer ans;
        if (ma && ma_ba_logged < 30 && f.len >= 26 && f.data[0] == 0xd0 && f.data[24] == 3) {
          ma_ba_logged++;
          char b[160];
          std::snprintf(b, sizeof(b),
                        "Ma: Block Ack action %u from %02x:%02x:%02x:%02x:%02x:%02x, fc %02x%02x, seq %u, "
                        "token %u, %u bytes",
                        f.data[25], f.data[10], f.data[11], f.data[12], f.data[13], f.data[14], f.data[15],
                        f.data[0], f.data[1], unsigned(f.data[22] | f.data[23] << 8) >> 4,
                        f.len > 26 ? f.data[26] : 0u, unsigned(f.len));
          log_line(b);
        }
        if (awdl::parse_addba_request(f.data, f.len, dev_address, &req)) {
          ba_rx_events.push_addba(req);
        } else if (awdl::parse_delba(f.data, f.len, dev_address, &sender, &tid)) {
          if (sender) ba_rx_events.push_delba(f.data + 10, tid);
          else if (agg.on && tid == 0 && std::memcmp(f.data + 10, agg.peer, 6) == 0) agg.delba = true;
        } else if (agg.on && agg.step == Agg::Asking && awdl::parse_addba_answer(f.data, f.len, dev_address, &ans) &&
                   std::memcmp(f.data + 10, agg.peer, 6) == 0 && ans.token == agg.token && ans.tid == 0) {
          if (ans.status == 0 && ans.immediate) {
            agg.peer_window = (ans.window && ans.window < awdl::kBaWindowMax) ? ans.window : awdl::kBaWindowMax;
            agg.answered = true;
          } else {
            agg.refused = true;
          }
        }
      }
      if (capture_on) {
        /* Radiotap: flags, channel (frequency + flags) and dBm signal, so a
         * capture says which channel each frame arrived on. flags at 8,
         * channel at 10 (2-byte aligned), signal at 14. */
        uint8_t rt[15] = {0, 0, 15, 0};
        const uint32_t present = (1u << 1) | (1u << 3) | (1u << 5);
        std::memcpy(rt + 4, &present, 4);
        const uint16_t freq = f.channel <= 14 ? uint16_t(2407 + 5 * f.channel)
                                              : uint16_t(5000 + 5 * f.channel);
        std::memcpy(rt + 10, &freq, 2);
        const uint16_t cflags = f.channel <= 14 ? 0x00a0 : 0x0140; /* CCK+OFDM / 5 GHz OFDM */
        std::memcpy(rt + 12, &cflags, 2);
        rt[14] = static_cast<uint8_t>(f.dbm);
        capture.write(rt, sizeof(rt), f.data, f.len);
      }
      if (!client_connected || f.len < 24) return;
      if (have_filter) {
        std::lock_guard<std::mutex> l(filter_mutex);
        if (std::memcmp(f.data + 16, bssid_filter, 6) != 0) return;
      }
      /* The radiotap header winawdl's radio sends: flags and signal. */
      constexpr size_t kRadiotapBytes = 10;
      uint8_t rt_hdr[kRadiotapBytes] = {0, 0, kRadiotapBytes, 0};
      const uint32_t present = (1u << 1) | (1u << 5);
      std::memcpy(rt_hdr + 4, &present, 4);
      rt_hdr[9] = static_cast<uint8_t>(f.dbm);
      if (kRadiotapBytes + f.len <= RADIO_LINK_MAX_PAYLOAD) {
        const uint8_t *xfer_peer = active_xfer_peer(now_us());
        if (xfer_peer && awdl::is_awdl_action(f.data, f.len) &&
            std::memcmp(f.data + 10, xfer_peer, 6) != 0) {
          std::vector<uint8_t> copy(f.data, f.data + f.len);
          awdl_plan::demote_foreign_sync_tree(copy.data(), copy.size(), xfer_peer);
          pipe.queue_rx({rt_hdr, kRadiotapBytes}, {copy.data(), copy.size()});
        } else {
          pipe.queue_rx({rt_hdr, kRadiotapBytes}, {f.data, f.len});
        }
      }
    });
    if constexpr (std::is_same_v<Dev, IwxDevice>) dev.set_station_beside(sta != nullptr);
    if (!dev.start_monitor(opt.channel, opt.width, dev.hw_address().data())) {
      log_line("could not start listening");
      failed = true;
      g_stop = true;
      dev.stop();
      return;
    }
    listen_ms = GetTickCount64();
    std::thread tap_thread;
    std::atomic<uint64_t> tap_reads{0}, tap_inbox_full{0};
    std::atomic<size_t> inbox_high{0};
    if (sta) {
      std::string err;
      if (!sta->start(sta_cfg, err)) {
        log_line("station: " + err);
        log_line("event: wifi failed");
        sta.reset();
        /* BE201: no station will ever join here, so the listener is created
         * now (the first creation of this boot) and AirDrop is not left deaf. */
        if constexpr (std::is_same_v<Dev, IwxDevice>) {
          dev.set_station_beside(false);
          dev.listener_ensure("station start failure");
        }
      } else {
        tap_thread = std::thread([&] {
          std::vector<uint8_t> eth;
          eth.reserve(2048);
          while (!stopping()) {
            if (!sta->tap().read(eth, 200)) {
              Sleep(50);
              continue;
            }
            if (eth.empty()) continue;
            tap_reads++;
            const size_t depth = inbox.size();
            if (depth > inbox_high) inbox_high = depth;
            if (depth < 4096) {
              inbox.push({kStaEthernet, std::move(eth)});
              eth = std::vector<uint8_t>();
              eth.reserve(2048);
            } else {
              tap_inbox_full++;
            }
          }
        });
      }
    }
    log_line(std::string("event: channel ") + std::to_string(opt.channel) + " " +
             (radio::channel_active(opt.channel, chan_flags(opt.channel)) ? "active" : "passive"));

    /* Host-side resend (ForbiddenItlwm's ResendState): frames to one station
     * go out one at a time; a failed one is sent again, with the retry flag,
     * for up to 400 ms, since the peer may be on another channel. */
    struct Unicast {
      std::vector<uint8_t> frame;
      TxRate rate;
      bool data;
      awdl::UnicastRetry tx{};
      uint64_t queued_us = 0; /* Bz: when it entered the queue (peer gating) */
      bool ends_ba = false;
      bool internal_mgmt = false;
      bool critical_delba = false; // Recipient only. ends_ba gates originator traffic.
      bool tx_addba = false;
      int rx_ba_tid = -1; // ADDBA response or recipient DELBA
      bool superseded = false;
    };
    std::deque<Unicast> uq;
    /* Broadcast/multicast from the client, waiting for a peer to listen (Bz). */
    std::deque<Unicast> mcastq;
    /* The firmware data ring holds 128 (AX210) / 256 entries. Sending one
     * frame and waiting for its TX-status reply serialises a round trip into
     * every packet (~1 ms), which caps an AWDL upload near 1 MB/s: a large
     * file then overflows uq (1024), drops frames and the peer's TCP/TLS
     * connection dies. Keep a small window of frames in flight instead; the
     * station path already sends that way. Management frames keep their
     * per-frame retry so ADDBA answers stay reliable. */
    /* Window, batched doorbell and ladder start, per backend
     * (radio::resolve_tx_config): above 8 the doorbell is rung once per batch
     * where the backend has one, and faster sending (experimental) starts one
     * step up, at HT MCS 4: a short send spent most of itself climbing from
     * legacy 24 (#4). */
    const radio::TxConfig txc = radio::resolve_tx_config(opt.tx_window, caps);
    if (txc.window_clamped)
      log_line("tx window " + std::to_string(opt.tx_window) + " is above what backend " + caps.backend +
               " takes: using " + std::to_string(txc.window));
    const unsigned kTxWindow = txc.window;
    const bool batch_kick = txc.batch_kick;
    be201::SlotOwnership slots;
    uint64_t resent = 0, gave_up = 0, uq_dropped = 0, missing_status = 0;
    const bool wide80 = opt.channel > 14 && opt.width >= 80;
    /* Start one-stream links at VHT MCS 4 on 80 MHz. */
    const unsigned ladder_base = (vht_1ss && wide80) ? 4u : txc.initial_rate_step;
    /* A one-stream link loses about one frame in sixteen, which sits between the
     * 5% "climb" and 20% "drop" rules, so the ladder never moved: measured
     * 2026-12-12, rate step 0 (0 up, 1 down) and 3.3 MB/s sending. Let that card
     * climb while up to one frame in ten fails; the 20% rule still drops back. */
    const unsigned up_div = vht_1ss ? 10u : 20u;
    awdl::RateLadder ladder;
    ladder.step = ladder_base;
    bool ladder_seeded = false;
    const auto rate_for_step = [&](unsigned st) -> TxRate {
      TxRate r;
      if (st == 0) {
        r.kind = TxRate::Legacy;
        r.mbps_x2 = 48;
      } else if (st <= 3) {
        r.kind = TxRate::Ht;
        r.mcs = awdl::kRateMcs[st];
      } else {
        r.kind = TxRate::Vht;
        r.mcs = awdl::kRateMcs[st];
        /* Fixed-rate data queue only. Receive and station rates are independent. */
        r.nss = vht_1ss ? 1 : 2;
        r.wide80 = true;
      }
      return r;
    };
    const auto data_rate = [&]() -> TxRate {
      if (opt.fixed_rate) return opt.data_rate;
      return rate_for_step(ladder.step);
    };
    const auto is_bystander_data = [&](const Unicast &f, uint64_t t_now) -> bool {
      if (!f.data || f.frame.size() < 10 || (f.frame[4] & 1)) return false;
      const uint8_t *xfer_peer = active_xfer_peer(t_now);
      return xfer_peer && std::memcmp(f.frame.data() + 4, xfer_peer, 6) != 0;
    };
    be201::TxAdmissionBatch admission;
    dev.set_tx_status_handler([&](unsigned slot, bool acked) {
      /* Find the frame this slot belongs to. With a window several frames are
       * outstanding; only their own status may retire or retry them. */
      for (auto &f : uq) {
        auto &tx = f.tx;
        if (tx.slot < 0 || slot != static_cast<unsigned>(tx.slot)) continue;
        if (!f.internal_mgmt) admission = {};
        slots.release(tx);
        if (f.superseded) {
          tx.abandon = true;
          return;
        }
        const uint64_t now = now_us();
        const bool bystander = is_bystander_data(f, now);
        if (f.data && tx.attempts == 1 && !bystander) ladder.note_with_limit(acked, wide80 ? 7u : 4u, up_div);
        if (acked) {
          tx.acked = true;
          return;
        }
        if (tx.expired(now) || (bystander && tx.attempts >= 2)) {
          if (f.data && !opt.fixed_rate && !bystander) ladder.note_give_up();
          tx.abandon = true;
          gave_up++;
          return;
        }
        f.frame[1] |= 0x08; /* retry */
        tx.next_us = now + awdl::resend_backoff_us(tx.attempts, ladder.probation);
        resent++;
        return;
      }
    });
    const auto fill_window = [&](uint64_t now) {
      bool removed = false;
      /* Upstream's send gate (A-MPDU sending only, once an aggregation session
       * is agreed): data frames for the schedule peer wait while its schedule
       * has it away or dozing, for at most the away run. Never gate while idle
       * or while asking for Block Ack (otherwise ADDBA requests and single-frame
       * traffic stall behind gate holds, #4), and never gate management frames. */
      bool gate_closed = false;
      const bool agg_tx_active = !be201_tx ||
          be201::agg_tx_flow_active(agg.bulk_wait_count, agg.activity.peer_burst_us, now);
      if (agg.on && agg.step == Agg::Agreed && agg_tx_active && agg.have_sched_peer && agg.sched.known() &&
          agg.sched.fresh(now)) {
        const bool dozing = agg.sched.presentEntries() <= awdl_sched::kPeerDozeMaxEntries &&
                            (!agg.sched_rx_us || now - agg.sched_rx_us > 100000);
        const auto gate = agg.sched.sendGate(now, dozing, 4000);
        if (gate == awdl_sched::PeerSchedule::SendGate::Open) {
          agg.gate_since_us = 0;
          agg.gate_kind = 0;
        } else {
          const uint8_t kind = static_cast<uint8_t>(gate);
          if (!agg.gate_since_us || kind != agg.gate_kind) {
            if (!agg.gate_since_us) agg.gate_holds++;
            agg.gate_since_us = now;
            agg.gate_kind = kind;
            agg.gate_limit_us = gate == awdl_sched::PeerSchedule::SendGate::Away ? agg.sched.pauseLimitUS(now)
                                                                                  : agg.sched.awUS() + 2000;
          }
          if (now - agg.gate_since_us < agg.gate_limit_us) gate_closed = true;
          else agg.gate_limit_us = 0;
        }
      } else {
        agg.gate_since_us = 0;
        agg.gate_kind = 0;
      }
      /* Fill the window, skipping frames that are still waiting on a status
       * or on their retry backoff. */
      bool sent = false;
      const bool mute_data = pm_yield && yield.visiting(now) &&
          (!be201_card || be201::mute_awdl_during_visit(be201_tx, ap_busy_logged));
      const be201::PendingOriginatorDelbas delbas(uq);
      be201::PeerBlockSet blocked;
      for (auto &f : uq) {
        auto &tx = f.tx;
        if (tx.slot >= 0 || tx.finished()) continue;
        const bool bystander = is_bystander_data(f, now);
        if (tx.expired(now) || (bystander && tx.attempts >= 2)) {
          if (f.data && !opt.fixed_rate && !bystander) ladder.note_give_up();
          tx.abandon = true;
          gave_up++;
          removed = true;
          continue;
        }
        if (slots.inflight() >= kTxWindow) break;
        if (be201::hold_for_visit_or_delba(mute_data, be201_tx, delbas, f)) {
          if (!mute_data) blocked.block(f);
          continue;
        }
        if (be201_tx && blocked.blocked(f)) continue;
        bool held = !tx.ready(now);
        if (!held && bz_card && f.data && f.frame.size() >= 10 && !(f.frame[4] & 1)) {
          /* Wait for the peer's listening window, but never forever. */
          if (!f.queued_us) f.queued_us = now;
          const uint64_t age = peer_age(f.frame.data() + 4, now);
          held = age != UINT64_MAX && age > kPeerWindowUS && now - f.queued_us < kPeerHoldUS;
        }
        // Drain in order: hardware queue 4, same-peer singles, then agg.wait.
        if (held ||
            be201::uq_blocked_by_agg(be201_tx, agg.on, agg_queued(), agg.peer, f.data,
                                     f.frame.data(), f.frame.size()) ||
            (gate_closed && f.data && f.frame.size() >= 10 &&
             std::memcmp(f.frame.data() + 4, agg.sched_peer, 6) == 0)) {
          if (be201_tx) blocked.block(f);
          continue;
        }
        if (!tx.attempts) {
          tx.first_us = now;
          if (f.data) {
            if (!ladder_seeded && !opt.fixed_rate && awdl_dbm > -120 && ladder.ups == 0 && ladder.downs == 0 &&
                ladder.ok == 0 && ladder.failed == 0) {
              ladder.step = awdl::rssi_initial_rate_step(awdl_dbm, wide80, ladder_base);
              ladder_seeded = true;
            }
            f.rate = data_rate();
          }
        } else if (f.data && !opt.fixed_rate) {
          f.rate = rate_for_step(awdl::retry_rate_step(ladder.step, tx.attempts));
        }
        const int slot = dev.transmit_slot(f.frame.data(), f.frame.size(), f.rate, !batch_kick);
        if (slot < 0) break; /* ring full: try again next tick */
        if (slots.submit(uq, slot, &tx, missing_status, gave_up)) removed = true;
        tx.attempts++;
        tx.sent_us = now;
        be201::note_tx_addba(agg, f, now, be201_tx);
        sent = true;
      }
      if constexpr (Dev::kCapabilities.supports_batched_kick) {
        if (sent && batch_kick) dev.kick_data(); /* one doorbell for the batch */
      }
      return sent || removed;
    };
    const auto may_send = [&] {
      return radio::channel_allows_tx(dev.channel(), chan_flags(dev.channel()), beacon_heard, Dev::kCapabilities);
    };
    const auto pump = [&] {
      return be201::pump_unicast(uq, slots, now_us(), may_send(), missing_status, gave_up, fill_window);
    };
    uint16_t mgmt_seq = 0;
    const auto clear_closed_ba_warmup = [&](const uint8_t *peer) {
      if constexpr (std::is_same_v<Dev, IwxDevice>) {
        if (be201_tx && dev.rx_ba_session_gen(peer) == 0) rx_bulk.on_rx_ba_closed(peer);
      }
    };
    be201::RecipientDelbas recipient_delbas;
    const auto try_recipient_delba = [&](const uint8_t *peer, uint8_t tid) {
      if (!may_send()) {
        be201::cancel_non_critical_rx_ba(uq, peer, tid);
        return false;
      }
      static constexpr uint8_t kAwdlBssid[6] = {0x00, 0x25, 0x00, 0xff, 0x94, 0x73};
      uint8_t delba[awdl::kDelbaLength];
      awdl::build_delba(delba, peer, dev_address, kAwdlBssid, tid, /*initiator=*/false,
                        static_cast<uint16_t>(mgmt_seq + 1));
      if (!be201::queue_rx_ba(uq, delba, sizeof(delba), tid, /*critical=*/true)) return false;
      ++mgmt_seq;
      return true;
    };
    const auto queue_recipient_delba = [&](const uint8_t *peer, uint8_t tid) {
      clear_closed_ba_warmup(peer);
      recipient_delbas.submit(uq, peer, tid, try_recipient_delba);
    };
    bool channel_open = radio::channel_active(dev.channel(), chan_flags(dev.channel()));
    /* One scan, 10 s after start, while the AWDL channel is passive and no
     * beacon unlocked it: access points' Country elements let the firmware
     * learn the country and send its notice (ForbiddenItlwm's discovery scan).
     * With --fast-unlock (experimental) up to three, sooner and shorter
     * (radio::passive_discovery_scan_delay_ms, fast_discovery_channels). */
    const uint64_t discovery_from = GetTickCount64();
    unsigned discovery_scans = 0;       /* discovery scans due so far */
    bool fast_discovery_wanted = false; /* the next scan is a fast discovery scan */
    bool fast_discovery_running = false;
    uint8_t fast_channels[radio::kFastDiscoveryChannelCount] = {};
    const size_t fast_channel_count = radio::fast_discovery_channels(opt.channel, fast_channels);
    if (opt.fast_unlock) log_line(radio::kFastUnlockOnLine);
    if (opt.coex_plan) log_line("experimental coexistence plan: on (router entries in our schedule when the station is on another 5 GHz channel)");
    if (opt.sta_yield_hold) {
      yield.idle_us = 30000000;
      yield.max_pause_us = 120000000;
    } else if (ma) {
      /* Ma AX211 buffered macro-TDMA: 10 s uninterrupted AWDL bursts (well
       * inside the 25 s AP keepalive) + 250 ms Wi-Fi drain windows so iPhone
       * TCP cwnd does not collapse on every visit while Wi-Fi stays alive. */
      yield.max_pause_us = 10000000;
      yield.visit_us = 250000;
      yield.min_back_us = 250000;
      yield.idle_us = 2000000;
    } else if (wh) {
      /* BE211 hands the one radio to AWDL by itself, so the duty cycle decides
       * whether the station still counts as online. These are the numbers for a
       * transfer on its own (the AP is quiet): 4.5 s bursts, 90 % of the air to
       * AWDL. The yield tick below gives the AP a third of the air in 200 ms
       * windows as soon as its own traffic says somebody is using it -- 4.5 s
       * alone left the AP 10 % and every DNS query timed out while a transfer
       * ran (2026-12-14 20:50: "百度都打不开").
       *
       * 10 s was tried on 2026-12-15 10:24 and is worse, not better: the phone
       * (same one that went 9 MB/s at 10:08 on 4.5 s) then churned its
       * availability sequence 43 times in 3.5 minutes (4 times in 35 s on
       * 4.5 s) and offered only 5/16 or 7/16 slots on our channel against
       * 11/16, settling at 0.1-0.2 MB/s. Fewer visits made the peer renegotiate
       * instead of letting go. Keep 4.5 s. */
      yield.max_pause_us = 4500000;
      yield.visit_us = 500000;
      yield.min_back_us = 500000;
      yield.idle_us = 1500000;
    } else if (late_card) {
      /* FM radio (BE200/BE201) buffered macro-TDMA: 4.5 s full-speed AWDL bursts
       * (with SKIP_OVER_DTIM + buffered Windows TX) + 0.5 s Wi-Fi drain windows
       * (< 600 ms AWDL resend window so zero in-flight AWDL frames expire) so
       * streaming/browsing stays alive while AirDrop ramps to 6-20 MB/s. */
      yield.max_pause_us = 4500000;
      yield.visit_us = 500000;
      yield.min_back_us = 500000;
      yield.idle_us = 1500000;
    }
    /* BE211 in Concurrent mode has a short 1.5 s AWDL-idle yield, which ends
     * in the middle of the 5 s Block Ack negotiation (2026-12-14 14:04:16:
     * "back on channel 36 (AWDL idle)" after 6 asks, then 15 unanswered asks).
     * Hold the pause while negotiating so the peer hears the ADDBA request. */
    const uint64_t yield_idle_base = yield.idle_us, yield_max_base = yield.max_pause_us;
    bool yield_ba_hold_logged = false;
    if (sta && yield_capable)
      log_line(!opt.sta_yield        ? "station pause for AWDL transfers: off"
               : opt.sta_yield_hold ? "station pause for AWDL transfers: on, held until AWDL is idle for 30 s"
               : wh                 ? "station pause for AWDL transfers: on, 4.5 s AWDL bursts, or a third of the air in 200 ms windows while the access point is in use (BE211 concurrent)"
               : be200_shared       ? "station pause for AWDL transfers: on, 4.5 s AWDL bursts; while sending, a third of the air in 200 ms windows if the access point is in use (BE200 concurrent)"
                                    : "station pause for AWDL transfers: on");
    if (decline_ba)
      log_line("Block Ack: peers' receive sessions declined (status 37); they send unaggregated");
    if constexpr (caps.supports_aggregate) agg.on = opt.aggregate && dev.agg_available();
    if (be201_tx)
      log_line("aggregate: BE201 TX A-MPDU uses host window 64, MLD TLC v6");
    if (opt.aggregate) log_line(agg.on ? "A-MPDU sending: on" : "A-MPDU sending: not available on this path");
    awdl::SameChannelProbe same_chan_probe;
    const auto listener_shares_sta_channel = [&]() -> bool {
      if constexpr (std::is_same_v<Dev, IwxDevice>) return dev.same_channel_station();
      else return false;
    };
    uint64_t ba_answers = 0, ba_declined = 0;
    if constexpr (std::is_same_v<Dev, IwxDevice>)
      initial_address.pending = dev.be201_txagg() || (sta && dev.card().wait_for_awdl_address);
    ready = true;
    log_line("ready on channel " + std::to_string(opt.channel) + ", waiting for a client");

    const auto log_agg_snapshot = [&] {
      if constexpr (Dev::kCapabilities.supports_aggregate) {
        if (!agg.on) return;
        const auto &a = dev.agg_stats();
        static const char *const kStep[] = {"idle", "asking", "agreed"};
        char rate[16], sdetail[112] = {}, rdetail[32] = {};
        std::snprintf(rate, sizeof(rate), "0x%08x", a.last_rate);
        if (a.agg_resps) {
          std::snprintf(rdetail, sizeof(rdetail), ", agg-tx %llu", static_cast<unsigned long long>(a.agg_resps));
        }
        if (a.singles) {
          std::snprintf(sdetail, sizeof(sdetail), " (ok %llu, fail %llu, last 0x%04x, rate 0x%08x)",
                        static_cast<unsigned long long>(a.singles_ok),
                        static_cast<unsigned long long>(a.singles_fail),
                        static_cast<unsigned>(a.last_fail_status),
                        static_cast<unsigned>(a.last_single_rate));
        }
        log_line(std::string("aggregate: ") + (agg.direct && agg.step == Agg::Agreed ? "direct" : kStep[agg.step]) + (agg.pause.paused ? ", paused" : "") + "; queue " +
                 std::to_string(dev.agg_queued()) + ", waiting " + std::to_string(agg.wait.size()) + "; " +
                 std::to_string(a.frames) + " frames, " + std::to_string(a.notifs) + " Block Acks (" +
                 std::to_string(a.txed) + " sent, " + std::to_string(a.acked) + " acked, largest " +
                 std::to_string(a.peak_frames) + ", rate " + rate + rdetail + "), " + std::to_string(a.singles) +
                 " singles" + sdetail + "; asks " + std::to_string(agg.asks_total) + ", agreed " +
                 std::to_string(agg.agreements) + ", refused " + std::to_string(agg.refusals) + ", DELBA " +
                 std::to_string(agg.delbas) + "; pauses " + std::to_string(agg.pause.pauses) + " (forced " +
                 std::to_string(agg.pause.forcedResumes) + ", errors " + std::to_string(agg.pause_errors) +
                 "), gate holds " + std::to_string(agg.gate_holds) + "; schedule " +
                 (!agg.sched.valid ? "none"
                  : agg.sched.calibrated ? "calibrated"
                  : agg.sched.known() ? "assumed"
                                      : "uncalibrated") +
                 ", " + std::to_string(agg.sched.valid ? agg.sched.presentEntries() : 0u) + "/16 entries here, " +
                 std::to_string(agg.sync_frames) + " sync frames");
      }
    };
    const auto back_to_uq = [&] {
      be201::requeue_agg_wait(uq, agg.wait, agg.bulk_wait_count, be201_tx ? agg.peer : nullptr);
    };
    const auto stop = [&](const char *why, bool drain_attempted = false) {
      /* Snapshot the live asking/agreed state before returning to idle (#4). */
      if (agg.step != Agg::Off) log_agg_snapshot();
      if (!be201::end_tx_agreement(uq, agg, dev_address, mgmt_seq, now_us(), be201_tx)) ++uq_dropped;
      if constexpr (caps.supports_aggregate) {
        if (agg.step == Agg::Agreed) {
          dev.agg_enable(false);
          if (!drain_attempted) dev.agg_flush();
        }
        if (agg.pause.paused) dev.agg_pause(false);
      }
      agg.pause = awdl_sched::PeerPauseState{};
      agg.gate_since_us = 0;
      agg.gate_kind = 0;
      back_to_uq();
      if (be201_tx) {
        stopped_us = now_us();
        // Keep agg.peer until queue 4 drains or the device drops it.
        agg.activity.peer_burst_us = 0;
        agg.asks = agg.stalls = 0;
        agg.retry_us = 0;
        agg.kept = {};
      }
      be201::reset_tx_negotiation(agg);
      agg.confirmed_bulk_us = 0;
      log_line(std::string("aggregate: stopped (") + why + ")");
    };
    const auto submit_mcast = [&](const uint8_t *frame, size_t len, const TxRate &rate) {
      // Multicast shares the data ring but never owns a unicast completion.
      const int slot = dev.transmit_slot(frame, len, rate);
      if (slot >= 0 && slots.submit(uq, slot, nullptr, missing_status, gave_up))
        be201::retire_finished(uq);
    };
    uint64_t idle_rounds = 0, last_report = GetTickCount64(), last_health = 0, last_rejoin = 0;
    uint64_t loop_rounds = 0, loop_us_max = 0, loop_us_sum = 0, loop_mark = now_us();
    std::deque<std::pair<uint64_t, uint64_t>> stall_hist; /* station packets in, out at each report */
    WifiStation::State published_wifi = WifiStation::State::Idle;
    /* BE201's listener starts down (PHY 0 only) and goes up after association;
     * other cards and backends have it from the start. */
    bool listener_ready = true;
    unsigned listener_epoch = 0;
    const auto yield_start_count = [&] {
      return be201_card ? be201_yield_starter.count() : awdl_start_data;
    };
    const auto reset_awdl_transfer_state = [&] {
      const uint64_t t_reset = now_us();
      be201_yield_starter.reset_window(t_reset);
      rx_bulk.reset();
      active_peers.reset();
      agg.confirmed_bulk_us = 0;
      rx_ba_open_us = last_rx_ucast_us = 0;
      have_rx_ba_peer = false;
      ba_owner = awdl::BaRxOwner{};
      recipient_delbas = {};
      ba_rx_events.clear();
      if (yield.paused) {
        if (sta) sta->set_yield(false);
        yield.resumed(t_reset);
        tx_input_filter.on_resume(t_reset);
        rx_backlog.on_resume(t_reset);
        if (yield_announced) {
          yield_announced = false;
          log_line("event: wifi-yield off");
        }
      }
      if constexpr (std::is_same_v<Dev, IwxDevice>) {
        if (be201_tx) dev.set_sta_visiting(false);
      }
      yield.reset_history(t_reset, yield_start_count(), awdl_keepalive_data);
    };
    const auto update_listener = [&] {
      if constexpr (std::is_same_v<Dev, IwxDevice>) {
        if (!dev.late_listener()) return;
        const bool ready_now = dev.awdl_listener_ready();
        const unsigned epoch_now = dev.awdl_listener_epoch();
        const bool replaced = epoch_now != listener_epoch;
        if (replaced || (listener_ready && !ready_now)) {
          /* A synchronous address/channel change can replace the queue between
           * observations. Frames and TX slots from the old queue expire here. */
          const size_t dropped = uq.size() + mcastq.size();
          if (be201_tx) {
            uq_dropped += agg.wait.size();
            const auto token = agg.token;
            agg = Agg{};
            agg.token = token;
            agg.on = dev.agg_available();
            agg.sched.reset();
            agg.sched.assumeZero = true;
            demand = {};
            retry_vht = false;
            stopped_us = 0;
          }
          uq.clear();
          mcastq.clear();
          slots = {};
          uq_dropped += dropped;
          reset_awdl_transfer_state();
          log_line("station: AWDL listener down: " + std::to_string(dropped) + " frames dropped");
        }
        if (ready_now && (!listener_ready || replaced))
          log_line("station: AWDL listener up: queue " + std::to_string(dev.awdl_tx_queue()));
        listener_ready = ready_now;
        listener_epoch = epoch_now;
      }
    };
    if constexpr (std::is_same_v<Dev, IwxDevice>) listener_ready = !dev.late_listener();
    Request req;
    while (!stopping() && dev.healthy()) {
      bool busy = dev.poll() > 0;
      update_listener();
      if (bz_card && !mcastq.empty()) {
        /* In the peer's listening window, or after holding it long enough. */
        const uint64_t t = now_us();
        if (!may_send()) {
          tx_held_passive += be201::expire_passive_mcast(mcastq, t, kPeerHoldUS);
        } else if ((peer_any_us && t - peer_any_us <= kPeerWindowUS) ||
                   t - mcastq.front().queued_us >= kPeerHoldUS) {
          submit_mcast(mcastq.front().frame.data(), mcastq.front().frame.size(),
                       mcastq.front().rate);
          mcastq.pop_front();
          busy = true;
        }
      }
      pipe.flush_send();
      if (sta) sta->begin_tx_batch();
      admission = {};
      for (int n = 0; n < 128 && (inbox.pop(req) || (pipe.pop_shm_tx(req.payload) && (req.type = RADIO_LINK_TX, true))); n++) {
        busy = true;
        if (req.type == RADIO_LINK_TX) {
          if (!listener_ready) {
            uq_dropped++;
            continue;
          }
          RadiotapInfo rt;
          if (!parse_radiotap(req.payload.data(), req.payload.size(), rt)) continue;
          const uint8_t *frame = req.payload.data() + rt.length;
          const size_t len = req.payload.size() - rt.length;
          if (!be201::valid_tx_frame(frame, len) ||
              be201::is_stale_tx_sa(mac_rotated, dev_address, frame, len)) {
            uq_dropped++;
            continue;
          }
          TxRate rate;
          const bool unicast = !(frame[4] & 1);
          const bool data = (frame[0] & 0x0c) == 0x08;
          if (data && unicast) {
            if (be201_card)
              be201_yield_starter.note(frame + 4, now_us(), true, be201::yield_start_weight(true, pm_yield, true, len));
            else
              awdl_start_data += be201::yield_start_weight(false, pm_yield, true, len);
            awdl_keepalive_data += be201::yield_keepalive_weight(be201_card, pm_yield, true, len);
          }
          if (opt.coex_plan) {
            const uint64_t t = now_us();
            if (data && unicast) {
              plan.last_data_us = t;
            } else if (plan.active && awdl::is_awdl_action(frame, len)) {
              /* Our sync frame from awdld: silent in a router entry, else
               * the router named in those entries. Only while awdld's AW
               * counter is in step with the peer's. */
              uint8_t *w = req.payload.data() + rt.length;
              if (!plan.sched.fresh(t) || !plan.sched.eawUS) {
                plan.stale++;
              } else {
                const uint32_t eaw = plan.sched.eawAt(t, nullptr);
                if (!awdl_plan::in_step(awdl_plan::frame_aw_counter(w, len), eaw)) {
                  plan.unaligned++;
                } else if (plan.away[eaw % 16]) {
                  plan.silenced++;
                  continue;
                } else if (awdl_plan::rewrite_frame(w, len, plan.away, plan.router_ch)) {
                  plan.rewritten++;
                }
              }
            }
          }
          if (rt.has_mcs) {
            rate.kind = TxRate::Ht;
            rate.mcs = rt.mcs;
          } else if (rt.has_rate && rt.rate_x2) {
            rate.mbps_x2 = rt.rate_x2;
          }
          if (!may_send()) {
            tx_held_passive++; /* no initiating on a passive channel */
          } else if (unicast) {
            bool via_agg = false;
            if (agg.on && be201::can_aggregate_data(frame, len)) {
              const uint64_t t = now_us();
              const bool to_peer = agg.step != Agg::Off && std::memcmp(frame + 4, agg.peer, 6) == 0;
              const bool retained = to_peer && agg.step == Agg::Agreed;
              bool reenter = false;
              if (be201_tx) {
                const bool demand_hit = !retry_vht &&
                    demand.note(frame + 4, len, t, retained ? be201::kTxReenterFrames : 24u);
                agg.kept.note_demand(t, agg.activity, retained, demand_hit);
                be201::record_demand(agg, frame + 4, t, demand_hit, to_peer, agg.step == Agg::Asking, len);
                reenter = demand_hit && retained;
              } else if (!agg.have_dest || std::memcmp(frame + 4, agg.dest, 6) != 0) {
                std::memcpy(agg.dest, frame + 4, 6);
                agg.have_dest = true;
                agg.bulk = awdl::BaTxBulk{};
              }
              /* Payload-sized frames only, so incoming TCP ACK bursts do not start a bulk send. */
              if (!be201_tx && len >= 1200) agg.dest_frames++;
              const bool legacy_bulk = !be201_tx && agg.bulk.bulk;
              via_agg = be201::route_via_agg(be201_tx, to_peer, agg.step == Agg::Agreed, agg_ready(),
                                             legacy_bulk, len, !agg.wait.empty() || agg_queued() > 0,
                                             agg.activity.peer_burst_us, agg.last_agg_us, t,
                                             agg.bulk_wait_count, reenter);
              if (!be201_tx && to_peer) agg.activity.last_peer_us = t;
            }
            if (!admission.try_admit(be201_tx, uq, agg.wait.size(), via_agg, be201::kQueueLimit)) {
              if (via_agg) agg.dropped++;
              else uq_dropped++;
            } else if (via_agg) {
              const uint64_t t_agg = now_us();
              if (len >= 1200) {
                if (!be201_tx) agg.activity.peer_burst_us = t_agg;
                ++agg.bulk_wait_count;
              }
              uint32_t gen = 0;
              if (be201_tx) gen = agg.kept.admit_wait_frame(dev.agg_queued());
              agg.wait.push_back({{frame, frame + len}, t_agg, gen});
              if (data) {
                if (const unsigned w = be201::bulk_frame_weight(be201_tx, len)) {
                  if (active_peers.note(frame + 4, t_agg, be201_tx, true, w)) agg.confirmed_bulk_us = t_agg;
                }
              }
            } else {
              if (be201_tx) be201::prepare_single(uq, agg, frame, len, stop);
              const uint64_t t_q = now_us();
              uq.push_back({std::vector<uint8_t>(frame, frame + len), rate, data, {}, t_q});
              if (data) {
                if (const unsigned w = be201::bulk_frame_weight(be201_tx, len))
                  active_peers.note(frame + 4, t_q, be201_tx, true, w);
              }
            }
          } else if (bz_card) {
            /* Bz: a broadcast is heard by whoever is listening, right after a
             * peer's own frame (sent from the main loop's tick). */
            if (mcastq.size() >= 256) uq_dropped++;
            else mcastq.push_back({std::vector<uint8_t>(frame, frame + len), rate, data, {}, now_us()});
          } else {
            submit_mcast(frame, len, rate);
          }
        } else if (req.type == kRejoinRequest) {
          if (sta && sta->yielded()) {
            log_line("wifi: rejoin ignored, the station is paused for an AWDL transfer");
          } else if (sta) {
            log_line("event: wifi-stall");
            sta->rejoin("the gateway stopped answering");
          }
        } else if (req.type == kScanRequest) {
          scan_wanted = true;
          scan_ssid = req.payload;
          fast_discovery_wanted = false; /* the service's full scan goes instead; it hears Country elements too */
        } else if (req.type == kStaEthernet) {
          if (sta) {
            const auto before = sta->tx_offered_bytes();
            sta->on_ethernet(req.payload.data(), req.payload.size());
            if (be201_interactive && sta->tx_offered_bytes() != before &&
                iwx_input::small_data(req.payload.data(), req.payload.size()))
              ++input_frames;
          }
        } else if (req.type == RADIO_LINK_SET_ADDRESS && req.payload.size() == 6) {
          admission = {};
          const bool had_addr = (dev_address[0] | dev_address[1] | dev_address[2] |
                                 dev_address[3] | dev_address[4] | dev_address[5]) != 0;
          const bool mac_changed = std::memcmp(dev_address, req.payload.data(), 6) != 0;
          if (had_addr && mac_changed) {
            /* In-place AWDL MAC rotation (#231): tear down per-MAC Block Ack
             * sessions before cycling the firmware MAC/link context (including
             * MLD BAIDs on Ma / --bz-block-ack) and reset legacy promiscuous
             * activity timers so no stale session or filter survives rotation. */
            if constexpr (caps.supports_aggregate) {
              if (agg.step != Agg::Off) {
                be201::cancel_tx_addba(uq);
                if (agg.step == Agg::Agreed) {
                  dev.agg_enable(false);
                  dev.agg_flush();
                }
                if (agg.pause.paused) dev.agg_pause(false);
                agg.pause = awdl_sched::PeerPauseState{};
                agg.gate_since_us = 0;
                agg.gate_kind = 0;
                be201::reset_tx_negotiation(agg);
              }
              agg.wait.clear();
              agg.bulk_wait_count = 0;
              agg.have_dest = agg.switch_pending = false;
              demand = {};
              retry_vht = false;
              agg.activity = {};
              agg.kept = {};
              stopped_us = now_us();
              agg.dest_frames = 0;
              agg.bulk = awdl::BaTxBulk{};
            }
            if constexpr (caps.supports_rx_ba) {
              for (unsigned t = 0; t < 8; t++) {
                if (!dev.rx_ba_open(t)) continue;
                if constexpr (std::is_same_v<Dev, IwxDevice>)
                  dev.remove_rx_ba(t, nullptr);
                else
                  dev.remove_rx_ba(t);
              }
            }
            reset_awdl_transfer_state();
          }
          const bool updated = dev.set_address(req.payload.data());
          update_listener();
          if constexpr (std::is_same_v<Dev, IwxDevice>) {
            if (dev.uses_mld_listener() && !updated) {
              if (!dev.listener_restart_requested()) {
                log_line("could not set the firmware's AWDL address");
                failed = true;
              }
              g_stop = true;
              break;
            }
          }
          if (updated) std::memcpy(dev_address, req.payload.data(), 6);
          if (had_addr && mac_changed && updated) {
            mac_rotated = true;
            // In-flight frames keep their slots until status, but cannot retry.
            for (auto &f : uq) {
              if (f.rx_ba_tid >= 0 || be201::is_stale_tx_sa(mac_rotated, dev_address, f.frame.data(), f.frame.size())) {
                f.superseded = true;
                if (f.tx.slot < 0) f.tx.abandon = true;
              }
            }
            for (auto it = mcastq.begin(); it != mcastq.end();) {
              if (be201::is_stale_tx_sa(mac_rotated, dev_address, it->frame.data(), it->frame.size())) {
                it = mcastq.erase(it);
              } else {
                ++it;
              }
            }
            log_line("awdl: rotated local MAC; reset BA sessions and retired old-SA queued frames");
          }
        } else if (req.type == RADIO_LINK_SET_BSSID_FILTER && req.payload.size() == 6) {
          std::lock_guard<std::mutex> l(filter_mutex);
          std::memcpy(bssid_filter, req.payload.data(), 6);
          static const uint8_t zero[6] = {};
          have_filter = std::memcmp(bssid_filter, zero, 6) != 0;
        } else if (req.type == RADIO_LINK_SET_CHANNEL && req.payload.size() == 1) {
          admission = {};
          const uint8_t ch = req.payload[0];
          const auto previous_channel = dev.channel();
          dev.set_channel(ch, ch <= 14 ? 20 : opt.width);
          if (dev.channel() != previous_channel) beacon_heard = false;
          update_listener();
        }
      }
      if (sta && sta->flush_tx()) busy = true;
      if (stopping()) break;
      /* Block Ack: open the firmware session, then answer from our queue. The
       * peer repeats its request until it hears an answer. */
      if (!listener_ready) {
        ba_rx_events.clear();
      }
      if constexpr (caps.supports_rx_ba) {
        decltype(ba_rx_events)::Event ev{};
        while (ba_rx_events.pop(ev)) {
          if (ev.is_delba) {
            recipient_delbas.cancel(ev.delba_peer, ev.delba_tid);
            be201::cancel_rx_ba(uq, ev.delba_peer, ev.delba_tid);
            if constexpr (std::is_same_v<Dev, IwxDevice>)
              dev.remove_rx_ba(ev.delba_tid, ev.delba_peer);
            else
              dev.remove_rx_ba(ev.delba_tid);
            clear_closed_ba_warmup(ev.delba_peer);
            continue;
          }
          const awdl::AddbaRequest &r = ev.addba;
          if (recipient_delbas.defer_addba(uq, r.peer, r.tid)) continue;
          if (!r.immediate || !may_send()) {
            be201::cancel_non_critical_rx_ba(uq, r.peer, r.tid);
            continue;
          }
          // Even a decline needs a reply slot. Leave the current agreement intact on overflow.
          if (!be201::rx_ba_response_room(uq, r.peer, r.tid)) {
            ++uq_dropped;
            continue;
          }
          /* Bz: the firmware's receive sessions stall the peer. Each lasts
           * 1-3 s and carries 5-10 frames before the iPhone deletes it and
           * asks again, ~7 KB/s; the one fast upload went unaggregated
           * (hardware, AX203, 2026-11-26). */
          /* All Bz cards (#153): BE200 uploads crawled at 5.8 KB/s with the firmware's
           * receive sessions, as AX203's did (#95); declined, the peer sends unaggregated. */
          bool kept_out = false;
          if constexpr (!std::is_same_v<Dev, IwxDevice>) {
            kept_out = !bz_card && ba_owner.keeps_out(r.peer, now_us());
            if (kept_out && ++ba_kept_out <= 20)
              log_line("Block Ack: another device asked during an upload, declined (" +
                       std::to_string(ba_kept_out) + ")");
          }
          bool decline = decline_ba || kept_out;
          if constexpr (std::is_same_v<Dev, IwxDevice>) {
            if (!decline && !dev.rx_ba_open(r.peer, r.tid) && !be201::rx_ba_admit_room(uq)) decline = true;
          }
          if (!decline) {
            if (!dev.add_rx_ba(r.peer, r.tid, r.ssn, r.window, r.token)) {
              if constexpr (std::is_same_v<Dev, IwxDevice>) decline = true;
              else {
                be201::cancel_rx_ba(uq, r.peer, r.tid);
                continue;
              }
            }
          }
          if (!decline) {
            if (!bz_card) {
              if (!have_rx_ba_peer || std::memcmp(rx_ba_peer, r.peer, 6) != 0) last_rx_ucast_us = 0;
              rx_ba_open_us = now_us();
              std::memcpy(rx_ba_peer, r.peer, 6);
              have_rx_ba_peer = true;
              ba_owner.opened(r.peer);
            }
            /* Enter filtered BA listener state before the ADDBA response goes
             * on the air so the peer's first A-MPDU gets hardware Block Acks
             * (ForbiddenItlwm PR #57). */
            if constexpr (caps.supports_promiscuous_toggle) {
              if (!(agg.on && agg.step == Agg::Asking) && dev.promiscuous()) dev.set_promiscuous(false);
            }
          }
          uint8_t answer[awdl::kAddbaResponseLength];
          const bool amsdu_ok = !decline && dev.rx_amsdu_capable();
          awdl::build_addba_response(answer, r, dev_address, ++mgmt_seq, amsdu_ok,
                                     decline ? awdl::kAddbaDeclined : 0);
          if (ma && ma_ba_logged < 30) {
            ma_ba_logged++;
            std::string hexs;
            for (size_t i = 0; i < sizeof(answer); i++) {
              char h[4];
              std::snprintf(h, sizeof(h), " %02x", answer[i]);
              hexs += h;
            }
            log_line("Ma: ADDBA answer:" + hexs);
          }
          if (!be201::queue_rx_ba(uq, answer, sizeof(answer), r.tid)) {
            ++uq_dropped;
          } else if (decline) ba_declined++;
          else ba_answers++;
          if constexpr (std::is_same_v<Dev, IwxDevice>) {
            uint8_t ev_peer[6] = {};
            uint8_t ev_tid = 0;
            while (dev.take_closed_rx_ba(ev_peer, ev_tid)) queue_recipient_delba(ev_peer, ev_tid);
            if (bz_card && listener_ready) dev.drain_bz_rx_delba(queue_recipient_delba);
          }
        }
      } else {
        /* No receive Block Ack: requests go unanswered, as when a session
         * cannot be opened, and the peer sends unaggregated. */
        ba_rx_events.clear();
      }
      /* A-MPDU sending: compiled only for backends that declare it (agg.on
       * is never set on the others). */
      if constexpr (caps.supports_aggregate) if (agg.on) {
        const uint64_t t = now_us();
        const auto cooldown = [&](const uint8_t *peer, uint64_t legacy_retry) {
          if (!be201_tx) {
            agg.retry_us = legacy_retry;
            return;
          }
          demand.failed(peer, t);
          if (!std::memcmp(agg.dest, peer, 6)) agg.have_dest = agg.switch_pending = false;
        };
        /* The peer's station was replaced (a receive session with another peer). */
        if (agg.step != Agg::Off && dev.ba_epoch() != agg.epoch) stop("peer station replaced");
        const bool was_bulk = agg.bulk.bulk;
        if (agg.switch_pending && (!agg.have_dest || agg.step != Agg::Off || !dev.healthy()))
          agg.switch_pending = false;
        const bool same = !std::memcmp(agg.dest, agg.peer, 6);
        const bool want_switch = agg.have_dest && !same && agg.activity.switch_requested(t, retry_vht);
        if (be201::peer_delba_stops_tx(agg, be201_tx)) {
          ++agg.delbas;
          stop("peer ended Block Ack session");
        }
        if (be201_tx && want_switch && agg.step == Agg::Agreed && t >= agg.activity.last_peer_us &&
            be201::can_switch(t - agg.activity.last_peer_us, dev.agg_queued(), agg.wait.size())) {
          stop("idle queue requested by another bulk peer");
          agg.switch_pending = true; // DELBA can outlast the requesting peer's burst.
        }
        const bool burst = agg.have_dest && agg.activity.requested(t, retry_vht, agg.switch_pending);
        if (be201_tx) agg.bulk.bulk = agg.activity.bulk_active(t, agg.step == Agg::Off, burst, same && retry_vht);
        else agg.bulk.note(t, agg.dest_frames, agg.step == Agg::Agreed);
        /* Record a snapshot when a bulk send ends so reports never show only a
         * later idle line (#4). */
        if (was_bulk && !agg.bulk.bulk && agg.step != Agg::Off) log_agg_snapshot();
        // Resolve old completions before submitting any newly admitted frames.
        if (agg.step == Agg::Agreed && agg.kept.checking) {
          const auto &a = dev.agg_stats();
          const auto check = agg.kept.check(a.frames, a.acked, be201_tx ? dev.agg_queued() : 0);
          if (check == awdl::KeptSendCheck::Acked) {
            demand.acked(agg.peer);
          } else if (check == awdl::KeptSendCheck::Stalled) {
            if (be201_tx) dev.agg_note_no_ba(agg.peer, agg.kept.base_acked);
            char detail[128];
            std::snprintf(detail, sizeof(detail),
                          "no Block Acks on the kept session after %llu frames; falling back to single-frame queue",
                          static_cast<unsigned long long>(a.frames - agg.kept.base_frames));
            if (be201_tx && a.acked > agg.kept.base_acked) {
              demand.acked(agg.peer);
              stop("late Block Ack on the kept session, preserving peer rate mode", true);
            } else {
              cooldown(agg.peer, t + awdl::ba_tx_backoff_us(be200_shared));
              stop(detail, be201_tx);
            }
          }
        }
        if (!be201_tx && keep_ba_session && !was_bulk && agg.bulk.bulk && agg.step == Agg::Agreed) {
          const auto &a = dev.agg_stats();
          agg.kept = {.checking = true, .base_frames = a.frames, .base_acked = a.acked};
          if (a.acked) log_line("aggregate: new send on the kept Block Ack session");
        }
        // Lost completions must not keep the poll loop busy forever, even
        // when this was the last burst and no new peer requests the queue.
        if (be201_tx && agg.step == Agg::Off && dev.agg_queued() &&
            be201::can_setup(stopped_us, t, dev.agg_queued())) {
          dev.agg_reset_peer(); // Failure marks the device for reset.
        }
        // A kept session can stop mid-tick while bulk still describes the old peer.
        const bool want_setup = be201_tx ? (agg.have_dest && agg.activity.requested(t, retry_vht, agg.switch_pending))
                                         : (agg.bulk.bulk && agg.have_dest);
        if (agg.step == Agg::Off && want_setup && t >= agg.retry_us && may_send() &&
            (be201_tx ? dev.healthy() && be201::setup_queue_ready(uq, agg.dest, agg.switch_pending) &&
                            !dev.agg_queued()
                      : be201::legacy_setup_ready(uq, agg.dest))) {
          agg.switch_pending = false;
          retry_vht = false;
          agg.direct = false;
          const bool setup_ok = dev.agg_setup(agg.dest, opt.channel > 14 && opt.width >= 80, true);
          if constexpr (std::is_same_v<Dev, IwxDevice>) {
            if (bz_card && listener_ready) dev.drain_bz_rx_delba(queue_recipient_delba);
          }
          if (setup_ok) {
            std::memcpy(agg.peer, agg.dest, 6);
            if (be201_tx) {
              agg.kept = {};
              agg.last_agg_us = 0;
              agg.activity.peer_burst_us = agg.activity.burst_us;
              agg.confirmed_bulk_us = 0;
              if (std::memcmp(agg.sched_peer, agg.peer, 6)) {
                agg.have_sched_peer = false;
                agg.sched_rx_us = 0;
              }
            }
            agg.epoch = dev.ba_epoch();
            be201::begin_tx_negotiation(agg, t);
            agg.peer_window = awdl::kBaWindowMax;
            agg.activity.last_peer_us = t;
            /* Open promiscuous + mgmt receive BEFORE sending the first ADDBA
             * request so the peer's ADDBA response is never dropped (#4); on
             * the station's channel SameChannelProbe bounds this to <= 250 ms. */
            if (!listener_shares_sta_channel() && !dev.promiscuous()) dev.set_promiscuous(true);
            log_line("aggregate: bulk send to a peer; asking it for Block Ack");
          } else {
            agg.setup_failures++;
            cooldown(agg.dest, t + 10000000);
            log_line("aggregate: could not set up the peer's station and queue");
          }
        }
        if (agg.step == Agg::Asking) {
          const bool probe = be201_tx && be201::probe_direct(agg.asks,
              t - agg.last_ask_us >= awdl::kBaTxAskIntervalUS, agg.answered, agg.refused);
          if ((agg.answered && !agg.refused) || probe) {
            agg.direct = probe;
            if (dev.agg_enable(true)) {
              agg.answered = false;
              const auto &a = dev.agg_stats();
              be201::cancel_tx_addba(uq);
              if (be201_tx) {
                agg.peer_bulk = {};
                progress = {t, 0};
              }
              agg.step = Agg::Agreed;
              agg.agreed_us = t;
              if (!agg.direct) agg.agreements++;
              agg.resume_failures = 0;
              agg.agree_frames = a.frames;
              agg.agree_notifs = a.notifs;
              agg.agree_singles = a.singles;
              agg.kept = {};
              if (probe) log_line("aggregate: no ADDBA answer after " + std::to_string(agg.asks) +
                                  " asks, probing direct TID=0 QoS TX");
              else log_line("aggregate: the peer agreed (window " + std::to_string(agg.peer_window) + "); sending A-MPDUs");
            } else {
              agg.setup_failures++;
              cooldown(agg.peer, t + 10000000);
              stop("the firmware refused aggregation");
            }
          } else if (agg.refused) {
            agg.refusals++;
            cooldown(agg.peer, t + awdl::kBaTxFailBackoffUS);
            stop("the peer refused Block Ack; falling back to single-frame queue");
          } else if (!agg.bulk.bulk && t - agg.activity.last_peer_us > 15000000) {
            stop("peer idle during ADDBA negotiation");
          } else if (const auto timeout = be201::ask_timeout(agg, t); timeout == be201::AskTimeout::Cancel) {
            stop("ADDBA timed out before submission");
          } else if (timeout == be201::AskTimeout::Cooldown) {
            /* Concurrent mode on the BE211 shares the radio with a Wi-Fi
             * station; a peer can disappear or be off-channel during the
             * whole negotiation (2026-12-14: 20 asks, 0 answers while the
             * station was being paused/resumed). A 60 s penalty leaves that
             * transfer in the ~3 MB/s single-frame queue for a minute. */
            cooldown(agg.peer, t + awdl::ba_tx_backoff_us(wh || be200_shared));
            char detail[128];
            std::snprintf(detail, sizeof(detail),
                          "no ADDBA answer after %u asks; falling back to single-frame queue", agg.asks);
            stop(detail);
          } else if (t >= agg.rest_until_us &&
                     (!agg.last_ask_us || t - agg.last_ask_us >= awdl::kBaTxAskIntervalUS) &&
                     (agg.asks == 0 || !(agg.have_sched_peer && agg.sched.shouldPause(t)))) {
            if (may_send() && (!be201_tx || !be201::unsent_tx_addba(uq, agg.peer)) && be201::mgmt_room(uq)) {
              static const uint8_t kAwdlBssid[6] = {0x00, 0x25, 0x00, 0xff, 0x94, 0x73};
              uint8_t ask[awdl::kAddbaResponseLength];
              awdl::build_addba_request(ask, agg.peer, dev_address, kAwdlBssid, agg.token, 0, 64, dev.agg_seq(),
                                        ++mgmt_seq);
              be201::queue_tx_addba(uq, ask, sizeof(ask));
              if (!be201_tx) {
                agg.asks++;
                agg.asks_total++;
                agg.last_ask_us = t;
              }
            }
          }
        }
        if (agg.step == Agg::Agreed && agg.delba) {
          agg.delbas++;
          log_agg_snapshot();
          dev.agg_enable(false);
          if (agg.pause.paused) dev.agg_pause(false);
          dev.agg_flush();
          agg.pause = awdl_sched::PeerPauseState{};
          back_to_uq();
          be201::begin_tx_negotiation(agg, t);
          if (!listener_shares_sta_channel() && !dev.promiscuous()) dev.set_promiscuous(true);
          log_line("aggregate: the peer ended our Block Ack session; asking again");
        }
        if (be201_tx && agg.step == Agg::Agreed) {
          const auto &a = dev.agg_stats();
          if (a.acked > 0) demand.acked(agg.peer);
          if (progress.expired(t, a.frames, dev.agg_queued())) {
            stop("no TX completion for five seconds");
            cooldown(agg.peer, 0);
          }
        }
        if (agg.step == Agg::Agreed) {
          const auto &a = dev.agg_stats();
          /* The BE200 keeps its session, so the idle end below never forgives
           * earlier stalls: a session that gets Block Acks does (#744). */
          if (be200_shared && a.notifs != agg.agree_notifs) agg.stalls = agg.wh_stalls = 0;
          /* Pause the peer's queue while its schedule has it away (upstream's
           * awdlCoexBaPauseStep): only while aggregate frames move or wait. */
          const bool moving = !be201_tx &&
              (agg.peer_bulk.note(t, static_cast<uint32_t>(dev.agg_stats().frames)) || agg.bulk.bulk ||
               be201::within_us(t, agg.last_agg_us, 500000));
          const bool have_peer_sched = agg.have_sched_peer && std::memcmp(agg.sched_peer, agg.peer, 6) == 0;
          const bool active_flow = be201_tx
              ? be201::agg_tx_flow_active(agg.bulk_wait_count, agg.activity.peer_burst_us, t)
              : moving || dev.agg_queued() > 0 || !agg.wait.empty();
          const bool want = active_flow && have_peer_sched && agg.sched.shouldPause(t);
          const auto before = agg.pause;
          const int change = agg.pause.step(want, t, agg.sched.pauseLimitUS(t));
          if (change && !dev.agg_pause(change > 0)) {
            agg.pause = before;
            agg.pause_errors++;
            /* A station left with transmit disabled blocks everything to the
             * peer: after five failed resumes aggregation stops. */
            if (change < 0 && ++agg.resume_failures >= 5) stop("the firmware would not resume the peer's queue");
          } else if (change < 0) {
            agg.resume_failures = 0;
          }
          const bool draining = active_flow && have_peer_sched && agg.sched.shouldDrain(t, dev.agg_queued());
          unsigned hw_cap = dev.agg_queue_cap();
          if constexpr (std::is_same_v<Dev, IwxDevice>) {
            // agg_frame_cnt_limit belongs to legacy LINK_QUALITY, not MLD TLC v6.
            // Bound outstanding TID 0 frames to one BA window on the host.
            if (dev.be201_txagg()) hw_cap = std::min<unsigned>(hw_cap, awdl::kBaWindowMax);
          }
          const unsigned limit =
              (agg.peer_window < awdl::kBaWindowMax && agg.peer_window < hw_cap) ? agg.peer_window : hw_cap;
          const unsigned agg_cap = nd_agg_depth(limit,
              have_peer_sched ? agg.sched.remainingHereUS(t) : UINT64_MAX,
              agg.stalls, (opt.fixed_rate || be201_tx) ? 0u : ladder.probation);
          bool agg_sent = false;
          std::vector<uint8_t> qos;
          const TxRate agg_r = data_rate();
          /* The station is on its access point's channel for this visit: A-MPDUs
           * sent now go unanswered, cost the firmware its rate and can end the
           * session. They wait here, as `uq` does for single frames (#744). */
          const bool visit_hold = be200_shared && yield.visiting(t);
          // Wait for the single-frame prefix, including in-flight retries.
          const bool pending_prefix = be201_tx && !agg.wait.empty() && be201::uq_has_pending_peer_data(uq, agg.peer);
          while (agg.step == Agg::Agreed && !agg.wait.empty() && !agg.pause.paused && !draining && !visit_hold &&
                 !pending_prefix && may_send() &&
                 !(be201_card && pm_yield && yield.visiting(t) &&
                   be201::mute_awdl_during_visit(be201_tx, ap_busy_logged)) &&
                 dev.agg_queued() < agg_cap) {
            auto &pending = agg.wait.front();
            const bool bulk_frame = pending.frame.size() >= 1200;
            if (!awdl::build_qos_data(pending.frame.data(), pending.frame.size(), 0, dev.agg_seq(), qos) ||
                !be201::valid_tx_frame(qos.data(), qos.size())) {
              std::move(pending).restore(uq.emplace_back());
              if (bulk_frame) --agg.bulk_wait_count;
              agg.wait.pop_front();
              if (be201_tx) break; // The fallback frame is now a pending prefix.
              continue;
            }
            // Old completions must be included in the baseline for the new send.
            if (be201_tx) {
              const bool was_armed = agg.kept.armed;
              if (!agg.kept.before_submit(dev.agg_queued(), a.frames, a.acked, pending.gen)) break;
              if (was_armed && agg.kept.checking)
                log_line("aggregate: new send on the kept Block Ack session");
            }
            if (agg_transmit(qos, agg_r) < 0) break;
            if (bulk_frame) agg.activity.submitted(t, agg.bulk_wait_count, be201_tx);
            agg.wait.pop_front();
            agg.last_agg_us = t;
            if (bulk_frame) {
              if (be201::peer_live(agg.confirmed_bulk_us, t)) agg.confirmed_bulk_us = t;
            }
            agg_sent = true;
          }
          if (agg_sent) dev.kick_agg(); /* one doorbell for the whole A-MPDU batch */
          /* The bulk send is over: end the session ourselves (DELBA), so the
           * next send asks again instead of sending A-MPDUs the peer may
           * have stopped taking (#4). */
          if (agg.step == Agg::Agreed && !agg.pause.paused && !keep_ba_session &&
              awdl::ba_tx_session_idle(agg.bulk.bulk, agg.wait.size(), dev.agg_queued(), agg.last_agg_us,
                                       agg.agreed_us, t,
                                       bz_card ? awdl::kBzBaTxIdleEndUS : awdl::kBaTxIdleEndUS)) {
            stop(agg.direct ? "direct QoS send finished" : "bulk send finished; ended our Block Ack session");
            /* This session did produce Block Acks: forgive earlier stalls, so a
             * once-broken peer does not keep aggregation off for the rest of the
             * radio's life. */
            agg.stalls = 0;
            demand.acked(agg.peer);
          }
          if (agg.step == Agg::Agreed &&
              (be201_tx ? be201::stalled(dev.agg_using_he80(), a.frames - dev.agg_queued(), a.acked)
                        : awdl::ba_tx_stalled_as_singles(a.frames - agg.agree_frames, a.notifs - agg.agree_notifs,
                                                         a.singles - agg.agree_singles))) {
            char detail[160];
            std::snprintf(detail, sizeof(detail),
                          "no Block Acks after %llu frames (%llu singles: %llu ok, %llu failed, last fail 0x%04x, rate 0x%08x); falling back to single-frame queue",
                          static_cast<unsigned long long>(a.frames - agg.agree_frames),
                          static_cast<unsigned long long>(a.singles - agg.agree_singles),
                          static_cast<unsigned long long>(a.singles_ok),
                          static_cast<unsigned long long>(a.singles_fail),
                          static_cast<unsigned>(a.last_fail_status),
                          static_cast<unsigned>(a.last_single_rate));
            if (be201_tx) {
              if (dev.agg_note_no_ba(agg.peer)) {
                // The old HE queue and TLC peer have already been retired.
                stop("HE80 A-MPDU got no Block Ack", true);
                demand.retry_now(agg.peer, now_us());
                agg.switch_pending = false;
                std::memcpy(agg.dest, agg.peer, 6);
                agg.have_dest = retry_vht = true;
              } else if (a.acked) {
                demand.acked(agg.peer);
                stop("late Block Ack during drain, preserving peer rate mode", true);
              } else {
                cooldown(agg.peer, t + awdl::kBaTxFailBackoffUS);
                stop(detail, true);
              }
            } else if (wh || be200_shared) {
              /* BE211 in Concurrent mode agrees to Block Ack but can still
               * send every A-MPDU entry as a single MPDU (2026-12-14: 128
               * frames, 0 Block Acks while the station shares the radio).
               * The old 60 s / 300 s backoff kept the transfer slow for
               * minutes. Retry a few times after a short pause; the fresh
               * negotiation also reinstalls the firmware rate table. Only
               * repeated failures fall back to the long backoff. */
              if (++agg.wh_stalls <= 3) agg.retry_us = t + 2500000;
              else agg.retry_us = awdl::ba_tx_retry_us(++agg.stalls, t);
              stop(detail);
            } else {
              /* A second stall means this card's firmware is probably not
               * reporting Block Acks (seen on an AX210, #39). Back off for a
               * long while rather than until the radio restarts: a later peer
               * or a channel change can still make aggregation work. */
              agg.retry_us = awdl::ba_tx_retry_us(++agg.stalls, t);
              stop(detail);
            }
            if (!be201_tx && agg.stalls >= awdl::kBaTxStallLimit)
              log_line("aggregate: no Block Acks again; next attempt in " +
                       std::to_string(awdl::kBaTxLongBackoffUS / 1000000) + " s");
          }
        }
      }
      if constexpr (caps.supports_station) if (opt.sta_yield && sta && yield_capable) {
        const uint64_t t = now_us();
        if (t - yield_tick_us >= (be201_card ? be201::kYieldTickUS : 100000ull)) {
          yield_tick_us = t;
          /* The station failed, rejoined or could not pause meanwhile. */
          if (yield.paused && !sta->yielded()) {
            yield.resumed(t);
            be201_yield_starter.reset_window(t);
            tx_input_filter.on_resume(t);
            rx_backlog.on_resume(t);
          }
          const auto &sp = dev.sta_params();
          /* Not on a Wi-Fi 6 (HE) link for AX203 LINK_CONFIG pause (#96);
           * PM yield (FM radios and Ma) does not touch LINK_CONFIG. */
          if (sp.he && !pm_yield && !yield_he_noted) {
            yield_he_noted = true;
            log_line("station pause for AWDL transfers: skipped on this Wi-Fi 6 link (#96)");
          }
          const bool eligible = sta->state() == WifiStation::State::Running && sp.channel &&
                                sp.channel != dev.channel() && (!sp.he || pm_yield);
          const bool hold_for_ba = (wh || be200_shared) && agg.on && agg.step == Agg::Asking;
          /* BE211: whoever uses the air decides how much of it AWDL gets. The
           * station's own byte counts are the signal, in both directions --
           * bytes from the AP (a page arriving) and bytes Windows handed us (a
           * page being asked for). The moment either moves it gets a third of
           * the air in 200 ms windows, and after kApHoldUS of quiet the
           * transfer goes back to its 4.5 s bursts. */
          bool ap_busy = false, interactive = false;
          // BE200 shares the air this way only while we send (#744): receiving
          // keeps the 4.5 s bursts it was measured with (#439).
          const bool ap_share = wh || be200_shared;
          // #695: one-way remote input can elicit only pure ACKs. Count
          // unicast RX separately so multicast cannot shorten BE201 bursts.
          if (ap_share || be201_interactive) {
            const bool down = ap_share ? ap_watch.tick(t, sta->rx_bytes())
                                       : ap_watch.tick(t, sta->rx_unicast_bytes());
            bool tx_in = false, rx_in = false;
            if (ap_share) {
              interactive = click_watch.tick(t, sta->tx_offered_bytes());
            } else {
              const auto drain_us = be201_tx || !ap_busy_logged ? be201::kRxBacklogDrainUS : be201::kFallbackRxDrainUS;
              const auto effective_tx_small = tx_input_filter.sample(t, yield.paused, input_frames, drain_us);
              tx_in = input_watch.tick(t, effective_tx_small);
              const auto effective_rx_small = rx_backlog.sample(t, yield.paused, sta->rx_small_data_frames(), drain_us);
              rx_in = rx_input_watch.tick(t, effective_rx_small);
              interactive = tx_in || rx_in;
            }
            if (be200_shared && !agg.bulk.bulk) interactive = false;
            ap_busy = (down && (!be200_shared || agg.bulk.bulk)) || interactive;
            if (ap_busy != ap_busy_logged) {
              ap_busy_logged = ap_busy;
              if (!ap_busy)
                log_line("station: the access point is quiet; back to 4.5 s AWDL bursts");
              else if (be201_tx || be201_interactive)
                log_line(std::string("station: BE201 Wi-Fi active (") +
                         (down ? "down" : tx_in && rx_in ? "tx+rx" : tx_in ? "tx" : "rx") +
                         (be201_tx ? "); firmware dynamic airtime sharing after BA warmup"
                                   : "); 200 ms AWDL bursts / 200 ms Wi-Fi visits"));
              else
                log_line(interactive ? "station: Windows is sending; short AWDL bursts after BA warmup"
                                     : "station: the access point is in use; a third of the air in 200 ms windows");
            }
          }
          bool ba_grace = be201::within_us(t, rx_ba_open_us, sta_yield::kBaGraceUS);
          if constexpr (std::is_same_v<Dev, IwxDevice>) {
            if (be201_tx)
              ba_grace = rx_bulk.any_ba_grace(t, yield.paused,
                  [&](const uint8_t *mac) { return dev.rx_ba_session_gen(mac); }, sta_yield::kBaGraceUS);
          }
          const bool defer = be201::defer_yield_for_interactive(be201_tx, ap_busy, ba_grace);
          const uint64_t busy_pause = be201_interactive ? (be201_tx ? sta_yield::kBaGraceUS :
              be201::kInputBurstUS)
              : nd_ap_pause(ba_grace, interactive, sta_yield::kBaGraceUS, sta_yield::kApBusyPauseUS);
          yield.idle_us = hold_for_ba ? 8000000ull : yield_idle_base;
          yield.max_pause_us = hold_for_ba ? 15000000ull
                             : ap_busy     ? busy_pause
                                           : yield_max_base;
          if (ap_share || be201_interactive) {
            const auto busy_visit = be201_interactive && !be201_tx ? be201::kFallbackVisitUS : sta_yield::kApBusyVisitUS;
            yield.visit_us = yield.min_back_us = ap_busy ? busy_visit : 500000ull;
          }
          if (hold_for_ba && yield.paused && !yield_ba_hold_logged) {
            log_line("station: holding the pause while Block Ack is negotiated");
            yield_ba_hold_logged = true;
          } else if (!hold_for_ba) {
            yield_ba_hold_logged = false;
          }
          sta_yield::Action a = yield.tick(t, yield_start_count(), awdl_keepalive_data, eligible && !defer);
          if constexpr (std::is_same_v<Dev, IwxDevice>) {
            if (be201_tx) dev.set_sta_visiting(ap_busy && yield.visiting(t));
          }
          if (a == sta_yield::Action::Pause && !sta->set_yield(true)) {
            yield.refused(t);
            be201_yield_starter.reset_window(t);
            tx_input_filter.on_resume(t);
            rx_backlog.on_resume(t);
            a = sta_yield::Action::None;
          } else if (a == sta_yield::Action::Resume) {
            be201_yield_starter.reset_window(t);
            tx_input_filter.on_resume(t);
            rx_backlog.on_resume(t);
            sta->set_yield(false);
          }
          if (a != sta_yield::Action::None) {
            const char *reason = defer && eligible ? "firmware dynamic airtime sharing" : sta_yield::why_name(yield.why);
            log_line(std::string("station: ") + (yield.paused ? "paused" : "back on channel " + std::to_string(sp.channel)) +
                     " (" + reason + "); " + std::to_string(yield.pauses) + " pauses, " +
                     std::to_string(yield.paused_us / 1000000) + " s paused, " +
                     std::to_string(sta->yield_dropped()) + " frames from Windows dropped");
          }
          const bool on = yield.paused && sta->yielded();
          if (on != yield_announced) {
            yield_announced = on;
            log_line(std::string("event: wifi-yield ") + (on ? "on" : "off"));
          }
        }
      }
      if constexpr (caps.supports_station) if (opt.coex_plan) {
        const uint64_t t = now_us();
        if (t - plan.tick_us >= 100000) {
          plan.tick_us = t;
          const bool up = sta && sta->state() == WifiStation::State::Running && !sta->yielded();
          /* Count unicast packets/bytes only so campus broadcast storms do not
           * steal AWDL slots during active AirDrop transfers. */
          if (up)
            plan.meter.note(t, sta->rx_unicast() + sta->tx_unicast(),
                            sta->rx_unicast_bytes() + sta->tx_unicast_bytes());
          const auto &sp = dev.sta_params();
          const bool moving = active_xfer_peer(t) != nullptr ||
                              (plan.last_data_us && t - plan.last_data_us < awdl_plan::kDataHoldUS);
          const awdl_plan::InfraClass eff_cls =
              !up      ? awdl_plan::InfraClass::Idle
              : moving ? (plan.meter.cls == awdl_plan::InfraClass::Streaming ? awdl_plan::InfraClass::Data
                                                                             : awdl_plan::InfraClass::Idle)
                       : plan.meter.cls;
          uint8_t away[16];
          const bool on = awdl_plan::plan_entries(up, sp.channel, sp.width, dev.channel(), moving, eff_cls, away);
          const uint8_t router = on ? sp.channel : 0;
          if (on != plan.active || router != plan.router_ch || std::memcmp(away, plan.away, 16) != 0) {
            std::memcpy(plan.away, away, 16);
            plan.active = on;
            plan.router_ch = router;
            plan.changes++;
            std::memcpy(plan.sched.ownAway, away, 16);
            std::memcpy(agg.sched.ownAway, away, 16);
            std::string entries;
            for (unsigned k = 0; k < 16; k++)
              if (away[k]) entries += (entries.empty() ? "" : ",") + std::to_string(k);
            log_line(on ? "coex plan: router on channel " + std::to_string(router) + " in entries " + entries +
                              (moving ? " (AWDL data, router " : " (AWDL idle, router ") +
                              (eff_cls == awdl_plan::InfraClass::Streaming ? "streaming)"
                               : eff_cls == awdl_plan::InfraClass::Data    ? "data)"
                                                                           : "idle)")
                        : std::string("coex plan: inactive (station on the AWDL channel, on 2.4 GHz, or not joined)"));
          }
        }
      }
      /* Promiscuous receive (ForbiddenItlwm PR #57):
       * - while asking for TX Block Ack: keep promiscuous + mgmt RX ON so the
       *   peer's ADDBA response is never dropped (#4);
       * - while TX Block Ack is agreed or an RX Block Ack session is open:
       *   keep promiscuous OFF continuously so Intel firmware sends hardware
       *   Block Acks and unicast ACKs;
       * - on the single-peer station path (!bz_card), retire an RX Block Ack
       *   session after 60 s without unicast data from that peer so promiscuous
       *   discovery resumes when it leaves without DELBA (MLD tracks multiple
       *   peer stations and never enables promiscuous receive). */
      if constexpr (caps.supports_rx_ba) if (!bz_card) {
        const uint64_t t_now = now_us();
        if constexpr (std::is_same_v<Dev, IwxDevice>) {
          if (dev.retire_idle_rx_ba(t_now, awdl::kBaRxIdleEndUS)) {
            uint8_t ev_peer[6] = {};
            uint8_t ev_tid = 0;
            while (dev.take_closed_rx_ba(ev_peer, ev_tid)) queue_recipient_delba(ev_peer, ev_tid);
            log_line("Block Ack: receive session idle for 60 s, closed");
          }
        } else {
          bool any_ba = false;
          for (unsigned t = 0; t < 8; t++) any_ba |= dev.rx_ba_open(t);
          if (any_ba && !rx_ba_open_us) rx_ba_open_us = t_now;
          if (any_ba && awdl::ba_rx_idle_retire_applicable(bz_card, rx_ba_open_us, last_rx_ucast_us, t_now)) {
            bool still_open = false, any_closed = false;
            for (unsigned t = 0; t < 8; t++) {
              if (!dev.rx_ba_open(t)) continue;
              const bool removed = dev.remove_rx_ba(t);
              if (!removed || dev.rx_ba_open(t)) {
                still_open = true;
                continue;
              }
              any_closed = true;
              if (have_rx_ba_peer) queue_recipient_delba(rx_ba_peer, static_cast<uint8_t>(t));
            }
            if (any_closed) log_line("Block Ack: receive session idle for 60 s, closed");
            if (!still_open) {
              rx_ba_open_us = 0;
              last_rx_ucast_us = 0;
              have_rx_ba_peer = false;
            } else {
              rx_ba_open_us = t_now;
            }
          } else if (!any_ba) {
            rx_ba_open_us = 0;
            have_rx_ba_peer = false;
          }
        }
      }
      if constexpr (std::is_same_v<Dev, IwxDevice>) {
        dev.set_awdl_transfer_active(active_xfer_peer(now_us()) != nullptr);
      }
      if constexpr (caps.supports_promiscuous_toggle) {
        bool any_ba = false;
        if constexpr (caps.supports_rx_ba) {
          for (unsigned t = 0; t < 8; t++) any_ba |= dev.rx_ba_open(t);
        }
        bool peer_station_active = false;
        const bool same_chan_sta = listener_shares_sta_channel();
        if constexpr (std::is_same_v<Dev, IwxDevice>) {
          const uint64_t t_now = now_us();
          if (!bz_card) {
            peer_station_active = dev.any_peer_station_active(t_now, awdl::kBaRxIdleEndUS, agg.activity.last_peer_us);
          }
          const bool have_peer_sched =
              agg.have_sched_peer && std::memcmp(agg.sched_peer, agg.peer, 6) == 0;
          const bool want_probe = same_chan_probe.active(
              same_chan_sta, agg.on && agg.step == Agg::Asking, agg.token, agg.asks, t_now,
              have_peer_sched && agg.sched.shouldPause(t_now));
          if (want_probe != dev.same_channel_probe()) dev.set_same_channel_probe(want_probe);
        }
        const bool want_promisc = awdl::want_promiscuous(agg.on && agg.step == Agg::Asking,
                                                         agg.on && agg.step == Agg::Agreed,
                                                         any_ba, peer_station_active, same_chan_sta);
        if (want_promisc != dev.promiscuous()) dev.set_promiscuous(want_promisc);
      }
      {
        if constexpr (caps.supports_country_notice) {
          std::string learned;
          if (dev.answer_country_notice(&learned) && learned.size() == 2 && learned != "00" && learned != have_country) {
            have_country = learned;
            log_line("event: country " + have_country); /* the service keeps two letters only */
          }
        }
        /* The channel's state as the firmware now gives it: a country taken
         * (or withdrawn) shows up here, and may_send() follows. */
        const bool open = radio::channel_active(dev.channel(), chan_flags(dev.channel()));
        if (open != channel_open) {
          channel_open = open;
          log_line(std::string("event: channel ") + std::to_string(dev.channel()) + (open ? " active" : " passive"));
        }
      }
      if (!want_country.empty() && want_country != have_country) {
        /* A peer's country (TLV 12) is applied only where the card takes one;
         * elsewhere it is dropped, as a refused one is. */
        if constexpr (caps.supports_set_country) {
          if (dev.set_country(want_country)) {
            have_country = want_country;
            log_line("event: country " + have_country);
          }
        }
        want_country.clear();
      }
      if (sta) {
        sta->tick(now_us());
        /* Against the last state published, not the one before tick(): a
         * deauthentication or rejoin changes it while frames are handled
         * (Codex review #14). */
        if (sta->state() != published_wifi) {
          published_wifi = sta->state();
          /* Before "failed", so the service knows the cause when it sees the failure (#97). */
          if (published_wifi == WifiStation::State::Failed && !sta->unsupported().empty())
            log_line("event: wifi-unsupported " + sta->unsupported());
          log_line(std::string("event: wifi ") + sta->state_name());
        }
        if constexpr (caps.supports_station) if (!sta->yielded()) {
          bool can_tx = true;
          if constexpr (std::is_same_v<Dev, IwxDevice>) can_tx = dev.sta_tx_mgmt_has_room();
          std::vector<uint8_t> ans;
          while (can_tx && sta->take_addba(ans)) {
            TxRate r;
            const bool prot = ans.size() > 1 && (ans[1] & 0x40) != 0;
            if (dev.sta_transmit(ans.data(), ans.size(), r, prot) < 0) {
              sta->requeue_addba(std::move(ans));
              break;
            }
            if constexpr (std::is_same_v<Dev, IwxDevice>) can_tx = dev.sta_tx_mgmt_has_room();
          }
        }
        const WifiStation::State st = sta->state();
        const bool joining = st != WifiStation::State::Idle && st != WifiStation::State::Running &&
                             st != WifiStation::State::Failed;
        if (joining || sta->tx_pending()) busy = true;
      }
      if constexpr (std::is_same_v<Dev, IwxDevice>) {
        if (dev.keep_on_channel()) busy = true;
        /* A listener add deferred while a firmware scan ran. */
        if (dev.listener_pending() && !dev.scan_running()) dev.listener_ensure("firmware scan");
      }
      update_listener();
      if constexpr (std::is_same_v<Dev, IwxDevice>) {
        // Peer eviction, TLC handoff and stall recovery all run on this
        // thread. Queue only after releasing the NIC lock, before pump().
        if (bz_card && listener_ready) {
          dev.drain_bz_rx_delba(queue_recipient_delba);
        } else if (listener_ready) {
          uint8_t ev_peer[6] = {};
          uint8_t ev_tid = 0;
          while (dev.take_closed_rx_ba(ev_peer, ev_tid)) queue_recipient_delba(ev_peer, ev_tid);
        }
      }
      if (listener_ready && may_send()) recipient_delbas.flush(try_recipient_delba);
      if (pump()) busy = true;
      const bool uq_held = pm_yield && yield.visiting(now_us()) &&
                           (!be201_card || be201::mute_awdl_during_visit(be201_tx, ap_busy_logged));
      if (be201::tx_queues_busy(may_send(), slots.inflight() || agg_queued() > 0,
                                (!uq.empty() && !uq_held) || !agg.wait.empty())) busy = true;
      {
        const uint64_t t_end = now_us(), d = t_end - loop_mark;
        loop_mark = t_end;
        loop_rounds++;
        loop_us_sum += d;
        if (d > loop_us_max) loop_us_max = d;
      }
      if (busy) {
        idle_rounds = 0;
      } else if (++idle_rounds > 200) {
        if (pipe.arm_shm_tx_wait()) {
          HANDLE wakes[2] = {};
          DWORD nwake = 0;
          if (inbox.wake_event()) wakes[nwake++] = inbox.wake_event();
          if (pipe.shm_tx_event()) wakes[nwake++] = pipe.shm_tx_event();
          if (nwake) WaitForMultipleObjects(nwake, wakes, FALSE, 1);
          else Sleep(1);
          pipe.disarm_shm_tx_wait();
        }
      } else {
        SwitchToThread();
      }
      const uint64_t now = GetTickCount64();
      bool sta_joining = false;
      if (sta) {
        const WifiStation::State st = sta->state();
        sta_joining = st != WifiStation::State::Idle && st != WifiStation::State::Running &&
                      st != WifiStation::State::Failed;
      }
      if (opt.fast_unlock && may_send()) discovery_scans = radio::kMaxPassiveDiscoveryScans;
      const unsigned discovery_due =
          radio::passive_discovery_scan_delay_ms(opt.fast_unlock, discovery_scans, sta_joining);
      if (discovery_due && now >= discovery_from + discovery_due) {
        if (!opt.fast_unlock) {
          /* The default, unchanged: due once, whatever happens. */
          discovery_scans++;
          if (radio::should_start_passive_discovery_scan(may_send(), scan_started, scan_wanted, caps)) {
            log_line("channel " + std::to_string(dev.channel()) + " is passive: scanning once so the firmware can learn the country");
            scan_wanted = true;
            scan_ssid.clear();
          }
        } else if (may_send()) {
          discovery_scans = radio::kMaxPassiveDiscoveryScans; /* unlocked: no more scans */
        } else if (radio::should_start_passive_discovery_scan(false, scan_started, scan_wanted, caps)) {
          discovery_scans++;
          log_line("channel " + std::to_string(dev.channel()) + " is passive: fast discovery scan " +
                   std::to_string(discovery_scans) + " of " + std::to_string(radio::kMaxPassiveDiscoveryScans) +
                   " so the firmware can learn the country");
          scan_wanted = true;
          scan_ssid.clear();
          fast_discovery_wanted = true;
        }
        /* Otherwise a scan is on its way (it hears Country elements too) or
         * this backend has no firmware scan: asked again next tick. */
      }
      if (scan_wanted && !scan_started) {
        scan_wanted = false;
        fast_discovery_running = fast_discovery_wanted;
        fast_discovery_wanted = false;
        bool started = false;
        if constexpr (caps.supports_umac_scan) {
          if (fast_discovery_running)
            started = dev.umac_scan(fast_channels, fast_channel_count, nullptr, 0, dev.hw_address().data());
          else
            started = dev.umac_scan(kScanChannels, sizeof(kScanChannels), scan_ssid.data(), scan_ssid.size(),
                                    dev.hw_address().data());
        }
        scan_started_ms = now;
        scan_started = true;
        /* A fast discovery scan is not the service's Wi-Fi list: it covers 11
         * channels, and a partial list would make a pending "connect to X"
         * fail as not found (Supervisor.AfterScan). So no scan events for it. */
        if (fast_discovery_running) {
          log_line(started ? "fast discovery scan started (" + std::to_string(fast_channel_count) + " channels)"
                           : std::string("fast discovery scan did not start"));
          if (!started) {
            scan_started = false;
            fast_discovery_running = false;
          }
        } else {
          log_line(started ? "event: scan-started" : "event: scan-started (beacons on this channel only)");
        }
      }
      bool scan_running = false;
      if constexpr (caps.supports_umac_scan) scan_running = scan_started && dev.scan_running();
      const bool scan_complete = radio::is_scan_complete(scan_started, scan_running, now - scan_started_ms, caps);
      if (scan_complete && fast_discovery_running) {
        scan_started = false;
        fast_discovery_running = false;
        log_line("fast discovery scan done; channel " + std::to_string(dev.channel()) +
                 (may_send() ? " now allows sending" : " still passive"));
      } else if (scan_complete) {
        scan_started = false;
        unsigned n = 0;
        for (const auto &[bssid, b] : bss_seen) {
          if (now - b.seen_ms > 120000 || b.ssid.empty()) continue;
          std::string hex;
          char h[3];
          for (unsigned char c : b.ssid) {
            std::snprintf(h, sizeof(h), "%02x", c);
            hex += h;
          }
          log_line("event: bss " + bssid + " " + std::to_string(b.channel) + " " + std::to_string(b.dbm) + " " +
                   b.security + " " + hex);
          n++;
        }
        log_line("event: scan-done " + std::to_string(n));
      }
      if (now - last_health >= 1000) {
        last_health = now;
        dev.check_health();
        if constexpr (std::is_same_v<Dev, IwxDevice>) {
          if (initial_address.timed_out(dev.listener_waiting_after_association(), client_connected, now)) {
            log_line("timed out waiting for the initial AWDL address; stopping for service retry");
            failed = true;
            g_stop = true;
            break;
          }
        }
      }
      if (now - last_report >= 5000) {
        last_report = now;
        const TxStats &s = dev.tx_stats();
        bool promiscuous = true; /* without the toggle the backend never turns it off */
        if constexpr (caps.supports_promiscuous_toggle) promiscuous = dev.promiscuous();
        log_line("rx: " + std::to_string(rx_all) + " frames, " + std::to_string(rx_awdl) +
                 " AWDL action frames (" + std::to_string(rx_psf) + " PSF, " + std::to_string(rx_mif) +
                 " MIF; last " + std::to_string(awdl_dbm) + " dBm), " +
                 std::to_string(rx_to_us) + " addressed to us, " + std::to_string(rx_data) +
                 " data" +
                 (rx_fcs ? ", FCS removed " + std::to_string(rx_fcs) : "") +
                 (rx_mif_tail ? ", MIF bad tail " + std::to_string(rx_mif_tail) : "") +
                 (rx_mif_nover ? ", MIF without version " + std::to_string(rx_mif_nover) : ""));
        if constexpr (std::is_same_v<Dev, IwxDevice>) {
          const auto &ro = dev.reorder_stats();
          if (ro.in_order || ro.held || ro.dropped_old || ro.notifications)
            log_line("reorder: " + std::to_string(ro.in_order) + " in order, " +
                     std::to_string(ro.held) + " held, " + std::to_string(ro.released) +
                     " released (" + std::to_string(ro.timed_out) + " by timeout), " +
                     std::to_string(ro.dropped_old) + " old dropped, " +
                     std::to_string(ro.notifications) + " release notifications");
        }
        if (opt.coex_plan)
          log_line(std::string("coex plan: ") + (plan.active ? "active" : "inactive") + "; " +
                   std::to_string(plan.rewritten) + " sync frames rewritten, " + std::to_string(plan.silenced) +
                   " held in router entries, " + std::to_string(plan.unaligned) + " out of step, " +
                   std::to_string(plan.stale) + " without a peer schedule; router " +
                   std::to_string(plan.meter.pps) + " pkt/s, " + std::to_string(plan.meter.avg) + " B avg");
        log_line("tx: " + std::to_string(s.submitted) + " submitted, " + std::to_string(s.acked) +
                 " done, " + std::to_string(s.failed) + " failed; unicast: " + std::to_string(resent) +
                 " resent, " + std::to_string(gave_up) + " given up, " + std::to_string(uq.size()) +
                 " waiting, " + std::to_string(uq_dropped) + " dropped, " +
                 std::to_string(missing_status) + " missing TX status; rate step " +
                 std::to_string(ladder.step) + " (" + std::to_string(ladder.ups) + " up, " +
                 std::to_string(ladder.downs) + " down); BA answers " + std::to_string(ba_answers) +
                 (ba_declined ? ", " + std::to_string(ba_declined) + " declined" : "") +
                 (promiscuous ? "" : ", promiscuous off") +
                 (tx_held_passive ? "; " + std::to_string(tx_held_passive) + " held (passive channel)" : ""));
        if constexpr (caps.supports_aggregate) if (agg.on) log_agg_snapshot();
        if (sta) {
          const auto &r = sta->rx_stats();
          const auto ws = sta->tap().write_stats();
          unsigned sta_acked = 0, sta_failed = 0, sta_submitted = 0;
          uint32_t sta_tx_ba = 0, sta_tx_rate = 0;
          if constexpr (caps.supports_station) {
            sta_acked = dev.sta_tx_acked();
            sta_failed = dev.sta_tx_failed();
            sta_submitted = dev.sta_tx_submitted();
            if constexpr (std::is_same_v<Dev, IwxDevice>) {
              sta_tx_ba = dev.sta_tx_ba_notifs();
              sta_tx_rate = dev.sta_tx_last_rate();
            }
          }
          char txr[32];
          std::snprintf(txr, sizeof(txr), "0x%08x", sta_tx_rate);
          /* "N submitted" here, no longer in the "tx:" line (#11): those
           * frames are the station's, not AWDL's. */
          const auto sta_air = [&]() -> std::string {
            if constexpr (std::is_same_v<Dev, IwxDevice>)
              return "air " + std::to_string(dev.sta_tx_media_us()) + " us, retries " +
                     std::to_string(dev.sta_tx_retries()) + ", RTS fails " + std::to_string(dev.sta_tx_rts_fail()) +
           "; ring full " + std::to_string(dev.sta_ring_full()) + ", queued " + std::to_string(dev.sta_ring_queued()) +
           ", paused drops " + std::to_string(dev.sta_pause_dropped()) + "; ";
            else
              return std::string();
          };
          log_line(std::string("wifi: ") + sta->state_name() + ", " + std::to_string(sta->rx_packets()) +
                   " packets in, " + std::to_string(sta->tx_packets()) + " out; frames to the AP " +
                   std::to_string(sta_submitted) + " submitted, " +
                   std::to_string(sta_acked) + " acknowledged, " + std::to_string(sta_failed) +
                   " not (txBA " + (sta->tx_ba_firmware() ? "firmware" : sta->tx_ba_active() ? "on" : "off") + ", BAs " + std::to_string(sta_tx_ba) +
                   ", txRate " + txr + "); from the AP " + std::to_string(r.data) + " data frames (" + std::to_string(r.unicast) + " unicast), " + std::to_string(r.amsdu) +
                   " A-MSDU, dropped " + std::to_string(r.undecrypted) + " undecrypted, " +
                   std::to_string(r.not_llc) + " not LLC, " + std::to_string(r.tap_failed) + " TAP; TAP writes " +
                   std::to_string(ws.writes) + ", queue max " +
                   std::to_string(ws.queued_max) + ", drops " +
                   std::to_string(ws.drops) + ", failed " +
                   std::to_string(ws.failed) + ", write avg " +
                   std::to_string(ws.writes ? ws.total_us / ws.writes : 0) +
                   " us, max " + std::to_string(ws.max_us) + " us; " + sta_air() + "TAP reads " + std::to_string(tap_reads.load()) +
                   ", inbox high " + std::to_string(inbox_high.exchange(0)) + ", inbox full " +
                   std::to_string(tap_inbox_full.load()) + "; loop " + std::to_string(loop_rounds) + " rounds, avg " +
                   std::to_string(loop_rounds ? loop_us_sum / loop_rounds : 0) + " us, max " +
                   std::to_string(loop_us_max) + " us; TX wait " +
                   std::to_string(sta->tx_wait_queued()) + " queued, " +
                   std::to_string(sta->tx_wait_dropped()) + " dropped; last rate 0x" +
                   std::to_string(r.last_rate) + " width " + std::to_string(r.last_rate_width) +
                   ", mcs " + std::to_string(r.last_rate_mcs));
          loop_rounds = loop_us_sum = loop_us_max = 0;
          /* Stall watchdog: Windows keeps sending but nearly nothing comes
           * back while the link still looks fine (hardware, 2026-11-17:
           * after ~40 minutes, 300-600 packets a minute out against 50-100
           * in, until the station was joined again). Two minutes of that
           * and the station joins again; at most once every 10 minutes.
           * Unicast only: Windows' own multicast never gets answers. The
           * service's gateway probe is the main check; this is the fallback. */
          if (sta->state() == WifiStation::State::Running) {
            const uint64_t in = sta->rx_unicast(), out = sta->tx_unicast();
            stall_hist.push_back({in, out});
            if (stall_hist.size() > 25) stall_hist.pop_front(); /* 2 minutes of 5 s reports */
            if (stall_hist.size() == 25) {
              const uint64_t din = in - stall_hist.front().first, dout = out - stall_hist.front().second;
              /* A diagnostic only (Codex review #17): a healthy upload looks
               * the same. Recovery is the service's gateway probe ("rejoin"). */
              if (dout >= 200 && din * 10 < dout && now - last_rejoin > 600000) {
                last_rejoin = now;
                log_line("wifi: few unicast replies (" + std::to_string(dout) + " out, " + std::to_string(din) +
                         " in over 2 minutes)");
              }
            }
          } else {
            stall_hist.clear();
          }
        }
      }
    }
    if (sta) sta->stop();
    if (tap_thread.joinable()) {
      g_stop = true;
      tap_thread.join();
    }
    if (!dev.healthy()) {
      bool listener_restart = false;
      if constexpr (std::is_same_v<Dev, IwxDevice>) listener_restart = dev.listener_restart_requested();
      log_line(listener_restart ? "restarting for a fresh firmware boot (late listener)"
                                : "the card stopped answering or the firmware failed");
    }
    bool clean = true;
    if constexpr (std::is_same_v<Dev, IwxDevice>) clean = dev.stop();
    else dev.stop();
    if (!clean) {
      failed = true;
      log_line("device stop did not complete cleanly; a PnP restart is required");
    }
    };
    IwxDevice idev(log_line);
    run(idev);
    g_stop = true;
  });

  /* Wait for the card before taking clients, so HELLO tells the truth. */
  while (!ready && !failed && !stopping()) Sleep(10);

  std::vector<uint8_t> payload;
  while (!stopping() && pipe.wait_for_client()) {
    radio_link_hello hello{RADIO_LINK_VERSION, opt.channel,
                           static_cast<uint8_t>(opt.channel <= 14 ? 20 : opt.width),
                           {pipe.shm_cap_flag(), 0}};
    if (!pipe.send(RADIO_LINK_HELLO, {reinterpret_cast<const uint8_t *>(&hello), sizeof(hello)})) {
      pipe.drop_client();
      continue;
    }
    client_connected = true;
    log_line("client connected (shm=" + std::to_string(pipe.shm_cap_flag()) + ")");
    radio_link_header header{};
    while (!stopping() && pipe.read_exact(&header, sizeof(header))) {
      if (header.length > RADIO_LINK_MAX_PAYLOAD) {
        log_line("client sent an oversized message");
        break;
      }
      payload.resize(header.length);
      if (header.length && !pipe.read_exact(payload.data(), header.length)) break;
      const bool address = header.type == RADIO_LINK_SET_ADDRESS && header.length == 6;
      if (!initial_address.admit(address, inbox.size())) continue;
      inbox.push({header.type, std::move(payload)});
      payload = std::vector<uint8_t>();
    }
    client_connected = false;
    {
      std::lock_guard<std::mutex> l(filter_mutex);
      have_filter = false;
    }
    log_line("client gone");
    pipe.drop_client();
  }
  g_stop = true;
  device_thread.join();
  timeEndPeriod(1);
  return failed ? 1 : 0;
}
