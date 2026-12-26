// SPDX-License-Identifier: GPL-2.0-only
/* Checks that need no card: the firmware ABI struct sizes the driver depends
 * on, that each bundled Qu/QuZ firmware parses into the section layout
 * and command versions the bring-up expects, and the radio backend contract
 * (tests/radio_backend_test.h).
 * Usage: iwx_selftest <firmware dir> */
#include <cstdio>
#include <deque>
#include <string>

#include "../src/iwx.h"
#include "../src/iwxreg.h"
#include "../src/iwx_igtk_cmd.h"
#include "../src/iwx_mld_cmd.h"
#include "../src/be201_tx_agg.h"
#include "../src/iwx_channel.h"
#include "../src/iwx_pci.h"
#include "../src/iwx_soc.h"
#include "../src/iwx_listener.h"
#include "dma_runs.h"
#include "../src/cards.h"
#include "../src/fw.h"
#include "awdl_policy.h"
#include "coex_plan.h"
#include "sta_yield.h"
#include "../src/iwx_input.h"
#include "crypto.h"
#include "rx_reorder.h"
#include "wpa3.h"
#include "sta_he.h"
#include "wifi_sta.h"
#include "sta_mac_nat.h"
#include "sta_tx_policy.h"
#include "radio_backend_test.h"
#include <cstring>
#include <vector>

static int failures = 0;

struct IwxRxTest {
  static void send_release(IwxDevice &dev, bool bar, uint16_t nssn);
  static void awdl_replacement(const std::vector<uint8_t> &mpdu);
  static void close_reorder(const std::vector<uint8_t> &mpdu);
  static void releases(const std::vector<uint8_t> &mpdu);
  static void batch(const std::vector<uint8_t> &mpdu);
};

struct Deferred {
  bool raw;
  uint32_t reorder_data;
  bool release = false, cancelled = false;
  uint8_t release_baid = 0;
  uint16_t release_nssn = 0;
  uint64_t seq = 0;
};

#define EXPECT_SIZE(type, n)                                                            \
  do {                                                                                  \
    if (sizeof(type) != (n)) {                                                          \
      std::printf("FAIL sizeof(%s) = %zu, expected %d\n", #type, sizeof(type), (n));    \
      failures++;                                                                       \
    } else {                                                                            \
      std::printf("ok   sizeof(%s) = %d\n", #type, (n));                                \
    }                                                                                   \
  } while (0)

int main(int argc, char **argv) {
  EXPECT_SIZE(IgtkCmdV2, 52);
  // Compare the entire firmware command against bytes, not a second C++ struct.
  const uint8_t test_igtk[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
  for (unsigned id : {4u, 5u}) {
    const auto cmd = iwx_igtk_cmd_v2(id, test_igtk, 0x060504030201ULL);
    uint8_t expected[52] = {2};
    std::memcpy(expected + 4, test_igtk, 16);
    expected[36] = static_cast<uint8_t>(id);
    // AP station 0 at offset 40; little-endian receive sequence at 44.
    for (unsigned i = 0; i < 6; ++i) expected[44 + i] = static_cast<uint8_t>(i + 1);
    if (std::memcmp(&cmd, expected, sizeof(expected)) != 0) {
      std::printf("FAIL MGMT_MCAST_KEY v2 wire image for slot %u\n", id);
      ++failures;
    }
  }
  static_assert(iwx_primary80_position(140) == IWX_PHY_VHT_CTRL_POS_1_ABOVE);
  static_assert(iwx_primary80_position(136) == IWX_PHY_VHT_CTRL_POS_1_BELOW);
  static_assert(iwx_primary80_position(144) == IWX_PHY_VHT_CTRL_POS_2_ABOVE);
  static_assert(iwx_primary80_position(149) == IWX_PHY_VHT_CTRL_POS_2_BELOW);
  static_assert(iwx_primary80_position(14) == -1 && iwx_primary80_position(146) == -1);
  static_assert(cards::ty_tx_ba_offload(0x420, 256, true, 3));
  static_assert(!cards::ty_tx_ba_offload(0x420, 128, true, 3));
  static_assert(!cards::ty_tx_ba_offload(0x430, 256, true, 3));
  static_assert(!cards::ty_tx_ba_offload(0x420, 256, false, 3));
  static_assert(!cards::ty_tx_ba_offload(0x420, 256, true, 4));
  static_assert(cards::is_ax201_sof_hr2(0x7AF0, 0x00748086, 0x430, 0x0010a100));
  static_assert(!cards::is_ax201_sof_hr2(0x7AF0, 0x00741028, 0x430, 0x0010a100));
  static_assert(!cards::is_ax201_sof_hr2(0x7AF0, 0x00740000, 0x430, 0x0010a100));
  static_assert(!cards::is_ax201_sof_hr2(0x7AF0, 0x00748086, 0x370, 0x0010a100));
  static_assert(!cards::is_ax201_sof_hr2(0x7AF0, 0x00748086, 0x430, 0x0010d000));
  static_assert(!cards::is_ax201_sof_hr2(0x7AF0, 0x00748086, 0x430, 0x1010a100));
  static_assert(!cards::is_ax201_sof_hr2(0x7AF0, 0x00908086, 0x430, 0x0010a100));
  static_assert(!cards::is_ax201_sof_hr2(0x43F0, 0x00748086, 0x354, 0x0010a100));
  static_assert(iwx_soc_ltr_flags(cards::kLtr200, true, 2) == 0x04);
  static_assert(iwx_soc_ltr_flags(cards::kLtr200, true, 1) == 0);
  static_assert(iwx_soc_ltr_flags(cards::kLtr200, true, IWX_FW_CMD_VER_UNKNOWN) == 0);
  static_assert(iwx_soc_ltr_flags(cards::kLtr200, false, 2) == 0);
  static_assert(iwx_soc_ltr_flags(IWX_SOC_FLAGS_LTR_APPLY_DELAY_2500, false, 2) == 0);
  if (iwx_pci_subsystem_id(L"PCI\\VEN_8086&DEV_7AF0&SUBSYS_00748086&REV_11\\3&1") != 0x00748086 ||
      iwx_pci_subsystem_id(L"PCI\\VEN_8086&DEV_7AF0&SUBSYS_00741028") != 0x00741028 ||
      iwx_pci_subsystem_id(L"PCI\\VEN_8086&DEV_7AF0&SUBSYS_00748086\\3&1") != 0x00748086 ||
      iwx_pci_subsystem_id(L"PCI\\VEN_8086&DEV_7AF0\\SUBSYS_00748086") ||
      iwx_pci_subsystem_id(L"PCI\\VEN_8086&DEV_7AF0&SUBSYS_007480860") ||
      iwx_pci_subsystem_id(L"PCI\\VEN_8086&DEV_7AF0&SUBSYS_0074808") ||
      iwx_pci_subsystem_id(L"PCI\\VEN_8086&DEV_7AF0&SUBSYS_00748086X")) {
    std::printf("FAIL PCI subsystem field or boundary\n");
    failures++;
  }
  {
    /* An early 4-page ring must not consume the only 8-page firmware span,
     * and RX's individual pages cannot take either reservation. */
    DmaRuns runs;
    runs.reset({100,101,102,103,104,105,106,107, 200,201,202,203, 300});
    const bool impossible = runs.reserve({9}).has_value();
    auto planned = runs.reserve({4, 8});
    if (impossible || !planned || planned->count(4) != 1 || planned->count(8) != 1 ||
        planned->find(4)->second != 8 || planned->find(8)->second != 0 ||
        runs.take(1) != std::optional<size_t>{12} || runs.take(1)) {
      std::printf("FAIL fragmented DMA runs (#30)\n");
      failures++;
    } else {
      std::printf("ok   fragmented DMA runs preserve firmware and rings (#30)\n");
    }
  }
  /* Sizes from Linux iwlwifi's fw/api headers for the same API versions. */
  EXPECT_SIZE(iwx_tfh_tb, 10);
  EXPECT_SIZE(iwx_tfh_tfd, 256);
  EXPECT_SIZE(iwx_cmd_header, 4);
  EXPECT_SIZE(iwx_cmd_header_wide, 8);
  EXPECT_SIZE(iwx_device_cmd, 324);
  EXPECT_SIZE(iwx_tx_cmd_gen2, 20);
  EXPECT_SIZE(iwx_rb_status, 12);
  EXPECT_SIZE(iwx_tx_queue_cfg_cmd, 24);
  EXPECT_SIZE(iwx_tx_queue_cfg_rsp, 8);
  EXPECT_SIZE(iwx_binding_cmd, 28);
  EXPECT_SIZE(iwx_phy_context_cmd, 32);
  EXPECT_SIZE(iwx_add_sta_cmd, 48); /* ADD_STA_CMD_API_S_VER_10 */
  EXPECT_SIZE(iwx_mcc_update_cmd, 28);
  EXPECT_SIZE(iwx_alive_resp_v4, 0x74);
  EXPECT_SIZE(iwx_tx_resp, 44);
  {
    // Windows negotiated GCMP-256. Only a mixed AP can offer us CCMP-128.
    WifiBeacon beacon;
    if (beacon.offers_ccmp128()) failures++;
    for (uint8_t group : {uint8_t{4}, uint8_t{9}}) {
      for (uint8_t second : {uint8_t{4}, uint8_t{9}}) {
        std::vector<uint8_t> frame(36);
        frame.insert(frame.end(), {48, 22, 1, 0, 0, 15, 172, group, 2, 0, 0, 15, 172, 9,
                                   0, 15, 172, second, 1, 0, 0, 15, 172, 2});
        beacon.parse(frame.data(), frame.size());
        if (beacon.offers_ccmp128() != (group == 4 && second == 4)) {
          std::printf("FAIL GCMP-256 AP group %u second pairwise %u\n", group, second);
          failures++;
        }
      }
    }
    // Overlong suite counts must not hide later HT and WMM elements.
    for (unsigned count_offset : {6u, 12u}) {
      std::vector<uint8_t> frame(36);
      frame.insert(frame.end(), {48, 18, 1, 0, 0, 15, 172, 4, 1, 0, 0, 15, 172, 4,
                                 1, 0, 0, 15, 172, 2, 45, 26});
      frame[38 + count_offset] = 8;
      frame.resize(frame.size() + 26);
      frame.insert(frame.end(), {221, 6, 0, 0x50, 0xf2, 2, 0, 1});
      WifiBeacon ap;
      ap.parse(frame.data(), frame.size());
      if (!ap._ap_ht || !ap._ap_wmm || ap._ap_pairwise != sta_rsn::Pairwise::Other || ap._ap_akms) {
        std::printf("FAIL malformed RSN count at %u followed by HT/WMM\n", count_offset);
        failures++;
      }
    }
    using sta_rsn::Pairwise;
    const uint8_t suites[] = {0, 0x0f, 0xac, 9, 0, 0x0f, 0xac, 4, 0, 0x50, 0xf2, 9};
    if (sta_rsn::pairwise(suites, 1) != Pairwise::Gcmp256 ||
        sta_rsn::pairwise(suites, 2) != Pairwise::Ccmp128 ||
        sta_rsn::pairwise(suites + 8, 1) != Pairwise::Other) {
      std::printf("FAIL RSN pairwise CCMP selection and GCMP-256 diagnosis\n");
      failures++;
    }
  }
  /* AX210 family */
  EXPECT_SIZE(iwx_tx_cmd_gen3, 28);          /* TX_CMD_API_S_VER_8 */
  EXPECT_SIZE(iwx_rx_transfer_desc, 16);
  EXPECT_SIZE(iwx_rx_completion_desc, 32);
  EXPECT_SIZE(iwx_gen3_bc_tbl, 2048);
  EXPECT_SIZE(iwx_context_info_gen3, 104);   /* IPC_CONTEXT_INFO_S */
  EXPECT_SIZE(iwx_alive_resp_v5, 0x74 + 12); /* v4 + sku_id */
  /* Bz family (BE200) and MLD API */
  EXPECT_SIZE(iwx_rx_completion_desc_bz, 4);
  EXPECT_SIZE(iwx_bz_bc_tbl, 8192);
  EXPECT_SIZE(iwx_prph_scratch_mem_desc_addr_array, 256);
  EXPECT_SIZE(iwx_mac_config_cmd, 52);       /* MAC_CONTEXT_CONFIG_CMD_API_S_VER_2 / _VER_3 */
  EXPECT_SIZE(iwx_link_config_cmd, 208);     /* LINK_CONTEXT_CONFIG_CMD_API_S_VER_1..9 */
  EXPECT_SIZE(iwx_sta_cfg_cmd_v1, 96);       /* STA_CMD_API_S_VER_1 */
  EXPECT_SIZE(iwx_sta_cfg_cmd_v2, 104);      /* STA_CMD_API_S_VER_2 */
  EXPECT_SIZE(iwx_remove_sta_cmd, 4);        /* REMOVE_STA_API_S_VER_1 */
  EXPECT_SIZE(iwx_rlc_config_cmd, 32);       /* RLC_CONFIG_CMD_API_S_VER_2 */
  EXPECT_SIZE(iwx_mcc_update_resp_v8, 24);   /* LAR_UPDATE_MCC_CMD_RESP_S_VER_8 */
  EXPECT_SIZE(iwx_rx_baid_cfg_cmd, 16);      /* RX_BAID_ALLOCATION_CONFIG_CMD_API_S_VER_2 */
  EXPECT_SIZE(iwx_rx_baid_cfg_resp, 4);      /* RX_BAID_ALLOCATION_RESPONSE_API_S_VER_1 */
  EXPECT_SIZE(iwx_scd_queue_cfg_cmd, 36);    /* TX_QUEUE_CFG_CMD_API_S_VER_3 */
  EXPECT_SIZE(iwx_sec_key_cmd, 80);          /* SEC_KEY_CMD_API_S_VER_1 */
  EXPECT_SIZE(iwx_tlc_config_cmd_v4, 28);    /* TLC_MNG_CONFIG_CMD_API_S_VER_4 */
  EXPECT_SIZE(iwx_mac_config_cmd_v4, 56);
  static_assert(offsetof(iwx_mac_config_cmd_v4, nic_not_ack_enabled) == 0x20);
  static_assert(offsetof(iwx_mac_config_cmd_v4, client.is_assoc) == 0x24);
  static_assert(offsetof(iwx_mac_config_cmd_v4, client.assoc_id) == 0x28);
  static_assert(offsetof(iwx_link_config_cmd, modify_mask) == 0x18);
  static_assert(offsetof(iwx_link_config_cmd, cck_rates) == 0x24);
  static_assert(offsetof(iwx_link_config_cmd, ofdm_rates) == 0x28);
  static_assert(offsetof(iwx_link_config_cmd, qos_flags) == 0x38);
  static_assert(offsetof(iwx_link_config_cmd, ac) == 0x3c && sizeof(iwx_ac_qos) == 8);
  static_assert(offsetof(iwx_sta_cfg_cmd_v3, ack_enabled) == 0x30);
  static_assert(offsetof(iwx_sta_cfg_cmd_v3, tx_ampdu_spacing) == 0x38);
  static_assert(offsetof(iwx_sta_cfg_cmd_v3, tx_ampdu_max_size) == 0x3c);
  static_assert(offsetof(iwx_sta_cfg_cmd_v3, sp_length) == 0x40);
  static_assert(offsetof(iwx_tlc_config_cmd_v6, ht_rates) == 0x10);
  static_assert(offsetof(iwx_tlc_config_cmd_v6, max_mpdu_len) == 0x28);
  EXPECT_SIZE(iwx_sta_cfg_cmd_v3, 112);
  EXPECT_SIZE(iwx_tlc_config_cmd_v6, 44);
  EXPECT_SIZE(iwx_mac_power_cmd_v3, 20);
  EXPECT_SIZE(iwx_scan_config, 12);          /* SCAN_CONFIG_DB_CMD_API_S_5 */

  /* Card selection (cards.h), with register values as iwx keeps them. */
  struct CardCase { uint16_t dev; uint32_t hw_rev, rf_id; const char *fw; bool ax210, bz, integrated, late; };
  const CardCase cases[] = {
      {0x43F0, 0x354, 0x0010a100, "iwlwifi-QuZ-a0-hr-b0-68.ucode", false, false, true, false}, /* this project's AX201 */
      {0xA0F0, 0x334, 0x0010a100, "iwlwifi-Qu-b0-hr-b0-68.ucode", false, false, true, false},
      {0x34F0, 0x338, 0x0010a100, "iwlwifi-Qu-c0-hr-b0-68.ucode", false, false, true, false},
      {0x02F0, 0x354, 0x00108000, "iwlwifi-QuZ-a0-jf-b0-68.ucode", false, false, true, false},  /* 9560 on QuZ */
      {0x2723, 0x340, 0x0010a100, "iwlwifi-cc-a0-68.ucode", false, false, false, false},        /* AX200 */
      {0x2725, 0x420, 0x0010d000, "iwlwifi-ty-a0-gf-a0-68.ucode", true, false, false, false},   /* AX210: discrete */
      {0x7AF0, 0x370, 0x0010d000, "iwlwifi-so-a0-gf-a0-68.ucode", true, false, true, false},    /* AX211 */
      {0x7AF0, 0x430, 0x0010a100, "iwlwifi-so-a0-hr-b0-68.ucode", true, false, true, false},
      {0x51F0, 0x370, 0x1010d000, "iwlwifi-so-a0-gf4-a0-68.ucode", true, false, true, false},   /* AX411 */
      {0x272B, 0x470, 0x00112000, "iwlwifi-gl-c0-fm-c0-100.ucode", true, true, false, true},    /* BE200: discrete Gl/Fm, late listener */
      {0x272B, 0x470, 0x0010d000, nullptr, true, true, false, false},                           /* Gl with non-FM radio */
      {0x7740, 0x460, 0x0010a000, "iwlwifi-bz-b0-hr-b0-100.ucode", true, true, true, false},     /* AX203 on Arrow Lake */
      {0x7740, 0x460, 0x2010d000, "iwlwifi-bz-b0-gf-a0-100.ucode", true, true, true, false},     /* AX211 on Arrow Lake (#30) */
      {0x7740, 0x460, 0x00112000, "iwlwifi-bz-b0-fm-c0-c107.ucode", true, true, true, true},    /* BE201 on Arrow Lake (#347): FM, late listener */
      {0x7740, 0x4B0, 0x00112000, "iwlwifi-bz-b0-fm-c0-c107.ucode", true, true, true, true},    /* BE201: Bz_W/FM on Arrow Lake */
      {0x7740, 0x460, 0x00113000, nullptr, true, true, true, false},                            /* Arrow Lake with a WH (BE211) radio */
      {0x7740, 0x4B0, 0x0010a000, nullptr, true, true, true, false},                            /* Bz_W is BE201-only */
      {0xA840, 0x460, 0x00112000, "iwlwifi-bz-b0-fm-c0-c107.ucode", true, true, true, true},    /* BE201: Bz/FM, late listener */
      {0xA840, 0x4B0, 0x00112000, "iwlwifi-bz-b0-fm-c0-c107.ucode", true, true, true, true},    /* BE201: Bz_W/FM */
      {0xA840, 0x460, 0x0010a000, nullptr, true, true, true, false},                            /* BE201 with HR radio */
      {0xA840, 0x460, 0x2010d000, "iwlwifi-bz-b0-gf-a0-100.ucode", true, true, true, false},     /* AX211 on Lunar Lake (#383) */
      {0xA840, 0x4B0, 0x2010d000, nullptr, true, true, true, false},                            /* Bz_W with GF radio */
      {0xE440, 0x480, 0x2010d000, "iwlwifi-sc-a0-gf-a0-100.ucode", true, true, true, false},    /* AX211/BE211 on Panther Lake (E440, GF) */
      {0xE440, 0x480, 0x00113000, "iwlwifi-sc-a0-wh-b0-c102.ucode", true, true, true, true},   /* BE211 on Panther Lake (E440, WH): late listener */
      {0xE440, 0x480, 0x00112000, nullptr, true, true, true, false},                            /* E440 with an FM radio (the WH/FM ids are distinct) */
      {0x7E40, 0x444, 0x0010d000, "iwlwifi-ma-b0-gf-a0-89.ucode", true, false, true, false},    /* AX211 on Meteor Lake (Ma) */
      {0x7E40, 0x441, 0x0010a100, "iwlwifi-ma-b0-hr-b0-89.ucode", true, false, true, false},    /* AX201 on Meteor Lake (Ma/HR2, #331) */
      {0x7E40, 0x444, 0x1010d000, nullptr, true, false, true, false},                           /* Ma with GF4: not yet */
      {0x7E40, 0x370, 0x0010d000, nullptr, true, false, true, false},                           /* So MAC on the Ma ID */
      {0x2726, 0x420, 0x0010d000, nullptr, true, false, true, false},                           /* SnJ: no firmware */
      {0x1234, 0x354, 0x0010a100, nullptr, false, false, true, false},
  };
  for (const auto &k : cases) {
    const CardInfo c = cards::select(k.dev, k.hw_rev, k.rf_id);
    const bool ok = k.fw ? (c.known && c.firmware == k.fw && c.ax210 == k.ax210 && c.bz == k.bz &&
                            c.integrated == k.integrated && c.late_listener == k.late)
                         : (!c.known && !c.late_listener);
    std::printf("%s card %04x rev %03x rf %08x -> %s%s\n", ok ? "ok  " : "FAIL", k.dev, k.hw_rev, k.rf_id,
                c.known ? c.firmware.c_str() : "unsupported: ", c.known ? "" : c.why.c_str());
    if (!ok) failures++;
  }
  {
    /* Both FM-radio Wi-Fi 7 cards (BE200, BE201) defer their listener; AX203
     * and the Qu/So families must not. */
    const CardInfo late_card = cards::select(0xA840, 0x460, 0x00112000);
    const CardInfo late_7740_card = cards::select(0x7740, 0x460, 0x00112000);
    const CardInfo be200_card = cards::select(0x272B, 0x470, 0x00112000);
    const CardInfo ax203_card = cards::select(0x7740, 0x460, 0x0010a000);
    const CardInfo qu_card = cards::select(0x43F0, 0x354, 0x0010a100);
    /* The BE211 (E440 WH) defers too: on its Sc firmware the client's first
     * LINK_CONFIG is never answered while the listener's MAC 0 exists.
     * The E440 GF variant upstream tested does not. */
    const CardInfo so_card = cards::select(0x7AF0, 0x370, 0x0010d000);
    const auto ax101 = cards::select(0x51F0, 0x370, 0x0010c000, 0x02448086);
    if (!ax101.vht_1ss || ax101.tested) {
      std::printf("FAIL AX101 HR1 must stay experimental with one stream\n");
      failures++;
    }
    const CardInfo be211_card = cards::select(0xE440, 0x480, 0x00113000);
    const CardInfo e440_gf_card = cards::select(0xE440, 0x480, 0x2010d000);
    if (!late_card.late_listener || !late_7740_card.late_listener || !be200_card.late_listener || !be211_card.late_listener ||
        ax203_card.late_listener || qu_card.late_listener || so_card.late_listener ||
        e440_gf_card.late_listener) {
      std::printf("FAIL late_listener is BE200/BE201 FM and BE211 WH only\n");
      failures++;
    } else {
      std::printf("ok   late_listener is BE200/BE201 FM and BE211 WH only\n");
    }
    if (!late_7740_card.wait_for_awdl_address || late_card.wait_for_awdl_address ||
        ax203_card.wait_for_awdl_address || cards::select(0x7740, 0x460, 0x0010d000).wait_for_awdl_address ||
        !be200_card.wait_for_awdl_address || be211_card.wait_for_awdl_address) {
      std::printf("FAIL only BE200 and BE201 on 7740 wait for the initial AWDL address\n");
      failures++;
    } else {
      std::printf("ok   only BE200 and BE201 on 7740 wait for the initial AWDL address\n");
    }
    iwx_listener::InitialAddress address;
    bool ok_address = address.admit(false, 4096) && !address.admit(true, 4097);
    address.pending = late_7740_card.wait_for_awdl_address;
    ok_address &= !address.timed_out(false, true, 0) && !address.timed_out(true, false, 20000);
    ok_address &= !address.timed_out(true, true, 40000) && !address.timed_out(true, true, 54999);
    ok_address &= !address.admit(false, 4097) && address.admit(true, 4097) && !address.admit(true, 4097);
    ok_address &= !address.timed_out(true, true, 55000);
    address.pending = true;
    ok_address &= !address.timed_out(true, true, 60000) && !address.timed_out(true, false, 70000);
    ok_address &= !address.timed_out(true, true, 80000) && !address.timed_out(true, true, 94999);
    ok_address &= address.timed_out(true, true, 95000);
    std::printf("%s BE201 initial address gets one reserved slot and a bounded wait\n", ok_address ? "ok  " : "FAIL");
    if (!ok_address) failures++;
    if (!be211_card.vht_1ss || !be211_card.wh || !be211_card.disable_sta_tx_agg ||
        !late_card.vht_1ss || !late_7740_card.vht_1ss || late_card.wh || late_7740_card.wh ||
        !late_card.disable_sta_tx_agg || !late_7740_card.disable_sta_tx_agg ||
        e440_gf_card.vht_1ss || be200_card.vht_1ss || ax203_card.vht_1ss || qu_card.vht_1ss || so_card.vht_1ss) {
      std::printf("FAIL monitor 1SS on BE201/BE211, WH policy on BE211 only\n");
      failures++;
    }
    /* A-MPDU sending on the MLD listener: the BE211 (measured) and the BE200
     * (experimental). BE201 opts in only after the runtime ABI check. E440 GF and AX203 stay single. */
    if (!be211_card.mld_tx_agg || !be200_card.mld_tx_agg || late_card.mld_tx_agg || late_7740_card.mld_tx_agg ||
        e440_gf_card.mld_tx_agg || ax203_card.mld_tx_agg || qu_card.mld_tx_agg || so_card.mld_tx_agg) {
      std::printf("FAIL mld_tx_agg is BE211 WH and BE200 only\n");
      failures++;
    } else {
      std::printf("ok   mld_tx_agg is BE211 WH and BE200 only\n");
    }
    /* BE211 joins BE200: after our own DELBA the peer never answers a new
     * ADDBA on this radio either (cards.h, 2026-12-14). */
    if (!be200_card.mld_agg_keep_session || !be211_card.mld_agg_keep_session || late_card.mld_agg_keep_session ||
        late_7740_card.mld_agg_keep_session || e440_gf_card.mld_agg_keep_session || ax203_card.mld_agg_keep_session ||
        qu_card.mld_agg_keep_session || so_card.mld_agg_keep_session) {
      std::printf("FAIL mld_agg_keep_session is BE200 and BE211 only\n");
      failures++;
    } else {
      std::printf("ok   mld_agg_keep_session is BE200 and BE211 only\n");
    }
    /* Sending A-MPDUs beside a Wi-Fi station (#744). */
    if (!be200_card.be200_shared_tx || be211_card.be200_shared_tx || late_card.be200_shared_tx ||
        late_7740_card.be200_shared_tx || e440_gf_card.be200_shared_tx || ax203_card.be200_shared_tx ||
        qu_card.be200_shared_tx || so_card.be200_shared_tx) {
      std::printf("FAIL be200_shared_tx is BE200 only\n");
      failures++;
    } else {
      std::printf("ok   be200_shared_tx is BE200 only\n");
    }

    using iwx_listener::State;
    using iwx_listener::SuspendAction;
    const struct {
      bool station_beside, spent;
      State listener;
      SuspendAction suspend;
      bool allowed;
    } decisions[] = {
        {true,  false, State::PhyOnly, SuspendAction::Proceed,        true},  // First join/add
        {true,  true,  State::Up,      SuspendAction::RequestRestart, false}, // Next join or live reconfiguration
        {true,  true,  State::PhyOnly, SuspendAction::RequestRestart, false}, // First add rolled back
        {false, true,  State::PhyOnly, SuspendAction::Proceed,        true},
        {false, true,  State::Up,      SuspendAction::Teardown,       true},
    };
    bool ok = true;
    for (const auto &d : decisions) {
      const bool late = late_card.late_listener;
      ok &= iwx_listener::suspend_action(late, d.station_beside, d.spent, d.listener) == d.suspend &&
            iwx_listener::may_create(late, d.station_beside, d.spent) == d.allowed;
    }
    for (const bool late : {ax203_card.late_listener,
                            qu_card.late_listener, so_card.late_listener}) {
      for (const State listener : {State::Absent, State::PhyOnly, State::Up})
        ok &= iwx_listener::suspend_action(late, true, true, listener) == SuspendAction::Proceed;
      ok &= iwx_listener::may_create(late, true, true);
    }
    std::printf("%s BE201 station-beside listener can be created only once per firmware boot\n", ok ? "ok  " : "FAIL");
    if (!ok) failures++;
  }
  {
    using iwx_listener::State;
    using iwx_listener::may_activate_client;
    using iwx_listener::state;
    /* The same flag-derived guard that protects sta_join and sta_pause.
     * A partial add/teardown also counts as Up until the last object is gone. */
    const State events[] = {
        state(false, false), // Absent: before start (or after stop)
        state(true, false),  // PhyOnly: start with station; first activation
        state(true, true),   // Up: listener added; receiver available
        state(true, false),  // PhyOnly: rollback of a partially added listener
        state(true, false),  // PhyOnly: add waiting for the firmware scan
        state(true, true),   // Up: add completed after association/scan
        state(false, false), // Absent: stop
    };
    const State expected[] = {State::Absent, State::PhyOnly, State::Up, State::PhyOnly,
                              State::PhyOnly, State::Up, State::Absent};
    bool ok = !may_activate_client(state(false, true));
    for (size_t i = 0; i < sizeof(events) / sizeof(events[0]); i++)
      ok &= events[i] == expected[i] && may_activate_client(events[i]) == (expected[i] != State::Up);
    std::printf("%s late listener state and client activation guard\n", ok ? "ok  " : "FAIL");
    if (!ok) failures++;
  }
  {
    const CardInfo c = cards::select(0x272B, 0x470, 0x00112000);
    if (!c.known || !c.ax210 || !c.bz || c.integrated || c.xtal_latency != 12000 ||
        !c.low_latency_xtal || c.tested || c.be201_tx_agg ||
        cards::family_device("be200") != 0x272B) {
      std::printf("FAIL BE200 transport parameters or family_device(\"be200\")\n");
      failures++;
    }
  }
  {
    const CardInfo c = cards::select(0x7740, 0x460, 0x0010a000);
    if (!c.known || !c.ax210 || !c.bz || !c.integrated || c.xtal_latency != 12000 ||
        c.ltr_delay != IWX_SOC_FLAGS_LTR_APPLY_DELAY_2500 || !c.low_latency_xtal || !c.tested ||
        c.pnvm != "iwlwifi-bz-b0-hr-b0.pnvm")
      std::printf("FAIL AX203 (8086:7740) transport parameters, PNVM or tested flag\n"), failures++;
    const CardInfo be201_card = cards::select(0xA840, 0x460, 0x00112000);
    if (!be201_card.known || be201_card.be200_shared_tx || be201_card.ax210 != c.ax210 || be201_card.bz != c.bz ||
        be201_card.integrated != c.integrated || be201_card.xtal_latency != c.xtal_latency ||
        be201_card.ltr_delay != c.ltr_delay || be201_card.low_latency_xtal != c.low_latency_xtal ||
        be201_card.imr != c.imr || !be201_card.pnvm.empty() || be201_card.tested ||
        !be201_card.be201_tx_agg || c.be201_tx_agg ||
        be201_card.name != "Intel(R) Wi-Fi 7 BE201 320MHz") {
      std::printf("FAIL BE201 (8086:A840) transport parameters, PNVM, tested flag or name\n");
      failures++;
    }
    const CardInfo be201_7740 = cards::select(0x7740, 0x460, 0x00112000);
    if (!be201_card.be201_interactive_yield || !be201_7740.be201_interactive_yield ||
        c.be201_interactive_yield) {
      std::printf("FAIL BE201 interactive yield profile selection\n");
      failures++;
    }
    if (!be201_7740.known || !be201_7740.late_listener || be201_7740.tested || !be201_7740.pnvm.empty() ||
        be201_7740.be201_tx_agg ||
        be201_7740.ax210 != be201_card.ax210 || be201_7740.bz != be201_card.bz ||
        be201_7740.integrated != be201_card.integrated || be201_7740.xtal_latency != be201_card.xtal_latency ||
        be201_7740.ltr_delay != be201_card.ltr_delay || be201_7740.low_latency_xtal != be201_card.low_latency_xtal ||
        be201_7740.imr != be201_card.imr || be201_7740.firmware != be201_card.firmware ||
        be201_7740.name != "Intel(R) Wi-Fi 7 BE201 320MHz") {
      std::printf("FAIL BE201 (8086:7740) transport parameters, firmware, PNVM, tested flag or name\n");
      failures++;
    }
  }
  {
    const CardInfo c = cards::select(0x43F0, 0x354, 0x0010a100);
    if (c.xtal_latency != 12000 || c.ltr_delay != IWX_SOC_FLAGS_LTR_APPLY_DELAY_2500 || !c.low_latency_xtal || !c.tested) {
      std::printf("FAIL the tested AX201 lost its transport parameters\n");
      failures++;
    }
  }
  {
    const CardInfo imr = cards::select(0x7A70, 0x430, 0x0010a100, 0x00708086);
    if (!imr.single_frame_awdl_rx() || imr.tested || !imr.imr || imr.xtal_latency != 12000 ||
        iwx_soc_ltr_flags(imr.ltr_delay, imr.ax201_sof_hr2, 2) != 8 ||
        cards::select(0x7A70, 0x430, 0x0010a100, 0x00701028).ax201_sof_hr2 ||
        cards::select(0x7A70, 0x430, 0x0010d000, 0x00708086).ax201_sof_hr2) {
      std::printf("FAIL #517 SoF/HR2 IMR transport or LTR flags\n");
      failures++;
    }
    const CardInfo sof_hr2 = cards::select(0x7AF0, 0x430, 0x0010a100, 0x00748086);
    const CardInfo other_vendor = cards::select(0x7AF0, 0x430, 0x0010a100, 0x00741028);
    if (!sof_hr2.ax201_sof_hr2 || sof_hr2.single_frame_awdl_rx() || !sof_hr2.tested || sof_hr2.name != "Intel(R) Wi-Fi 6 AX201 (SoF/HR2)" ||
        !other_vendor.known || other_vendor.ax201_sof_hr2 || other_vendor.tested || other_vendor.firmware != sof_hr2.firmware ||
        cards::select(0x7AF0, 0x430, 0x0010a100, 0x00908086).tested ||
        cards::select(0x7AF0, 0x430, 0x0010d000, 0x00748086).tested) {
      std::printf("FAIL SoF/HR2 tested status or subsystem match\n");
      failures++;
    }
  }
  {
    /* The Raptor Lake AX211 (issue #2): Linux's so_long_latency_imr parameters. */
    const CardInfo c = cards::select(0x7A70, 0x370, 0x0010d000);
    if (!c.known || !c.integrated || !c.imr || !c.low_latency_xtal || c.xtal_latency != 12000) {
      std::printf("FAIL the 7A70 AX211 lost its IMR / long-latency parameters\n");
      failures++;
    }
  }
  std::printf("info IWX_RX_DESC_SIZE_V1 = %zu, sizeof(iwx_context_info) = %zu, "
              "sizeof(iwx_mac_ctx_cmd) = %zu\n",
              (size_t)IWX_RX_DESC_SIZE_V1, sizeof(iwx_context_info), sizeof(iwx_mac_ctx_cmd));

  if (argc > 1) {
    const char *names[] = {"iwlwifi-Qu-b0-hr-b0-68.ucode", "iwlwifi-Qu-c0-hr-b0-68.ucode",
                           "iwlwifi-QuZ-a0-hr-b0-68.ucode", "iwlwifi-Qu-b0-jf-b0-68.ucode",
                           "iwlwifi-Qu-c0-jf-b0-68.ucode", "iwlwifi-QuZ-a0-jf-b0-68.ucode",
                           "iwlwifi-cc-a0-68.ucode", "iwlwifi-so-a0-gf-a0-68.ucode",
                           "iwlwifi-so-a0-gf4-a0-68.ucode", "iwlwifi-so-a0-hr-b0-68.ucode",
                           "iwlwifi-so-a0-jf-b0-68.ucode", "iwlwifi-ty-a0-gf-a0-68.ucode"};
    for (const char *name : names) {
      Firmware fw;
      std::string error;
      const std::string path = std::string(argv[1]) + "\\" + name;
      if (!fw.load(path, error)) {
        std::printf("FAIL %s: %s\n", name, error.c_str());
        failures++;
        continue;
      }
      size_t lmac = 0, umac = 0, paging = 0, seps = 0;
      for (const auto &s : fw.regular) {
        if (s.devoff == IWX_CPU1_CPU2_SEPARATOR_SECTION || s.devoff == IWX_PAGING_SEPARATOR_SECTION)
          seps++;
        else if (seps == 0) lmac++;
        else if (seps == 1) umac++;
        else paging++;
      }
      size_t largest = 0;
      for (const auto &s : fw.regular) largest = s.len > largest ? s.len : largest;
      std::printf("ok   %s: version %s, %zu LMAC / %zu UMAC / %zu paging sections, largest %zu "
                  "bytes, phy_config 0x%x\n",
                  name, fw.version.c_str(), lmac, umac, paging, largest, fw.phy_config);
      std::printf("     cmd versions: TX_CMD %u, PHY_CONTEXT %u, ADD_STA %u, SCAN_REQ_UMAC %u, "
                  "MAC_CONTEXT %u; DQA %d, LAR %d, CDB %d, UHB %d, NVM_INFO_v4 %d\n",
                  fw.cmd_version(IWX_LONG_GROUP, IWX_TX_CMD),
                  fw.cmd_version(IWX_LONG_GROUP, IWX_PHY_CONTEXT_CMD),
                  fw.cmd_version(IWX_LONG_GROUP, IWX_ADD_STA),
                  fw.cmd_version(IWX_LONG_GROUP, IWX_SCAN_REQ_UMAC),
                  fw.cmd_version(IWX_LONG_GROUP, IWX_MAC_CONTEXT_CMD),
                  fw.has_capa(IWX_UCODE_TLV_CAPA_DQA_SUPPORT), fw.has_capa(IWX_UCODE_TLV_CAPA_LAR_SUPPORT),
                  fw.has_capa(IWX_UCODE_TLV_CAPA_CDB_SUPPORT),
                  fw.has_capa(IWX_UCODE_TLV_CAPA_ULTRA_HB_CHANNELS),
                  fw.has_api(IWX_UCODE_TLV_API_REGULATORY_NVM_INFO));
      const bool ax210 = std::strncmp(name, "iwlwifi-so-", 11) == 0 || std::strncmp(name, "iwlwifi-ty-", 11) == 0;
      if (std::strcmp(name, "iwlwifi-so-a0-hr-b0-68.ucode") == 0) {
        const auto card = cards::select(0x7AF0, 0x430, 0x0010a100, 0x00748086);
        const auto version = fw.cmd_version(IWX_SYSTEM_GROUP, IWX_SOC_CONFIGURATION_CMD);
        if (card.xtal_latency != 500 || !card.pnvm.empty() || version != 2 ||
            iwx_soc_ltr_flags(card.ltr_delay, card.ax201_sof_hr2, version) != 0x04) {
          std::printf("FAIL SoF/HR2 firmware and SoC latency configuration\n");
          failures++;
        }
      }
      if (ax210 && !fw.iml_len) {
        std::printf("FAIL %s: an AX210-family firmware without an image loader\n", name);
        failures++;
      }
      if (largest > (2u << 20)) {
        std::printf("FAIL a section is larger than one 2 MiB DMA block\n");
        failures++;
      }
    }
    Firmware be200;
    std::string be200_error;
    if (!be200.load(std::string(argv[1]) + "\\iwlwifi-gl-c0-fm-c0-100.ucode", be200_error)) {
      std::printf("FAIL BE200 firmware: %s\n", be200_error.c_str());
      failures++;
    } else if (!be200.has_capa(IWX_UCODE_TLV_CAPA_MLD_API_SUPPORT) ||
               !be200.has_api(IWX_UCODE_TLV_API_SMART_FIFO_OFFLOAD)) {
      std::printf("FAIL BE200 firmware did not advertise MLD and Smart FIFO offload\n");
      failures++;
    } else {
      std::printf("ok   BE200 firmware %s advertises MLD and Smart FIFO offload\n", be200.version.c_str());
    }
    Firmware be201;
    std::string be201_error;
    if (!be201.load(std::string(argv[1]) + "\\iwlwifi-bz-b0-fm-c0-c107.ucode", be201_error)) {
      std::printf("FAIL BE201 firmware: %s\n", be201_error.c_str());
      failures++;
    } else if (!be201.has_capa(IWX_UCODE_TLV_CAPA_MLD_API_SUPPORT)) {
      std::printf("FAIL BE201 firmware did not advertise MLD\n");
      failures++;
    } else {
      const auto mac = be201.cmd_version(IWX_MAC_CONF_GROUP, IWX_MAC_CONFIG_CMD);
      const auto sta = be201.cmd_version(IWX_MAC_CONF_GROUP, IWX_STA_CONFIG_CMD);
      const auto mac_size = [](auto cmd) { return static_cast<int>(sizeof(cmd)); };
      const auto station = [](auto &cmd, size_t size) {
        uint32_t link;
        std::memcpy(&link, reinterpret_cast<const uint8_t *>(&cmd) + 4, sizeof(link));
        return std::pair{size, link};
      };
      const auto eligible = [&](uint16_t device, unsigned rev, bool aggregate) {
        const auto card = cards::select(device, rev, 0x00112000);
        return be201::eligible(card.bz && card.late_listener && card.be201_tx_agg, aggregate,
                               device, card.firmware, be201.version, mac,
                               be201.cmd_version(IWX_MAC_CONF_GROUP, IWX_LINK_CONFIG_CMD), sta,
                               be201.cmd_version(IWX_DATA_PATH_GROUP, IWX_SCD_QUEUE_CONFIG_CMD),
                               be201.cmd_version(IWX_DATA_PATH_GROUP, IWX_TLC_MNG_CONFIG_CMD));
      };
      const bool ok = eligible(0xa840, 0x460, true) && eligible(0xa840, 0x4b0, true) &&
          !eligible(0x7740, 0x460, true) && !eligible(0x7740, 0x4b0, true) &&
          !eligible(0xa840, 0x460, false) && !eligible(0x7740, 0x460, false) &&
          mac == 4 && mld_cmd::mac(mac, mac_size) == 56 && mld_cmd::mac(3, mac_size) == 52 &&
          sta == 3 && mld_cmd::station(sta, 0, station) == std::pair{size_t(112), 1u} &&
          mld_cmd::station(sta, 1, station) == std::pair{size_t(112), 2u} &&
          mld_cmd::station(4, 1, station) == std::pair{size_t(104), 1u} &&
          mld_cmd::station(2, 1, station) == std::pair{size_t(104), 1u} &&
          mld_cmd::station(IWX_FW_CMD_VER_UNKNOWN, 0, station) == std::pair{size_t(96), 0u} &&
          be201.cmd_version(IWX_MAC_CONF_GROUP, IWX_LINK_CONFIG_CMD) == 8 &&
          be201.cmd_version(IWX_DATA_PATH_GROUP, IWX_SCD_QUEUE_CONFIG_CMD) == 3 &&
          mld_cmd::station_tlc_v6(be201.cmd_version(IWX_DATA_PATH_GROUP, IWX_TLC_MNG_CONFIG_CMD), false) &&
          be201.cmd_version(IWX_LONG_GROUP, IWX_MAC_PM_POWER_TABLE) == 3 &&
          be201.has_capa(IWX_UCODE_TLV_CAPA_DYNAMIC_QUOTA) &&
          be201.cmd_version(IWX_MAC_CONF_GROUP, 0x03) == IWX_FW_CMD_VER_UNKNOWN &&
          be201.cmd_version(IWX_LONG_GROUP, IWX_SCAN_REQ_UMAC) == 18;
      std::printf("%s BE201 firmware %s MLD command versions and layouts\n", ok ? "ok  " : "FAIL", be201.version.c_str());
      if (!ok) failures++;
    }
    /* The two Sc images (8086:E440) are what this fork adds: the WH one is the
     * local BE211 port. A wrong or truncated image would otherwise only fail
     * at bring-up on the user's board, so open both here. */
    for (const auto &sc : {std::pair{"iwlwifi-sc-a0-gf-a0-100.ucode", "AX211 (GF)"},
                           std::pair{"iwlwifi-sc-a0-wh-b0-c102.ucode", "BE211 (WH)"}}) {
      Firmware img;
      std::string err;
      if (!img.load(std::string(argv[1]) + "\\" + sc.first, err)) {
        std::printf("FAIL %s firmware %s: %s\n", sc.second, sc.first, err.c_str());
        failures++;
      } else if (!img.has_capa(IWX_UCODE_TLV_CAPA_MLD_API_SUPPORT)) {
        std::printf("FAIL %s firmware %s did not advertise MLD\n", sc.second, sc.first);
        failures++;
      } else {
        if (std::strcmp(sc.second, "BE211 (WH)") == 0) {
          const auto tlc = img.cmd_version(IWX_DATA_PATH_GROUP, IWX_TLC_MNG_CONFIG_CMD);
          if (tlc != 6 || mld_cmd::station_tlc_v6(tlc, true)) {
            std::printf("FAIL BE211 TLC v6 must remain listener-only\n");
            failures++;
          }
        }
        std::printf("ok   %s firmware %s MLD MAC %u STA %u TLC %u PM %u scan %u\n", sc.second, img.version.c_str(),
                    img.cmd_version(IWX_MAC_CONF_GROUP, IWX_MAC_CONFIG_CMD),
                    img.cmd_version(IWX_MAC_CONF_GROUP, IWX_STA_CONFIG_CMD),
                    img.cmd_version(IWX_DATA_PATH_GROUP, IWX_TLC_MNG_CONFIG_CMD),
                    img.cmd_version(IWX_LONG_GROUP, IWX_MAC_PM_POWER_TABLE),
                    img.cmd_version(IWX_LONG_GROUP, IWX_SCAN_REQ_UMAC));
      }
    }
  }

  /* AWDL policy (ported from ForbiddenItlwm), on a captured iPhone frame. */
  {
#define CHECK(cond, what)                                                                   \
  do {                                                                                      \
    if (cond) std::printf("ok   %s\n", what);                                               \
    else {                                                                                  \
      std::printf("FAIL %s\n", what);                                                       \
      failures++;                                                                           \
    }                                                                                       \
  } while (0)
    {
      const int cam = mld_cmd::virtual_mac_power(3, [](const auto &pm) {
        return sizeof(pm) == 20 && pm.id_and_color == 0 && pm.flags == 0 &&
               le16toh(pm.keep_alive_seconds) == 25 && le32toh(pm.rx_data_timeout) == 50000 &&
               le32toh(pm.tx_data_timeout) == 50000 && pm.lprx_rssi_threshold == 0 &&
               pm.skip_dtim_periods == 0 ? 0 : 1;
      });
      CHECK(cam == 0, "BE201 MAC 0 CAM v3 keeps the virtual BSS awake with a 25 s keep-alive");
      const uint16_t yield_flags = IWX_POWER_FLAGS_POWER_SAVE_ENA_MSK |
          IWX_POWER_FLAGS_POWER_MANAGEMENT_ENA_MSK | IWX_POWER_FLAGS_SKIP_OVER_DTIM_MSK;
      const int yield = mld_cmd::mac_power(3, 1, yield_flags, 0, 15, [&](const auto &pm) {
        return sizeof(pm) == 20 && le32toh(pm.id_and_color) == IWX_FW_CMD_ID_AND_COLOR(1, 0) &&
               le16toh(pm.flags) == yield_flags && pm.rx_data_timeout == 0 &&
               pm.tx_data_timeout == 0 && pm.skip_dtim_periods == 15 ? 0 : 1;
      });
      CHECK(yield == 0, "BE201 MAC 1 PM yield retains skip-DTIM 15");
      CHECK(be201::station_timeout_us(true) == 250000 && be201::station_timeout_us(false) == 50000,
            "BE201 bridges short input gaps without changing other MAC timeouts");
      CHECK(!be201::peer_live(0, 1) && !be201::peer_live(100, 99) &&
            be201::peer_live(100, 1800099) && !be201::peer_live(100, 1800100),
            "expired BE201 peer cannot reclaim low latency with a lone packet");
      {
        using be201::Priority;
        CHECK(be201::ll_should_update(true, true, 1001, 1000), "priority changes bypass release retry delay");
        CHECK(!be201::ll_should_update(false, false, 101000, 1000), "stable priority needs no retry");
        CHECK(!be201::ll_should_update(false, true, 100999, 1000), "failed release throttled below 100 ms");
        CHECK(be201::ll_should_update(false, true, 101000, 1000), "unchanged priority retries release at 100 ms");
        bool correct = true;
        for (unsigned state = 0; state < 256; ++state) {
          const bool txagg = (state & 1) != 0, associated = (state & 2) != 0;
          const bool sta_mac = (state & 4) != 0, shared = (state & 8) != 0;
          const bool awdl_mac = (state & 16) != 0, transfer = (state & 32) != 0;
          const bool paused = (state & 64) != 0, visiting = (state & 128) != 0;
          const auto target = be201::low_latency_target(txagg, associated, sta_mac, shared,
                                                        awdl_mac, transfer, paused, visiting);
          // Only BE201 with an associated, separate STA binding competes.
          // Index by listener present, transfer active and PM yield.
          constexpr Priority competing[] = {
              Priority::Station, Priority::Station, Priority::Station, Priority::Awdl,
              Priority::Station, Priority::Awdl, Priority::Station, Priority::Awdl};
          const auto expected = (state & 15) != 7 ? Priority::None
                              : visiting && !paused ? Priority::Station : competing[(state >> 4) & 7];
          if (target != expected) {
            std::printf("FAIL low-latency state %u\n", state);
            correct = false;
          }
        }
        CHECK(correct, "BE201 MLD quota targets across all 256 binding, transfer, PM and visit states");
      }
      CHECK(be201::probe_direct(4, true, false, false) && !be201::probe_direct(3, true, false, false) &&
            !be201::probe_direct(4, false, false, false) && !be201::probe_direct(4, true, true, false) &&
            !be201::probe_direct(4, true, false, true),
            "BE201 direct probe requires four unanswered requests and the last response interval");
      {
        iwx_mac_config_cmd_v4 mac{};
        mac.action = IWX_FW_CTXT_ACTION_ADD;
        mac.filter_flags = 0x0f;
        mac.nic_not_ack_enabled = 1;
        mac.client.is_assoc = 1;
        mac.client.assoc_id = 7;
        mld_cmd::be201_virtual_mac(mac, false);
        CHECK(mac.mac_type == IWX_FW_MAC_TYPE_BSS_STA && mac.filter_flags == 0x0e &&
              mac.he_support == 1 && !mac.nic_not_ack_enabled && !mac.client.is_assoc &&
              !mac.client.assoc_id,
              "BE201 virtual BSS ADD is unassociated BSS_STA with 0x0e filter and HE support");
        mac.action = IWX_FW_CTXT_ACTION_MODIFY;
        mld_cmd::be201_virtual_mac(mac, true);
        CHECK(mac.client.is_assoc == 1 && mac.client.assoc_id == 1,
              "BE201 virtual BSS MODIFY associates with AID 1");
        iwx_sta_cfg_cmd_v3 peer{};
        mld_cmd::be201_virtual_peer(peer, false);
        CHECK(!peer.assoc_id && !peer.mimo && peer.ack_enabled == 1 &&
              peer.tx_ampdu_spacing == 4 && peer.tx_ampdu_max_size == 7 && !peer.mfp && !peer.sp_length,
              "BE201 placeholder peer starts unassociated with A-MPDU limits");
        peer = {};
        mld_cmd::be201_virtual_peer(peer, true);
        CHECK(peer.assoc_id == 1 && peer.mimo == 1 && peer.ack_enabled == 1 &&
              peer.tx_ampdu_spacing == 4 && peer.tx_ampdu_max_size == 7 && !peer.mfp,
              "BE201 associated peer uses AID 1, MIMO and A-MPDU limits");
        iwx_link_config_cmd link{};
        mld_cmd::listener_edca(link);
        mld_cmd::listener_qos(link, 20, 149);
        CHECK(link.qos_flags == IWX_MAC_QOS_FLG_UPDATE_EDCA, "20 MHz listener omits TGN");
        mld_cmd::listener_qos(link, 40, 6);
        CHECK(link.qos_flags == IWX_MAC_QOS_FLG_UPDATE_EDCA, "2.4 GHz listener omits TGN");
        mld_cmd::listener_qos(link, 80, 149);
        const iwx_ac_qos expected[] = {{15, 1023, 7, 2, 0}, {15, 1023, 3, 4, 0},
                                       {7, 15, 2, 8, 3008}, {3, 7, 2, 16, 1504}};
        CHECK(link.qos_flags == 3 && !std::memcmp(link.ac, expected, sizeof(expected)) &&
              !std::memcmp(link.ibss_bssid_addr, "\0\0\0\0\0\0", 6),
              "BE201 virtual link keeps the IBSS address clear and uses HT QoS/EDCA wire bytes");
        iwx_link_config_cmd rate_link{};
        rate_link.cck_rates = 0;
        rate_link.ofdm_rates = 0x00ff;
        rate_link.short_slot = 1;
        rate_link.qos_flags = 3;
        CHECK(!rate_link.cck_rates && rate_link.ofdm_rates == 0x00ff && rate_link.short_slot &&
              rate_link.qos_flags == 3, "BE201 5 GHz rate wire values");
      }
      {
        iwx_tlc_config_cmd_v6 he6{};
        he6.mode = 0;
        he6.sgi_ch_width_supp = 7;
        mld_cmd::tlc_he(he6, true);
        iwx_tlc_config_cmd_v6 vht6{};
        vht6.mode = 0;
        vht6.sgi_ch_width_supp = 0;
        mld_cmd::tlc_vht(vht6, true);
        CHECK(he6.mode == IWX_TLC_MNG_MODE_HE && !he6.sgi_ch_width_supp &&
              he6.ht_rates[0][IWX_TLC_MCS_PER_BW_80] == 0x0ff0 &&
              he6.ht_rates[1][IWX_TLC_MCS_PER_BW_80] == 0x0ff0,
              "BE201 HE80 TLC uses mode 3, sgi 0 and 2SS MCS 4..11");
        CHECK(vht6.mode == IWX_TLC_MNG_MODE_VHT && vht6.sgi_ch_width_supp == 7 &&
              vht6.ht_rates[0][IWX_TLC_MCS_PER_BW_80] == 0x03f0 &&
              vht6.ht_rates[1][IWX_TLC_MCS_PER_BW_80] == 0x03f0,
              "BE201 VHT80 TLC uses mode 2, sgi 7 and 2SS MCS 4..9");
        iwx_tlc_config_cmd_v6 one{};
        mld_cmd::tlc_he(one, false);
        CHECK(one.ht_rates[0][IWX_TLC_MCS_PER_BW_80] == 0x0ff0 &&
              !one.ht_rates[1][IWX_TLC_MCS_PER_BW_80],
              "BE201 HE80 TLC leaves the second stream empty on a 1SS radio");
      }
      CHECK(be201::rx_amsdu_supported(true, 8192) && !be201::rx_amsdu_supported(true, 4096) &&
            !be201::rx_amsdu_supported(false, 8192),
            "RX A-MSDU is advertised only with --he80 and 8 KiB DMA buffers");
      {
        const uint8_t a[6] = {2, 1}, b[6] = {2, 2};
        be201::TxDemand tx;
        bool early = false;
        for (unsigned i = 1; i <= 23; ++i) {
          early |= tx.note(a, 1500, i);
          early |= tx.note(b, 1500, i);
          early |= tx.note(a, 90, i);
        }
        CHECK(!early && tx.note(a, 1200, 24) && !tx.note(b, 1500, 100002),
              "BE201 TX requires 24 payloads within 100 ms for one MAC");
        tx.failed(a, 100003);
        bool blocked = true, other = false;
        for (unsigned i = 0; i < 24; ++i) {
          blocked &= !tx.note(a, 1500, 2600002);
          other |= tx.note(b, 1500, 2600002);
        }
        for (unsigned i = 0; i < 23; ++i) blocked &= !tx.note(a, 1500, 2600003);
        CHECK(blocked && other && tx.note(a, 1500, 2600003),
              "BE201 TX cooldown is per MAC and requires fresh demand after 2.5 s");
        CHECK(be201::can_switch(500000, 0, 0) && !be201::can_switch(499999, 0, 0) &&
              !be201::can_switch(500000, 1, 0) && !be201::can_switch(500000, 0, 1),
              "BE201 queue preemption requires 500 ms idle and both queues empty");
        CHECK(!be201::can_setup(1, 1000000, 33) && be201::can_setup(1, 1000001, 33) &&
              be201::can_setup(1, 2, 0), "BE201 queue drain has bounded wait before forced removal");
      }
      {
        RadioAggStats stats{};
        stats.frames = 163;
        stats.singles = 130;
        stats.singles_ok = 128;
        stats.singles_fail = 2;
        CHECK(!be201::begin_session(stats, 33) && stats.frames == 163 &&
              be201::begin_session(stats, 0) && !stats.frames && !stats.singles &&
              !stats.singles_ok && !stats.singles_fail,
              "BE201 TX session counters reset only after drain");
        CHECK(!be201::stalled(true, 63, 0) && be201::stalled(true, 64, 0) &&
              !be201::stalled(true, 64, 1) && !be201::stalled(false, 127, 0) &&
              be201::stalled(false, 128, 0) && !be201::stalled(false, 128, 1),
              "BE201 zero acknowledgements stall after 64 HE or 128 VHT completions");
        CHECK(be201::valid_progress(0, 2, 2) && !be201::valid_progress(1, 2, 2) &&
              !be201::valid_progress(0, 0, 2) && !be201::valid_progress(0, 3, 2),
              "BE201 ignores duplicate, wrong TID and out-of-window completions");
        for (unsigned fail = 0; fail < 3; ++fail) {
          std::string order;
          const bool released = be201::release_queue(3,
              [&] { order += 'F'; return fail != 1; },
              [&] { order += 'R'; return fail != 2; });
          CHECK(released == (fail == 0) && order == (fail == 1 ? "F" : "FR"),
                "BE201 failed flush blocks REMOVE and failed REMOVE is never repeated");
        }
        CHECK(be201::release_queue(0, [] { return false; }, [] { return true; }),
              "BE201 empty queue skips flush");
        be201::CompletionWatch watch;
        CHECK(!watch.expired(10, 64, 64) &&
              !watch.expired(5000009, 64, 64) && watch.expired(5000010, 64, 64) &&
              !watch.expired(5000011, 64, 63) && !watch.expired(1, 64, 63) &&
              !watch.expired(6000000, 64, 0),
              "BE201 lost completions time out, progress, clock rollback and idle reset the timer");
        CHECK(!watch.expired(16000000, 65, 1) && !watch.expired(16500000, 65, 1) &&
              !watch.expired(20500000, 66, 1) && !watch.expired(25000000, 67, 1) &&
              !watch.expired(31000000, 67, 0),
              "BE201 idle gap, channel visits and sparse completions do not trip the watchdog");
        CHECK(!be201::unsent_delba_expired(1000099, 100, 0) &&
              be201::unsent_delba_expired(1000100, 100, 0) &&
              !be201::unsent_delba_expired(1000100, 100, 1) &&
              !be201::unsent_delba_expired(99, 100, 0),
              "BE201 DELBA expires even when its first submission never gets a ring slot");
        const uint8_t ap[6] = {2, 1, 2, 3, 4, 5};
        const uint8_t none[6] = {255, 255, 255, 255, 255, 255};
        static_assert(IWX_MAX_PORT_ID_NUM == 2);
        constexpr auto header = sizeof(iwx_rx_packet);
        CHECK(mld_cmd::valid_reply(IWX_DATA_PATH_GROUP, header) &&
              mld_cmd::valid_reply(IWX_DATA_PATH_GROUP, header + sizeof(iwx_rx_baid_cfg_resp)) &&
              !mld_cmd::valid_reply(IWX_DATA_PATH_GROUP | IWX_CMD_FAILED_MSK, header) &&
              !mld_cmd::valid_reply(IWX_DATA_PATH_GROUP, header - 1) &&
              !mld_cmd::valid_reply(IWX_DATA_PATH_GROUP, IWX_CMD_RESP_MAX + 1),
              "MLD key and BAID removal accept header-only success and reject failed or invalid replies");
        alignas(4) uint8_t real_buf[sizeof(iwx_mcast_filter_cmd)]{}, virtual_buf[sizeof(iwx_mcast_filter_cmd)]{};
        auto &real_filter = *reinterpret_cast<iwx_mcast_filter_cmd *>(real_buf);
        auto &virtual_filter = *reinterpret_cast<iwx_mcast_filter_cmd *>(virtual_buf);
        iwx_listener::StationMulticast station;
        unsigned writes = 0;
        auto clear = [&](unsigned port) {
          ++writes;
          mld_cmd::multicast_all(real_filter, none, port);
          return 0;
        };
        CHECK(station.update(true, [](unsigned) { return 1; }) && !station.update(false, clear) && !writes,
              "BE201 rejected AP filter needs no cleanup");
        CHECK(!station.update(true, [&](unsigned port) {
          mld_cmd::multicast_all(real_filter, ap, port);
          return 0;
        }) && station.installed, "BE201 installs AP filter before listener creation");
        mld_cmd::multicast_all(virtual_filter, mld_cmd::kVirtualBssid, be201::filter_port(true));
        CHECK(sizeof(real_filter) == 12 && virtual_filter.port_id == 1 && virtual_filter.filter_own &&
              virtual_filter.pass_all && !virtual_filter.count && !std::memcmp(virtual_filter.bssid, mld_cmd::kVirtualBssid, 6),
              "BE201 virtual multicast command selects a second pass-all BSS");
        mld_cmd::multicast_all(virtual_filter, none, be201::filter_port(true));
        CHECK(!real_filter.port_id && real_filter.pass_all && !std::memcmp(real_filter.bssid, ap, 6) &&
              virtual_filter.port_id == 1 && !std::memcmp(virtual_filter.bssid, none, 6) && !be201::filter_port(false),
              "BE201 Concurrent virtual BSS leaves the Wi-Fi multicast port intact");
        auto uncertain = station;
        CHECK(uncertain.update(false, [](unsigned) { return 1; }) && uncertain.installed,
              "BE201 failed AP filter clear retains ownership until reset");
        CHECK(!station.update(false, clear) && !station.installed && !station.update(false, clear) &&
              writes == 1 && !real_filter.port_id && !std::memcmp(real_filter.bssid, none, 6),
              "BE201 station leave clears port zero exactly once after virtual teardown");
        constexpr auto fw = "iwlwifi-bz-b0-fm-c0-c107.ucode";
        CHECK(be201::eligible(true, true, 0xa840, fw, "107.1", 4, 8, 3, 3, 6) &&
              !be201::eligible(true, true, 0x7740, fw, "107.1", 4, 8, 3, 3, 6) &&
              !be201::eligible(false, true, 0xa840, fw, "107.1", 4, 8, 3, 3, 6) &&
              !be201::eligible(true, false, 0xa840, fw, "107.1", 4, 8, 3, 3, 6) &&
              !be201::eligible(true, true, 0x272b, fw, "107.1", 4, 8, 3, 3, 6) &&
              !be201::eligible(true, true, 0xe440, fw, "107.1", 4, 8, 3, 3, 6) &&
              !be201::eligible(true, true, 0xa840, fw, "100.1", 4, 8, 3, 3, 6) &&
              !be201::eligible(true, true, 0xa840, fw, "107.1", 4, 8, 3, 3, 5),
              "BE201 virtual BSS requires A840 FM, aggregate, c107 and matching command ABI");
      }
      {
        be201::TlcCache cache;
        const uint8_t iphone[6] = {1, 2, 3, 4, 5, 6};
        const uint8_t imac[6] = {6, 5, 4, 3, 2, 1};
        const uint8_t locked[6] = {7, 7, 7, 7, 7, 7};
        const uint8_t late_lock[6] = {8, 8, 8, 8, 8, 8};
        const uint8_t vht_peer[6] = {9, 9, 9, 9, 9, 9};
        uint64_t acked = 0;
        unsigned retires = 0;
        CHECK(!cache.finish_stall(imac, 1, true, acked, [&] { ++retires; return false; }) &&
              !cache.vht_only(imac) &&
              !cache.finish_stall(imac, 2, true, acked, [&] { ++retires; ++acked; return true; }) &&
              cache.he_ok(imac) && !cache.vht_only(imac),
              "BE201 retirement failure or BA during forced queue removal prevents downgrade");
        acked = 0;
        retires = 0;
        const auto retire = [&] { ++retires; return true; };
        CHECK(!cache.finish_stall(imac, 3, true, acked, retire) &&
              retires == 1 && cache.he_ok(imac) && !cache.vht_only(imac),
              "BE201 locked HE peer retires on a later stall without losing HE80");
        CHECK(cache.prefer_he(iphone, 10) && cache.prefer_he(imac, 10) && !cache.vht_only(iphone),
              "BE201 TLC cache allows HE80 for every new peer");
        retires = 0;
        CHECK(cache.finish_stall(iphone, 20, true, acked, retire) &&
              retires == 1 && cache.vht_only(iphone) &&
              !cache.prefer_he(iphone, 30) && cache.prefer_he(imac, 30),
              "BE201 HE80 no-BA stall downgrades only that MAC to VHT80");
        retires = 0;
        CHECK(!cache.finish_stall(iphone, 31, false, acked, retire) &&
              retires == 1 && cache.vht_only(iphone) && !cache.he_ok(iphone),
              "BE201 VHT80 stall retires the station and preserves VHT-only mode");
        acked = 1;
        retires = 0;
        CHECK(!cache.finish_stall(imac, 32, true, acked, retire) &&
              !cache.finish_stall(iphone, 33, false, acked, retire) &&
              !retires && cache.he_ok(imac) && cache.vht_only(iphone),
              "BE201 late BA during drain preserves HE and VHT stations");
        const uint64_t kept = 2614;
        acked = kept;
        CHECK(!cache.finish_stall(imac, 34, true, acked, retire, kept) &&
              retires == 1 && cache.he_ok(imac) && !cache.vht_only(imac),
              "BE201 historical BAs do not prevent retirement on a kept-session stall");
        retires = 0;
        CHECK(!cache.finish_stall(iphone, 35, false, acked, [&] { ++acked; return retire(); }, kept) &&
              retires == 1 && acked > kept && cache.vht_only(iphone),
              "BE201 kept-session BA during retirement remains visible for cooldown decisions");
        retires = 0;
        CHECK(!cache.finish_stall(imac, 36, true, acked, retire, kept) && !retires && cache.he_ok(imac),
              "BE201 new BA during kept-session drain preserves the station");
        CHECK(!cache.note_no_ba(iphone, 40, true, 0) && !cache.note_no_ba(iphone, 40, false, 0),
              "BE201 a downgraded peer stays VHT80 and a VHT80 stall is not an HE downgrade");
        CHECK(cache.prefer_he(locked, 50), "BE201 locked peer starts on HE80");
        cache.note_ba(locked, 60, true);
        CHECK(cache.he_ok(locked) && !cache.vht_only(locked) && cache.prefer_he(locked, 70) &&
              !cache.note_no_ba(locked, 80, true, 0),
              "BE201 a real Block Ack under HE80 locks the MAC to HE80");
        CHECK(cache.prefer_he(late_lock, 90) && !cache.note_no_ba(late_lock, 95, true, 3) &&
              cache.he_ok(late_lock),
              "BE201 HE80 Block Ack observed at a stall check locks instead of downgrading");
        CHECK(cache.prefer_he(vht_peer, 100) && !cache.note_no_ba(vht_peer, 110, false, 0) &&
              !cache.vht_only(vht_peer) && cache.prefer_he(vht_peer, 120),
              "BE201 VHT80 no-BA stall does not mark an HE80-capable peer as VHT-only");
        be201::TlcCache lru;
        uint8_t first[6] = {0xcc, 0, 0, 0, 0, 1};
        CHECK(lru.prefer_he(first, 1), "BE201 TLC cache starts with an empty entry");
        lru.note_no_ba(first, 1, true, 0);
        uint8_t m2[6] = {0xcc, 0, 0, 0, 0, 2};
        uint8_t m3[6] = {0xcc, 0, 0, 0, 0, 3};
        for (unsigned i = 2; i <= 16; ++i) {
          uint8_t m[6] = {0xcc, 0, 0, 0, 0, static_cast<uint8_t>(i)};
          lru.prefer_he(m, i);
        }
        CHECK(lru.vht_only(first) && lru.prefer_he(m2, 50) && lru.prefer_he(m3, 51),
              "BE201 TLC cache retains 16 peers and touches them for LRU order");
        uint8_t m17[6] = {0xcc, 0, 0, 0, 0, 17};
        lru.prefer_he(m17, 60);
        CHECK(!lru.find(first) && lru.find(m17) && lru.find(m2) && lru.find(m3),
              "BE201 TLC cache evicts the least recently used peer after 16 entries");
        uint8_t m4[6] = {0xcc, 0, 0, 0, 0, 4};
        uint8_t m18[6] = {0xcc, 0, 0, 0, 0, 18};
        lru.prefer_he(m18, 70);
        CHECK(lru.find(m2) && lru.find(m3) && lru.find(m17) && lru.find(m18) && !lru.find(m4),
              "BE201 TLC cache keeps recently touched peers on eviction");
      }
      {
        /* Zero-cooldown HE80 -> VHT80 retry, then normal exponential backoff. */
        be201::TxDemand d;
        const uint8_t a[6] = {1}, b[6] = {2};
        bool ready = false;
        for (unsigned i = 0; i < 24; ++i) ready = d.note(a, 1500, 1000 + i);
        CHECK(ready && d.existing(a) && d.existing(a)->failures == 0,
              "BE201 fresh burst starts with an HE80 attempt");
        d.retry_now(a, 2000);
        CHECK(d.existing(a)->retry == 2000 && d.existing(a)->failures == 0,
              "BE201 HE80 downgrade uses zero cooldown and no failure count");
        ready = false;
        for (unsigned i = 0; i < 24; ++i) ready = d.note(a, 1500, 2000);
        CHECK(ready, "BE201 fresh demand retries immediately after zero cooldown");
        d.failed(a, 3000);
        CHECK(d.existing(a)->retry == 3000 + 2500000, "BE201 VHT80 first stall waits 2.5 s");
        bool burst = false;
        for (unsigned i = 0; i < 24; ++i) burst = d.note(a, 1500, 3000 + 2500000);
        CHECK(burst, "BE201 VHT80 retries after the first backoff");
        d.failed(a, 10000000);
        CHECK(d.existing(a)->retry == 10000000 + 10000000, "BE201 VHT80 second stall waits 10 s");
        d.failed(a, 30000000);
        CHECK(d.existing(a)->retry == 30000000 + 30000000, "BE201 VHT80 third stall waits 30 s");
        bool early = false;
        for (unsigned i = 0; i < 24; ++i) early |= d.note(a, 1500, 60000000 - 1);
        CHECK(!early, "BE201 30 s backoff blocks fresh demand early");
        ready = false;
        for (unsigned i = 0; i < 24; ++i) ready = d.note(a, 1500, 60000000);
        CHECK(ready, "BE201 backoff expires after 30 s");
        bool other = false;
        for (unsigned i = 0; i < 24; ++i) other = d.note(b, 1500, 100000000);
        CHECK(other && d.existing(a)->failures == 3,
              "BE201 independent MAC demand preserves another peer's backoff");
        d.retry_now(a, 100000001);
        CHECK(d.note(a, 1200, 100000002) && !d.existing(a)->failures,
              "BE201 downgrade needs no second burst");
        d.failed(a, UINT64_MAX - 10);
        CHECK(!d.note(a, 1500, UINT64_MAX - 1) && !d.note(a, 1500, 1) &&
              !d.existing(a)->retry && !be201::can_setup(100, 1, 1),
              "BE201 cooldown saturates and clock rollback cannot force queue reuse");
      }
      {
        /* Single AWDL TX-TLC slot: retire the previous TLC peer before
         * configuring another, but reuse the same peer at zero cost. */
        struct TlcPeer { bool used = false; bool tlc_active = false; };
        TlcPeer peers[4]{};
        unsigned retired[4]{};
        peers[0].used = true;
        peers[0].tlc_active = true;
        CHECK(be201::tlc_slots_to_retire(peers, 0, retired, 4) == 0,
              "BE201 TLC: same peer reuses its slot without STA_REMOVE");
        CHECK(be201::tlc_slots_to_retire(peers, 1, retired, 4) == 1 && retired[0] == 0,
              "BE201 TLC: previous TLC peer is retired before configuring another peer");
        peers[1].used = true; /* RX-only peer: no TLC_MNG_CONFIG yet */
        CHECK(be201::tlc_slots_to_retire(peers, 2, retired, 4) == 1 && retired[0] == 0,
              "BE201 TLC: RX-only peer holds no TLC slot and is not retired");
        peers[0] = {};
        peers[1].tlc_active = true;
        peers[2].used = true;
        peers[2].tlc_active = true;
        CHECK(be201::tlc_slots_to_retire(peers, 3, retired, 4) == 2 && retired[0] == 1 &&
              retired[1] == 2, "BE201 TLC: every stale TLC peer is collected, never the new slot");
        TlcPeer pool[4]{};
        const auto activate = [&](unsigned slot) -> unsigned {
          unsigned out[4]{};
          const unsigned n = be201::tlc_slots_to_retire(pool, static_cast<int>(slot), out, 4);
          for (unsigned i = 0; i < n; i++) pool[out[i]] = {};
          pool[slot].used = true;
          pool[slot].tlc_active = true;
          return n;
        };
        CHECK(activate(0) == 0 && activate(0) == 0, "BE201 TLC: repeated same-peer TX does not retire");
        CHECK(activate(1) == 1 && !pool[0].used && !pool[0].tlc_active && pool[1].tlc_active,
              "BE201 TLC: switching 0 -> 1 retires 0");
        CHECK(activate(2) == 1 && !pool[1].used && pool[2].tlc_active,
              "BE201 TLC: switching 1 -> 2 retires 1");
        CHECK(activate(3) == 1 && !pool[2].used && pool[3].tlc_active,
              "BE201 TLC: switching 2 -> 3 retires 2");
        CHECK(activate(0) == 1 && !pool[3].used && pool[0].tlc_active,
              "BE201 TLC: switching back 3 -> 0 retires 3");
      }
      {
        /* HE80 -> VHT80 downgrade keeps the same peer address: without an
         * explicit retirement the old HE TLC slot survives the VHT80 retry. */
        struct TlcPeer { bool used = false; bool tlc_active = false; };
        TlcPeer peers[4]{};
        peers[2].used = true;
        peers[2].tlc_active = true;
        unsigned retired[4]{};
        CHECK(be201::tlc_slots_to_retire(peers, 2, retired, 4) == 0 &&
              be201::downgrade_retire_slot(peers, 2, true) == 2,
              "BE201 HE80 -> VHT80 downgrade retires the old peer TLC slot");
        CHECK(be201::downgrade_retire_slot(peers, 2, false) == -1 &&
              be201::downgrade_retire_slot(peers, -1, true) == -1,
              "BE201 non-downgrade or idle peer retires no TLC slot");
        /* bz_agg_queue_drop() + bz_peer_drop() clears the slot; the VHT80
         * rebuild reuses the same slot with no stale HE TLC context. */
        peers[2] = {};
        peers[2].used = true;
        peers[2].tlc_active = true;
        CHECK(be201::tlc_slots_to_retire(peers, 2, retired, 4) == 0 &&
              be201::downgrade_retire_slot(peers, 3, true) == -1,
              "BE201 VHT80 rebuild starts clean on the retired peer slot");
      }
      {
        struct Slot { bool used; uint64_t last_us; };
        Slot slots[] = {{true, 1}, {true, 2}, {true, 9}, {true, 3}};
        CHECK(be201::eviction_slot(slots, false, 1) == 0 &&
              be201::eviction_slot(slots, false, 0) == 1 &&
              be201::eviction_slot(slots, true, 1) == 3 &&
              be201::eviction_slot(slots, false, -1) == 0,
              "BE201 peer reuse protects the associated AP and SCD owner");
      }
      {
        /* MLD RX activity refreshes an existing peer only, keeping it out of
         * the 4-slot LRU eviction. */
        struct RxPeer { bool used = false; uint8_t addr[6] = {}; uint64_t last_us = 0; };
        RxPeer peers[4]{};
        const uint8_t a[6] = {1}, b[6] = {2}, c[6] = {3};
        peers[0].used = true;
        std::memcpy(peers[0].addr, a, 6);
        peers[0].last_us = 10;
        peers[1].used = true;
        std::memcpy(peers[1].addr, b, 6);
        peers[1].last_us = 20;
        CHECK(be201::note_rx_peer(peers, a, 500) && peers[0].last_us == 500,
              "MLD RX note refreshes an existing peer's last_us");
        CHECK(!be201::note_rx_peer(peers, c, 600) && !peers[2].used,
              "MLD RX note does not create a peer for an unknown source");
        CHECK(be201::eviction_slot(peers, false, -1) == 1,
              "MLD RX refresh keeps the active peer out of LRU eviction");
      }
      for (int fail = 0; fail <= 3; ++fail) {
        bool associated = true, queue = true, station = true;
        std::string order;
        const bool ok = iwx_listener::drop_dummy(associated, queue, station,
            [&] { order += 'A'; return fail != 1; },
            [&] { order += 'Q'; return fail != 2; },
            [&] { order += 'S'; return fail != 3; });
        CHECK(ok == !fail && order == std::string("AQS").substr(0, fail ? fail : 3) &&
              associated == (fail == 1) && queue == (fail == 1 || fail == 2) && station == !!fail,
              "BE201 virtual BSS teardown stops on error and preserves live objects");
      }
      CHECK(iwx_listener::suspend_action(true, true, true, iwx_listener::State::Up, true) ==
                iwx_listener::SuspendAction::Teardown &&
            iwx_listener::suspend_action(true, true, true, iwx_listener::State::PhyOnly, true) ==
                iwx_listener::SuspendAction::RequestRestart &&
            !iwx_listener::may_create(true, true, true) && iwx_listener::may_create(true, true, false),
            "BE201 concurrent teardown precedes fresh firmware restore");
      bool associated = true, queue = false, station = true;
      CHECK(iwx_listener::drop_dummy(associated, queue, station, [] { return true; },
                [] { return false; }, [] { return true; }) && !associated && !queue && !station,
            "BE201 queue-less teardown allows restore");
    }
    /* TLV 18 as an iPhone in Japan sent it on 2026-11-16, and TLV 12 "JP". */
    const uint8_t tlv18[] = {0x0f, 0x03, 0x00, 0x03, 0xff, 0xff, 0x2c, 0x80, 0x2c, 0x80, 0x2c, 0x80,
                             0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x2c, 0x80, 0x06, 0x51,
                             0x2c, 0x80, 0x2c, 0x80, 0x2c, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                             0x2c, 0x80, 0x00, 0x00, 0x00};
    std::vector<uint8_t> f(40, 0);
    f[0] = 0xd0; f[24] = 0x7f; f[25] = 0x00; f[26] = 0x17; f[27] = 0xf2; f[28] = 0x08;
    f.push_back(18); f.push_back(sizeof(tlv18)); f.push_back(0);
    f.insert(f.end(), tlv18, tlv18 + sizeof(tlv18));
    const uint8_t tlv12[] = {12, 4, 0, 0, 0, 'J', 'P'};
    f.insert(f.end(), tlv12, tlv12 + sizeof(tlv12));
    CHECK(awdl::is_awdl_action(f.data(), f.size()), "AWDL action frame recognised");
    {
      /* Station pause during AWDL transfers (sta_yield.h), 100 ms ticks. */
      using sta_yield::Action;
      sta_yield::Controller y;
      uint64_t t = 1000000, n = 0;
      Action a = Action::None;
      for (int i = 0; i < 30; i++, t += 100000) a = y.tick(t, n += (i % 3 == 0), true);
      CHECK(!y.paused, "station stays on the air for AWDL discovery's trickle (3 frames/s)");
      for (int i = 0; i < 10 && !y.paused; i++, t += 100000) a = y.tick(t, n += 5, true);
      CHECK(y.paused && a == Action::Pause && y.why == sta_yield::Why::Busy, "an AWDL transfer pauses the station");
      sta_yield::Controller z = y;
      CHECK(z.tick(t, n + 50, false) == Action::Resume, "station down or on AWDL's channel ends the pause");
      for (int i = 0; i < 5; i++, t += 100000) a = y.tick(t, n += 5, true);
      CHECK(y.paused, "pause holds while the transfer runs");
      bool resumed = false;
      for (int i = 0; i < 30; i++, t += 100000) a = y.tick(t, i == 0 ? n += 40 : n, true);
      CHECK(y.paused, "a 3 s retransmission gap does not end the pause");
      for (int i = 0; i < 80 && !resumed; i++, t += 100000) resumed = y.tick(t, n, true) == Action::Resume;
      CHECK(resumed && y.why == sta_yield::Why::Idle, "AWDL idle for 5 s brings the station back");
      for (int i = 0; i < 300 && y.why != sta_yield::Why::Visit; i++, t += 100000) y.tick(t, n += 5, true);
      CHECK(y.why == sta_yield::Why::Visit && !y.paused, "a long transfer still visits the access point");
      bool early = false;
      const uint64_t back = t;
      for (; t - back < sta_yield::kVisitUS - 100000; t += 100000) early |= y.tick(t, n += 5, true) == Action::Pause;
      CHECK(!early, "the visit lasts its full time");
    }
    {
      /* Whether the access point is in use, from the station's own byte counts
       * (sta_yield.h): the BE211 gives it a share of the air only while it is.
       * Bytes, not frames: an idle network still carries mDNS, ARP and other
       * neighbours' broadcast at a few frames a second, and a frame test never
       * goes quiet. 64 KB in a second is a page, not chatter. */
      sta_yield::ApWatch w;
      uint64_t t = 1000000, n = 0;
      bool busy = true;
      for (int i = 0; i < 30; i++, t += 100000) busy = w.tick(t, n); /* an idle PC: nothing in or out */
      CHECK(!busy, "a quiet access point leaves AWDL its long bursts");
      for (int i = 0; i < 30; i++, t += 100000) busy = w.tick(t, n += 2000);
      CHECK(!busy, "20 KB/s of neighbour chatter does not take the air from AWDL");
      for (int i = 0; i < 10; i++, t += 100000) busy = w.tick(t, n += 40000); /* a page loading */
      CHECK(busy, "traffic on the access point takes its share of the air in 200 ms windows");
      for (int i = 0; i < 55; i++, t += 100000) busy = w.tick(t, n); /* page done, 5.5 s of quiet */
      CHECK(busy, "the access point keeps its share between the bursts of one page");
      /* The window is a second long, so the burst still counts for a second
       * after it ends: the hold runs out kApHoldUS plus kApWindowUS later. */
      for (int i = 0; i < 45; i++, t += 100000) busy = w.tick(t, n); /* 10 s of quiet */
      CHECK(!busy, "a quiet access point gets the long bursts back");
      CHECK(w.tick(t, n += 70000), "a page takes the air back at once");
    }
    {
      /* What Windows asks for, with the bar a click needs (sta_yield.h): a
       * click is a DNS query, a SYN and a TLS hello, about a kilobyte inside
       * one round trip; the idle station link measured ~150 B/s each way. */
      sta_yield::ApWatch c(sta_yield::kClickBytes, sta_yield::kClickWindowUS, sta_yield::kClickHoldUS);
      uint64_t t = 1000000, n = 0;
      bool busy = true;
      for (int i = 0; i < 50; i++, t += 100000) busy = c.tick(t, n += 15); /* 150 B/s of chatter */
      CHECK(!busy, "idle telemetry does not bring the station back");
      for (int i = 0; i < 3; i++, t += 100000) busy = c.tick(t, n += 300); /* DNS, SYN, hello */
      CHECK(busy, "one page request brings the station back at once");
      for (int i = 0; i < 30; i++, t += 100000) busy = c.tick(t, n); /* 3 s later */
      CHECK(!busy, "the click is served and AWDL gets its bursts back");
      // Repeated small Windows packets, not one large page request (#695).
      uint8_t packet[300] = {};
      packet[12] = 8; packet[14] = 0x45; packet[17] = 40; packet[23] = 6; packet[46] = 0x50;
      CHECK(!iwx_input::small_data(packet, 60), "padded TCP ACK is not interactive");
      packet[17] = 48;
      CHECK(iwx_input::small_data(packet, 62), "small TCP data counts");
      CHECK(!iwx_input::small_data(packet, 54), "truncated TCP ignored");
      CHECK(!iwx_input::small_data(packet, 300), "large frames ignored");
      packet[0] = 1;
      CHECK(!iwx_input::small_data(packet, 62), "multicast ignored");
      packet[0] = 0; packet[12] = 0x86; packet[13] = 0xdd; packet[14] = 0x60;
      packet[19] = 16; packet[20] = 17; packet[59] = 16;
      CHECK(iwx_input::small_data(packet, 70), "small IPv6 UDP data counts");
      packet[56] = 0x14; packet[57] = 0xe9;
      CHECK(!iwx_input::small_data(packet, 70), "unicast mDNS ignored");
      auto interactive = [](uint64_t tx, uint64_t rx) {
        sta_yield::ApWatch up(be201::kInputBurstFrames, sta_yield::kClickWindowUS, be201::kInteractiveHoldUS);
        auto down = up;
        up.tick(100000, 0);
        down.tick(100000, 0);
        const bool tx_in = up.tick(600000, tx);
        const bool rx_in = down.tick(600000, rx);
        return tx_in || rx_in;
      };
      CHECK(!interactive(4, 4), "background TX and RX do not add up to BE201 input");
      CHECK(!interactive(7, 7), "each direction needs eight small frames");
      CHECK(interactive(8, 0), "eight uplink frames alone trigger BE201 input");
      CHECK(interactive(0, 8), "eight downlink frames alone trigger BE201 input");
      sta_yield::ApWatch input(be201::kInputBurstFrames, sta_yield::kClickWindowUS, be201::kInteractiveHoldUS);
      n = 0;
      input.tick(t, n);
      for (int i = 0; i < 8; ++i, t += 50000) busy = input.tick(t, ++n);
      CHECK(busy, "small interactive packets reclaim BE201 airtime");
      CHECK(input.tick(t + 2800000, n) && !input.tick(t + 3000000, n),
            "one-way input bridges short gaps then releases the AP");
    }
    {
      using namespace be201;
      constexpr uint64_t start = 1000000;
      for (bool paused : {false, true}) {
        TxInputFilter spike;
        sta_yield::ApWatch background(kInputBurstFrames, sta_yield::kClickWindowUS, kInteractiveHoldUS);
        background.tick(start, 0);
        const auto capped = spike.sample(start + kYieldTickUS, paused, 20);
        CHECK(capped == 2 && !background.tick(start + kYieldTickUS, capped),
              "one TX spike cannot claim airtime awake or paused");
        CHECK(spike.sample(start + 50000, paused, 1) == 0 && spike.sample(start + 75000, paused, 3) == 2,
              "TX counter wrap rebases suppression");

        TxInputFilter input;
        sta_yield::ApWatch watch(kInputBurstFrames, sta_yield::kClickWindowUS, kInteractiveHoldUS);
        watch.tick(start, 0);
        input.on_resume(start);
        uint64_t raw = 0;
        for (unsigned i = 1; i <= 17; ++i) {
          const auto now = start + i * kYieldTickUS;
          raw += 1 + i % 2;
          if (!paused && i == 2) raw += 20;
          const auto effective = input.sample(now, paused, raw);
          if (paused) CHECK(effective == raw, "60 Hz TX input passes during a pause even after a short visit");
          else if (i < 9) CHECK(!effective, "AP drain suppresses TX replies for 220 ms");
          CHECK(watch.tick(now, effective) == (i >= (paused ? 5u : 13u)),
                "60 Hz TX triggers at 125 ms paused or 325 ms after resume");
        }
      }
      TxInputFilter fallback;
      fallback.on_resume(start);
      CHECK(!fallback.sample(start + 26000, false, 20, kFallbackRxDrainUS) &&
            fallback.sample(start + 51000, false, 22, kFallbackRxDrainUS) == 2,
            "fallback drops a late first sample then counts TX during the short visit");
    }
    {
      be201::RxBacklogFilter filter;
      sta_yield::ApWatch watch(be201::kInputBurstFrames, sta_yield::kClickWindowUS, be201::kInteractiveHoldUS);
      auto rx = [&](uint64_t t, bool paused, uint64_t raw) {
        return watch.tick(t, filter.sample(t, paused, raw));
      };
      CHECK(!rx(25000, false, 0) && !rx(50000, false, 12),
            "single-tick downlink burst is capped and does not trip interactive mode");
      CHECK(!rx(75000, false, 15) && rx(100000, false, 17) && rx(125000, false, 19),
            "sustained multi-tick downlink input triggers on the eighth effective frame");
      CHECK(!rx(4550000, true, 20), "input hold expires during PM yield");
      constexpr uint64_t resume = 4575000;
      filter.on_resume(resume);
      CHECK(!rx(resume, false, 20) && !rx(resume + 150000, false, 29) &&
            !rx(resume + 219999, false, 29),
            "pause and AP backlog drain window do not trigger downlink input");
      CHECK(!rx(resume + 220000, false, 45),
            "post-drain single-tick reply spike is capped and does not trip interactive mode");
      for (unsigned i = 0; i < 6; ++i)
        CHECK(rx(resume + 245000 + i * 25000, false, 46 + i) == (i >= 5),
              "sustained 60 Hz downlink triggers within the same visit after drain");
      CHECK(!rx(resume + 3600000, false, 1) && !rx(resume + 3625000, false, 4) &&
            !rx(resume + 3650000, false, 7) && !rx(resume + 3675000, false, 9) &&
            rx(resume + 3700000, false, 11),
            "downlink counter reset rebases the suppressed offset");
      CHECK(!be201::mute_awdl_during_visit(true, false) &&
            be201::mute_awdl_during_visit(true, true) &&
            be201::mute_awdl_during_visit(false, false),
            "quiet BE201 TX-agg visits keep AWDL flowing while interactive/fallback visits mute");
      struct Agreement {
        uint8_t valid = 0;
        uint32_t rx_ba_gen = 0;
        uint32_t baid[8]{};
        uint8_t token[8]{};
        uint16_t ssn[8]{}, window[8]{};
      } saved, restored;
      uint32_t seq = 0;
      be201::open_rx_ba_tid(saved, 2, seq);
      saved.baid[2] = 3;
      saved.token[2] = 7;
      saved.ssn[2] = 4094;
      saved.window[2] = 64;
      RxReorder reorder([](const RxFrame &) {});
      reorder.open(3, saved.ssn[2], 32);
      reorder.release(3, 4095);
      reorder.release(3, 0);
      uint16_t head = 99, window = 0;
      CHECK(reorder.session_state(3, head, window) && head == 0 && window == 32,
            "live RX reorder state wraps past 4095 before TLC recycle");
      reorder.close(3);
      be201::restore_rx_ba_identity(restored, saved, 2, 5);
      reorder.open(5, head, window);
      CHECK(restored.baid[2] == 5 && reorder.session_state(5, head, window) && !head && window == 32 &&
            be201::rx_ba_params_match(restored.token[2], restored.ssn[2], restored.window[2], 7, 4094, 64),
            "TLC recycle resumes at live head but recognizes original negotiated ADDBA");

      const uint8_t peer[6] = {2, 3};
      constexpr uint64_t grace = sta_yield::kBaGraceUS;
      for (int scenario = 0; scenario < 3; ++scenario) {
        auto p = saved;
        uint32_t generation = seq;
        be201::RxBulkTrack bulk;
        const auto tick = [&](uint64_t now) {
          bulk.note(peer, now, 24, 24);
          return bulk.any_ba_grace(now, false, [&](const uint8_t *) { return p.valid ? p.rx_ba_gen : 0u; }, grace);
        };
        CHECK(p.rx_ba_gen == 1 && tick(1) && !tick(1 + grace), "initial RX BA warmup expires");
        const auto now = 2 + grace;
        if (scenario == 2) {
          p = restored;
          CHECK(p.valid == saved.valid && p.rx_ba_gen == 1 && !tick(now), "TLC restore preserves elapsed RX BA warmup");
          continue;
        }
        if (scenario == 0) {
          be201::close_rx_ba_tid(p, 2);
          CHECK(!p.valid && !p.rx_ba_gen, "replacement closes the last TID");
        } else {
          p = Agreement{};
        }
        be201::open_rx_ba_tid(p, 2, generation);
        CHECK(p.rx_ba_gen == 2 && tick(now) && tick(now + grace - 1) && !tick(now + grace),
              scenario == 0 ? "last-TID ADDBA replacement renews full warmup without DELBA"
                            : "same-batch eviction and reopen renew full warmup");
      }
      seq = UINT32_MAX;
      Agreement wrapped;
      be201::open_rx_ba_tid(wrapped, 1, seq);
      be201::open_rx_ba_tid(wrapped, 2, seq);
      be201::close_rx_ba_tid(wrapped, 1);
      CHECK(seq == 1 && wrapped.rx_ba_gen == 1, "generation skips zero and survives another TID");

      std::deque<Deferred> frames = {{true, 0x83000001}, {true, 0x04000000}, {false, 0x03000002},
                                     {true, 0x03000003}};
      const auto retire = [&] { return be201::invalidate_deferred_baid(frames, 3, 0x7f000000, 24); };
      CHECK(retire() == 2 && !frames[0].raw && frames[1].raw && !frames[2].raw && !frames[3].raw &&
            frames[2].reorder_data == 0x03000002 && retire() == 0,
            "BAID replacement retires only matching raw frames including flagged descriptors");
      frames.push_back({true, 0x03000004});
      CHECK(retire() == 1 && !frames.back().raw && frames[1].raw,
            "DELBA after ADDBA reuse retires only the new generation");
    }
    for (bool first_addba : {false, true}) {
      std::deque<bool> pending;
      std::vector<bool> delivered;
      unsigned depth = 0;
      const auto hardware = [&](bool addba) {
        if (be201::should_defer_rx(depth, false, !pending.empty())) pending.push_back(addba);
        else delivered.push_back(addba);
      };
      ++depth;
      hardware(first_addba);  // nested poll in a command
      --depth;
      hardware(!first_addba);
      CHECK(delivered.empty() && pending.size() == 2 &&
            be201::should_defer_rx(depth, false, true) && be201::should_defer_rx(1, true, false),
            "hardware and direct emissions wait behind pending RX or a nested command");
      while (!pending.empty()) {
        const bool addba = pending.front();
        pending.pop_front();
        if (!be201::should_defer_rx(depth, true, !pending.empty())) delivered.push_back(addba);
      }
      CHECK(delivered.size() == 2 && delivered[0] == first_addba && delivered[1] != first_addba,
            first_addba ? "nested poll preserves ADDBA then DELBA" : "nested poll preserves DELBA then ADDBA");
    }
    {
      using namespace be201;
      const uint8_t a[6] = {2, 1}, b[6] = {2, 2};
      uint8_t frame[24]{};
      const uint8_t c[6] = {2, 3};
      const auto stale = [&](const uint8_t *active, const uint8_t *sa, bool rotated = true) {
        std::memcpy(frame + 10, sa, 6);
        return is_stale_tx_sa(rotated, active, frame, sizeof(frame));
      };
      CHECK(!stale(a, b, false) && !is_stale_tx_sa(true, a, frame, 15) &&
            is_stale_tx_sa(true, a, frame, 16), "unrotated and short SHM frames pass through");
      CHECK(stale(b, a) && !stale(b, b), "A -> B accepts B only");
      CHECK(stale(c, a) && stale(c, b) && !stale(c, c), "A -> B -> C rejects both stale SHM addresses");
      CHECK(stale(a, b) && !stale(a, a), "A -> B -> A accepts current A again");

      PeerYieldStarter starter;
      RxBulkTrack rx;
      ActivePeerTracker tracker;
      for (unsigned i = 0; i < 13; ++i) {
        const auto *peer = i == 6 ? b : a;
        const uint64_t now = 1000 + i * 50000;
        const auto weight = bulk_frame_weight(true, 1480);
        starter.note(peer, now, false, bulk_frame_weight(true, 1480));
        rx.note(peer, now, kBulkBurstFrames, weight);
        tracker.note(peer, now, true, false, weight);
        const auto *owner = select_active_xfer_peer(true, true, b, true, now, 0, tracker, now);
        if (i < 12) {
          CHECK(!owner && !starter.count() && !rx.live(now), "interleaved candidates never pool weights");
        } else {
          CHECK(owner && !std::memcmp(owner, a, 6) && starter.count() == 24 &&
                rx.live_for(a, now) && !rx.live_for(b, now), "A6 B1 A6 confirms A across all three trackers");
        }
      }
    }
    {
      using namespace be201;
      const uint8_t peer[6] = {2, 1};
      for (bool bulk_tx : {false, true}) {
        PeerYieldStarter starter;
        ActivePeerTracker tracker;
        uint64_t now = 100000;
        auto note = [&](bool tx) {
          now += 500;
          starter.note(peer, now, tx, bulk_frame_weight(true, 1480));
          tracker.note(peer, now, true, tx, bulk_frame_weight(true, 1480));
        };
        for (unsigned i = 0; i < 8; ++i) note(true);
        for (unsigned i = 0; i < 5; ++i) note(false);
        CHECK(!starter.count(), "/Discover 8 TX + 5 RX cannot start PM yield");
        CHECK(!tracker.active(now), "/Discover 8 TX + 5 RX cannot claim AWDL");
        for (unsigned i = bulk_tx ? 8 : 5; i < 11; ++i) note(bulk_tx);
        CHECK(!starter.count() && !tracker.active(now), "eleven MTUs in one direction stay below threshold");
        note(bulk_tx);
        CHECK(starter.count() == 24 && tracker.active(now) && !std::memcmp(tracker.active(now), peer, 6),
              "the twelfth MTU in either direction immediately qualifies the peer");
      }
      ActivePeerTracker legacy;
      CHECK(!legacy.note(peer, 1000, false, true, 4) && legacy.note(peer, 2000, false, false, 4),
            "legacy cards still combine TX and RX weights");
    }
    {
      using namespace be201;
      const uint8_t peer[6] = {2, 1}, other[6] = {2, 2};
      PeerYieldStarter starter;
      RxBulkTrack rx;
      ActivePeerTracker tracker;
      auto note = [&](uint64_t elapsed_us, size_t len, bool expected) {
        const uint64_t now = 100000 + elapsed_us;  // Timestamp zero means unset.
        const unsigned weight = bulk_frame_weight(true, len);
        starter.note(peer, now, false, bulk_frame_weight(true, len));
        rx.note(peer, now, kBulkBurstFrames, weight);
        tracker.note(peer, now, true, false, weight);
        const auto *active = tracker.active(now);
        const auto *owner = select_active_xfer_peer(true, true, other, true, now, 0, tracker, now);
        if (!expected) return !starter.count() && !rx.live_for(peer, now) && !active && !owner;
        return starter.count() == 24 && rx.live_for(peer, now) && active &&
               !std::memcmp(active, peer, 6) && owner == active;
      };
      CHECK(note(0, 1100, false), "handshake alone does not qualify");
      for (unsigned i = 0; i < 6; ++i)
        CHECK(note(995000 + i * 800, 1480, false), "first six MTUs stay below threshold");
      for (unsigned i = 0; i < 6; ++i)
        CHECK(note(1000000 + i * 1000, 1480, i == 5),
              "twelve MTUs across 1 s qualify together after the handshake expires");

      starter.reset();
      rx.reset();
      tracker.reset();
      for (unsigned i = 0; i < 50; ++i)
        CHECK(note(i * 100000, 1100, false), "ten frames per second never qualify");
      for (unsigned i = 0; i < 12; ++i)
        CHECK(note(i * 1000, 1480, i == 11), "rollback counts only the new burst");
    }
    {
      using namespace be201;
      using sta_yield::Action;
      const uint8_t a[6] = {2, 1}, b[6] = {2, 2};
      constexpr uint64_t start = 100000;  // relative time zero (timestamp 0 means unset)
      RxBulkTrack rx;
      sta_yield::Controller y;
      y.max_pause_us = sta_yield::kBaGraceUS;
      y.visit_us = y.min_back_us = sta_yield::kApBusyVisitUS;
      y.busy_frames = kYieldStartFrames;
      const auto grace = [&](uint64_t elapsed) {
        return rx.any_ba_grace(start + elapsed, y.paused, [](const uint8_t *) { return true; },
                               sta_yield::kBaGraceUS);
      };
      rx.note(a, start, 24, 24);
      CHECK(grace(0) && grace(1400000), "A warms up for 1.4 s");
      rx.on_rx_ba_closed(a);  // ADDBA follows DELBA before another tick
      rx.note(a, start + 1400000);
      CHECK(grace(1400000) && grace(2899999) && !grace(2900000), "same-tick reopen grants a fresh 1.5 s");

      rx.reset();
      y.tick(start - kYieldTickUS, 0, true);
      const auto tick = [&](uint64_t elapsed) {
        return y.tick(start + elapsed, kYieldStartFrames + elapsed / kYieldTickUS,
                      !defer_yield_for_interactive(true, true, grace(elapsed)));
      };
      rx.note(a, start, 24, 24);
      CHECK(tick(0) == Action::Pause, "A starts interactive PM pause");
      rx.note(b, start + 1400000, 24, 24);
      CHECK(tick(1400000) == Action::None && tick(1499999) == Action::None &&
            tick(1500000) == Action::Resume && y.why == sta_yield::Why::Visit && y.visiting(start + 1500000),
            "B warmup cannot extend A's pause beyond 1500 ms");
      constexpr auto after = 1500000 + sta_yield::kApBusyVisitUS;
      CHECK(!y.visiting(start + after) && grace(after) && grace(2899999) && !grace(2900000),
            "B keeps its independent grace across the AP visit");
    }
    {
      using namespace be201;
      const uint8_t peer[6] = {2, 1}, other[6] = {2, 2};
      TxDemand demand;
      for (unsigned i = 1; i <= 25; ++i) {
        const auto now = 1000000 + i * 1000;
        const bool ready = demand.note(peer, 1200, now, kTxReenterFrames);
        CHECK(ready == (i >= 8) && demand.note(other, 1500, now) == (i >= 24),
              "retained demand takes eight frames while a new peer needs 24");
        CHECK(route_via_agg(true, true, true, true, false, 1200, false, 0, 0, now, 0, ready) == (i >= 8),
              "short Ask and Discover responses stay on the single-frame queue");
        if (i < 8)
          CHECK(!agg_tx_flow_active(0, 0, now), "idle agreement leaves RX ungated");
      }
      CHECK(demand.note(peer, 1200, 1101001, kTxReenterFrames) &&
            !demand.note(peer, 1199, 1101002, kTxReenterFrames) && demand.existing(peer)->win.total == 25,
            "only the oldest payload expires and small frames add no demand");
      for (unsigned threshold : {8u, 24u}) {
        TxDemand sliding;
        CHECK(!sliding.note(peer, 1200, 0, threshold), "one initial payload");
        for (unsigned i = 1; i <= threshold; ++i)
          CHECK(sliding.note(peer, 1200, i <= threshold / 2 ? 95000 : 105000, threshold) == (i == threshold),
                "a burst straddling 100 ms qualifies exactly at its threshold");
        CHECK(!sliding.note(peer, 1200, 0, threshold), "backward clock resets demand");
        for (unsigned i = 2; i <= threshold; ++i)
          CHECK(sliding.note(peer, 1200, 100000, threshold) == (i == threshold),
                "the 100 ms endpoint remains inclusive");
      }
      demand.failed(peer, 1200000);
      for (unsigned i = 0; i < 8; ++i)
        CHECK(!demand.note(peer, 1500, 3699999, kTxReenterFrames), "re-entry respects cooldown");
      struct Entry {
        std::vector<uint8_t> frame;
        awdl::UnicastRetry tx{};
        bool data = true;
        uint64_t queued_us = 0;
        bool ends_ba = false;
        bool internal_mgmt = false, critical_delba = false, tx_addba = false, superseded = false;
      };
      Entry uq[4]{};
      for (auto &f : uq) f.frame = {0, 0, 0, 0, 2, 1, 0, 0, 0, 0};
      uq[0].data = false;
      uq[1].frame[5] = 2;
      uq[2].frame.resize(9);
      uq[3].tx.slot = 1;
      CHECK(uq_has_pending_peer_data(uq, peer), "in-flight prefix blocks aggregate submission");
      uq[3].tx.acked = true;
      CHECK(!uq_has_pending_peer_data(uq, peer), "finished, management, short and other peer frames do not block");
      auto blocked = [&](const Entry &f, unsigned queued) {
        return uq_blocked_by_agg(true, true, queued, peer, f.data, f.frame.data(), f.frame.size());
      };
      Entry single{uq[0].frame};
      single.frame.resize(1200);
      CHECK(blocked(single, 2) && blocked(single, 1) && !blocked(single, 0),
            "after stop enters Off with a timed-out flush, only the final completion releases same-peer data");
      CHECK(route_via_agg(true, true, true, true, false, 1200, false, 1000000, 0, 1490000, 0) &&
            !route_via_agg(true, true, true, true, false, 1200, true, 1000000, 1490000, 1501000, 0) &&
            blocked(single, 1) && !blocked(single, 0), "after hold expiry a single waits for the +490 ms aggregate");
      CHECK(!blocked(uq[0], 1) && !blocked(uq[1], 1) && !blocked(uq[2], 1),
            "management, other peers and short frames bypass queue 4");
      std::deque<Entry> singles{uq[0], uq[0]};
      std::deque<WaitFrame> wait;
      unsigned count = 0;
      demand = {};
      for (uint8_t i = 1; i <= 10; ++i) {
        auto frame = uq[0].frame;
        frame.resize(1200);
        frame[0] = i;
        if (demand.note(peer, frame.size(), 1000000 + i, kTxReenterFrames)) {
          wait.push_back({frame, 1000000u + i});
          ++count;
        } else singles.push_back({frame});
      }
      singles.push_back(uq[1]);
      singles.push_back(uq[3]);
      CHECK(count == 3, "DELBA interrupts re-entry with frames 8..10 waiting");
      requeue_agg_wait(singles, wait, count, peer);
      CHECK(!count && wait.empty() && singles.size() == 14 && !singles[0].data && !singles[1].data &&
            singles[12].frame == uq[1].frame,
            "DELBA keeps management priority and empties the aggregate backlog");
      for (unsigned i = 1; i <= 10; ++i)
        CHECK(singles[i + 1].frame[0] == i, "DELBA preserves frames 1..10 before unrelated and completed frames");
      wait.push_back({{42}, 1000011});
      requeue_agg_wait(singles, wait, count, other);
      CHECK(singles[13].frame[0] == 42, "requeue follows only the selected peer's unfinished prefix");
      wait.push_back({{43}, 1000012});
      requeue_agg_wait(singles, wait, count, nullptr);
      CHECK(singles[2].frame[0] == 43 && singles[2].queued_us == 1000012,
            "legacy requeue retains timestamp and priority over data");
      std::deque<Entry> idle{uq[0], uq[0], uq[1], uq[3]};
      wait.push_back({uq[0].frame, 1000000});
      wait.back().frame[0] = 44;
      requeue_agg_wait(idle, wait, count, peer);
      idle.push_back({uq[0].frame, {}, true, 1000100});
      constexpr uint64_t hold = 2000000, now = 1000000 + hold;
      CHECK(idle[2].queued_us == 1000000 && now - idle[2].queued_us >= hold &&
            now - idle.back().queued_us < hold, "requeued ACK reaches the two-second peer gate before newer data");
      CHECK(!idle[0].data && !idle[1].data && idle[2].frame[0] == 44 && idle[3].frame == uq[1].frame &&
            wait.empty() && can_switch(kTxBurstHoldUS, 0, wait.size()),
            "without a peer prefix the ACK tail follows management and precedes unrelated data");
      single.frame[0] = 0x08;
      {
        Entry native = single;
        auto &f = native.frame;
        CHECK(!is_native_tid0_qos_data(f.data(), f.size()), "plain Data has no native TID");
        f[0] = 0x88;
        f[1] = 3;
        f[24] = 6;
        f[30] = 0x80;
        CHECK(is_native_tid0_qos_data(f.data(), 32) && !is_native_tid0_qos_data(f.data(), 31),
              "four-address QoS needs both control bytes after address 4");
        f[1] = 0;
        CHECK(!is_native_tid0_qos_data(f.data(), 26), "TID 6 is independent of TID 0");
        f[24] = 0;
        CHECK(is_native_tid0_qos_data(f.data(), 26) && !is_native_tid0_qos_data(f.data(), 25),
              "three-address QoS uses the control at offset 24");

        struct Session {
          enum Step { Off, Asking, Agreed } step;
          const uint8_t *peer;
          std::deque<WaitFrame> wait;
          unsigned bulk_wait_count;
          bool answered = false;
          unsigned asks = 0;
          bool direct = false, delba = false, refused = false, addba_submitted = false;
          uint64_t asks_total = 0, last_ask_us = 0;
          uint64_t ask_started_us = 0, rest_until_us = 0;
          uint8_t token = 0;
        };
        Session pending{Session::Off, peer, {}, 0};
        std::deque<Entry> backlog{native};
        TxDemand fresh;
        TxActivity activity;
        bool latched = false;
        for (unsigned i = 1; i <= 24; ++i) {
          backlog.push_back(single);
          const auto now = 1000000u + i;
          activity.note(now, fresh.note(peer, single.frame.size(), now), false, false, single.frame.size());
        }
        const auto tick = [&](uint64_t now) {
          if (pending.step == Session::Off && activity.requested(now, false, latched) &&
              setup_queue_ready(backlog, peer, latched)) {
            latched = false;
            pending.step = Session::Asking;
          } else if (pending.step == Session::Asking && pending.answered) {
            pending.step = Session::Agreed;
          }
        };
        tick(1000024);
        CHECK(latched && pending.step == Session::Off && !uq_has_pending_native_tid0(backlog, other),
              "24 bulk frames cannot start ADDBA ahead of native TID 0 for this peer");
        backlog.front().tx.slot = 1;
        tick(2000000);
        CHECK(pending.step == Session::Off, "in-flight native frame holds setup past the burst window");
        backlog.front().tx.acked = true;
        tick(2000001);
        CHECK(pending.step == Session::Asking && !latched, "native completion releases the latched setup");
        pending.answered = true;
        tick(2000002);
        CHECK(pending.step == Session::Agreed, "accepted ADDBA completes delayed setup");

        pending.step = Session::Asking; // Accepted in poll(), before the next tick.
        std::deque<Entry> full(kMgmtQueueReserve);
        for (auto &e : full) { e.data = false; e.internal_mgmt = true; }
        uint16_t seq = 0;
        auto end = [&](bool = false) { return enqueue_tx_delba(full, peer, other, seq, 100); };
        {
          auto legacy = full;
          uint16_t serial = 0;
          CHECK(!mgmt_room(legacy) && legacy_setup_ready(legacy, peer) &&
                enqueue_tx_delba(legacy, peer, other, serial, 100) &&
                enqueue_tx_delba(legacy, peer, other, serial, 101) && serial == 1 &&
                legacy.size() == kMgmtQueueReserve + 1 && !legacy_setup_ready(legacy, peer) &&
                legacy_setup_ready(legacy, other), "legacy stop/stall reserves one teardown despite 64 ADDBAs");
          auto &first = legacy.front();
          bool initiator = false;
          uint8_t tid = 1;
          CHECK(first.tx.ready(102) && awdl::parse_delba(first.frame.data(), first.frame.size(), peer,
                                                        &initiator, &tid) && initiator && tid == 0,
                "first free slot sends the legacy originator DELBA");
          first.tx.slot = 1;
          CHECK(!legacy_setup_ready(legacy, peer), "in-flight legacy DELBA prevents premature re-setup");
          first.tx.slot = -1;
          first.tx.acked = true;
          CHECK(legacy_setup_ready(legacy, peer) && retire_finished(legacy) == 1 && !mgmt_room(legacy),
                "DELBA completion releases setup independently of normal capacity");
          uint8_t addr[6] = {2};
          for (size_t i = 0; i < kOriginatorDelbaLimit; ++i) {
            addr[5] = static_cast<uint8_t>(i);
            CHECK(legacy_setup_ready(legacy, addr) && enqueue_tx_delba(legacy, addr, other, serial, 103),
                  "each legacy setup reserves its teardown");
          }
          addr[5] = 99;
          CHECK(!legacy_setup_ready(legacy, addr) && !enqueue_tx_delba(legacy, addr, other, serial, 104),
                "legacy setup stops before exhausting dedicated teardown capacity");
        }
        prepare_single(full, pending, f.data(), f.size(), [&](const char *) {
          end_tx_agreement(full, pending, other, seq, 100, true);
          CHECK(uq_has_pending_ends_ba(full, peer), "accepted Asking queues DELBA before stop");
          pending.step = Session::Off;
        });
        CHECK(pending.step == Session::Off && !mgmt_room(full) && end() && seq == 1 &&
              full.size() == kMgmtQueueReserve + 1 && full.front().ends_ba,
              "critical teardown survives a full reserve and coalesces per peer");
        full.push_back(native);
        auto &tx = full.front().tx;
        auto independent = native;
        independent.frame[24] = 6;
        auto bystander = native;
        std::memcpy(bystander.frame.data() + 4, other, 6);
        const auto held = [&] { return PendingOriginatorDelbas(full).native_waits_for_delba(full.back()); };
        CHECK(held() && !PendingOriginatorDelbas(full).native_waits_for_delba(independent) && !PendingOriginatorDelbas(full).native_waits_for_delba(bystander),
              "only same-peer native TID 0 waits for teardown");
        tx.abandon = unsent_delba_expired(1000100, full.front().queued_us, tx.attempts);
        CHECK(!held(), "unsent DELBA timeout releases native data");
        tx = {};
        tx.slot = 1;
        tx.attempts = 1;
        tx.first_us = 100;
        CHECK(held(), "in-flight DELBA holds native data");
        tx.slot = -1;
        tx.next_us = 500;
        CHECK(!tx.ready(200) && held(), "DELBA retry backoff holds native data");
        tx.abandon = tx.expired(100 + awdl::kResendWindowUS);
        CHECK(!held(), "retry expiry releases native data");
        tx.abandon = false;
        tx.acked = true;
        CHECK(!held(), "DELBA completion releases native data");

        {
          std::deque<Entry> frames(4096, native);
          for (size_t i = 0; i < frames.size(); ++i) {
            frames[i].frame[8] = uint8_t(i >> 8);
            frames[i].frame[9] = uint8_t(i);
          }
          struct CountedQueue {
            const std::deque<Entry> &frames;
            mutable size_t reads = 0;
            size_t size() const { return frames.size(); }
            const Entry &operator[](size_t i) const { ++reads; return frames[i]; }
          } counted{frames};
          const PendingOriginatorDelbas empty(counted);
          CHECK(counted.reads == 1 && !empty.native_waits_for_delba(frames.front()),
                "no DELBA stops at the first data frame");
          Entry recipient{};
          recipient.data = false;
          recipient.internal_mgmt = recipient.critical_delba = true;
          for (size_t i = 0; i < kCriticalDelbaLimit; ++i) insert_mgmt(frames, recipient);
          for (size_t i = 0; i < kOriginatorDelbaLimit; ++i) {
            const auto dest = frames[kCriticalDelbaLimit + i + i * 1024].frame;
            CHECK(enqueue_tx_delba(frames, dest.data() + 4, other, seq, 100), "reserve originator DELBA");
          }
          auto &inflight = frames[kCriticalDelbaLimit].tx;
          inflight.slot = 7;
          inflight.attempts = 1;
          counted.reads = 0;
          const PendingOriginatorDelbas active(counted);
          size_t muted = 0, waiting = 0, index = 0;
          bool exact = true;
          for (const auto &entry : frames) {
            const bool visit = hold_for_visit_or_delba(true, true, active, entry);
            const bool normal = hold_for_visit_or_delba(false, true, active, entry);
            exact &= visit == entry.data && normal == (entry.data && index % 1024 == 0);
            muted += visit;
            waiting += normal;
            if (entry.data) ++index;
          }
          CHECK(exact && muted == 4096 && waiting == 4 && counted.reads == kCriticalDelbaLimit + 4,
                "4096 distinct native peers need one DELBA prefix scan and no queue rescans");
          inflight.abandon = true;
          CHECK(!active.native_waits_for_delba(frames[kCriticalDelbaLimit + 4]),
                "slot reclamation releases a peer within the same pump");
        }

        const auto be201_stop = [&](Session session, bool expect, const char *reason) {
          std::deque<Entry> queue;
          uint8_t ask[awdl::kAddbaResponseLength];
          awdl::build_addba_request(ask, peer, other, other, 1, 0, 64, 0, 1);
          queue_tx_addba(queue, ask, sizeof(ask));
          uint16_t serial = 0;
          bool switching = true;
          CHECK(end_tx_agreement(queue, session, other, serial, 100, true) &&
                queue.size() == size_t(expect) && serial == unsigned(expect) &&
                uq_has_pending_ends_ba(queue, peer) == expect &&
                setup_queue_ready(queue, other, switching) == !expect, reason);
        };
        Session exiting{Session::Agreed, peer, {}, 0};
        exiting.addba_submitted = true;
        exiting.direct = true;
        be201_stop(exiting, false, "BE201 direct stop cancels ADDBA without delaying peer switch");
        exiting.direct = false;
        be201_stop(exiting, true, "BE201 negotiated BA requires originator DELBA");
        exiting.delba = true;
        be201_stop(exiting, false, "peer DELBA needs no reply");
        exiting = {Session::Asking, peer, {}, 0};
        be201_stop(exiting, false, "timeout before first ADDBA submission skips DELBA");
        exiting.addba_submitted = true;
        be201_stop(exiting, false, "BE201 unanswered ADDBA skips DELBA even after submission");
        exiting.answered = true;
        {
          struct Firmware {
            bool accept;
            bool agg_enable(bool enable) { return enable && accept; }
          } fw{false};
          auto session = exiting;
          std::deque<Entry> q;
          uint16_t serial = 0;
          if (!enable_tx_aggregation(session, fw, false)) {
            CHECK(end_tx_agreement(q, session, other, serial, 100, true), "stop queues DELBA");
            reset_tx_negotiation(session);
          }
          bool initiator = false;
          uint8_t tid = 1;
          CHECK(q.size() == 1 && q.front().ends_ba &&
                awdl::parse_delba(q.front().frame.data(), q.front().frame.size(), peer, &initiator, &tid) &&
                initiator && tid == 0 && session.step == Session::Off && !session.answered && !session.refused,
                "BE201 firmware rejection after ADDBA acceptance sends originator DELBA then resets");
          fw.accept = true;
          session = exiting;
          CHECK(enable_tx_aggregation(session, fw, false) && !session.answered,
                "successful firmware enable consumes ADDBA acceptance");
        }
        exiting.refused = true;
        be201_stop(exiting, false, "explicit ADDBA refusal skips DELBA");

        {
          const auto legacy_stop = [&](Session state, bool expect, const char *reason) {
            auto q = std::deque<Entry>(kMgmtQueueReserve);
            for (auto &e : q) { e.data = false; e.internal_mgmt = true; }
            uint16_t serial = 0;
            bool initiator = false;
            uint8_t tid = 1;
            CHECK(end_tx_agreement(q, state, other, serial, 100, false) &&
                  q.size() == kMgmtQueueReserve + expect && serial == unsigned(expect) &&
                  (!expect || (q.front().ends_ba && !q.front().critical_delba &&
                   awdl::parse_delba(q.front().frame.data(), q.front().frame.size(), peer, &initiator, &tid) &&
                   initiator && tid == 0)), reason);
          };
          Session legacy{Session::Agreed, peer, {}, 0};
          legacy_stop(legacy, true, "legacy ba_epoch change tears down established BA despite full normal reserve");
          legacy.step = Session::Asking;
          legacy.answered = true;
          legacy_stop(legacy, true, "legacy agg_enable failure after acceptance sends originator DELBA");
          legacy.answered = false;
          legacy.asks = 3;
          legacy_stop(legacy, false, "legacy queued asks alone do not establish BA");
          legacy.refused = true;
          legacy_stop(legacy, false, "legacy decline needs no DELBA");
          legacy = {Session::Agreed, peer, {}, 0};
          legacy.asks = 3;
          legacy_stop(legacy, true, "legacy fifth resume failure tears down active BA");
          legacy.delba = true;
          legacy_stop(legacy, false, "legacy peer teardown needs no reply");

          uint8_t ask[awdl::kAddbaResponseLength];
          awdl::build_addba_request(ask, peer, other, other, 1, 0, 64, 0, 1);
          std::deque<Entry> q;
          Session interrupted{Session::Off, peer, {}, 0};
          begin_tx_negotiation(interrupted, 100);
          const auto old_token = interrupted.token;
          queue_tx_addba(q, ask, sizeof(ask));
          queue_tx_addba(q, ask, sizeof(ask));
          q.front().tx.slot = 7;
          q.front().tx.attempts = 1;
          note_tx_addba(interrupted, q.front(), 110, false);
          interrupted.delba = true;
          CHECK(peer_delba_stops_tx(interrupted, false) && peer_delba_stops_tx(interrupted, true),
                "peer DELBA stops Asking on legacy and BE201");
          CHECK(end_tx_agreement(q, interrupted, other, seq, 120, false) && q.size() == 1 &&
                q.front().tx_addba && q.front().superseded && q.front().tx.slot == 7,
                "peer DELBA cancels queued and in-flight requests without a teardown reply");
          reset_tx_negotiation(interrupted);
          CHECK(interrupted.step == Session::Off && !interrupted.delba && !interrupted.addba_submitted,
                "legacy stop clears peer teardown and submission state");
          begin_tx_negotiation(interrupted, 130);
          CHECK(interrupted.step == Session::Asking && interrupted.token != old_token && !interrupted.delba,
                "legacy renegotiation starts with a fresh dialog token");
          interrupted.addba_submitted = true;
          CHECK(end_tx_agreement(q, interrupted, other, seq, 5000130, false) && uq_has_pending_ends_ba(q, peer),
                "old peer DELBA cannot suppress teardown after a new unanswered request");
          q.clear();

          CHECK(!tx_queues_busy(false, false, true) && tx_queues_busy(true, false, true),
                "unsent queues keep polling only when transmission is allowed");
          CHECK(tx_queues_busy(false, true, false) && !tx_queues_busy(true, false, false),
                "hardware completions keep polling even on passive channels");

          for (bool be201_tx : {false, true}) {
            Session session{Session::Off, peer, {}, 0};
            session.token = 0xff;
            begin_tx_negotiation(session, 100);
            CHECK(session.token == 1, "ADDBA dialog token skips zero on wrap");
            queue_tx_addba(q, ask, sizeof(ask));
            if (!be201_tx) ++session.asks;
            constexpr auto deadline = 100 + awdl::kBaTxAskTimeoutUS;
            CHECK(ask_timeout(session, deadline - 1) == AskTimeout::Pending &&
                  ask_timeout(session, deadline) == AskTimeout::Cancel,
                  "unsubmitted ADDBA times out without peer cooldown");
            CHECK(end_tx_agreement(q, session, other, seq, deadline, be201_tx) && q.empty(),
                  "timeout cancels the unsent request without DELBA");
            reset_tx_negotiation(session);
            SlotOwnership slots;
            uint64_t missing = 0, dropped = 0;
            unsigned sent = 0;
            auto pump = [&](uint64_t now, unsigned channel, uint32_t flags, bool heard) {
              const bool allowed = radio::channel_allows_tx(channel, flags, heard, radio::iwx_capabilities());
              return pump_unicast(q, slots, now, allowed, missing, dropped, [&](uint64_t t) {
                for (auto &entry : q) {
                  if (!entry.tx.ready(t)) continue;
                  slots.submit(q, ++sent, &entry.tx, missing, dropped);
                  ++entry.tx.attempts;
                  entry.tx.first_us = entry.tx.sent_us = t;
                  note_tx_addba(session, entry, t, be201_tx);
                }
                return true;
              });
            };
            begin_tx_negotiation(session, 100);
            queue_tx_addba(q, ask, sizeof(ask));
            CHECK(pump(100, 36, radio::kChannelActiveFlag, false) && sent == 1 && session.addba_submitted,
                  "active channel submits the first ADDBA");
            CHECK(ask_timeout(session, deadline) == AskTimeout::Cooldown,
                  "unanswered submitted ADDBA still triggers peer cooldown");
            queue_tx_addba(q, ask, sizeof(ask));
            q.push_back({.frame = {0xd0}, .data = false, .internal_mgmt = true}); // RX BA response
            q.push_back(single);
            pump(200, 52, 0, false);
            CHECK(sent == 1, "passive switch blocks already queued data, ADDBA and RX BA response");
            CHECK(end_tx_agreement(q, session, other, seq, 5000100, be201_tx), "timeout cancels outstanding ADDBA");
            reset_tx_negotiation(session);
            pump(5000100, 52, 0, false);
            CHECK(sent == 1 && !slots.inflight() && missing == 1 && uq_has_pending_ends_ba(q, peer) == !be201_tx,
                  "passive timeout reclaims the lost slot with DELBA pending only on legacy");
            pump(6000100, 52, 0, false);
            CHECK(sent == 1 && q.size() == 2 && !pending_delba(q) && legacy_setup_ready(q, peer),
                  "unsent DELBA expires while passive and releases negotiation");
            begin_tx_negotiation(session, 6000200);
            queue_tx_addba(q, ask, sizeof(ask));
            CHECK(pump(6000200, 52, 0, true) && sent == 4 && session.addba_submitted,
                  "hearing a beacon resumes queued traffic and a fresh ADDBA");
            q.clear();
          }
          for (bool submitted : {false, true}) {
            Session asking{Session::Asking, peer, {}, 0};
            queue_tx_addba(q, ask, sizeof(ask));
            asking.asks = 1;
            asking.asks_total = 1;
            asking.last_ask_us = 100;
            if (submitted) {
              q.front().tx.slot = 7;
              q.front().tx.attempts = 1;
              note_tx_addba(asking, q.front(), 200, false);
              q.front().tx.slot = -1;
              q.front().tx.acked = true; // MAC ACK, but no ADDBA response.
              retire_finished(q);
            }
            CHECK(asking.asks == 1 && asking.asks_total == 1 && asking.last_ask_us == 100,
                  "legacy submission preserves enqueue count and retry interval");
            CHECK(end_tx_agreement(q, asking, other, seq, 5000100, false) && q.size() == size_t(submitted) &&
                  (!submitted || uq_has_pending_ends_ba(q, peer)),
                  "legacy unanswered timeout sends DELBA only after hardware submission");
            q.clear();
          }
          for (int i = 0; i < 3; ++i) queue_tx_addba(q, ask, sizeof(ask));
          q[0].tx.slot = 7;
          q[0].tx.attempts = q[1].tx.attempts = 1;
          cancel_tx_addba(q); // Acceptance before an immediate stall.
          CHECK(q.size() == 1 && q.front().superseded && q.front().tx.slot == 7,
                "legacy acceptance cancels queued and retry requests while retaining slot ownership");
          legacy.delba = false;
          CHECK(end_tx_agreement(q, legacy, other, seq, 100, false) && q.size() == 2 && q.front().ends_ba,
                "legacy stall sends DELBA ahead of superseded request");
          q.front().tx.acked = true;
          q.back().tx.slot = -1;
          q.back().tx.abandon = q.back().superseded; // Late failed TX status.
          retire_finished(q);
          CHECK(q.empty(), "no stale legacy ADDBA can retry after DELBA completion");
          queue_tx_addba(q, ask, sizeof(ask));
          legacy.step = Session::Asking;
          legacy.refused = true;
          CHECK(end_tx_agreement(q, legacy, other, seq, 101, false) && q.empty(),
                "legacy stop cancels unsent requests even when no DELBA is due");
        }

        auto native_case = [&](Session::Step step, unsigned asks, bool direct, bool expect_delba) {
          Session session{step, peer, {}, 0, false, asks};
          std::deque<Entry> queue;
          session.direct = direct;
          session.addba_submitted = asks != 0;
          prepare_single(queue, session, f.data(), f.size(), [&](const char *) {
            end_tx_agreement(queue, session, other, seq, 100, true);
            CHECK(uq_has_pending_ends_ba(queue, peer) == expect_delba, "teardown precedes stop");
            session.step = Session::Off;
          });
          queue.push_back(native);
          CHECK(session.step == Session::Off && queue.size() == 1u + expect_delba &&
                PendingOriginatorDelbas(queue).native_waits_for_delba(queue.back()) == expect_delba,
                "BE201 native data waits only for negotiated BA teardown");
        };
        native_case(Session::Asking, 1, false, false);
        native_case(Session::Agreed, 4, true, false);
        native_case(Session::Agreed, 1, false, true);
        native_case(Session::Asking, 0, false, false);

        Session active{Session::Agreed, peer, {}, 0};
        Entry qos_null = native;
        qos_null.frame[0] = 0xc8;
        std::deque<Entry> null_queue;
        bool ended = false, deferred = false;
        prepare_single(null_queue, active, qos_null.frame.data(), qos_null.frame.size(),
                       [&](const char *) { ended = true; active.step = Session::Off; });
        null_queue.push_back(qos_null);
        CHECK(!is_native_tid0_qos_data(qos_null.frame.data(), qos_null.frame.size()) &&
              !ended && active.step == Session::Agreed && setup_queue_ready(null_queue, peer, deferred) && !deferred,
              "TID 0 QoS Null neither ends an agreement nor blocks a new one");

        auto intake = [&](Session::Step step, uint8_t tid, bool same_peer) {
          Session session{step, same_peer ? peer : other, {}, 2};
          session.wait.push_back({single.frame, 101});
          session.wait.push_back({single.frame, 102});
          std::deque<Entry> queue;
          f[24] = tid;
          unsigned delbas = 0, stops = 0;
          prepare_single(queue, session, f.data(), f.size(), [&](const char *) {
            std::deque<Entry> notices;
            end_tx_agreement(notices, session, other, seq, 100, true);
            delbas = static_cast<unsigned>(notices.size());
            CHECK(delbas == unsigned(step == Session::Agreed) && queue.empty(),
                  "end negotiated BA before stopping and appending native data");
            ++stops;
            requeue_agg_wait(queue, session.wait, session.bulk_wait_count, session.peer);
            session.step = Session::Off;
          });
          queue.push_back(native);
          const bool teardown = same_peer && tid == 0;
          CHECK(stops == unsigned(teardown) && delbas == unsigned(teardown && step == Session::Agreed) &&
                session.step == (teardown ? Session::Off : step), "only same-peer TID 0 stops BA");
          CHECK(queue.back().frame == f && (same_peer ?
                queue.size() == 3 && queue[0].queued_us == 101 && queue[1].queued_us == 102 &&
                session.wait.empty() && !session.bulk_wait_count && blocked(queue.back(), 1) && !blocked(queue.back(), 0)
                : queue.size() == 1 && session.wait.size() == 2),
                "native QoS follows same-peer backlog and hardware drain");
        };
        intake(Session::Agreed, 0, true);
        intake(Session::Asking, 0, true);
        intake(Session::Agreed, 6, true);
        intake(Session::Agreed, 0, false);
      }
      auto check_single = [&](uint8_t flags, size_t len, uint8_t fragment = 0) {
        Entry input = single;
        input.frame.resize(len);
        input.frame[1] = flags;
        input.frame[22] = fragment;
        const auto *frame = input.frame.data();
        CHECK(valid_tx_frame(frame, len) && !can_aggregate_data(frame, len),
              "unsupported QoS conversion leaves a valid single");
        std::deque<Entry> queue;
        wait.push_back({single.frame, 101});
        count = 1;
        before_single(queue, wait, count, peer, frame, len);
        queue.push_back(input);
        CHECK(wait.empty() && !count && queue.size() == 2 && queue[0].queued_us == 101 &&
              queue[1].frame == input.frame, "single follows the older aggregate without blocking wait");
      };
      check_single(0x80, 24);
      check_single(0x03, 30);
      check_single(0x04, 100, 0);
      check_single(0x04, 100, 1);
      check_single(0, 100, 2);
      check_single(0, 4095);
      check_single(0, 4096);
      auto largest = single.frame;
      largest.resize(4094);
      std::vector<uint8_t> qos;
      CHECK(can_aggregate_data(largest.data(), largest.size()) &&
            awdl::build_qos_data(largest.data(), largest.size(), 0, 0, qos) == 4096 &&
            valid_tx_frame(qos.data(), qos.size()), "largest eligible Data fits after QoS conversion");
      std::deque<Entry> fifo{uq[0], single, uq[1]};
      wait.push_back({single.frame, 101});
      single.frame[22] = 16;
      wait.push_back({single.frame, 102});
      count = 2;
      single.frame[0] = 0x88;
      before_single(fifo, wait, count, peer, single.frame.data(), single.frame.size());
      fifo.push_back(single);
      CHECK(wait.empty() && !count && fifo.size() == 6 && !fifo[0].data && fifo[1].queued_us == 0 &&
            fifo[2].frame[0] == 0x08 && fifo[2].frame[22] == 0 && fifo[2].queued_us == 101 &&
            fifo[3].frame[0] == 0x08 && fifo[3].frame[22] == 16 && fifo[3].queued_us == 102 &&
            fifo[4].frame == uq[1].frame && fifo[5].frame[0] == 0x88,
            "QoS Data follows the entire older aggregate backlog and existing singles");
      for (auto i : {1, 2, 3, 5})
        CHECK(blocked(fifo[i], 1) && !blocked(fifo[i], 0), "same-peer FIFO waits for hardware drain");

      constexpr size_t limit = 4096;
      TxAdmissionBatch admission;
      fifo.clear();
      unsigned dropped = 0;
      bool bounded = true;
      for (unsigned i = 0; i < 8192; ++i) {
        const bool via_agg = (i / 24) % 2 == 0;
        single.frame[0] = via_agg ? 0x08 : 0x88;
        if (!admission.try_admit(true, fifo, wait.size(), via_agg, limit)) {
          ++dropped;
        } else if (via_agg) {
          wait.push_back({single.frame, i});
          ++count;
        } else {
          before_single(fifo, wait, count, peer, single.frame.data(), single.frame.size());
          fifo.push_back(single);
        }
        bounded &= fifo.size() + wait.size() <= limit;
      }
      CHECK(bounded && dropped == limit && !wait.empty(), "stalled alternating Data/QoS batches share one limit");
      requeue_agg_wait(fifo, wait, count, peer);
      CHECK(fifo.size() == limit && wait.empty() && !count, "full backlog migrates without loss");
      std::deque<Entry> wait_empty;
      CHECK(admission.try_admit(false, fifo, 0, true, limit) && admission.try_admit(false, wait_empty, limit, false, limit),
            "legacy admission checks only the selected queue");

      std::deque<Entry> held{single};
      for (size_t i = 0; i < kQueueLimit; ++i) held.emplace_back(uq[1]).tx.acked = true;
      CHECK(TxAdmissionBatch{}.try_admit(true, held, 0, true, kQueueLimit) && held.size() == 1 &&
            held.front().frame == single.frame, "held A cannot exhaust B's aggregate quota with 4096 completions");
      held.push_back(uq[1]);
      held.back().tx.abandon = true;
      held.push_back(uq[3]);
      CHECK(retire_finished(held) == 1 && held.size() == 2 && held.front().frame == single.frame &&
            held.back().tx.slot == 1, "pump preserves the held head and a finished slot awaiting status");
      held.clear();
      for (size_t i = 0; i < kMgmtQueueReserve; ++i) held.emplace_back(uq[0]).internal_mgmt = true;
      admission = {};
      CHECK(!mgmt_room(held) && admission.try_admit(true, held, kQueueLimit - 1, true, kQueueLimit),
            "64 internal frames leave room for the 4096th client frame");
      held.push_back(single);
      CHECK(!admission.try_admit(true, held, kQueueLimit - 1, true, kQueueLimit), "client quota still binds");

      {
        struct CountedRetry : awdl::UnicastRetry {
          unsigned *visits;
          bool finished() const { ++*visits; return awdl::UnicastRetry::finished(); }
        };
        struct Item {
          CountedRetry tx{};
          bool internal_mgmt = false, critical_delba = false;
        };
        unsigned visits = 0;
        std::deque<Item> full(kQueueLimit);
        full.emplace_back().internal_mgmt = true;
        full.emplace_back().internal_mgmt = true;
        full.back().critical_delba = true;
        for (auto &f : full) f.tx.visits = &visits;
        full[5].tx.acked = full[7].tx.acked = true;
        full[7].tx.slot = 9;
        TxAdmissionBatch batch;
        CHECK(batch.try_admit(true, full, 0, false, kQueueLimit) && full.size() == kQueueLimit + 1 &&
              full[6].tx.slot == 9, "retire only the non-head completion whose slot was released");
        full.emplace_back().tx.visits = &visits;
        const unsigned scanned = visits;
        for (unsigned i = 0; i < 128; ++i)
          CHECK(!batch.try_admit(true, full, 0, i % 2 != 0, kQueueLimit), "reject full batch");
        CHECK(scanned && visits == scanned, "rejected frames never rescan the saturated queue");
        full[6].tx.slot = -1;
        batch = {};
        CHECK(batch.try_admit(true, full, 0, true, kQueueLimit) &&
              !batch.try_admit(true, full, 1, false, kQueueLimit) && full.size() == kQueueLimit + 1,
              "released slot admits exactly one aggregate despite both management reserves");
      }

      std::deque<Entry> pass{single, single, uq[0], uq[1]};
      auto &a = pass.front();
      a.tx.attempts = 1;
      a.tx.first_us = now;
      a.tx.next_us = now + 500;
      PeerBlockSet skipped;
      if (!a.tx.ready(now)) skipped.block(a);
      CHECK(skipped.blocked(pass[1]) && !skipped.blocked(pass[2]) && !skipped.blocked(pass[3]),
            "retry backoff holds same-peer B but allows management and other-peer data");
      a.tx.slot = 3;
      PeerBlockSet submitted;
      submitted.block(a);
      CHECK(!submitted.blocked(pass[1]), "in-flight A permits concurrent B");
      a.tx.slot = -1;
      a.tx.abandon = true;
      PeerBlockSet many;
      std::deque<Entry> large(kQueueLimit, single);
      bool exact = true;
      for (size_t i = 0; i < large.size(); ++i) {
        auto &entry = large[i];
        entry.frame[9] = static_cast<uint8_t>(i % 32);
        const bool held = i % 32 < 16;
        const bool seen = many.blocked(entry);
        exact &= seen == (held && i >= 32);
        if (!seen && held) many.block(entry);
        if (i == 7) {
          many.block(entry);
          exact &= !many.spill;
        }
        if (i == 8) exact &= many.spill.has_value();
      }
      CHECK(exact && many.spill && many.spill->size() == 8,
            "4096 single-entry lookups block exactly 16 peers without queue access");

      PeerBlockSet expired;
      expired.block(a);
      CHECK(!expired.blocked(pass[1]), "expired A no longer holds B");
    }
    {
      using namespace be201;
      struct Entry {
        std::vector<uint8_t> frame;
        awdl::UnicastRetry tx{};
        bool internal_mgmt = true, tx_addba = true, superseded = false;
      };
      struct {
        bool addba_submitted = false;
        unsigned asks = 0;
        uint64_t asks_total = 0, last_ask_us = 0;
      } agg;
      const uint8_t peer[6] = {2};
      const Entry ask{{0xd0, 0, 0, 0, 2, 0, 0, 0, 0, 0}};
      std::deque<Entry> queue;
      constexpr auto interval = awdl::kBaTxAskIntervalUS;
      auto probe = [&](uint64_t now) {
        return probe_direct(agg.asks, now - agg.last_ask_us >= interval, false, false);
      };
      for (uint64_t t = 1000000; t <= 1400000; t += interval) {
        if (!unsent_tx_addba(queue, peer)) queue.push_front(ask);
        CHECK(queue.size() == 1 && !agg.asks && !agg.asks_total && !agg.last_ask_us && !probe(t),
              "400 ms with a full TX window leaves one unsent ADDBA and no probe");
      }
      uint64_t t = 1400000;
      for (int i = 0; i < 4; ++i, t += interval) {
        if (!unsent_tx_addba(queue, peer)) queue.push_front(ask);
        auto &f = queue.front();
        f.tx.slot = i;
        f.tx.attempts = 1;
        note_tx_addba(agg, f, t, true);
        ++f.tx.attempts;
        note_tx_addba(agg, f, t + 1, true);
        CHECK(agg.addba_submitted && agg.asks == unsigned(i + 1) && agg.asks_total == agg.asks && agg.last_ask_us == t &&
              !probe(t + interval - 1), "only first hardware submission starts the ADDBA interval");
        if (i < 3) queue.pop_front();
      }
      CHECK(probe(t), "four submitted requests and a full interval allow direct probing");
      queue.push_front(ask);
      queue.push_back(ask);
      queue.back().tx_addba = false;
      cancel_tx_addba(queue);
      CHECK(queue.size() == 2 && queue.front().tx.slot == 3 && queue.front().superseded &&
            !queue.back().tx_addba && !queue.back().superseded,
            "leaving Asking erases unsent requests, suppresses retries and preserves unrelated management");
    }
    {
      struct Single { awdl::UnicastRetry tx; };
      std::deque<Single> uq(2);
      struct CountScans {
        std::deque<Single> &queue;
        unsigned scans = 0;
        auto begin() { ++scans; return queue.begin(); }
        auto end() { return queue.end(); }
      } counted{uq};
      be201::SlotOwnership slots;
      uint64_t missing = 0, gave_up = 0;
      slots.submit(counted, 3, &uq[0].tx, missing, gave_up);
      slots.submit(counted, 7, &uq[1].tx, missing, gave_up);
      CHECK(!counted.scans && slots.inflight() == 2, "free slots never scan the queue");
      for (unsigned wrap = 1; wrap <= 2; ++wrap) {
        auto &stale = uq.back().tx;
        auto &fresh = uq.emplace_back().tx;
        CHECK(slots.submit(counted, 7, &fresh, missing, gave_up) && counted.scans == wrap &&
              stale.slot == -1 && stale.abandon && missing == wrap && gave_up == wrap,
              "SSN reuse retires exactly one lost status before assigning slot 7");
        CHECK(slots.inflight() == 2 && std::count_if(uq.begin(), uq.end(), [](const auto &f) { return f.tx.slot == 7; }) == 1,
              "slot 7 has one owner on each ring wrap");
      }
      for (auto &f : uq) {
        if (f.tx.slot != 7) continue;
        slots.release(f.tx);
        f.tx.acked = true;
        break;
      }
      CHECK(uq.back().tx.acked && !uq[1].tx.acked && !uq[2].tx.acked && slots.inflight() == 1 &&
            be201::retire_finished(uq) == 3 && uq.size() == 1 && uq.front().tx.slot == 3,
            "only the newest frame receives the slot 7 completion");

      // Another lost unicast status, then multicast gets slot 7 on wrap.
      slots.submit(counted, 7, &uq.emplace_back().tx, missing, gave_up);
      CHECK(counted.scans == 2, "completion clears occupancy without a stale scan on reuse");
      CHECK(slots.submit(counted, 7, nullptr, missing, gave_up) &&
            uq.back().tx.abandon && uq.back().tx.slot == -1 && slots.inflight() == 1 && missing == 3 && gave_up == 3,
            "multicast reuse retires the lost unicast without taking an inflight credit");
      CHECK(be201::retire_finished(uq) == 1 && uq.size() == 1 && uq.front().tx.slot == 3 &&
            std::none_of(uq.begin(), uq.end(), [](const auto &f) { return f.tx.slot == 7; }),
            "multicast completion has no unicast owner and leaves slot 3 outstanding");
      slots.submit(counted, 7, nullptr, missing, gave_up);
      uq.clear();
      slots = {};
      slots.submit(counted, 3, &uq.emplace_back().tx, missing, gave_up);
      CHECK(counted.scans == 3 && slots.inflight() == 1, "multicast and listener reset leave no stale owners");
      auto &tx = uq.front().tx;
      slots.release(tx);
      slots.release(tx);
      CHECK(tx.slot == -1 && !slots.inflight(), "double release cannot consume another slot credit");
      for (int invalid : {-1, 256}) {
        auto &owner = uq.emplace_back().tx;
        const auto before = missing;
        CHECK(slots.submit(counted, invalid, &owner, missing, gave_up) && owner.abandon &&
              owner.slot == -1 && !slots.inflight() && missing == before + 1 && gave_up == missing,
              "untrackable unicast is abandoned after submission");
        CHECK(!slots.submit(counted, invalid, nullptr, missing, gave_up) && missing == before + 1 &&
              gave_up == missing && !slots.inflight() && be201::retire_finished(uq) == 1,
              "invalid multicast slot consumes no credit and only the abandoned unicast retires");
      }
    }
    {
      struct Mcast { uint64_t queued_us; };
      std::deque<Mcast> mcastq{{1}, {100}, {101}, {201}};
      CHECK(be201::expire_passive_mcast(mcastq, 200, 100) == 2 &&
            mcastq.size() == 2 && mcastq.front().queued_us == 101,
            "passive multicast drops only expired frames including the hold boundary");
      CHECK(!be201::expire_passive_mcast(mcastq, 99, 100) && mcastq.size() == 2,
            "passive multicast keeps frames queued after the sampled time");
    }
    for (bool a_first : {false, true}) {
      using namespace be201;
      struct {
        TxActivity activity;
        uint8_t dest[6] = {2, 1};
        bool have_dest = true, switch_pending = false;
      } agg;
      TxDemand demand;
      const uint8_t a[6] = {2, 1}, b[6] = {2, 2};
      auto burst = [&](const uint8_t *mac, uint64_t now) {
        const bool current = mac == a;
        const unsigned threshold = current ? kTxReenterFrames : 24u;
        for (unsigned i = 0; i < threshold; ++i)
          record_demand(agg, mac, now, demand.note(mac, 1500, now, threshold), current, false, 1500);
      };
      if (a_first) burst(a, 999999);
      burst(b, 1000000);
      burst(a, 1000001);
      auto &activity = agg.activity;
      CHECK(agg.have_dest && !std::memcmp(agg.dest, b, 6) && activity.burst_us == 1000000 &&
            activity.peer_burst_us == 1000001 && activity.last_peer_us == 1000001,
            "B-A and A-B-A preserve B's request while A renews its agreement");
      auto ready = [&](uint64_t now, unsigned queued, unsigned waiting) {
        return activity.switch_requested(now, false) && can_switch(now - activity.last_peer_us, queued, waiting);
      };
      CHECK(!ready(1500000, 0, 0) && !ready(1500001, 1, 0) && !ready(1500001, 0, 1) && ready(1500001, 0, 0),
            "B can switch only after A drains and idles for 500 ms");
      agg.switch_pending = ready(1500001, 0, 0);
      CHECK(activity.requested(1500001, false, agg.switch_pending) && !std::memcmp(agg.dest, b, 6),
            "Off sets up B after its short burst expires");
    }
    {
      using namespace be201;
      TxDemand demand;
      TxActivity activity;
      const uint8_t peer[6] = {2, 1};
      constexpr uint64_t start = 1000000;
      activity.burst_us = start; // Original setup request.
      auto enqueue = [&](uint64_t now) {
        const bool hit = demand.note(peer, 1200, now, kTxReenterFrames);
        activity.note(now, hit, true, false, 1200);
        return route_via_agg(true, true, true, true, false, 1200, false, activity.peer_burst_us, 0, now, 0, hit);
      };
      for (unsigned i = 0; i < 8; ++i) enqueue(start);
      CHECK(enqueue(start + 400000), "isolated payload still follows the active burst");
      unsigned count = 1;
      activity.submitted(start + 401000, count, true);
      CHECK(!count && activity.burst_us == start && activity.peer_burst_us == start && activity.last_peer_us == start &&
            !within_us(start + 500000, activity.burst_us, kTxBurstHoldUS) &&
            !agg_tx_flow_active(count, activity.peer_burst_us, start + 500000),
            "isolated enqueue and submission leave the original 500 ms deadline intact");
      for (unsigned i = 2; i <= 10; ++i)
        CHECK(!enqueue(start + i * 400000) && activity.burst_us == start && activity.peer_burst_us == start,
              "one payload every 400 ms cannot revive retained aggregation");
      count = kTxReenterFrames;
      activity.submitted(start + 4100000, count, true);
      CHECK(activity.peer_burst_us == start + 4100000 && count == 7, "real backlog renews hold before decrement");
      for (unsigned i = 0; i < 8; ++i) enqueue(start + 4420000 + i * 200);
      CHECK(activity.burst_us == start && activity.peer_burst_us == start + 4421400,
            "eight payloads after a 320 ms away window renew only the agreement");
    }
    {
      using namespace be201;
      TxActivity activity;
      constexpr uint64_t start = 1000000;
      activity.note(start, true, true, false, 1500);           // A
      activity.note(start + 450000, true, false, false, 1500); // B
      unsigned waiting = kTxReenterFrames + 1;
      while (waiting > 1) activity.submitted(start + 600000, waiting, true);
      const bool refreshed = activity.submitted(start + 620000, waiting, true);
      const auto switch_to_b = [&](uint64_t now) {
        return activity.switch_requested(now, false) && can_switch(now - activity.last_peer_us, 0, waiting);
      };
      CHECK(!waiting && !refreshed && activity.peer_burst_us == start + 600000 &&
            !switch_to_b(start + 620000) && !switch_to_b(start + 1099999) && switch_to_b(start + 1100000),
            "B waits 500 ms from A's backlog refresh even after A drains");
      activity.submitted(start + 1200000, waiting, true);
      CHECK(!waiting, "submission with an empty backlog cannot wrap the bulk count");
    }
    {
      using namespace be201;
      const uint8_t a[6] = {2, 1}, b[6] = {2, 2};
      const uint8_t *dest = nullptr;
      TxDemand demand;
      TxActivity activity;
      KeptSend kept;
      unsigned waiting = 0;
      const bool was_bulk = activity.bulk_active(1000000, false, true, false);
      for (unsigned i = 0; i < 124; ++i) {
        const bool retained = i < 100;
        const auto *mac = retained ? a : b;
        const auto now = 999901u + i + (retained ? 0 : 4);
        const bool hit = demand.note(mac, 1500, now, retained ? kTxReenterFrames : 24u);
        kept.note_demand(now, activity, retained, hit);
        activity.note(now, hit, retained, false, 1500);
        if (hit && !retained) dest = mac;
        if (route_via_agg(true, retained, true, true, was_bulk, 1500, waiting != 0,
                          activity.peer_burst_us, 0, now, waiting, hit)) {
          kept.admit_wait_frame(0);
          ++waiting;
        }
      }
      bool switch_pending = false;
      const auto requested = [&](uint64_t now) {
        return dest && activity.requested(now, false, switch_pending);
      };
      CHECK(waiting == 93 && dest == b && activity.peer_burst_us == 1000000 && activity.burst_us == 1000028,
            "one batch retains A frames 8..100 and records B's 24-frame switch request separately");
      const bool bulk = activity.bulk_active(1000028, false, requested(1000028), false);
      CHECK(!was_bulk && bulk && kept.armed && kept.latest_gen == 1 && kept.before_submit(0, 1000, 17, 1) && kept.checking,
            "B cannot hide A's re-entry or skip its kept-send BA baseline");
      while (waiting) activity.submitted(1000028, waiting, true);
      auto try_switch = [&](uint64_t now) {
        return activity.switch_requested(now, false) && can_switch(now - activity.last_peer_us, 0, waiting);
      };
      CHECK(!try_switch(1499900) && !requested(1500100) && !requested(2400000) &&
            !activity.switch_requested(2500028, false) && activity.switch_requested(2500028, true),
            "Off ignores stale demand and unswitched requests expire after 1.5 s");
      struct Single {
        bool ends_ba;
        awdl::UnicastRetry tx;
        bool data = false;
        std::vector<uint8_t> frame;
        bool internal_mgmt = false, critical_delba = false;
      };
      {
        auto stalled = kept;
        auto recent = activity;
        constexpr uint64_t now = 2500029;
        recent.peer_burst_us = now - 1; // A stayed active while B's request expired.
        const bool old_bulk = recent.bulk_active(now, false, false, false);
        bool off = stalled.check(1256, 17, 0) == awdl::KeptSendCheck::Stalled;
        if (off) recent.peer_burst_us = 0;
        std::deque<Single> teardown{{true, {}}};
        bool latched = false;
        const auto start = [&] {
          return off && dest && recent.requested(now, false, latched) && setup_queue_ready(teardown, dest, latched);
        };
        CHECK(old_bulk && off && !recent.switch_requested(now, false) && !start() && !latched,
              "kept A stall cannot latch expired B demand behind DELBA");
        teardown.clear();
        CHECK(!start(), "finishing A teardown does not start ADDBA for expired B");
      }
      constexpr uint64_t switch_at = 1500100;
      switch_pending = try_switch(switch_at);
      CHECK(switch_pending, "B switches even when polling misses the 28 us overlap");
      std::deque<Single> queue{{true, {}}};
      queue[0].tx.slot = 1;
      const auto ready = [&](uint64_t now) {
        return activity.bulk_active(now, true, requested(now), false) && !pending_delba(queue);
      };
      const auto done = switch_at + 1100000;
      CHECK(!within_us(done, activity.burst_us, kTxBurstHoldUS) && !ready(done),
            "in-flight DELBA delays setup past B's demand window");
      queue[0].tx.acked = true;
      CHECK(dest == b && ready(done), "DELBA completion releases B for setup without new traffic");
      switch_pending = false;
      CHECK(!ready(done), "setup consumes the switch request");
    }
    {
      using namespace be201;
      using awdl::KeptSendCheck;
      for (bool old_ba : {false, true}) {
        KeptSend kept;
        std::deque<WaitFrame> wait;
        struct Single { std::vector<uint8_t> frame; bool data = true; awdl::UnicastRetry tx{}; };
        const uint8_t peer[6] = {2};
        std::deque<Single> uq(7);
        for (auto &f : uq) { f.frame.resize(24); f.frame[4] = peer[0]; }
        auto append = [&](unsigned count, uint64_t now) {
          kept.on_reenter();
          for (unsigned i = 0; i < count; ++i)
            wait.push_back({{}, now + i, kept.admit_wait_frame(0)});
        };
        append(93, 1000000);
        CHECK(kept.armed && !kept.checking && uq_has_pending_peer_data(uq, peer),
              "seven singles block 93 aggregate frames");
        append(old_ba ? 256 : 163, 1500100);
        if (old_ba) append(10, 2000400);
        CHECK(kept.check_gen == 1 && kept.latest_gen == (old_ba ? 3u : 2u) && kept.armed && !kept.checking,
              "re-entry preserves the earliest unsubmitted generation");
        uq.clear();
        unsigned queued = 0, sent = 1000;
        while (!wait.empty() && !uq_has_pending_peer_data(uq, peer) &&
               kept.before_submit(queued, sent, 17, wait.front().gen)) {
          ++queued;
          ++sent;
          wait.pop_front();
        }
        CHECK(queued == 93 && wait.front().gen == 2 && kept.checking && kept.rearm_on_ack &&
              kept.base_frames == 1000, "first generation counts and the next waits for drain");
        if (old_ba) {
          auto gap = kept;
          CHECK(gap.check(sent, 18, 1) == KeptSendCheck::Acked &&
                !gap.before_submit(1, sent, 18, 3) && gap.check_gen == 3 &&
                gap.before_submit(0, sent, 19, 3) && gap.checking && gap.base_acked == 19,
                "an empty generation advances to the actual front before draining");
          CHECK(kept.check(sent, 18, 1) == KeptSendCheck::Acked && kept.armed && kept.check_gen == 2 &&
                !kept.before_submit(1, sent, 18, 2), "old BA rearms but cannot release an undrained tail");
        } else {
          CHECK(kept.check(sent, 17, 0) == KeptSendCheck::Wait, "93 zero-BA completions remain pending");
        }
        const unsigned acked = old_ba ? 19 : 17;
        queued = 0;
        bool submitted = true;
        while (!wait.empty() && wait.front().gen == 2) {
          submitted &= kept.before_submit(queued, sent, acked, wait.front().gen);
          wait.pop_front();
          ++queued;
          ++sent;
        }
        CHECK(submitted && wait.size() == (old_ba ? 10u : 0u) && kept.check_gen == 2 && !kept.rearm_on_ack && kept.base_acked == acked &&
              kept.base_frames == (old_ba ? 1093 : 1000) &&
              kept.check(sent, acked, 1) == KeptSendCheck::Wait &&
              kept.check(sent, acked, 0) == KeptSendCheck::Stalled,
              "stall at 93 + 163 completions without BA, or 256 after a late BA");
      }
    }
    {
      using namespace be201;
      KeptSend kept;
      TxDemand demand;
      TxActivity activity;
      const uint8_t peer[6] = {2};
      activity.note(1000000, true, true, false, 1500);
      const bool previous_bulk = activity.bulk_active(1499000, false, true, false);
      constexpr uint64_t now = 1501000;
      CHECK(previous_bulk && !agg_tx_flow_active(0, activity.peer_burst_us, now),
            "499 ms bulk tick cannot gate traffic at 501 ms");
      for (unsigned i = 1; i <= 8; ++i) {
        const bool hit = demand.note(peer, 1500, now, kTxReenterFrames);
        kept.note_demand(now, activity, true, hit);
        activity.note(now, hit, true, false, 1500);
        CHECK(route_via_agg(true, true, true, true, previous_bulk, 1500, false,
                            activity.peer_burst_us, 0, now, 0, hit) == (i == 8),
              "without an idle tick only frame eight re-enters aggregation");
      }
      CHECK(kept.admit_wait_frame(0) == 1 && kept.before_submit(0, 1000, 17, 1) &&
            kept.checking && kept.check(1256, 17, 0) == awdl::KeptSendCheck::Stalled,
            "501 ms re-entry detects 256 completions without a BA");
    }
    {
      using namespace be201;
      KeptSend kept;
      std::deque<WaitFrame> wait;
      wait.push_back({{}, 1000000, kept.admit_wait_frame(0)});
      // A pending prefix blocks the fresh agreement until the next burst.
      TxActivity activity;
      activity.note(wait.front().queued_us, true, true, false, 1500);
      kept.note_demand(1501000, activity, true, true);
      wait.push_back({{}, 1501000, kept.admit_wait_frame(0)});
      CHECK(kept.armed && wait.front().gen == 0 && wait.back().gen == 1 &&
            kept.before_submit(0, 0, 0, wait.front().gen), "gen zero can submit ahead of the armed send");
      wait.pop_front();
      CHECK(!kept.before_submit(1, 1, 0, wait.front().gen) &&
            kept.before_submit(0, 1, 1, wait.front().gen) && kept.checking &&
            kept.base_frames == 1 && kept.base_acked == 1 &&
            kept.check(257, 1, 0) == awdl::KeptSendCheck::Stalled,
            "the first BA from the delayed prefix generation establishes the next baseline");
    }
    {
      be201::KeptSend kept;
      kept.on_reenter();
      const auto first = kept.admit_wait_frame(0);
      kept.on_reenter();
      const auto second = kept.admit_wait_frame(0);
      CHECK(first == 1 && second == 2 && kept.before_submit(0, 0, 0, first) &&
            kept.armed && !kept.checking && kept.check_gen == second &&
            !kept.before_submit(1, 1, 0, second) &&
            kept.before_submit(0, 1, 1, second) && kept.checking &&
            kept.base_frames == 1 && kept.base_acked == 1 &&
            kept.check(257, 1, 1) == awdl::KeptSendCheck::Wait &&
            kept.check(257, 1, 0) == awdl::KeptSendCheck::Stalled,
            "queued gen 2 drains gen 1's first BA and stalls after 256 unacked completions");
    }
    {
      uint8_t frame[4097]{};
      const auto valid = [&](uint8_t fc, uint8_t flags, size_t len) {
        frame[0] = fc;
        frame[1] = flags;
        return be201::valid_tx_frame(frame, len);
      };
      CHECK(!valid(0x08, 0, 20) && valid(0x08, 0, 24) &&
            valid(0x08, 0, 4096) && !valid(0x08, 0, 4097), "client data frame length limits");
      CHECK(!valid(0x88, 0, 25) && valid(0x88, 0, 26) &&
            !valid(0x08, 3, 29) && valid(0x08, 3, 30) &&
            !valid(0x88, 0x83, 35) && valid(0x88, 0x83, 36), "QoS, fourth address and HT control");
      CHECK(!valid(0, 0, 23) && valid(0, 0, 24) && !valid(0xd4, 0, 9) &&
            valid(0xd4, 0, 10) && valid(0xc4, 0, 10) &&
            !valid(0xb4, 0, 15) && valid(0xb4, 0, 16), "management and control header lengths");
    }
    {
      using namespace be201;
      KeptSend kept;
      TxDemand demand;
      TxActivity activity;
      const uint8_t peer[6] = {2};
      struct Entry {
        awdl::UnicastRetry tx{};
        bool internal_mgmt = false, critical_delba = false;
      };
      std::deque<Entry> singles(4089);
      for (unsigned i = 1; i <= 9; ++i) {
        const auto now = 1000000 + i;
        const bool hit = demand.note(peer, 1500, now, kTxReenterFrames);
        kept.note_demand(now, activity, true, hit);
        activity.note(now, hit, true, false, 1500);
        if (!TxAdmissionBatch{}.try_admit(true, singles, 0, hit, kQueueLimit)) {
          CHECK(i == 8 && hit && kept.pending_new_send && !kept.latest_gen,
                "4089 + seven singles drop the re-entry frame but retain demand");
          singles.pop_front();
        } else if (!hit) {
          singles.emplace_back();
        } else {
          CHECK(i == 9 && kept.admit_wait_frame(0) == 1 && kept.armed && !kept.pending_new_send,
                "frame nine consumes the pending re-entry once space opens");
        }
      }
      CHECK(kept.before_submit(0, 1000, 17, 1) &&
            kept.check(1256, 17, 0) == awdl::KeptSendCheck::Stalled,
            "queue-full re-entry still detects 256 zero-BA completions");
    }
    {
      using awdl::KeptSendCheck;
      be201::KeptSend bursts;
      for (unsigned i = 0; i < 3; ++i) {
        const auto sent = 1000 + 93 * i;
        bursts.on_reenter();
        const auto gen = bursts.admit_wait_frame(i ? 2 : 0);
        if (i) {
          CHECK(!bursts.before_submit(2, sent, 14, gen) &&
                bursts.check(sent, 14, 0) == KeptSendCheck::Wait, "drain each short burst without a BA");
        }
        CHECK(bursts.before_submit(0, sent, 14, gen) && bursts.base_frames == 1000,
              "re-entry preserves an unfinished check");
      }
      CHECK(bursts.check(1279, 14, 24) == KeptSendCheck::Wait &&
            bursts.check(1279, 14, 23) == KeptSendCheck::Stalled,
            "three 93-frame bursts stall at exactly 256 completions without BA");
      for (bool same_tick : {true, false}) {
        be201::KeptSend kept;
        kept.on_reenter();
        CHECK(kept.admit_wait_frame(2) == 1 && !kept.before_submit(1, 1000, 13, 1) &&
              kept.before_submit(0, 1000, 14, 1) && kept.base_acked == 14,
              "drain outstanding BAs before taking the first baseline");
        kept.on_reenter();
        CHECK(kept.admit_wait_frame(same_tick ? 0 : 2) == 2, "admit before checking poll results");
        if (!same_tick) {
          CHECK(kept.check(1093, 14, 2) == KeptSendCheck::Wait && !kept.before_submit(2, 1093, 14, 2),
                "overlapping burst waits for the old hardware tail");
        }
        CHECK(kept.check(1093, 15, same_tick ? 0 : 1) == KeptSendCheck::Acked &&
              kept.armed && kept.check_gen == 2 && kept.before_submit(1, 1093, 15, 1) &&
              !kept.before_submit(1, 1094, 15, 2) && kept.before_submit(0, 1094, 16, 2) &&
              kept.base_frames == 1094 && kept.base_acked == 16,
              "same- or next-tick BA releases older software frames and isolates the new baseline");
        CHECK(kept.check(1187, 17, 0) == KeptSendCheck::Acked && !kept.check_gen && !kept.armed,
              "only a new BA satisfies the new send");
      }
      be201::KeptSend kept;
      kept.on_reenter();
      CHECK(kept.admit_wait_frame(1) == 1 && kept.before_submit(0, 20, 0, 1) &&
            !kept.armed && !kept.checking && !kept.check_gen && be201::stalled(false, 128, 0),
            "draining without any BA leaves ordinary stall detection active");
      kept.on_reenter();
      kept = {};
      CHECK(!kept.pending_new_send && !kept.latest_gen && !kept.check_gen && !kept.armed &&
            !kept.checking && !kept.rearm_on_ack, "session reset discards pending re-entry and generations");
    }
    {
      using namespace be201;
      constexpr uint64_t bulk = 1000000;
      TxActivity activity{bulk, bulk, bulk};
      TxDemand demand;
      const uint8_t b[6] = {2, 2};
      uint64_t last_agg = bulk;
      unsigned wait = 1, singles = 0;
      bool routing_ok = true, gate_ok = true;
      awdl_sched::PeerPauseState pause{};
      for (unsigned ms = 1; ms <= 700; ++ms) {
        const uint64_t now = bulk + ms * 1000;
        // Hardware still reports outstanding ACKs even after the host queue drains.
        activity.note(now, false, true, false, 80);
        const bool via = route_via_agg(true, true, true, true, false, 80, true, activity.peer_burst_us, last_agg, now, 0);
        routing_ok &= via == (ms < 500);
        if (ms >= 477 && ms <= 500)
          activity.note(now, demand.note(b, 1500, now), false, false, 1500);
        if (ms == 500)
          CHECK(activity.burst_us == now && activity.last_peer_us == bulk &&
                !can_switch(now - activity.last_peer_us, 1, wait), "peer B waits only for A's remaining hardware ACK");
        if (ms == 501)
          CHECK(can_switch(now - activity.last_peer_us, 0, wait), "continuous tiny ACKs let B switch after drain");
        if (via) ++wait;
        else ++singles;
        const bool active = agg_tx_flow_active(0, bulk, now);
        pause.step(active && ms % 40 >= 20, now);
        if (wait && !pause.paused) {
          wait -= (std::min)(wait, 3u);
          last_agg = now;
        }
        gate_ok &= active == (ms < 500) && (ms < 500 || !pause.paused);
      }
      CHECK(routing_ok && route_via_agg(true, true, true, true, false, 80, false, bulk, 0, bulk + 320000, 0) &&
            route_via_agg(true, true, true, true, false, 80, true, bulk, 0, bulk + 500000, 1),
            "ACKs bridge 7/16 away gaps and stay ordered behind queued payloads");
      CHECK(gate_ok, "residual ACKs cannot hold the peer gate");
      CHECK(!wait && singles == 201 && pause.pauses && pause.resumes &&
            agg_tx_flow_active(1, bulk, bulk + 700000) &&
            !route_via_agg(true, true, true, true, true, 80, false, 0, 0, bulk, 0) &&
            route_via_agg(false, true, true, true, false, 80, true, 0, 0, bulk, 0),
            "ACK queue drains while pending bulk and legacy ordering stay protected");
    }
    {
      using namespace be201;
      const uint8_t a[6] = {2, 1}, b[6] = {2, 2};
      RxBulkTrack rx;
      bool open_a = true;
      const auto open = [&](const uint8_t *mac) { return open_a || !std::memcmp(mac, b, 6); };
      const auto grace = [&](uint64_t now, bool paused = false) {
        return rx.any_ba_grace(now, paused, open, sta_yield::kBaGraceUS);
      };
      rx.note(a, 100, 24, 24);
      CHECK(grace(100) && !grace(1500100) && rx.live_for(a, 1500100), "A expires while still live");
      rx.note(b, 1500200, 24, 24);
      CHECK(grace(1500200) && grace(3000199) && !grace(3000200), "B receives its own full BA warmup");
      rx.reset();
      rx.note(a, 4000000, 24, 24);
      CHECK(grace(4000000), "new A warmup");
      open_a = false;
      CHECK(!grace(4100000, true), "last BA closing during pause immediately clears A warmup");

      PeerYieldStarter starter;
      sta_yield::Controller y;
      y.fresh_start_after_resume = true;
      y.busy_frames = kYieldStartFrames;
      y.min_back_us = kFallbackVisitUS;
      using sta_yield::Action;
      y.tick(100000, 0, 0, true);
      for (unsigned i = 0; i < 6; ++i) {
        starter.note(a, 100001 + i, false, bulk_frame_weight(true, 1500));
        starter.note(b, 100001 + i, true, bulk_frame_weight(true, 1500));
      }
      CHECK(!starter.count() && y.tick(125000, starter.count(), 12, true) == Action::None,
            "two half bursts cannot pool PM start weight");
      for (unsigned i = 0; i < 6; ++i) starter.note(a, 125001 + i, false, 2);
      CHECK(starter.count() == 24 && y.tick(150000, starter.count(), 18, true) == Action::Pause,
            "one peer publishes all twelve MTU frames on the next 25 ms tick");
      y.resumed(175000);
      starter.reset_window(175000);
      for (unsigned i = 0; i < 6; ++i) starter.note(b, 175001 + i, true, 2);
      CHECK(starter.count() == 24 && y.tick(325000, starter.count(), 24, true) == Action::None,
            "resume discards previous partial burst");
      starter.reset_window(325000);
      y.reset_history(325000, starter.count(), 24);
      for (unsigned i = 0; i < 6; ++i) starter.note(b, 325001 + i, true, 2);
      CHECK(starter.count() == 24 && y.tick(350000, starter.count(), 30, true) == Action::None,
            "identity reset also discards partial weight without rolling back counters");
    }
    {
      using namespace be201;
      const uint8_t a[6] = {2, 1}, b[6] = {2, 2};
      const auto has_ba = [&](const uint8_t *mac) { return !std::memcmp(mac, a, 6); };
      RxBulkTrack rx;
      ActivePeerTracker tracker;
      const unsigned mtu = bulk_frame_weight(true, 1480);
      for (unsigned i = 1; i <= 6; ++i) {
        rx.note(a, i, 24, mtu);
        rx.note(b, i, 24, mtu);
      }
      CHECK(!rx.live(6), "two peers cannot pool six full-MTU frames each");
      for (unsigned i = 7; i <= 12; ++i) rx.note(b, i, 24, mtu);
      CHECK(rx.live_for(b, 12) && !rx.live_for(a, 12) && !rx.any_live_with_ba(12, has_ba),
            "retained BA on A does not warm bulk RX from B");
      for (unsigned i = 13; i <= 18; ++i) rx.note(a, i, 24, mtu);
      const bool warm = rx.any_live_with_ba(18, has_ba);
      CHECK(warm && rx.any_ba_grace(18, false, has_ba, sta_yield::kBaGraceUS),
            "twelve full-MTU frames from the BA owner enable warmup");
      for (uint8_t i = 3; i <= 5; ++i) {
        uint8_t mac[6] = {2, i};
        rx.note(mac, 20 + i);
      }
      CHECK(rx.live_for(a, 25) && !rx.live_for(b, 25), "fifth RX peer evicts least recently used slot");
      tracker.note(a, 25, true, true, 24);
      tracker.note(b, 26, true, true, 23);
      rx.note(b, 26, 24, 23);
      tracker.reset();
      rx.reset();
      rx.note(b, 27);
      CHECK(!tracker.active(27) && !tracker.note(b, 27, true, true, 1) && !rx.live(27),
            "listener or MAC reset clears ownership, live RX peers and partial bursts");

      const auto owner = [&](uint64_t now, uint64_t confirmed) {
        return select_active_xfer_peer(true, true, a, true, now, confirmed, tracker, now);
      };
      bool idle = true;
      for (unsigned i = 1; i <= 100; ++i) {
        tracker.note(a, i * 1000, true, true, bulk_frame_weight(true, 60));
        idle &= !owner(i * 1000, 0);
      }
      CHECK(idle, "retained TX BA with queued ACKs never claims the transfer");
      for (unsigned i = 1; i <= 12; ++i) tracker.note(b, 100000 + i, true, true, mtu);
      bool isolated = true;
      for (uint64_t t = 200000; t <= 4200000; t += 1000000) {
        isolated &= !tracker.note(a, t, true, true, bulk_frame_weight(true, 1200));
        const auto *peer = owner(t, 0);
        isolated &= t < 1900012 ? (peer && !std::memcmp(peer, b, 6)) : !peer;
      }
      CHECK(isolated, "one large frame per second cannot take ownership from B or idle");
      uint64_t confirmed = 0;
      for (unsigned i = 1; i <= 12; ++i)
        if (tracker.note(a, 6000000 + i, true, true, mtu)) confirmed = 6000000 + i;
      CHECK(confirmed == 6000012 && owner(confirmed, confirmed) == a &&
            !owner(confirmed + kPeerHoldUS, confirmed), "confirmed full-MTU TX burst owns BA until hold expires");
      CHECK(!tracker.active(10) && !tracker.note(a, 10, true, true, mtu) && !tracker.active(confirmed) &&
            !owner(10, confirmed), "clock rollback invalidates TX ownership and burst history");
      CHECK(select_active_xfer_peer(false, true, a, true, 0, 0, tracker, 100) == a &&
            select_active_xfer_peer(false, true, a, false, 90, 0, tracker, 100) == a &&
            !select_active_xfer_peer(false, false, a, true, 90, 0, tracker, 100),
            "legacy aggregate ownership still follows queued or recent TX on agreed BA");
      rx.note(a, 100, 24, 24);
      const bool future = rx.live(90);
      rx.note(a, 90);
      CHECK(!future && !rx.live(100), "clock rollback discards future RX bulk state");
      RxBacklogFilter filter;
      filter.yield_resumed_us = 100;
      CHECK(!within_us(99, 100, 10) && !within_us(10, 0, 20) && within_us(109, 100, 10) &&
            !within_us(110, 100, 10) && filter.sample(99, false, 2) == 2 &&
            filter.sample(100, false, 4) == 2 && filter.sample(100 + kRxBacklogDrainUS, false, 6) == 4,
            "elapsed windows exclude rollback, unset timestamps and exact expiration");
    }
    {
      const uint8_t rx_mac[6] = {2};
      be201::RxBulkTrack rx_bulk;
      for (unsigned i = 0; i + 1 < be201::kBulkBurstFrames; ++i)
        rx_bulk.note(rx_mac, 100000 + i * 1000);
      CHECK(!rx_bulk.live(125000), "small RX handshake bursts do not trigger RX BA warmup");
      rx_bulk.note(rx_mac, 125000);
      CHECK(rx_bulk.live(125000) && rx_bulk.live(125000 + be201::kPeerHoldUS - 1),
            "24 large RX frames activate RX BA warmup");
      rx_bulk.note(rx_mac, 125000 + be201::kPeerHoldUS - 1);
      CHECK(rx_bulk.live(125000 + be201::kPeerHoldUS) &&
            !rx_bulk.live(125000 + 2 * be201::kPeerHoldUS),
            "RX bulk liveness renews while active and expires after idle hold");
      be201::RxBulkTrack full_mtu_rx;
      for (unsigned i = 0; i < 11; ++i)
        full_mtu_rx.note(rx_mac, 100000 + i * 500, be201::kBulkBurstFrames, be201::bulk_frame_weight(true, 1480));
      CHECK(!full_mtu_rx.live(106000), "11 full-MTU RX frames stay just below bulk activation");
      full_mtu_rx.note(rx_mac, 106000, be201::kBulkBurstFrames, be201::bulk_frame_weight(true, 1480));
      CHECK(full_mtu_rx.live(106000), "12 full-MTU RX frames activate RX BA warmup immediately");
      CHECK(be201::rx_ba_params_match(7, 100, 64, 7, 100, 64) &&
            !be201::rx_ba_params_match(7, 100, 64, 8, 100, 64) &&
            !be201::rx_ba_params_match(7, 100, 64, 7, 101, 64) &&
            !be201::rx_ba_params_match(7, 100, 64, 7, 100, 32),
            "RX BA reuse checks token, initial SSN and window");
      struct FakeQItem {
        std::vector<uint8_t> frame;
        awdl::UnicastRetry tx{};
        int rx_ba_tid = -1;
        bool superseded = false, data = false, internal_mgmt = false, critical_delba = false, ends_ba = false;
      };
      std::deque<FakeQItem> fq;
      uint8_t fake_resp[12]{};
      fake_resp[4] = 0x2e; fake_resp[5] = 0xbf;
      be201::queue_rx_ba(fq, fake_resp, sizeof(fake_resp), 0);
      be201::cancel_rx_ba(fq, fake_resp + 4, 0);
      CHECK(fq.empty(),
            "peer DELBA cancels queued RX ADDBA acceptance for the same peer and TID");
    }
    {
      using sta_yield::Action;
      CHECK(be201::bulk_frame_weight(true, 999) == 0 && be201::bulk_frame_weight(true, 1000) == 1 &&
            be201::bulk_frame_weight(true, 1349) == 1 && be201::bulk_frame_weight(true, 1350) == 2 &&
            be201::bulk_burst_threshold(true) == 24 && be201::kYieldStartFrames == 24 &&
            be201::bulk_frame_weight(false, 299) == 0 &&
            be201::bulk_frame_weight(false, 300) == 1 &&
            be201::bulk_burst_threshold(false) == 8, "bulk thresholds isolate BE201 TX aggregation");
      CHECK(be201::bulk_frame_weight(true, 400) == 0 &&
            be201::yield_keepalive_weight(true, true, false, 400) == 1 &&
            be201::bulk_frame_weight(true, 1350) == 2 &&
            be201::yield_keepalive_weight(true, true, true, 1350) == 1 &&
            be201::yield_keepalive_weight(true, true, true, 299) == 0,
            "BE201 counts keepalives independently of weighted start traffic");
      CHECK(be201::yield_keepalive_weight(false, true, true, 60) == 4 &&
            be201::yield_keepalive_weight(false, true, false, 60) == 1 &&
            be201::yield_keepalive_weight(false, false, true, 60) == 1 &&
            sta_yield::Controller{}.busy_frames == 8, "other cards retain original PM weights and threshold");
      sta_yield::Controller y;
      y.busy_frames = be201::kYieldStartFrames;
      y.idle_us = 1500000;
      y.fresh_start_after_resume = true;
      uint64_t start = 0, keep = 0, t = 100000;
      const auto note = [&](bool tx, size_t len) {
        start += be201::bulk_frame_weight(true, len);
        keep += be201::yield_keepalive_weight(true, true, tx, len);
      };
      const auto tick = [&] {
        t += be201::kYieldTickUS;
        return y.tick(t, start, keep, true);
      };
      tick();
      for (unsigned i = 0; i < 75; ++i) note(true, i < 2 ? 80 : 999);
      CHECK(!start && keep == 73 && tick() == Action::None, "discovery and small TLS frames never start PM yield");
      for (unsigned i = 0; i + 1 < be201::kYieldStartFrames; ++i) note(i % 2 == 0, 1000);
      CHECK(tick() == Action::None, "23 large frames fall short of a BE201 transfer");
      note(false, 1000);
      CHECK(tick() == Action::Pause, "24 large frames in either direction start PM yield");
      for (unsigned i = 0; i < 30; ++i) note(false, 400);
      t += y.idle_us;
      CHECK(start == be201::kYieldStartFrames && y.tick(t, start, keep, true) == Action::None,
            "400 B keepalives maintain a pause without adding start weight");
      note(true, 60);
      t += y.idle_us;
      CHECK(y.tick(t, start, keep, true) == Action::Resume && y.why == sta_yield::Why::Idle,
            "tiny control frames cannot prolong a quiet pause");
      CHECK(be201::yield_keepalive_weight(true, true, false, be201::kYieldMinFrameBytes) == 1,
            "data-sized frames maintain liveness while paused");
    }
    {
      using sta_yield::Action;
      sta_yield::Controller y;
      y.busy_frames = be201::kYieldStartFrames;
      y.fresh_start_after_resume = true;
      y.max_pause_us = be201::kInputBurstUS;
      y.min_back_us = y.visit_us = be201::kFallbackVisitUS;
      y.tick(100000, 0, true);
      constexpr auto burst = be201::kYieldStartFrames;
      CHECK(y.tick(200000, burst, true) == Action::Pause, "BE201 transfer starts");
      auto quiet = y;
      quiet.max_pause_us = 4500000;
      quiet.visit_us = quiet.min_back_us = 500000;
      quiet.idle_us = 1500000;
      for (unsigned i = 1; i < 180; ++i)
        quiet.tick(200000 + i * be201::kYieldTickUS, burst + i, true);
      CHECK(quiet.pauses == 1 && quiet.tick(4700000, burst + 180, true) == Action::Resume &&
            quiet.visiting(5199999) && !quiet.visiting(5200000),
            "quiet BE201 retains 4.5 s AWDL bursts and 500 ms AP visits");
      // TX input initially holds interactive mode. Only downlink input remains
      // after the first second. Sample before applying the current tick's action.
      auto cycle = y;
      be201::RxBacklogFilter backlog;
      sta_yield::ApWatch rx_input_watch(be201::kInputBurstFrames, sta_yield::kClickWindowUS,
                                        be201::kInteractiveHoldUS);
      uint64_t raw = 0;
      bool busy = true, continuous = true;
      for (unsigned i = 0; i <= 400; ++i) {
        const uint64_t now = 200000 + i * be201::kYieldTickUS;
        // First tick drains a burst. The remaining seven see alternating 1/2 frames.
        if (!cycle.paused)
          raw += now - backlog.yield_resumed_us == be201::kYieldTickUS ? 20 : 1 + i % 2;
        const auto effective = backlog.sample(now, cycle.paused, raw,
            busy ? be201::kFallbackRxDrainUS : be201::kRxBacklogDrainUS);
        const bool rx_in = rx_input_watch.tick(now, effective);
        if (i == 9) CHECK(raw == 20 && effective == 0, "first fallback tick drops all 20 backlog frames");
        if (i == 14) CHECK(!rx_in && effective == 7, "seven frames remain below the input threshold");
        if (i == 16) CHECK(rx_in && effective == 10, "one visit qualifies downlink input");
        busy = i < 40 || rx_in;
        if (i >= 16) continuous &= rx_in;
        cycle.max_pause_us = busy ? be201::kInputBurstUS : 4500000;
        cycle.visit_us = cycle.min_back_us = busy ? be201::kFallbackVisitUS : 500000;
        if (cycle.tick(now, (i + 1) * burst, true) == Action::Resume)
          backlog.on_resume(now);
      }
      CHECK(continuous, "60 Hz downlink alone keeps every fallback visit interactive after TX stops");
      CHECK(cycle.pauses == 26, "fallback repeats 200/200 ms cycles for ten seconds");
      using namespace be201;
      CHECK(small_frames_tick_cap(0) == 2 && small_frames_tick_cap(25000) == 2 &&
            small_frames_tick_cap(35000) == 3 && small_frames_tick_cap(40000) == 4 &&
            small_frames_tick_cap(200000) == 4, "scale delayed samples and bound long stalls");
      bool sufficient_visit = true;
      // Independent maxima bound every pair of pause and visit intervals.
      uint64_t max_pause = 0, max_visit = 0;
      for (uint64_t dt = 25000; dt <= 50000; ++dt) {
        const auto ticks = (kFallbackVisitUS + dt - 1) / dt;
        max_pause = std::max(max_pause, ((kInputBurstUS + dt - 1) / dt) * dt);
        max_visit = std::max(max_visit, ticks * dt);
        sufficient_visit &= (ticks - 1) * dt * 60 / 1000000 >= kInputBurstFrames;
      }
      CHECK(max_pause + max_visit < sta_yield::kClickWindowUS,
            "every asymmetric 25..50 ms tick pair keeps the cycle below 500 ms");
      CHECK(sufficient_visit, "after dropping one tick each visit still captures eight 60 Hz frames");
      auto delayed_input = [&](auto filter, uint64_t dt, uint64_t phase) {
        auto controller = y;
        sta_yield::ApWatch input(kInputBurstFrames, sta_yield::kClickWindowUS, kInteractiveHoldUS);
        uint64_t now = 200000, offered = 0;
        bool ap_busy = true;
        // Seed one hold, then require the selected direction to renew it.
        input.tick(now - 1, 0);
        input.tick(now, kInputBurstFrames);
        for (unsigned i = 1; i <= 1500; ++i) {
          const auto prev = now;
          now += dt ? dt : (i % 2 ? 35000 : 40000);
          // Only the selected direction delivers input during each AP visit.
          if (!controller.paused) offered += (now * 60 + phase) / 1000000 - (prev * 60 + phase) / 1000000;
          const auto previous_suppressed = filter.suppressed;
          const bool first_sample = filter.drop_first_after_resume;
          const auto value = filter.sample(now, controller.paused, offered,
                                           ap_busy ? kFallbackRxDrainUS : kRxBacklogDrainUS);
          if (!controller.paused && !first_sample && filter.suppressed != previous_suppressed) return false;
          ap_busy = input.tick(now, kInputBurstFrames + value);
          controller.max_pause_us = ap_busy ? kInputBurstUS : 4500000;
          controller.visit_us = controller.min_back_us = ap_busy ? kFallbackVisitUS : 500000;
          if (controller.tick(now, (i + 1) * burst, true) == Action::Resume) filter.on_resume(now);
          if (!ap_busy) return false;
        }
        return controller.pauses >= 70;
      };
      // Zero selects alternating 35/40 ms ticks. Phase is in millionths of a frame.
      for (auto dt : {25000, 38800, 39000, 40000, 50000, 0}) {
        for (auto phase : {0, 250000, 500000, 750000, 999999}) {
          CHECK(delayed_input(RxBacklogFilter{}, dt, phase), "delayed fallback visits sustain 60 Hz downlink alone");
          CHECK(delayed_input(TxInputFilter{}, dt, phase), "delayed fallback visits sustain 60 Hz uplink alone");
        }
      }
      // Keep the firmware clock running across pauses. Align the specified
      // batch with the first resume, then let detections drive the schedule.
      auto batched_input = [&](auto filter, bool start_busy, uint64_t dt_pause, uint64_t dt_visit, uint64_t offset) {
        auto controller = y;
        sta_yield::ApWatch input(kInputBurstFrames, sta_yield::kClickWindowUS, kInteractiveHoldUS);
        constexpr uint64_t period = 102400;
        uint64_t now = 200000, raw = 0, slot = 0;
        bool busy = start_busy;
        input.tick(199999, 0);
        if (busy) input.tick(200000, raw = kInputBurstFrames);
        filter.last_raw = raw;
        for (unsigned i = 1; i <= 1000; ++i) {
          now += controller.paused ? dt_pause : dt_visit;
          if (slot && now >= slot) {
            if (!controller.paused) raw += slot * 60 / 1000000 - (slot - period) * 60 / 1000000;
            slot += period;
          }
          const auto value = filter.sample(now, controller.paused, raw,
                                           busy ? kFallbackRxDrainUS : kRxBacklogDrainUS);
          const bool detected = input.tick(now, value);
          if (busy && !detected) return false;
          busy = detected;
          controller.max_pause_us = busy ? kInputBurstUS : 4500000;
          controller.visit_us = controller.min_back_us = busy ? kFallbackVisitUS : 500000;
          const auto action = controller.tick(now, (i + 1) * burst, true);
          if (action == Action::Resume) {
            filter.on_resume(now);
            if (!slot) slot = now + offset % period;
          }
          if (action == Action::Pause && !busy) return false; // Missed the first quiet visit.
        }
        return busy && controller.pauses >= 40;
      };
      CHECK(batched_input(RxBacklogFilter{}, false, 25088, 25088, 298000), "49-slot quiet cycle detects 60 Hz RX in one visit");
      CHECK(batched_input(RxBacklogFilter{}, true, 25600, 25600, 20000), "five-slot fallback phase lock cannot expire input");
      for (auto dt : {25000, 25088, 25600, 32000, 37500, 39385, 40000, 46545, 49999, 50000}) {
        for (auto phase : {0, 15000, 20000, 30000, 45000, 60000, 75000, 90000, 102399}) {
          CHECK(batched_input(RxBacklogFilter{}, false, dt, dt, phase), "quiet visits detect every sampled firmware phase");
          CHECK(batched_input(RxBacklogFilter{}, true, dt, dt, phase), "fallback sustains every sampled firmware phase");
        }
      }
      // 1000 ticks run for at least 25 s, well beyond the initial 3 s hold.
      for (auto [pause, visit] : {std::pair{40100, 38550}, {38550, 40100}, {45000, 45000}, {49000, 49000}}) {
        // Ticks and batches lie on a 50 us grid. Each batch saturates the
        // four-token bucket, so only the tick that samples it matters.
        bool rx = true, tx = true;
        for (unsigned phase = 0; phase < 102400; phase += 50) {
          rx &= batched_input(RxBacklogFilter{}, true, pause, visit, phase);
          tx &= batched_input(TxInputFilter{}, true, pause, visit, phase);
        }
        CHECK(rx, "fallback sustains RX at every batch phase including +30 ms");
        CHECK(tx, "fallback sustains TX at every batch phase including +30 ms");
      }
      auto isolated_spike = [](auto filter) {
        sta_yield::ApWatch input(kInputBurstFrames, sta_yield::kClickWindowUS, kInteractiveHoldUS);
        for (uint64_t now = kYieldTickUS; now <= 10000000; now += kYieldTickUS)
          input.tick(now, filter.sample(now, false, 0));
        const auto value = filter.sample(10000000 + kYieldTickUS, false, 20);
        return value == 4 && !input.tick(10000000 + kYieldTickUS, value);
      };
      CHECK(isolated_spike(RxBacklogFilter{}) && isolated_spike(TxInputFilter{}),
            "ten seconds of quiet ticks cannot bank more than four frames");
      auto delayed_spike = [](auto filter, uint64_t dt) {
        sta_yield::ApWatch input(kInputBurstFrames, sta_yield::kClickWindowUS, kInteractiveHoldUS);
        input.tick(100000, filter.sample(100000, false, 0));
        const auto value = filter.sample(100000 + dt, false, 20);
        return value == kSmallBucketMax && !input.tick(100000 + dt, value);
      };
      for (auto dt : {25000, 35000, 38800, 39000, 40000, 50000, 100000, 10000000})
        CHECK(delayed_spike(RxBacklogFilter{}, dt) && delayed_spike(TxInputFilter{}, dt),
              "one 20-frame spike cannot trigger input in either direction");
      be201::RxBacklogFilter replies;
      replies.on_resume(100000);
      sta_yield::ApWatch background(be201::kInputBurstFrames, sta_yield::kClickWindowUS, be201::kInteractiveHoldUS);
      background.tick(100000, 0);
      CHECK(!background.tick(126000, replies.sample(126000, false, 20, be201::kFallbackRxDrainUS)) &&
            replies.suppressed == 20 &&
            replies.sample(151000, false, 40, be201::kFallbackRxDrainUS) == 2,
            "late first fallback tick is discarded and subsequent ticks are capped");
      auto fallback = y;
      CHECK(fallback.tick(399999, 2 * burst, true) == Action::None &&
            fallback.tick(400000, 3 * burst, true) == Action::Resume &&
            fallback.visiting(599999) && !fallback.visiting(600000) &&
            fallback.tick(600000, 4 * burst, true) == Action::Pause,
            "BE201 without dynamic quota gets 200 ms bursts and 200 ms visits");
      CHECK(!be201::defer_yield_for_interactive(false, true, false) &&
            !be201::defer_yield_for_interactive(true, false, false) &&
            !be201::defer_yield_for_interactive(true, true, true),
            "quiet AP, BA warmup and non-c107 keep PM yield");
      sta_yield::ApWatch input(be201::kInputBurstFrames, sta_yield::kClickWindowUS, be201::kInteractiveHoldUS);
      input.tick(200000, 0);
      const bool down = input.tick(300000, 8);
      CHECK(y.tick(300000, 2 * burst, !be201::defer_yield_for_interactive(true, down, false)) == Action::Resume &&
            !y.paused && !y.visiting(300000), "downlink alone resumes c107 into dynamic sharing");
      sta_yield::ApWatch download;
      download.tick(100000, 0);
      CHECK(!download.tick(200000, 65535) && download.tick(300000, 65536),
            "unicast download reclaims airtime without small packets");
    }
    {
      awdl::AddbaRequest r{};
      r.token = 9;
      r.tid = 0;
      r.window = 64;
      uint8_t own[6] = {2, 0, 0, 0, 0, 1}, out[awdl::kAddbaResponseLength];
      awdl::build_addba_response(out, r, own, 1, false, awdl::kAddbaDeclined);
      CHECK(out[26] == 9 && out[27] == 37 && out[28] == 0, "ADDBA declined: token kept, status 37");
      awdl::build_addba_response(out, r, own, 1);
      CHECK(out[27] == 0 && out[28] == 0, "ADDBA accepted: status 0");
    }
    {
      /* build_addba_request() and parse_addba_request() must agree. The station
       * sends the request (#88); the parser is what reads a peer's request in
       * the AWDL path, so parse our own frame with the peer as the addressee. */
      uint8_t peer[6] = {0x24, 0x04, 0x25, 0x00, 0x00, 0x72};
      uint8_t station[6] = {0x00, 0xff, 0xff, 0x50, 0xbf, 0xf9};
      uint8_t req[awdl::kAddbaResponseLength];
      const size_t len = awdl::build_addba_request(req, peer, station, peer, 7, 0, 64, 0, 42);
      CHECK(len == 33 && req[0] == 0xd0 && req[24] == 3 && req[25] == 0 && req[26] == 7,
            "ADDBA request: 33 bytes, category 3, action 0, token kept");
      awdl::AddbaRequest back{};
      CHECK(awdl::parse_addba_request(req, len, peer, &back), "ADDBA request round-trips");
      CHECK(back.token == 7 && back.tid == 0 && back.window == 64 && back.immediate && !back.amsdu &&
                back.ssn == 0 && std::memcmp(back.peer, station, 6) == 0 &&
                std::memcmp(back.bssid, peer, 6) == 0,
            "ADDBA request: token, tid, window, policy, sequence and addresses survive");
      /* Bit 0 of the parameter set is the A-MSDU bit; the station sets it. */
      req[27] = static_cast<uint8_t>(req[27] | 0x01);
      CHECK(awdl::parse_addba_request(req, len, peer, &back) && back.amsdu, "ADDBA request: A-MSDU bit");
      /* A frame addressed to someone else must not parse. */
      uint8_t other[6] = {0x02, 0, 0, 0, 0, 0x99};
      CHECK(!awdl::parse_addba_request(req, len, other, &back), "ADDBA request: foreign address refused");
    }
    {
      /* FCS (#24/#25): CRC-32 check value, then a frame with its FCS. */
      const uint8_t nine[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
      CHECK(awdl::crc32_ieee(nine, 9) == 0xCBF43926u, "CRC-32 check value");
      CHECK(awdl::crc32_ieee(nullptr, 0) == 0, "empty CRC-32");
      /* Independent IEEE CRC-32 vectors for unaligned input and every tail length. */
      alignas(8) uint8_t pattern[72];
      for (size_t i = 0; i < sizeof(pattern); ++i) pattern[i] = static_cast<uint8_t>(i * 37 + 11);
      constexpr uint32_t expected[] = {0xA454924Bu, 0x63AD523Bu, 0xE30FCC30u, 0xDF8C8A7Fu,
                                       0x040BC0EFu, 0xE5DEDFBDu, 0x2585660Fu, 0xD3FC1BEDu};
      bool tails_ok = true;
      for (size_t tail = 0; tail < 8; ++tail)
        tails_ok &= awdl::crc32_ieee(pattern + 1, 64 + tail) == expected[tail];
      CHECK(tails_ok, "CRC-32 with unaligned monitor frames and partial final words");
      std::vector<uint8_t> g = f;
      g.push_back(21); g.push_back(2); g.push_back(0); g.push_back(3); g.push_back(2); /* version TLV */
      const size_t bare = g.size();
      CHECK(awdl::strip_valid_fcs(g.data(), bare) == bare, "frame without FCS kept whole");
      const awdl::AwdlTlvFit fit = awdl::awdl_tlv_fit(g.data(), bare);
      CHECK(fit.left == 0 && fit.has_version, "TLVs fill the frame, version TLV found");
      const uint32_t fcs = awdl::crc32_ieee(g.data(), bare);
      for (int i = 0; i < 4; i++) g.push_back(static_cast<uint8_t>(fcs >> (8 * i)));
      CHECK(awdl::strip_valid_fcs(g.data(), g.size()) == bare, "valid FCS removed");
      CHECK(awdl::awdl_tlv_fit(g.data(), g.size()).left == 4, "FCS left on shows as 4 bytes after the TLVs");
      g.back() ^= 1;
      CHECK(awdl::strip_valid_fcs(g.data(), g.size()) == g.size(), "wrong FCS kept");
    }
    {
      /* #4: our DELBA as the session's sender, and when an idle session ends. */
      const uint8_t phone[6] = {2, 1, 1, 1, 1, 1}, pc[6] = {2, 2, 2, 2, 2, 2};
      const uint8_t bss[6] = {0x00, 0x25, 0x00, 0xff, 0x94, 0x73};
      uint8_t d[awdl::kDelbaLength];
      CHECK(awdl::build_delba(d, phone, pc, bss, 0, true, 7) == 30, "DELBA is 30 bytes");
      bool sender = false;
      uint8_t tid = 9;
      CHECK(awdl::parse_delba(d, sizeof(d), phone, &sender, &tid) && sender && tid == 0,
            "DELBA reads back as the sender's, TID 0");
      const be201::RxBaSnapshot rx{0x89, 0x89};
      CHECK(rx.needs_station() && rx.lost_tids(0x89) == 0, "restored RX agreements need no DELBA");
      CHECK(rx.lost_tids(0x09) == 0x80, "only the failed RX TID needs DELBA");
      CHECK(rx.lost_tids(0) == 0x89, "station restore failure loses every RX TID");
      const be201::RxBaSnapshot empty{};
      CHECK(!empty.needs_station() && !empty.lost_tids(0), "TX-only peer skips RX station restore");
      const be201::RxBaSnapshot missing{0x08};
      CHECK(!missing.needs_station() && missing.lost_tids(0) == 0x08,
            "missing reorder state falls back to DELBA without a station");
      be201::PendingRxDelba pending;
      struct Peer {
        bool used;
        uint8_t addr[6], valid;
      } peers[] = {{false, {2, 1, 1, 1, 1, 1}, 0}};
      unsigned emitted = 0;
      bool valid_frames = true;
      const auto receive = [&](const uint8_t *addr, uint8_t t) {
        awdl::build_delba(d, addr, pc, bss, t, false, 8);
        valid_frames &= !std::memcmp(d + 4, phone, 6) && d[26] == 0 && d[27] == (t << 4) &&
                        d[28] == 39 && d[29] == 0 &&
                        awdl::parse_delba(d, sizeof(d), phone, &sender, &tid) && !sender && tid == t;
        emitted += 1u << t;
      };
      pending.record(phone, 0);
      pending.drain(peers, receive);
      CHECK(!emitted, "Bz drop without RX sessions sends no DELBA");
      pending.record(peers[0].addr, 1);
      pending.record(phone, 0x41);
      peers[0].addr[5] = 2;
      pending.drain(peers, receive);
      pending.drain(peers, receive);
      CHECK(valid_frames && emitted == 0x41,
            "Bz slot reuse preserves recipient DELBA address, TIDs 0 and 6 once each, reason 39");
      peers[0] = {true, {2, 1, 1, 1, 1, 1}, 1};
      pending.record(phone, 0x41);
      emitted = 0;
      pending.drain(peers, receive);
      CHECK(emitted == 0x40, "Bz recipient DELBA skips a reopened TID");
      bool overflow_reported = true;
      for (unsigned i = 0; i <= pending.capacity; ++i) {
        uint8_t addr[6] = {2, 0, 0, 0, 0, static_cast<uint8_t>(i)};
        if (pending.record(addr, 1) != (i < pending.capacity)) overflow_reported = false;
      }
      unsigned notices = 0;
      pending.drain(peers, [&](const uint8_t *, uint8_t) { ++notices; });
      CHECK(overflow_reported && notices == pending.capacity, "Bz reports dropped RX DELBA when full");
      struct Queued {
        std::vector<uint8_t> frame;
        awdl::UnicastRetry tx{};
        int rx_ba_tid = -1;
        bool superseded = false, ends_ba = false, data = false, internal_mgmt = false, critical_delba = false;
        uint64_t queued_us = 0;
      };
      std::deque<Queued> queued(100); // Client management frames.
      for (unsigned i = 0; i < 100; ++i) {
        auto &done = queued.emplace_back();
        done.internal_mgmt = true;
        done.tx.abandon = true;
      }
      CHECK(be201::mgmt_room(queued), "client and finished management frames leave BA reserve free");
      for (unsigned i = 0; i < 63; ++i) queued.emplace_back().internal_mgmt = true;
      CHECK(be201::mgmt_room(queued), "one internal BA slot remains");
      queued.emplace_back().internal_mgmt = true;
      CHECK(!be201::mgmt_room(queued), "64 unfinished internal frames fill the BA reserve");
      queued.clear();
      awdl::AddbaRequest request{};
      std::memcpy(request.peer, phone, 6);
      request.tid = 6;
      uint8_t acceptance[awdl::kAddbaResponseLength];
      awdl::build_addba_response(acceptance, request, pc, 8, false, 0);
      be201::queue_rx_ba(queued, acceptance, sizeof(acceptance), 6);
      struct LegacyPeer { bool used; uint8_t addr[6]; uint8_t valid; };
      LegacyPeer legacy[2]{};
      CHECK(be201::closed_rx_ba_still_closed(legacy, phone, 6), "legacy eviction leaves a pending DELBA");
      legacy[1].used = true;
      std::memcpy(legacy[1].addr, phone, 6);
      legacy[1].valid = 1u << 6;
      if (be201::closed_rx_ba_still_closed(legacy, phone, 6))
        be201::cancel_rx_ba(queued, phone, 6);
      CHECK(!queued.front().superseded && queued.front().tx.ready(0) &&
            be201::closed_rx_ba_still_closed(legacy, phone, 5) &&
            be201::closed_rx_ba_still_closed(legacy, pc, 6),
            "legacy reopen in another slot filters only the stale peer/TID notice");
      queued.front().tx.slot = 7;
      be201::queue_rx_ba(queued, acceptance, sizeof(acceptance), 6);
      awdl::build_delba(d, pc, phone, bss, 6, false, 9);
      be201::queue_rx_ba(queued, d, sizeof(d), 6, true);
      awdl::build_delba(d, phone, pc, bss, 6, false, 10);
      be201::queue_rx_ba(queued, d, sizeof(d), 6, true);
      CHECK(!queued.front().ends_ba && queued.front().tx.ready(0) &&
            queued.size() == 3 && !queued[1].superseded &&
            queued[2].superseded && queued[2].tx.slot == 7 && !queued[2].tx.finished(),
            "Bz recipient DELBA replaces stale retries, keeps in-flight slots and leaves other peers alone");
      queued.clear();
      const auto respond = [&](uint16_t status) {
        awdl::build_addba_response(acceptance, request, pc, 11, false, status);
        be201::queue_rx_ba(queued, acceptance, sizeof(acceptance), request.tid);
      };
      request.token = 4;
      request.ssn = 4095;
      respond(0);
      queued.front().tx.slot = 5;
      request.ssn = 0;
      respond(awdl::kAddbaDeclined);
      CHECK(!std::memcmp(acceptance + 4, request.peer, 6) && !std::memcmp(d + 4, request.peer, 6) &&
            queued.front().superseded && queued.front().tx.slot == 5 && !queued.front().tx.abandon &&
            queued.back().frame[27] == awdl::kAddbaDeclined && queued.back().tx.ready(0),
            "same token with new SSN and failed replacement supersedes in-flight acceptance with decline");
      respond(0);
      CHECK(queued.size() == 2 && queued.back().tx.ready(0), "success supersedes a pending decline");
      be201::cancel_rx_ba(queued, request.peer, request.tid);
      respond(0);
      CHECK(queued.size() == 2 && queued.back().tx.ready(0) && queued.front().tx.slot == 5,
            "ADDBA DELBA ADDBA leaves only the newest acceptance eligible");
      be201::cancel_rx_ba(queued, request.peer, request.tid);
      CHECK(queued.size() == 1 && queued.back().superseded, "passive channel cancels stale retries without a reply");

      // A full ring never completes slot 5. Only the latest unsent reply survives.
      auto repeated = request;
      const auto repeat_response = [&] {
        awdl::build_addba_response(acceptance, repeated, pc, 11, false, 0);
        return be201::queue_rx_ba(queued, acceptance, sizeof(acceptance), repeated.tid);
      };
      bool bounded = true;
      for (unsigned i = 0; i < 5000; ++i) {
        ++repeated.token;
        bounded &= repeat_response();
        bounded &= queued.size() == 2 && queued.front().tx.slot == 5;
      }
      CHECK(bounded && queued.back().frame[26] == repeated.token, "5000 ADDBAs retain one reply and one live slot");
      queued.clear();
      queued.resize(4000);
      for (auto &f : queued) f.data = true;
      std::deque<be201::WaitFrame> backlog(200);
      unsigned bulk_wait = 200;
      be201::requeue_agg_wait(queued, backlog, bulk_wait, nullptr);
      CHECK(queued.size() == 4200 && be201::mgmt_room(queued) &&
            be201::queue_rx_ba(queued, d, sizeof(d), 6) && queued.size() == 4201 &&
            !queued.front().data && !std::memcmp(queued.front().frame.data(), d, sizeof(d)),
            "legacy queue merge leaves DELBA room at the front of 4200 data frames");
      repeated.peer[0] ^= 0x02; // Keep replies distinct from the DELBA.
      for (unsigned i = 1; i <= be201::kMgmtQueueReserve + 1; ++i) {
        repeated.peer[5] = static_cast<uint8_t>(i);
        bounded &= repeat_response() == (i < be201::kMgmtQueueReserve);
      }
      CHECK(bounded && queued.size() == 4200 + 64 && !be201::mgmt_room(queued),
            "internal management traffic remains bounded at 64 after a legacy merge");
      queued.clear();
      queued.resize(be201::kMgmtQueueReserve);
      for (auto &e : queued) e.internal_mgmt = true;
      CHECK(!be201::queue_rx_ba(queued, acceptance, sizeof(acceptance), 6) &&
            be201::queue_rx_ba(queued, d, sizeof(d), 6, true) &&
            be201::queue_rx_ba(queued, d, sizeof(d), 6, true) &&
            queued.size() == be201::kMgmtQueueReserve + 1 && queued.front().rx_ba_tid == 6 &&
            queued.front().frame == std::vector<uint8_t>(d, d + sizeof(d)),
            "full reserve rejects ADDBA replies but retains one critical recipient DELBA per peer/TID");
      awdl::build_delba(d, phone, pc, bss, 0, false, 10);
      request.tid = 0;
      awdl::build_addba_response(acceptance, request, pc, 11, false, awdl::kAddbaDeclined);
      queued.pop_front();
      CHECK(be201::queue_rx_ba(queued, d, sizeof(d), 0, true) &&
            !be201::queue_rx_ba(queued, acceptance, sizeof(acceptance), 0) &&
            queued.size() == be201::kMgmtQueueReserve + 1 && queued.front().critical_delba &&
            !queued.front().superseded && !queued.front().ends_ba &&
            queued.front().frame == std::vector<uint8_t>(d, d + sizeof(d)),
            "failed decline preserves the unsent recipient DELBA");
      be201::cancel_non_critical_rx_ba(queued, phone, 0);
      CHECK(queued.front().critical_delba && !queued.front().superseded,
            "response cancellation preserves queued critical DELBA");
      queued.front().tx.slot = 2;
      be201::cancel_non_critical_rx_ba(queued, phone, 0);
      CHECK(queued.front().critical_delba && !queued.front().superseded && queued.front().tx.slot == 2,
            "response cancellation preserves in-flight critical DELBA");
      queued.pop_front();
      queued.pop_back();
      awdl::build_addba_response(acceptance, request, pc, 12, false, 0);
      CHECK(be201::queue_rx_ba(queued, acceptance, sizeof(acceptance), 0), "old acceptance fills last slot");
      CHECK(be201::rx_ba_admit_room(queued) && !be201::rx_ba_response_room(queued, request.peer, 1) &&
            !be201::rx_ba_response_room(queued, pc, 0) && be201::rx_ba_response_room(queued, request.peer, 0),
            "full normal reserve requires an unsent response for the same peer and TID");
      queued.back().tx.slot = 3;
      CHECK(!be201::rx_ba_response_room(queued, request.peer, 0) && !queued.back().superseded,
            "preflight leaves an in-flight acceptance intact when no response fits");
      // Direct callers still cancel stale retries defensively if enqueue fails.
      {
        auto full = queued;
        auto renegotiated = request;
        ++renegotiated.ssn;
        struct { uint8_t valid = 1; uint32_t rx_ba_gen = 1; } session;
        if (!be201::rx_ba_params_match(request.token, request.ssn, request.window,
                                       renegotiated.token, renegotiated.ssn, renegotiated.window))
          be201::close_rx_ba_tid(session, request.tid); // REMOVE succeeded, ADD failed.
        awdl::build_addba_response(acceptance, renegotiated, pc, 13, false, awdl::kAddbaDeclined);
        CHECK(!session.valid && !be201::queue_rx_ba(full, acceptance, sizeof(acceptance), request.tid) &&
              full.size() == 64 && full.back().frame[27] == 0 && full.back().tx.slot == 3 &&
              full.back().superseded, "unqueued decline after failed ADD prevents old success retry on TX failure");
      }
      auto replacement = request;
      ++replacement.token;
      awdl::build_addba_response(acceptance, replacement, pc, 13, false, 0);
      CHECK(!be201::queue_rx_ba(queued, acceptance, sizeof(acceptance), 0),
            "full management queue cannot replace in-flight acceptance");
      CHECK(queued.size() == 64 && queued.back().tx.slot == 3 && queued.back().superseded,
            "new firmware session prevents retry of obsolete acceptance even without room for its reply");
      queued.back().tx.slot = -1;
      be201::cancel_non_critical_rx_ba(queued, request.peer, 0);
      CHECK(queued.size() == 63, "obsolete unsent acceptance is erased");
      request.tid = 6;
      queued.clear();
      {
        // --tx-window 1. B replaces its reply before every free slot, including
        // the tick when A's failed DELBA becomes eligible for retransmission.
        auto b = request;
        b.peer[1] ^= 1;
        // Normal replies also retain FIFO position through retry backoff.
        queued.emplace_back().data = true;
        awdl::build_addba_response(acceptance, request, pc, 1, false, 0);
        CHECK(be201::queue_rx_ba(queued, acceptance, sizeof(acceptance), request.tid), "queue normal A reply");
        unsigned sent_normal = 0;
        for (unsigned tick = 1; tick <= 4; ++tick) {
          awdl::build_addba_response(acceptance, b, pc, tick, false, 0);
          CHECK(be201::queue_rx_ba(queued, acceptance, sizeof(acceptance), b.tid), "queue normal B reply");
          for (auto &f : queued) {
            if (!f.tx.ready(tick)) continue;
            if (be201::matches_rx_ba(f, phone, request.tid) && ++sent_normal == 1) f.tx.next_us = 3;
            else f.tx.acked = true;
            break; // --tx-window 1
          }
          be201::retire_finished(queued);
          CHECK(sent_normal == (tick < 3 ? 1u : 2u) && !queued.empty() && queued.back().data,
                "normal A wins first and retry slots ahead of continuous B replies and client data");
        }
        queued.clear();
        be201::RecipientDelbas retry;
        CHECK(be201::queue_rx_ba(queued, d, sizeof(d), 0, true), "queue A's critical DELBA");
        unsigned sent_a = 0;
        for (unsigned tick = 1; tick <= 4; ++tick) {
          awdl::build_addba_response(acceptance, b, pc, tick, false, 0);
          CHECK(be201::queue_rx_ba(queued, acceptance, sizeof(acceptance), b.tid), "new B reply each tick");
          for (auto &f : queued) {
            if (!f.tx.ready(tick)) continue;
            ++f.tx.attempts;
            if (be201::matches_rx_ba(f, phone, 0) && ++sent_a == 1) f.tx.next_us = 3;
            else f.tx.acked = true;
            break;
          }
          be201::retire_finished(queued);
          CHECK(sent_a == (tick < 3 ? 1u : 2u) && retry.defer_addba(queued, phone, 0) == (tick < 3),
                "A wins first slot and first retry slot despite continuous B responses");
        }
        queued.clear();
      }
      for (size_t i = 0; i < be201::kCriticalDelbaLimit; ++i) {
        if (i == 56) {
          auto batch = queued;
          unsigned admitted = 0;
          for (uint8_t victim : {80, 81}) {
            if (!be201::rx_ba_admit_room(batch)) continue;
            ++admitted;
            const uint8_t addr[6] = {2, 0, 0, 0, 0, victim};
            pending.record(addr, 0x1f);
            pending.drain(peers, [&](const uint8_t *peer, uint8_t t) {
              uint8_t delba[awdl::kDelbaLength];
              awdl::build_delba(delba, peer, pc, bss, t, false, 14);
              CHECK(be201::queue_rx_ba(batch, delba, sizeof(delba), t, true), "queue each eviction DELBA");
            });
          }
          CHECK(admitted == 1 && batch.size() == 61, "first five-TID eviction blocks second ADDBA in same batch");
          bool latched = false;
          CHECK(!be201::setup_queue_ready(batch, phone, latched) && latched,
                "TX setup waits for DELBA capacity and retains the request");
          batch.resize(56);
          CHECK(!be201::setup_queue_ready(batch, phone, latched), "eight slots cover eviction alone");
          batch.resize(33);
          CHECK(!be201::setup_queue_ready(batch, phone, latched), "31 slots cannot cover a full peer switch");
          batch.resize(32);
          CHECK(be201::setup_queue_ready(batch, phone, latched), "32 slots cover eviction and all TLC retirements");
          struct SwitchPeer {
            bool used = true, tlc_active = true;
            uint8_t addr[6] = {2}, valid = 0xff;
            unsigned last_us = 0;
          } pool[4];
          for (unsigned j = 0; j < 4; ++j) {
            pool[j].addr[5] = static_cast<uint8_t>(90 + j);
            pool[j].last_us = j;
          }
          const int keep = be201::eviction_slot(pool, false, 1);
          CHECK(keep == 0 && pending.record(pool[0].addr, pool[0].valid), "evict oldest RX peer");
          pool[0].addr[5] = 100;
          pool[0].valid = 0;
          pool[0].tlc_active = false;
          unsigned stale[4]{};
          const unsigned count = be201::tlc_slots_to_retire(pool, keep, stale, 4);
          CHECK(count == 3, "all other TLC stations retire in one setup");
          for (unsigned j = 0; j < count; ++j) {
            auto &p = pool[stale[j]];
            const be201::RxBaSnapshot saved{p.valid, p.valid};
            p.valid = 0; // All BAID restores failed.
            CHECK(pending.record(p.addr, saved.lost_tids(p.valid)), "record stale TLC losses");
          }
          pending.drain(pool, [&](const uint8_t *peer, uint8_t t) {
            uint8_t delba[awdl::kDelbaLength];
            awdl::build_delba(delba, peer, pc, bss, t, false, 15);
            CHECK(be201::queue_rx_ba(batch, delba, sizeof(delba), t, true), "queue full switch DELBA");
          });
          CHECK(batch.size() == be201::kCriticalDelbaLimit, "all 32 switch notices fit without loss");
        }
        CHECK(be201::rx_ba_admit_room(queued) == (i <= be201::kCriticalDelbaLimit - 8),
              "new station needs eight free recipient DELBA slots");
        d[9] = static_cast<uint8_t>(i);
        CHECK(be201::queue_rx_ba(queued, d, sizeof(d), 0, true), "fill critical reserve");
      }
      CHECK(be201::mgmt_room(queued) && be201::queue_rx_ba(queued, d, sizeof(d), 0, true),
            "full critical reserve allows unsent replacement and leaves normal slots free");
      CHECK(queued.front().frame[9] == 0 && queued.back().frame[9] == be201::kCriticalDelbaLimit - 1,
            "critical DELBAs stay FIFO");
      queued.back().tx.slot = 1;
      CHECK(!be201::queue_rx_ba(queued, d, sizeof(d), 0, true) && !queued.back().superseded &&
            queued.size() == be201::kCriticalDelbaLimit, "in-flight DELBA still counts against hard limit");
      for (int slot : {-1, 3}) {
        auto full = queued;
        be201::RecipientDelbas retry;
        awdl::build_addba_response(acceptance, request, pc, 16, false, 0);
        CHECK(be201::queue_rx_ba(full, acceptance, sizeof(acceptance), 6), "accept before TLC stall");
        full.back().tx.slot = slot;
        const auto send = [&](const uint8_t *addr, uint8_t t) {
          uint8_t frame[awdl::kDelbaLength];
          awdl::build_delba(frame, addr, pc, bss, t, false, 17);
          return be201::queue_rx_ba(full, frame, sizeof(frame), t, true);
        };
        const be201::RxBaSnapshot stalled{0x41, 0x41};
        peers[0].valid = 1; // Stall recovery restored TID 0 only.
        CHECK(pending.record(phone, stalled.lost_tids(peers[0].valid)), "record failed TLC restore");
        pending.drain(peers, [&](const uint8_t *addr, uint8_t t) { retry.submit(full, addr, t, send); });
        CHECK(full.size() == queued.size() + (slot >= 0) &&
              (slot < 0 || (full.back().superseded && full.back().tx.slot == slot)),
              "saturated critical queue cancels stale ADDBA success immediately");
        retry.submit(full, phone, 6, send);
        retry.flush(send);
        CHECK(retry.defer_addba(full, phone, 6), "defer renegotiation while teardown is pending");
        full.pop_front();
        retry.flush(send);
        constexpr auto last = be201::kCriticalDelbaLimit - 1;
        CHECK(full[last].critical_delba && be201::matches_rx_ba(full[last], phone, 6) &&
              retry.defer_addba(full, phone, 6), "first free slot delivers the failed TID teardown");
        full[last].tx.slot = 4;
        CHECK(retry.defer_addba(full, phone, 6), "in-flight DELBA still gates renegotiation");
        full.erase(full.begin() + last);
        CHECK(!retry.defer_addba(full, phone, 6) && be201::queue_rx_ba(full, acceptance, sizeof(acceptance), 6),
              "renegotiate after teardown completion");
        retry.flush(send);
        CHECK(!retry.defer_addba(full, phone, 6) && !full.back().critical_delba && !full.back().superseded &&
              be201::matches_rx_ba(full.back(), phone, 6), "no duplicate teardown clobbers the new session");
      }
      be201::BaRxEventQueue<awdl::AddbaRequest> events;
      decltype(events)::Event ev{};
      events.push_addba(request);
      events.push_delba(request.peer, 6);
      ++request.token;
      events.push_addba(request);
      CHECK(events.pop(ev) && !ev.is_delba && ev.addba.token == 4 &&
            events.pop(ev) && ev.is_delba && ev.delba_tid == 6 && !std::memcmp(ev.delba_peer, phone, 6) &&
            events.pop(ev) && !ev.is_delba && ev.addba.token == 5 && !events.pop(ev),
            "mixed BA events preserve arrival order");
      static_assert(events.kMaxAddba + 4 == pending.capacity);
      bool accepted = true;
      for (uint8_t i = 0; i < 4; ++i) {
        uint8_t mac[6] = {2, 0, 0, 0, 0, i};
        accepted &= pending.record(mac, 1);
      }
      for (uint8_t i = 4; i < 20; ++i) {
        request.peer[5] = i;
        accepted &= events.push_addba(request);
      }
      accepted &= !events.push_addba(request);
      for (uint8_t i = 0; i < 16; ++i) accepted &= events.push_delba(phone, i % 8);
      CHECK(accepted && !events.push_delba(phone, 0) && events.size() == 32,
            "full ADDBA budget still admits 16 DELBAs across ring wrap");
      for (uint8_t i = 4; i < 20; ++i) {
        accepted &= events.pop(ev) && !ev.is_delba && ev.addba.peer[5] == i;
        accepted &= pending.record(ev.addba.peer, 1);
      }
      notices = 0;
      pending.drain(peers, [&](const uint8_t *, uint8_t) { ++notices; });
      CHECK(accepted && notices == 20 && events.push_addba(request) && !events.push_delba(phone, 0),
            "four existing stations plus worst-case ADDBA eviction fit all 20 teardown notices");
      for (uint8_t i = 0; i < 16; ++i)
        accepted &= events.pop(ev) && ev.is_delba && ev.delba_tid == i % 8;
      CHECK(accepted && events.size() == 1 && events.push_delba(phone, 0), "pop restores only the matching budget");
      events.clear();
      CHECK(events.empty() && !events.pop(ev) && events.push_delba(phone, 2) && events.push_addba(request),
            "listener reset clears BA event queue and both budgets");
      CHECK(!awdl::ba_tx_session_idle(true, 0, 0, 1000000, 500000, 9000000), "BA session kept during a bulk send");
      CHECK(!awdl::ba_tx_session_idle(false, 3, 0, 1000000, 500000, 9000000), "BA session kept while frames wait");
      CHECK(!awdl::ba_tx_session_idle(false, 0, 1, 1000000, 500000, 9000000), "BA session kept while frames are queued");
      CHECK(!awdl::ba_tx_session_idle(false, 0, 0, 1000000, 500000, 2000000), "BA session kept 1 s after the last A-MPDU");
      CHECK(!awdl::ba_tx_session_idle(false, 0, 0, 1000000, 500000, 3400000), "BA session kept 2.4 s after the last A-MPDU");
      CHECK(awdl::ba_tx_session_idle(false, 0, 0, 1000000, 500000, 3600000), "BA session ended 2.6 s after the last A-MPDU");
      CHECK(awdl::ba_tx_session_idle(false, 0, 0, 0, 500000, 3100000), "BA session with no A-MPDU ends 2.6 s after agreeing");
      /* BE211 keeps the session through a back-to-back send; other cards do not. */
      CHECK(!awdl::ba_tx_session_idle(false, 0, 0, 1000000, 500000, 4900000, awdl::kBzBaTxIdleEndUS),
            "BE211 keeps BA through a 3.9 s gap between sends");
      CHECK(!awdl::ba_tx_session_idle(false, 0, 0, 1000000, 500000, 7000000, awdl::kBzBaTxIdleEndUS),
            "BE211 keeps BA 6 s after the last A-MPDU");
      CHECK(awdl::ba_tx_session_idle(false, 0, 0, 1000000, 500000, 9200000, awdl::kBzBaTxIdleEndUS),
            "BE211 ends BA 8.2 s after the last A-MPDU");
      /* BE200 keeps the session; each send on it must get a Block Ack. */
      CHECK(awdl::ba_tx_backoff_us(false) == awdl::kBaTxFailBackoffUS, "BA backoff: a minute without a station");
      CHECK(awdl::ba_tx_backoff_us(true) == 10000000, "BA backoff: 10 s when a station shares the radio");
      {
        /* The window the A-MPDU queue is held for (#744), at the BE200's 4.5 s / 0.5 s. */
        sta_yield::Controller y;
        y.max_pause_us = 4500000;
        y.visit_us = y.min_back_us = 500000;
        y.idle_us = 1500000;
        uint64_t t = 1000000, n = 0;
        while (y.tick(t, n += 50, true) != sta_yield::Action::Pause) t += 100000;
        CHECK(!y.visiting(t), "BE200 A-MPDUs flow during the AWDL burst");
        while (y.tick(t, n += 50, true) != sta_yield::Action::Resume) t += 100000;
        CHECK(y.visiting(t) && y.visiting(t + 499999), "BE200 A-MPDUs are held for the whole visit");
        CHECK(!y.visiting(t + 500000), "BE200 A-MPDUs resume when the visit ends");
      }
      CHECK(awdl::ba_tx_kept_send_check(10, 0) == awdl::KeptSendCheck::Wait, "kept BA: waits for the first acks");
      CHECK(awdl::ba_tx_kept_send_check(255, 0) == awdl::KeptSendCheck::Wait, "kept BA: 255 frames unacked still waits");
      CHECK(awdl::ba_tx_kept_send_check(256, 0) == awdl::KeptSendCheck::Stalled, "kept BA: 256 frames unacked ends it");
      CHECK(awdl::ba_tx_kept_send_check(300, 1) == awdl::KeptSendCheck::Acked, "kept BA: one ack clears the send");
    }
    {
      /* --coex-plan (ForbiddenItlwm PR #30). */
      using namespace awdl_plan;
      uint8_t away[16];
      CHECK(!plan_entries(true, 44, 80, 44, false, InfraClass::Idle, away), "plan: station on the AWDL channel, no router entries");
      CHECK(!plan_entries(true, 6, 20, 149, false, InfraClass::Idle, away), "plan: 2.4 GHz station keeps none");
      CHECK(!plan_entries(false, 40, 80, 149, false, InfraClass::Idle, away), "plan: no station, none");
      CHECK(plan_entries(true, 44, 160, 44, false, InfraClass::Idle, away), "plan: 160 MHz station over the AWDL channel");
      CHECK(plan_entries(true, 40, 80, 149, false, InfraClass::Idle, away) && away[6] && away[7] && away[14] &&
                away[15] && !away[0] && !away[13], "plan: AWDL idle: entries 6, 7, 14, 15");
      CHECK(plan_entries(true, 40, 80, 149, true, InfraClass::Idle, away) && away[15] && !away[6],
            "plan: AWDL data, router idle: entry 15 only");
      CHECK(plan_entries(true, 100, 80, 149, true, InfraClass::Data, away) && away[4] && away[12] && !away[11],
            "plan: router on a radar channel allowed; router data: 4, 5, 12-15");
      CHECK(plan_entries(true, 40, 80, 149, true, InfraClass::Streaming, away) && away[11],
            "plan: router streaming adds entry 11");
      InfraMeter m;
      m.note(1000000, 0, 0);
      CHECK(m.note(2000000, 200, 200 * 300) && m.cls == InfraClass::Data, "plan: 200 small packets/s is data");
      CHECK(m.note(3000000, 260, 200 * 300 + 60 * 1500) && m.cls == InfraClass::Streaming, "plan: big packets are streaming");
      CHECK(!m.note(3500000, 999, 0), "plan: sampled once a second");
      /* A frame of ours: TLV 4 (33 bytes, AW counter 0x0123 at 29, then a
       * 16-entry op-class sequence) and TLV 18 (the same sequence). */
      std::vector<uint8_t> g(40, 0);
      g[0] = 0xd0; g[24] = 0x7f; g[25] = 0x00; g[26] = 0x17; g[27] = 0xf2; g[28] = 0x08;
      std::vector<uint8_t> cs = {15, 3, 0, 3, 0xff, 0xff};
      for (int k = 0; k < 16; k++) { cs.push_back(149); cs.push_back(124); }
      std::vector<uint8_t> t4(33, 0);
      t4[29] = 0x23; t4[30] = 0x01;
      t4.insert(t4.end(), cs.begin(), cs.end());
      t4.push_back(0); t4.push_back(0);
      g.push_back(4); g.push_back(uint8_t(t4.size())); g.push_back(0);
      g.insert(g.end(), t4.begin(), t4.end());
      const size_t t18 = g.size();
      g.push_back(18); g.push_back(uint8_t(cs.size() + 3)); g.push_back(0);
      g.insert(g.end(), cs.begin(), cs.end());
      g.push_back(0); g.push_back(0); g.push_back(0);
      CHECK(frame_aw_counter(g.data(), g.size()) == 0x0123, "plan: AW counter read from TLV 4");
      CHECK(in_step(0x0123, 0x0123 / 4) && in_step(0x0123, 0x0123 / 4 + 1) && !in_step(0x0123, 0x0123 / 4 + 3),
            "plan: in step within one extended AW");
      plan_entries(true, 40, 80, 149, false, InfraClass::Idle, away);
      CHECK(rewrite_frame(g.data(), g.size(), away, 40), "plan: frame rewritten");
      const uint8_t *e18 = g.data() + t18 + 3 + 6;
      CHECK(e18[2 * 6] == 40 && e18[2 * 6 + 1] == 115 && e18[2 * 15] == 40 && e18[0] == 149 && e18[2 * 13] == 149,
            "plan: TLV 18 names channel 40 (class 115) in 6/15, 149 elsewhere");
      const uint8_t *e4 = g.data() + 40 + 3 + 33 + 6;
      CHECK(e4[2 * 7] == 40 && e4[2 * 8] == 149, "plan: TLV 4's sequence rewritten the same way");
      CHECK(awdl::awdl_tlv_fit(g.data(), g.size()).left == 0, "plan: rewritten frame keeps its TLV layout");
    }
    uint8_t seq[16];
    CHECK(awdl::peer_sequence(f.data(), f.size(), seq), "channel sequence parsed");
    CHECK(awdl::peer_channel(seq) == 44, "iPhone in Japan: peer 5 GHz channel is 44");
    char c[3];
    CHECK(awdl::peer_country(f.data(), f.size(), c) && std::string(c) == "JP", "peer country JP");
    awdl::PeerCountry pc;
    bool changed = false;
    for (int k = 0; k < 5; k++) changed |= pc.note(c);
    CHECK(changed && std::string(pc.confirmed) == "JP", "country confirmed after 5 frames");
    uint8_t s149[16] = {149, 149, 149, 0, 0, 0, 0, 0, 6, 149, 149, 149, 0, 0, 0, 0};
    CHECK(awdl::peer_channel(s149) == 149, "sequence naming 149 gives 149");
    uint8_t wifi44[16] = {149, 149, 0, 0, 0, 0, 44, 44, 149, 149, 0, 0, 0, 0, 44, 44};
    CHECK(awdl::peer_channel(wifi44) == 149, "44 only in Wi-Fi slots, 149 named: 149");
    uint8_t mostly149[16] = {44, 0, 149, 0, 0, 149, 0, 0, 6, 0, 149, 0, 0, 149, 0, 0};
    CHECK(awdl::peer_channel(mostly149) == 149, "mixed 44/149 sequence picks 149 when 149 has more AWDL slots (#590)");
    uint8_t wifi149[16] = {149, 149, 149, 0, 0, 0, 149, 149, 6, 149, 149, 0, 0, 0, 149, 149};
    CHECK(awdl::peer_channel(wifi149) == 149, "149 shared by AWDL and Wi-Fi slots still resolves to 149 (#590)");
    uint8_t tied[16] = {44, 149, 0, 0, 0, 0, 0, 0, 44, 149, 0, 0, 0, 0, 0, 0};
    CHECK(awdl::peer_channel(tied) == 44, "equal non-Wi-Fi slot counts keep 44 as tie-breaker");

    /* ADDBA request -> response round trip. */
    const uint8_t own[6] = {0x02, 1, 2, 3, 4, 5}, peer[6] = {0x66, 0x71, 0xa5, 0xbe, 0xeb, 0xb3};
    uint8_t req[33] = {};
    req[0] = 0xd0;
    std::memcpy(req + 4, own, 6);
    std::memcpy(req + 10, peer, 6);
    req[24] = 3; req[25] = 0; req[26] = 7;
    const uint16_t params = uint16_t(2 | (5 << 2) | (64 << 6));
    req[27] = uint8_t(params & 0xff); req[28] = uint8_t(params >> 8);
    req[31] = uint8_t((123 << 4) & 0xff); req[32] = uint8_t(123 >> 4);
    awdl::AddbaRequest r;
    CHECK(awdl::parse_addba_request(req, sizeof(req), own, &r) && r.tid == 5 && r.window == 64 &&
              r.ssn == 123 && r.token == 7 && r.immediate,
          "ADDBA request parsed (tid 5, window 64, ssn 123)");
    uint8_t ans[33];
    awdl::build_addba_response(ans, r, own, 9);
    CHECK(ans[25] == 1 && ans[26] == 7 && std::memcmp(ans + 4, peer, 6) == 0 &&
              (((ans[29] | ans[30] << 8) >> 2) & 15) == 5,
          "ADDBA response built for the same token and tid");

    /* Promiscuous policy + RX BA idle teardown (ForbiddenItlwm PR #57). */
    CHECK(awdl::want_promiscuous(false, false, false), "promiscuous stays on during idle discovery");
    CHECK(!awdl::want_promiscuous(false, false, true),
          "opening an RX BA session turns promiscuous off immediately without waiting for traffic");
    CHECK(!awdl::want_promiscuous(false, true, false), "agreed TX BA keeps promiscuous off");
    CHECK(!awdl::want_promiscuous(false, false, false, true), "active peer BA station keeps promiscuous off");
    CHECK(awdl::want_promiscuous(true, false, true), "asking for TX BA keeps promiscuous on for ADDBA response (#4)");
    CHECK(!awdl::want_promiscuous(false, false, false, false, true) &&
              !awdl::want_promiscuous(true, false, false, false, true),
          "same-channel Wi-Fi station keeps continuous listener IN_PROMISC off (iface108)");
    CHECK(radio::can_share_station_binding(true, true, 149, 149, radio::kChannelActiveFlag) &&
              radio::can_share_station_binding(true, true, 6, 6, 0) &&
              !radio::can_share_station_binding(true, true, 44, 44, 0) &&
              !radio::can_share_station_binding(true, true, 149, 36, radio::kChannelActiveFlag) &&
              !radio::can_share_station_binding(false, true, 149, 149, radio::kChannelActiveFlag) &&
              !radio::can_share_station_binding(true, false, 149, 149, radio::kChannelActiveFlag),
          "station shares listener binding only on the same active channel");
    {
      awdl::SameChannelProbe probe;
      CHECK(!probe.active(true, true, 1, 1, 1000), "same-channel probe waits for the first ask before opening");
      CHECK(!probe.active(true, true, 1, 2, 50000, true),
            "same-channel probe defers opening while peer schedule marks peer away");
      CHECK(probe.active(true, true, 1, 2, 100000, false) && probe.active(true, true, 1, 3, 250000, false),
            "same-channel probe opens one <= 250 ms receive window once peer is on-channel at ask #2");
      CHECK(!probe.active(true, true, 1, 3, 260000, true),
            "same-channel probe yields while peer transitions off-channel");
      CHECK(!probe.active(true, true, 1, 4, 100000 + awdl::SameChannelProbe::kWindowUS) &&
                !probe.active(true, true, 1, 5, 500000),
            "same-channel probe closes after 250 ms and stays closed across remaining asks in the bucket");
      CHECK(probe.active(true, true, 1, 2 + awdl::SameChannelProbe::kRetryAsks, 700000),
            "same-channel probe reopens a fresh <= 250 ms window on the next retry bucket (e.g. 2.4 GHz ch 6)");
      CHECK(probe.active(true, true, 2, 2, 1000000), "same-channel probe allows a new window for a new dialog token");
      CHECK(!probe.active(true, false, 2, 2, 1010000), "same-channel probe closes immediately once asking ends");
    }
    CHECK(!awdl::ba_rx_session_idle(1000000, 0, 60000000), "RX BA session stays open across a 59 s pause");
    CHECK(awdl::ba_rx_session_idle(1000000, 0, 61000000), "RX BA session with no data expires after 60 s");
    CHECK(!awdl::ba_rx_session_idle(1000000, 50000000, 109000000), "recent RX unicast data extends RX BA session");
    CHECK(awdl::ba_rx_session_idle(1000000, 50000000, 110000000), "RX BA session expires 60 s after last RX data");
    CHECK(awdl::ba_rx_idle_retire_applicable(false, 1000000, 0, 61000000),
          "60 s idle RX BA retirement runs on single-peer path");
    CHECK(!awdl::ba_rx_idle_retire_applicable(true, 1000000, 0, 61000000),
          "60 s idle RX BA retirement skipped on MLD multi-peer path");

    /* Two Apple devices and one firmware Block Ack station (#377). */
    const uint8_t ba_a[6] = {2, 0, 0, 0, 0, 1}, ba_b[6] = {2, 0, 0, 0, 0, 2};
    awdl::BaRxOwner ba_own;
    CHECK(!ba_own.keeps_out(ba_b, 1000000), "no RX BA owner: any peer may open a session");
    ba_own.opened(ba_a);
    CHECK(!ba_own.keeps_out(ba_b, 1000000), "an idle RX BA owner gives way to another peer");
    for (unsigned k = 0; k < awdl::BaRxOwner::kBulkFrames - 1; k++) ba_own.data(ba_a, 2000000 + k);
    CHECK(!ba_own.keeps_out(ba_b, 2100000), "a few frames (Discover, Ask) do not hold the RX BA station");
    ba_own.data(ba_a, 2100000);
    CHECK(ba_own.keeps_out(ba_b, 2100001), "an upload holds the RX BA station against another peer");
    CHECK(!ba_own.keeps_out(ba_a, 2100001), "the uploading peer may renew its own session");
    for (unsigned k = 0; k < 200; k++) ba_own.data(ba_b, 4000000 + k);
    CHECK(ba_own.keeps_out(ba_b, 2100000 + awdl::BaRxOwner::kHoldUS - 1), "the hold lasts over a short pause");
    CHECK(!ba_own.keeps_out(ba_b, 2100000 + awdl::BaRxOwner::kHoldUS), "another peer's data does not extend the hold");
    ba_own.data(ba_a, 9000000);
    CHECK(!ba_own.keeps_out(ba_b, 9000001), "one late frame does not hold the station again");
    ba_own.opened(ba_b);
    CHECK(!ba_own.keeps_out(ba_a, 9000002), "a new owner starts without a hold");

    awdl::RateLadder rl;
    for (int k = 0; k < 16; k++) rl.note(true, false);
    CHECK(rl.step == 1, "16 clean frames step the rate up");
    for (int k = 0; k < 16; k++) rl.note(k % 3 != 0, false);
    CHECK(rl.step == 0, "a third lost steps it back down");
    for (int k = 0; k < 16 * 8; k++) rl.note(true, false);
    CHECK(rl.step == 3, "20 MHz tops out at HT MCS 7");
    for (int k = 0; k < 16 * 8; k++) rl.note(true, true);
    CHECK(rl.step == 6, "80 MHz reaches VHT 2x2 MCS 8");
    for (int k = 0; k < 4; k++) rl.note(false, true);
    CHECK(rl.step == 5, "4 consecutive failures step down immediately (#91)");
    rl.note_give_up();
    CHECK(rl.step == 3, "abandoned unicast frame steps down by 2 (#91)");
    {
      /* One stream (BE211): 1 frame in 16 lost sits between the 5% climb and
       * the 20% drop rules, so the ladder stood still at legacy 48 Mbps. */
      awdl::RateLadder slow;
      slow.step = 4;
      for (int k = 0; k < 30; k++) slow.note(k % 16 != 0, true);
      CHECK(slow.step == 4 && slow.ups == 0, "1 in 16 lost, 5% rule: VHT MCS 4 does not climb");
      awdl::RateLadder fast;
      fast.step = 4;
      for (int k = 0; k < 30; k++) fast.note_with_limit(k % 16 != 0, 7u, 10u);
      CHECK(fast.step == 5 && fast.ups == 1, "1 in 16 lost, 10% rule: VHT MCS 4 climbs once");
    }
    CHECK(awdl::rssi_initial_rate_step(-42, true, 1) == 5, "strong 80 MHz RSSI (>=-46 dBm) seeds VHT80 MCS 7");
    CHECK(awdl::rssi_initial_rate_step(-52, true, 1) == 4, "good 80 MHz RSSI (>=-54 dBm) seeds VHT80 MCS 4");
    CHECK(awdl::rssi_initial_rate_step(-58, true, 1) == 1, "moderate/weak RSSI keeps conservative base step");
    CHECK(awdl::rssi_initial_rate_step(-40, false, 1) == 1, "20/40 MHz keeps conservative base step");
    CHECK(awdl::retry_rate_step(6, 0) == 6 && awdl::retry_rate_step(6, 1) == 4 && awdl::retry_rate_step(6, 2) == 0,
          "retries fall back two steps then Legacy 24 (#91)");

    awdl::BaTxBulk bulk;
    bulk.note(1000000, 0, false);
    CHECK(!bulk.note(1005000, 5, false) && !bulk.bulk, "BaTxBulk waits for 6 payload frames");
    CHECK(bulk.note(1006000, 6, false) && bulk.bulk, "BaTxBulk triggers immediately at 6+ payload frames");
    for (int k = 1; k <= 3; k++) CHECK(!bulk.note(1006000 + uint64_t(k) * 250000, 6, false) && bulk.bulk, "BaTxBulk holds across brief quiet");
    CHECK(bulk.note(2006000, 6, false) && !bulk.bulk, "BaTxBulk exits after 4 quiet windows (1 s)");
  }

  /* WPA2 crypto against published vectors. */
  {
    const auto hex_eq = [](const uint8_t *p, const char *hex) {
      for (size_t i = 0; hex[2 * i]; i++) {
        unsigned v;
        std::sscanf(hex + 2 * i, "%2x", &v);
        if (p[i] != v) return false;
      }
      return true;
    };
    uint8_t pmk[32];
    CHECK(crypto::pmk_from_passphrase("password", "IEEE", pmk) &&
              hex_eq(pmk, "f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e"),
          "PBKDF2 PMK matches IEEE 802.11i H.4 (\"password\"/\"IEEE\")");
    uint8_t key20[20];
    std::memset(key20, 0x0b, 20);
    uint8_t prf[64];
    const char *hi = "Hi There";
    CHECK(crypto::prf_sha1(key20, 20, "prefix", reinterpret_cast<const uint8_t *>(hi), 8, prf, 64) &&
              hex_eq(prf, "bcd4c650b30b9684951829e0d75f9d54b862175ed9f00606e17d8da35402ffee"
                          "75df78c3d31e0f889f012120c0862beb67753e7439ae242edb8373698356cf5a"),
          "PRF-512 matches IEEE 802.11i H.3 test 1");
    uint8_t kek[16], plain[16];
    for (int i = 0; i < 16; i++) {
      kek[i] = static_cast<uint8_t>(i);
      plain[i] = static_cast<uint8_t>(0x11 * i);
    }
    std::vector<uint8_t> wrapped, back;
    CHECK(crypto::aes_wrap(kek, 16, plain, 16, wrapped) &&
              hex_eq(wrapped.data(), "1fa68b0a8112b447aef34bd8fb5a7b829d3e862371d2cfe5"),
          "AES key wrap matches RFC 3394 4.1");
    CHECK(crypto::aes_unwrap(kek, 16, wrapped.data(), wrapped.size(), back) && back.size() == 16 &&
              std::memcmp(back.data(), plain, 16) == 0,
          "AES key unwrap round-trips");
    wrapped[3] ^= 1;
    CHECK(!crypto::aes_unwrap(kek, 16, wrapped.data(), wrapped.size(), back),
          "AES key unwrap rejects a corrupted key");

    /* WPA3: AES-CMAC (RFC 4493), P-256, SAE (IEEE 802.11-2020 J.10, as hostap's sae_tests), OWE. */
    auto unhex = [](const char *h, uint8_t *out) {
      for (size_t i = 0; h[2 * i]; i++) {
        unsigned b;
        std::sscanf(h + 2 * i, "%2x", &b);
        out[i] = static_cast<uint8_t>(b);
      }
    };
    uint8_t ck[16], cm[64], tag[16];
    unhex("2b7e151628aed2a6abf7158809cf4f3c", ck);
    unhex("6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51"
          "30c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710", cm);
    CHECK(wpa3::aes_cmac(ck, cm, 0, tag) && hex_eq(tag, "bb1d6929e95937287fa37d129b756746"), "AES-CMAC RFC 4493 (empty)");
    CHECK(wpa3::aes_cmac(ck, cm, 40, tag) && hex_eq(tag, "dfa66747de9ae63030ca32611497c827"), "AES-CMAC RFC 4493 (40 bytes)");
    CHECK(wpa3::aes_cmac(ck, cm, 64, tag) && hex_eq(tag, "51f0bebf7e3b9d92fc49741779363cfe"), "AES-CMAC RFC 4493 (64 bytes)");
    uint8_t two[32] = {}, g2[64];
    two[31] = 2;
    CHECK(wpa3::p256_mul_base(two, g2) &&
              hex_eq(g2, "7cf27b188d034f7e8a52380304b51ac3c08969e277f21b35a60b48fc47669978"
                         "07775510db8ed040293d9ac69f7430dbba7dade63ce982299e04b79d227873d1"),
          "P-256 2G");
    const uint8_t sa1[6] = {0x4d, 0x3f, 0x2f, 0xff, 0xe3, 0x87}, sa2[6] = {0xa5, 0xd8, 0xaa, 0x95, 0x8e, 0x3c};
    uint8_t srand[32], smask[32], peer[98];
    unhex("992465fd3daa3c60aa6565b7f62a2a7f2e12dd12f198faf4fbed89d7ff1ace94", srand);
    unhex("9507a90f777a044d6a0830b91ea3d5dd70bece44e1acffb86983b5e1bf9fb322", smask);
    unhex(
        "1300591b96f3397fb945100848e7b550543b6720d88337ee93fc49fd6df7e08b"
        "5223e71b9bb048d3873f20556953a96c91536fd8ee6ca9b4a68a148b056a909b"
        "e03e83ae208f60f8ef5537858074db06687032399862999b511e0a1552a5fea3"
        "17c2",
        peer);
    wpa3::Sae sae;
    const bool sae_ok = sae.prepare(sa1, sa2, "mekmitasdigoat") && sae.commit(srand, smask);
    const std::vector<uint8_t> body = sae.commit_body({});
    CHECK(sae_ok && body.size() == 98 &&
              hex_eq(body.data(),
        "13002e2c0f0db52440ad146d967114ce005ce1eab0aa2c2e5c2871b774f6c257"
        "5c65d5ad9e00829707aa36ba8b859738fc961d08243505f47c035376d7ac4bc8"
        "d7b95083bf43827d0fc31ed778dd3671fd21a46d1091d64b6f9a1e1272621325"
        "dbe1"),
          "SAE commit matches IEEE 802.11-2020 J.10");
    CHECK(sae.process_commit(peer, sizeof(peer)) &&
              hex_eq(sae.kck(), "1e733f6d9bd53256287304338831b09a39406d121017073a5c30db36f36cb81a") &&
              hex_eq(sae.pmk(), "4e4dfab1a2dd8ac1a91790f953faaa452ae5c6873ab75b63605ba663f8a7fe59") &&
              hex_eq(sae.pmkid(), "8747a600eea3f9f22475df58ca1e5498"),
          "SAE KCK, PMK and PMKID match J.10");
    CHECK(!sae.process_commit(body.data(), body.size()), "SAE refuses a reflected commit");
    {
      wpa3::Sae a, b;
      bool ok = a.prepare(sa1, sa2, "correct horse") && b.prepare(sa2, sa1, "correct horse") && a.commit() && b.commit();
      const auto ba = a.commit_body({}), bb = b.commit_body({});
      uint8_t ca[32], cb[32];
      ok = ok && a.process_commit(bb.data(), bb.size()) && b.process_commit(ba.data(), ba.size()) && a.confirm(1, ca) &&
           b.confirm(1, cb);
      CHECK(ok && std::memcmp(a.pmk(), b.pmk(), 32) == 0 && a.verify(1, cb) && b.verify(1, ca),
            "SAE peers with random values agree and confirm");
    }
    wpa3::Owe owe_a, owe_b;
    CHECK(owe_a.generate() && owe_b.generate() && owe_a.derive(owe_b.public_x()), "OWE key agreement");
  }

  /* Radio backends: capability matrix, per-capability policies, and a
   * station-less backend meeting the contract without stubs. */
  failures += radio_backend_test::run();

  /* Out-of-order completion: entries behind an older frame must not go back
   * into the hardware window, regardless of their previous retry deadline. */
  {
    awdl::UnicastRetry head, acked, failed;
    head.slot = 4;
    head.attempts = 1;
    head.first_us = head.sent_us = 100;
    acked.acked = true;
    failed.abandon = true;
    CHECK(!head.ready(101) && !acked.ready(101) && !failed.ready(101),
          "out-of-order completions stay out of the TX window");
    CHECK(!head.status_missing(100 + awdl::kTxStatusTimeoutUS - 1) &&
              head.status_missing(100 + awdl::kTxStatusTimeoutUS) &&
              head.expired(100 + awdl::kTxStatusTimeoutUS),
          "missing TX completion is recognized after the retry window");
    head.slot = -1;
    head.next_us = 2100;
    CHECK(!head.ready(2099) && head.ready(2100) && !head.expired(2100),
          "an unconfirmed frame still retries within its backoff and window");
    CHECK(head.expired(100 + awdl::kResendWindowUS),
          "expired retries cannot be resubmitted after a long pause");
    head.attempts = awdl::kResendMaxAttempts;
    CHECK(head.expired(2100), "unicast also bounds the number of retries");
  }

  /* Experimental A-MPDU send fallback (#4): trip only after two full windows
   * with zero Block Acks and >= 64 single-frame completions. */
  CHECK(!awdl::ba_tx_stalled_as_singles(127, 0, 127), "no-BA fallback waits for 128 frames");
  CHECK(!awdl::ba_tx_stalled_as_singles(128, 0, 63), "no-BA fallback waits for 64 single completions");
  CHECK(!awdl::ba_tx_stalled_as_singles(256, 1, 200), "no-BA fallback stays quiet once any Block Ack arrives");
  CHECK(awdl::ba_tx_stalled_as_singles(128, 0, 64), "no-BA fallback triggers on 128 frames / 0 BA / 64 singles");

  /* Never disable A-MPDU sending for the rest of the radio's life: a first
   * stall retries after a minute, later ones after five, and a session that did
   * produce Block Acks clears the count (#39). */
  CHECK(awdl::ba_tx_retry_us(1, 1000) == 1000 + awdl::kBaTxFailBackoffUS,
        "a first BA stall retries after the short backoff");
  CHECK(awdl::ba_tx_retry_us(2, 1000) == 1000 + awdl::kBaTxLongBackoffUS,
        "the second BA stall backs off for the long interval");
  CHECK(awdl::ba_tx_retry_us(9, 1000) == 1000 + awdl::kBaTxLongBackoffUS,
        "later BA stalls keep the long backoff, never forever");
  CHECK(awdl::kBaTxLongBackoffUS > awdl::kBaTxFailBackoffUS,
        "the long backoff is longer than the short one");

  /* Host TX queue policy: no station frame may leave the host while the
   * station is yielded to AWDL or paused, and a stranded queue must not keep
   * the radio main loop busy after the link leaves Running. */
  {
    CHECK(!sta_tx::can_send(false, false, false), "TX policy: a station that is not Running cannot send");
    CHECK(!sta_tx::can_send(true, true, false), "TX policy: a yielded station cannot send");
    CHECK(!sta_tx::can_send(true, false, true), "TX policy: a paused station cannot send");
    CHECK(sta_tx::can_send(true, false, false), "TX policy: a running, unyielded station can send");
    CHECK(!sta_tx::pending(false, false, false, true, 1), "TX policy: not Running is not busy");
    CHECK(!sta_tx::pending(true, true, false, true, 1), "TX policy: yielded queue is not busy");
    CHECK(!sta_tx::pending(true, false, true, true, 1), "TX policy: paused queue is not busy");
    CHECK(sta_tx::pending(true, false, false, true, 0), "TX policy: host queue is busy");
    CHECK(sta_tx::pending(true, false, false, false, 1), "TX policy: firmware queue is busy");
    CHECK(!sta_tx::host_queue_full(sta_tx::kHostQueueLimit - 1), "TX policy: one below the limit has room");
    CHECK(sta_tx::host_queue_full(sta_tx::kHostQueueLimit), "TX policy: the limit is full");
  }

  /* Intel MQ-RX / BAID hardware descriptor reordering (RxReorder: AWDL + Station). */
  {
    std::vector<uint16_t> out;
    RxReorder ro([&](const RxFrame &f) {
      const uint16_t sc = static_cast<uint16_t>(f.data[22] | (f.data[23] << 8));
      out.push_back(static_cast<uint16_t>((sc >> 4) & 0x0fffu));
    });
    const auto make_qos = [](uint16_t seq) {
      std::vector<uint8_t> buf(32, 0);
      buf[0] = 0x88; /* unicast QoS Data, unencrypted */
      buf[4] = 0x02; /* unicast RA */
      const uint16_t sc = static_cast<uint16_t>(seq << 4);
      buf[22] = static_cast<uint8_t>(sc);
      buf[23] = static_cast<uint8_t>(sc >> 8);
      return buf;
    };
    const auto wrap = [](const std::vector<uint8_t> &b) {
      RxFrame r{};
      r.data = b.data();
      r.len = b.size();
      return r;
    };
    const auto rdata = [](unsigned baid, uint16_t sn, uint16_t nssn, bool old_sn = false) -> uint32_t {
      return (old_sn ? 0x80000000u : 0u) | ((baid & 0x7fu) << 24) | ((uint32_t(sn) & 0xfffu) << 12) |
             (uint32_t(nssn) & 0xfffu);
    };
    auto f100 = make_qos(100), f101 = make_qos(101), f102 = make_qos(102), f104 = make_qos(104), f105 = make_qos(105);
    IwxRxTest::awdl_replacement(f100);
    IwxRxTest::close_reorder(f100);
    IwxRxTest::releases(f100);
    IwxRxTest::batch(f100);
    // Both STA REMOVE paths can poll a last MPDU before the BAID is recycled.
    for (bool mld : {false, true}) {
      unsigned delivered = 0;
      const auto deliver = [&](const RxFrame &) { ++delivered; };
      RxReorder sta_ro(deliver);
      sta_ro.open(3, 99, mld ? 64 : 32);
      std::deque<Deferred> pending{{true, rdata(3, 100, 101)}};
      if (mld) {
        be201::invalidate_deferred_baid(pending, 3, 0x7f000000, 24);
        sta_ro.close(3);
      }
      pending.push_back({true, rdata(3, 100, 101)});  // nested poll during REMOVE_STA
      be201::invalidate_deferred_baid(pending, 3, 0x7f000000, 24);
      if (!mld) sta_ro.close(3);
      sta_ro.open(3, 100, 32);
      for (const auto &old : pending)
        if (!old.raw || !sta_ro.frame(wrap(f100), old.reorder_data, false, true, 999)) deliver(wrap(f100));
      uint16_t head = 0, window = 0;
      CHECK(!pending.front().raw && !pending.back().raw && delivered == 2 &&
            sta_ro.session_state(3, head, window) && head == 100 && window == 32,
            mld ? "MLD STA deferred delivery preserves reused BAID" : "legacy STA deferred delivery preserves reused BAID");
      CHECK(sta_ro.frame(wrap(f100), rdata(3, 100, 101), false, true, 1000) &&
            sta_ro.session_state(3, head, window) && head == 101 && delivered == 3,
            "new STA agreement still accepts the first sequence number");
      sta_ro.close(3);
    }
    /* Unopened BAIDs (e.g. invalid 0x7f) pass straight through. */
    CHECK(!ro.frame(wrap(f100), rdata(0x7f, 100, 101), false, true, 1000) &&
              !ro.frame(wrap(f100), rdata(5, 100, 101), false, true, 1000) && out.empty(),
          "RxReorder leaves unopened and invalid BAIDs untouched");
    ro.open(2, 100, 64);
    /* Hardware-split A-MSDU subframes share one SN and must all be delivered without dropping subframe #2. */
    CHECK(ro.frame(wrap(f100), rdata(2, 100, 101), true, false, 1000) &&
              ro.frame(wrap(f100), rdata(2, 100, 101), true, true, 1001) &&
              out.size() == 2 && out[0] == 100 && out[1] == 100 &&
              ro.stats().in_order == 2 && ro.stats().held == 0,
          "RxReorder delivers all hardware-split A-MSDU subframes sharing one SN");
    /* Out-of-order subframe 102 (hole at 101, NSSN still 101) is buffered, and non-A-MSDU duplicate 102 is dropped. */
    CHECK(ro.frame(wrap(f102), rdata(2, 102, 101), false, true, 1100) && out.size() == 2 && ro.stats().held == 1,
          "RxReorder holds out-of-order subframe behind missing SN");
    CHECK(ro.frame(wrap(f102), rdata(2, 102, 101), false, true, 1120) && out.size() == 2 && ro.stats().held == 1 &&
              ro.stats().dropped_old == 1,
          "RxReorder suppresses duplicate non-A-MSDU retransmission in reorder buffer");
    /* Retransmitted missing subframe 101 with NSSN=103 releases 101 and 102 in order. */
    CHECK(ro.frame(wrap(f101), rdata(2, 101, 103), false, true, 1200) && out.size() == 4 && out[2] == 101 &&
              out[3] == 102,
          "RxReorder releases buffered subframes in sequence order once hole fills");
    /* Duplicate L2 retransmission flagged OLD_SN OR behind head_sn without OLD_SN is dropped without rewinding head_sn. */
    CHECK(ro.frame(wrap(f101), rdata(2, 101, 103, true), false, true, 1250) &&
              ro.frame(wrap(f101), rdata(2, 101, 102, false), false, true, 1260) && out.size() == 4 &&
              ro.stats().dropped_old == 3,
          "RxReorder drops stale behind-head retransmissions even without BA_OLD_SN");
    /* BAR / FRAME_RELEASE advances NSSN across a permanently lost frame (103). */
    CHECK(ro.frame(wrap(f104), rdata(2, 104, 103), false, true, 2000) && out.size() == 4,
          "RxReorder buffers 104 behind hole at 103");
    ro.release(2, 105);
    CHECK(out.size() == 5 && out[4] == 104 && ro.stats().notifications == 1,
          "RxReorder flushes up to NSSN on FRAME_RELEASE / BAR_FRAME_RELEASE");
    /* Timeout expiration flushes stalled frames after 100 ms, and close() flushes remaining on DELBA. */
    auto f106 = make_qos(106), f107 = make_qos(107);
    CHECK(ro.frame(wrap(f106), rdata(2, 106, 105), false, true, 3000) && out.size() == 5,
          "RxReorder holds 106 behind gap at 105");
    CHECK(ro.frame(wrap(f107), rdata(2, 107, 105), false, true, 3000) && out.size() == 5,
          "RxReorder holds 107 behind gap at 105");
    ro.expire(3000 + RxReorder::kTimeoutUs + 1);
    CHECK(out.size() == 7 && out[5] == 106 && out[6] == 107 && ro.stats().timed_out == 2,
          "RxReorder expires stalled subframes after 100 ms");
    auto f109 = make_qos(109);
    CHECK(ro.frame(wrap(f109), rdata(2, 109, 108), false, true, 200000) && out.size() == 7,
          "RxReorder holds 109 before session teardown");
    ro.close(2);
    CHECK(out.size() == 8 && out[7] == 109 && !ro.is_open(2),
          "RxReorder flushes remaining frames on session close");
  }

  /* AWDL TLV 18 channel sequence encodings (SIMPLE=0, LEGACY=1, OPCLASS=3). */
  {
    std::vector<uint8_t> mif(40 + 3 + 6 + 32, 0);
    mif[40] = 18;
    mif[41] = 38;
    mif[42] = 0;
    mif[43] = 15; /* count - 1 */
    mif[44] = 1;  /* LEGACY encoding: [flags, channel] */
    mif[45] = 0;
    for (unsigned n = 0; n < 16; ++n) {
      mif[49 + 2 * n] = 0x2b; /* flags byte (= 43, NOT channel!) */
      mif[49 + 2 * n + 1] = (n & 7) < 6 ? 149 : 6;
    }
    uint8_t seq[16] = {};
    CHECK(awdl::peer_sequence(mif.data(), mif.size(), seq) && seq[0] == 149 && seq[6] == 6 &&
              awdl::peer_channel(seq) == 149,
          "AWDL peer_sequence decodes LEGACY [flags, channel] TLV 18 properly");
  }

  /* Experimental Wi-Fi 6 station: our HE Capabilities, the AP's elements and
   * what the firmware gets from them. */
  {
    uint8_t mine[sta_he::kOurCapElementSize];
    CHECK(sta_he::our_cap_element(mine, true) == 24 && mine[0] == 255 && mine[1] == 22 && mine[2] == 35 &&
              mine[3] == 0x01 && (mine[10] & 0x20) && mine[20] == 0xfa && mine[21] == 0xff,
          "HE: our capabilities element (HTC-HE, LDPC, MCS 0-11 on two streams)");
    sta_he::our_cap_element(mine, false);
    CHECK(mine[20] == 0xfe && mine[22] == 0xfe, "HE: one-stream map when the card has one chain");

    /* PPE thresholds: NSS field 1 (two streams), RU 242 and 484; PPET16, PPET8 per pair. */
    const unsigned vals[4][2] = {{1, 2}, {3, 4}, {5, 6}, {0, 7}};
    uint8_t ppe[4] = {0x19, 0, 0, 0};
    unsigned bit = 7;
    for (const auto &v : vals)
      for (unsigned k = 0; k < 2; k++, bit += 3)
        for (unsigned b = 0; b < 3; b++)
          if ((v[k] >> b) & 1) ppe[(bit + b) / 8] |= static_cast<uint8_t>(1u << ((bit + b) % 8));
    std::vector<uint8_t> cap = {0x09, 0, 0x28, 0, 0, 0,                    /* MAC: HTC-HE, BSR, 32-bit BA */
                                0x04, 0x20, 0x08, 0, 0, 0, 0x80, 0, 0, 0, 0, /* PHY: 80 MHz, LDPC, STBC RX, PPE */
                                0xfa, 0xff, 0xfa, 0xff};
    cap.insert(cap.end(), ppe, ppe + 4);
    sta_he::ApHe ap;
    CHECK(sta_he::ppe_size(0x19, cap.data() + 6) == 4, "HE: PPE threshold size for 2 streams x 2 RUs");
    CHECK(sta_he::parse_cap(cap.data(), cap.size(), ap) && ap.cap && ap.ppe_len == 4 && ap.rx_mcs80 == 0xfffa &&
              ap.ldpc(),
          "HE: AP capabilities parsed");
    CHECK(!sta_he::parse_cap(cap.data(), cap.size() - 1, ap), "HE: truncated PPE thresholds rejected");
    sta_he::parse_cap(cap.data(), cap.size(), ap);
    const uint8_t op[6] = {0x44, 0x00, 0x00, 0x05, 0xfc, 0xff}; /* PE 4, RTS 4 (x32 us), color 5 */
    CHECK(sta_he::parse_op(op, sizeof(op), ap) && ap.bss_color() == 5 &&
              (ap.op_params & sta_he::kOpPeDurationMask) == 4 &&
              ((ap.op_params & sta_he::kOpRtsThresholdMask) >> 4) == 4,
          "HE: AP operation parsed (PE duration, RTS threshold, BSS color)");
    const uint8_t op_vht[6] = {0x00, 0x40, 0x00, 0x01, 0xfc, 0xff};
    sta_he::ApHe ap2;
    CHECK(!sta_he::parse_op(op_vht, sizeof(op_vht), ap2), "HE: operation missing its VHT info rejected");
    const uint8_t edca[13] = {0, 0x03, 0xa4, 8, 0x27, 0xa4, 8, 0x42, 0x43, 8, 0x62, 0x32, 8};
    CHECK(sta_he::parse_mu_edca(edca, sizeof(edca), ap) && ap.mu_edca && ap.mu_edca_rec[1] == 0xa4,
          "HE: MU EDCA records parsed");
    CHECK(sta_he::mu_edca_fw_ac(0) == 1 && sta_he::mu_edca_fw_ac(1) == 0 && sta_he::mu_edca_fw_ac(3) == 3,
          "HE: MU EDCA BE/BK/VI/VO map to firmware ACs");

    uint8_t pe[2][4][2];
    CHECK(sta_he::packet_ext(ap, &pe[0][0][0], 4) && pe[0][0][1] == 1 && pe[0][0][0] == 2 && pe[0][1][1] == 3 &&
              pe[0][1][0] == 4 && pe[1][0][1] == 5 && pe[1][0][0] == 6 && pe[1][1][1] == 0 && pe[1][1][0] == 7 &&
              pe[0][2][0] == 7 && pe[1][3][1] == 7,
          "HE: packet extension from PPE thresholds");
    sta_he::ApHe pad = ap;
    pad.phy[6] = 0;
    pad.ppe_len = 0;
    pad.phy[9] = 0x80; /* nominal padding 16 us */
    CHECK(sta_he::packet_ext(pad, &pe[0][0][0], 4) && pe[0][0][0] == 7 && pe[0][0][1] == 0 && pe[1][3][1] == 0,
          "HE: packet extension from nominal padding");
    pad.phy[9] = 0xc0;
    CHECK(!sta_he::packet_ext(pad, &pe[0][0][0], 4), "HE: reserved padding means no packet extension");
    uint8_t pe5[2][5][2];
    CHECK(sta_he::packet_ext(ap, &pe5[0][0][0], 5) && pe5[0][1][0] == 4 && pe5[1][1][1] == 0 && pe5[0][4][0] == 7,
          "HE: packet extension in the MLD layout (5 RU sizes)");

    CHECK(sta_he::tlc_mask(0xfffa, 0, true) == 0x0fff && sta_he::tlc_mask(0xfffa, 1, true) == 0x0fff,
          "HE: TLC MCS 0-11 on both streams");
    CHECK(sta_he::tlc_mask(0xfffa, 0, false) == 0x03ff, "HE: no MCS 10/11 without LDPC");
    CHECK(sta_he::tlc_mask(0xfff4, 0, true) == 0x00ff && sta_he::tlc_mask(0xfff4, 1, true) == 0x03ff,
          "HE: TLC follows the AP's per-stream map");
    CHECK(sta_he::tlc_mask(0xfffe, 1, true) == 0 && sta_he::ap_streams(0xfffe) == 1 && sta_he::ap_streams(0xfffa) == 2,
          "HE: one-stream AP");
    CHECK(sta_he::htc_flags(ap) == (1u | 1u << 4), "HE: HT Control flags (HTC-HE, BSR)");
  }

  /* Station MAC translation at the TAP boundary (#96): ARP, DHCPv4, IPv6 NDP. */
  {
    const uint8_t tap_mac[6] = {0x00, 0xff, 0xb1, 0xc5, 0x24, 0xcc};
    const uint8_t win_mac[6] = {0xa4, 0x6b, 0xb6, 0x12, 0x34, 0x56}; /* universal OUI (bit 1 == 0) */
    uint8_t arp[28] = {0x00, 0x01, 0x08, 0x00, 0x06, 0x04, 0x00, 0x01};
    std::memcpy(arp + 8, tap_mac, 6);
    CHECK(sta_mac_nat::translate_payload(0x0806, arp, sizeof(arp), tap_mac, win_mac, true) &&
              std::memcmp(arp + 8, win_mac, 6) == 0,
          "MAC NAT: ARP TX rewrites sender hardware address");
    std::memcpy(arp + 18, win_mac, 6);
    CHECK(sta_mac_nat::translate_payload(0x0806, arp, sizeof(arp), win_mac, tap_mac, false) &&
              std::memcmp(arp + 18, tap_mac, 6) == 0,
          "MAC NAT: ARP RX rewrites target hardware address");

    /* IPv4 DHCP Discover (20 IPv4 + 8 UDP + 250 BOOTP/options). */
    std::vector<uint8_t> dhcp(20 + 8 + 250, 0);
    dhcp[0] = 0x45;
    dhcp[9] = 17;
    dhcp[16] = 255; dhcp[17] = 255; dhcp[18] = 255; dhcp[19] = 255;
    const uint16_t ulen = 8 + 250;
    dhcp[20] = 0; dhcp[21] = 68; dhcp[22] = 0; dhcp[23] = 67;
    dhcp[24] = static_cast<uint8_t>(ulen >> 8); dhcp[25] = static_cast<uint8_t>(ulen);
    dhcp[26] = 0x12; dhcp[27] = 0x34; /* non-zero so checksum is recomputed */
    uint8_t *bp = dhcp.data() + 28;
    bp[0] = 1; bp[1] = 1; bp[2] = 6;
    std::memcpy(bp + 28, tap_mac, 6);
    bp[236] = 0x63; bp[237] = 0x82; bp[238] = 0x53; bp[239] = 0x63;
    bp[240] = 61; bp[241] = 7; bp[242] = 1;
    std::memcpy(bp + 243, tap_mac, 6);
    CHECK(sta_mac_nat::translate_payload(0x0800, dhcp.data(), dhcp.size(), tap_mac, win_mac, true) &&
              std::memcmp(bp + 28, win_mac, 6) == 0 && std::memcmp(bp + 243, win_mac, 6) == 0,
          "MAC NAT: DHCPv4 TX rewrites chaddr and Option 61");
    uint32_t sum = sta_mac_nat::csum_add(0, dhcp.data() + 12, 8);
    sum += 17u + ulen;
    sum = sta_mac_nat::csum_add(sum, dhcp.data() + 20, ulen);
    CHECK(sta_mac_nat::csum_fold(sum) == 0, "MAC NAT: DHCPv4 TX UDP checksum valid");

    /* DHCPv4 broadcast-flag fallback for campus/captive-portal relays. */
    std::vector<uint8_t> disc(20 + 8 + 256, 0);
    disc[0] = 0x45;
    disc[9] = 17;
    disc[16] = 255; disc[17] = 255; disc[18] = 255; disc[19] = 255;
    const uint16_t ulen2 = 8 + 256;
    disc[20] = 0; disc[21] = 68; disc[22] = 0; disc[23] = 67;
    disc[24] = static_cast<uint8_t>(ulen2 >> 8); disc[25] = static_cast<uint8_t>(ulen2);
    disc[26] = 0xab; disc[27] = 0xcd;
    uint8_t *bp2 = disc.data() + 28;
    bp2[0] = 1; bp2[1] = 1; bp2[2] = 6;
    std::memcpy(bp2 + 28, win_mac, 6);
    bp2[236] = 0x63; bp2[237] = 0x82; bp2[238] = 0x53; bp2[239] = 0x63;
    bp2[240] = 53; bp2[241] = 1; bp2[242] = 1; /* DISCOVER */
    bp2[243] = 255;

    bool ciaddr_zero = false;
    CHECK(sta_mac_nat::dhcp_message_type(disc.data(), disc.size(), true, &ciaddr_zero) == 1 && ciaddr_zero,
          "DHCP fallback: parses DHCPDISCOVER and zero ciaddr");

    sta_mac_nat::DhcpBroadcastFallback fb;
    bool latched = false;
    /* INIT-REBOOT REQUEST #1 followed by DHCPNAK, then DISCOVER #1 (unicast), then DISCOVER #2 (broadcast). */
    CHECK(!fb.on_tx(3, true, latched) && !latched, "DHCP fallback: initial reboot REQUEST stays unicast");
    fb.on_rx(6); /* DHCPNAK */
    CHECK(!fb.on_tx(1, true, latched) && !latched, "DHCP fallback: first DISCOVER stays unicast");
    CHECK(fb.on_tx(1, true, latched) && latched, "DHCP fallback: second DISCOVER without reply latches broadcast");
    CHECK(sta_mac_nat::set_dhcp_broadcast(disc.data(), disc.size()) && (bp2[10] & 0x80) != 0,
          "DHCP fallback: sets BOOTP BROADCAST flag (0x8000)");
    uint32_t sum_b = sta_mac_nat::csum_add(0, disc.data() + 12, 8);
    sum_b += 17u + ulen2;
    sum_b = sta_mac_nat::csum_add(sum_b, disc.data() + 20, ulen2);
    CHECK(sta_mac_nat::csum_fold(sum_b) == 0, "DHCP fallback: UDP checksum valid after BROADCAST flag");
    fb.on_rx(2); /* broadcast DHCPOFFER arrives */
    CHECK(fb.on_tx(3, true, latched) && !latched,
          "DHCP fallback: follow-up REQUEST keeps BROADCAST flag so DHCPACK is broadcast too");
    fb.on_rx(5); /* DHCPACK */
    CHECK(!fb.on_tx(3, false, latched), "DHCP fallback: bound RENEW (ciaddr != 0) stays unicast");

    /* IPv6 NDP Neighbor Solicitation (40 IPv6 + 32 ICMPv6). */
    std::vector<uint8_t> ndp(40 + 32, 0);
    ndp[0] = 0x60;
    ndp[5] = 32;
    ndp[6] = 58;
    ndp[8] = 0xfe; ndp[9] = 0x80;
    ndp[24] = 0xff; ndp[25] = 0x02;
    ndp[40] = 135; /* NS */
    ndp[64] = 1; ndp[65] = 1; /* SLLA */
    std::memcpy(ndp.data() + 66, tap_mac, 6);
    CHECK(sta_mac_nat::translate_payload(0x86dd, ndp.data(), ndp.size(), tap_mac, win_mac, true) &&
              std::memcmp(ndp.data() + 66, win_mac, 6) == 0,
          "MAC NAT: IPv6 NDP rewrites SLLA option");
    uint32_t sum6 = sta_mac_nat::csum_add(0, ndp.data() + 8, 32);
    sum6 += 32u + 58u;
    sum6 = sta_mac_nat::csum_add(sum6, ndp.data() + 40, 32);
    CHECK(sta_mac_nat::csum_fold(sum6) == 0, "MAC NAT: IPv6 NDP ICMPv6 checksum valid");
  }

  /* AWDL peer schedule pre-drain and pause margins across cross-channel away slots. */
  {
    awdl_sched::PeerSchedule s{};
    s.assumeZero = true;
    awdl_sched::PeerSyncInfo info{};
    info.awCounter = 0;      /* anchorEaw = 0 */
    info.downCounterTU = 64; /* anchorEndUS = 1000000 + 65536 */
    info.awPeriodTU = 16;    /* eawUS = 65536 */
    /* Slots 0..3 on ch 149, slots 4..7 away on ch 161, slot 8 on ch 6, slots 9..15 on ch 149. */
    const uint8_t seq[16] = {149, 149, 149, 149, 161, 161, 161, 161, 6, 149, 149, 149, 149, 149, 149, 149};
    std::memcpy(info.channels, seq, sizeof(seq));
    const uint64_t t0 = 1000000;
    s.note(info, t0, 149);
    const uint64_t eaw = 65536;
    const uint64_t end0 = t0 + eaw;         /* end of EAW 0 -> EAW 1 (both 149) */
    const uint64_t end1 = end0 + eaw;       /* end of EAW 1 -> EAW 2 (both 149) */
    const uint64_t end3 = end0 + 3 * eaw;   /* end of EAW 3 (149) -> EAW 4 (161 away) */
    const uint64_t start9 = end0 + 8 * eaw; /* start of EAW 9 (149) after EAW 8 (6 away) */

    CHECK(!s.shouldDrain(end1 - 4000) && !s.shouldPause(end1 - 4000),
          "peer schedule: consecutive present slots neither drain nor pause");
    CHECK(!s.shouldDrain(end3 - 10000) && !s.shouldPause(end3 - 10000),
          "peer schedule: >9 ms before away slot stays open");
    CHECK(s.shouldDrain(end3 - 8000) && !s.shouldPause(end3 - 8000),
          "peer schedule: 6-9 ms before away slot drains hardware ring before pausing");
    CHECK(s.shouldDrain(end3 - 5500) && s.shouldPause(end3 - 5500),
          "peer schedule: <=6 ms before away slot pauses station transmit");
    CHECK(s.shouldPause(start9 + 2000) && s.shouldDrain(start9 + 2000),
          "peer schedule: holds pause during 2.5 ms channel-return settling window");
    CHECK(!s.shouldPause(start9 + 3000) && !s.shouldDrain(start9 + 3000),
          "peer schedule: resumes cleanly after 2.5 ms return settling window");
    /* 5 away slots (4..8) = 327680 us; pauseLimitUS from 5500 us early must cover the full run + 2500 us late. */
    CHECK(s.pauseLimitUS(end3 - 5500) >= 5500 + 5 * eaw + awdl_sched::kPeerResumeLateUS,
          "peer schedule: pauseLimitUS covers early margin, 5-slot away run, and late margin");
  }

  /* Station TX STBC policy: requires 2 TX chains and AP RX STBC support (#336). */
  {
    CHECK(!sta_tx::allow_stbc_tx(0x1, true, 0x01ef, 0x33c279b1),
          "station TLC: 1x1 card (e.g. 9462) never enables VHT TX STBC");
    CHECK(!sta_tx::allow_stbc_tx(0x1, false, 0x01ef, 0),
          "station TLC: 1x1 card never enables HT TX STBC");
    CHECK(sta_tx::allow_stbc_tx(0x3, true, 0x01ef, 0x33c279b1),
          "station TLC: 2x2 card enables VHT TX STBC when AP supports RX STBC");
    CHECK(sta_tx::allow_stbc_tx(0x3, false, 0x01ef, 0),
          "station TLC: 2x2 card enables HT TX STBC when AP supports RX STBC");
    CHECK(!sta_tx::allow_stbc_tx(0x3, true, 0x01ef, 0x33c278b1),
          "station TLC: 2x2 card omits VHT TX STBC when AP lacks RX STBC");
    CHECK(!sta_tx::allow_stbc_tx(0x3, false, 0x00ef, 0),
          "station TLC: 2x2 card omits HT TX STBC when AP lacks RX STBC");
  }

  /* Open-WLAN DHCP broadcast fallback, control-frame priority, 1-hop sync tree
   * demotion, and AWDL 450 ms reorder timeout. */
  {
    sta_mac_nat::DhcpBroadcastFallback open_fb;
    open_fb.reset(true);
    bool latched = false;
    CHECK(open_fb.on_tx(3, true, latched) && !latched,
          "DHCP fallback: open network sets BROADCAST on initial INIT-REBOOT REQUEST");
    CHECK(!open_fb.on_tx(3, false, latched),
          "DHCP fallback: open network keeps bound RENEW unicast");

    uint8_t doze44[16] = {44, 0, 149, 0, 0, 0, 0, 0, 6, 0, 149, 0, 0, 0, 0, 0};
    CHECK(awdl::peer_channel(doze44) == 149,
          "dozing CN peer on Ch-44 router (two 149 social slots vs one 44): 149");

    std::vector<uint8_t> arp(42, 0);
    arp[12] = 0x08; arp[13] = 0x06;
    auto make_ipv4 = [](uint8_t proto, uint16_t ip_len, uint16_t sp, uint16_t dp) {
      std::vector<uint8_t> f(14 + ip_len, 0);
      f[12] = 0x08; f[13] = 0x00; f[14] = 0x45;
      f[16] = static_cast<uint8_t>(ip_len >> 8); f[17] = static_cast<uint8_t>(ip_len & 0xff);
      f[23] = proto;
      if (ip_len >= 24) {
        f[34] = static_cast<uint8_t>(sp >> 8); f[35] = static_cast<uint8_t>(sp & 0xff);
        f[36] = static_cast<uint8_t>(dp >> 8); f[37] = static_cast<uint8_t>(dp & 0xff);
      }
      return f;
    };
    auto dhcp = make_ipv4(17, 300, 68, 67);
    auto dns = make_ipv4(17, 72, 51234, 53);
    auto tcp_syn = make_ipv4(6, 52, 54321, 443);
    auto tcp_bulk = make_ipv4(6, 1400, 54321, 443);
    CHECK(sta_tx::is_priority_eth(arp.data(), arp.size()), "priority eth: ARP");
    CHECK(sta_tx::is_priority_eth(dhcp.data(), dhcp.size()), "priority eth: DHCPv4");
    CHECK(sta_tx::is_priority_eth(dns.data(), dns.size()), "priority eth: DNS");
    CHECK(sta_tx::is_priority_eth(tcp_syn.data(), tcp_syn.size()), "priority eth: small TCP control");
    CHECK(!sta_tx::is_priority_eth(tcp_bulk.data(), tcp_bulk.size()), "priority eth: bulk TCP is non-priority");

    /* 1-hop sync tree demotion during active transfers. */
    const uint8_t active_peer[6] = {0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0x01};
    const uint8_t bystander_peer[6] = {0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0x02};
    auto make_elec_v2 = [](const uint8_t sa[6]) {
      std::vector<uint8_t> f(40, 0);
      f[0] = 0xd0;
      std::memcpy(f.data() + 10, sa, 6);
      f[24] = 0x7f; f[25] = 0x00; f[26] = 0x17; f[27] = 0xf2; f[28] = 0x08;
      f.push_back(24); f.push_back(40); f.push_back(0);
      std::vector<uint8_t> t24(40, 0);
      t24[12] = 9; t24[20] = 0x50; t24[24] = 0x50; t24[36] = 9;
      f.insert(f.end(), t24.begin(), t24.end());
      return f;
    };
    auto f_act = make_elec_v2(active_peer);
    auto f_bys = make_elec_v2(bystander_peer);
    CHECK(!awdl_plan::demote_foreign_sync_tree(f_act.data(), f_act.size(), active_peer),
          "coex sync tree: active transfer peer untouched");
    CHECK(awdl_plan::demote_foreign_sync_tree(f_bys.data(), f_bys.size(), active_peer) &&
              f_bys[43 + 12] == 0 && f_bys[43 + 20] == 1 && f_bys[43 + 24] == 1 && f_bys[43 + 36] == 0,
          "coex sync tree: foreign peer Election v2 demoted to metric=1, counter=0");

    /* RxReorder per-session timeout: 450 ms AWDL session holds across 200 ms gap. */
    unsigned delivered = 0;
    RxReorder ro([&](const RxFrame &) { delivered++; });
    ro.open(5, 10, 64, RxReorder::kAwdlTimeoutUs);
    uint8_t dummy[32] = {};
    dummy[0] = 0x88; /* unicast QoS Data */
    dummy[4] = 0x02;
    RxFrame rf{};
    rf.data = dummy;
    rf.len = sizeof(dummy);
    const uint32_t rd_sn11 = (5u << 24) | (11u << 12) | 10u; /* BAID 5 | SN 11 | NSSN 10 (hole at 10) */
    CHECK(ro.frame(rf, rd_sn11, false, true, 1000000) && ro.stats().held == 1,
          "RxReorder: holds out-of-order frame in 450 ms AWDL session");
    ro.expire(1200000); /* +200 ms: still held under 450 ms AWDL timeout */
    CHECK(delivered == 0 && ro.stats().timed_out == 0,
          "RxReorder: 450 ms AWDL session holds out-of-order frame across 200 ms off-channel gap");
    ro.expire(1500000); /* +500 ms: expires */
    CHECK(delivered == 1 && ro.stats().timed_out == 1,
          "RxReorder: 450 ms AWDL session releases held frame after timeout");
  }

  std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures ? 1 : 0;
}
static std::vector<uint8_t> legacy_mpdu(const std::vector<uint8_t> &frame, uint32_t reorder) {
  std::vector<uint8_t> bytes(IWX_RX_DESC_SIZE_V1 + frame.size());
  auto *desc = reinterpret_cast<iwx_rx_mpdu_desc *>(bytes.data());
  desc->status = htole16(IWX_RX_MPDU_RES_STATUS_CRC_OK | IWX_RX_MPDU_RES_STATUS_OVERRUN_OK);
  desc->mpdu_len = htole16(static_cast<uint16_t>(frame.size()));
  desc->reorder_data = htole32(reorder);
  std::memcpy(bytes.data() + IWX_RX_DESC_SIZE_V1, frame.data(), frame.size());
  return bytes;
}

void IwxRxTest::send_release(IwxDevice &dev, bool bar, uint16_t nssn) {
  const iwx_frame_release normal{3, 0, htole16(nssn)};
  const iwx_bar_frame_release from_bar{0, htole32((3u << 24) | nssn)};
  const size_t size = bar ? sizeof(from_bar) : sizeof(normal);
  std::vector<uint8_t> bytes(sizeof(iwx_rx_packet) + size);
  auto *pkt = reinterpret_cast<iwx_rx_packet *>(bytes.data());
  pkt->hdr.qid = 0x80;
  pkt->hdr.cmd = bar ? IWX_BAR_FRAME_RELEASE : IWX_FRAME_RELEASE;
  if (bar) std::memcpy(pkt->data, &from_bar, size);
  else std::memcpy(pkt->data, &normal, size);
  dev.handle_packet(bytes.data(), bytes.size());
}

void IwxRxTest::awdl_replacement(const std::vector<uint8_t> &mpdu) {
  {
    bool attempted = false;
    auto dev = std::make_unique<IwxDevice>([&](const std::string &line) {
      if (line.find("session refused on station") != std::string::npos) attempted = true;
    });
    dev->_mac_added = dev->_open = true;
    dev->_nic_locks = 1;
    dev->_cmd_slots.resize(2);
    dev->_cmdq.count = 2;
    dev->_cmdq.queued = 1; // Both REMOVE and ADD fail with ENOSPC.
    auto &p = dev->_legacy_peers[0];
    p.used = true;
    p.addr[0] = 2;
    p.valid = p.token[0] = 1;
    p.baid[0] = 3;
    dev->open_rx_reorder(3, 109, 64, RxReorder::kAwdlTimeoutUs);
    CHECK(!dev->add_rx_ba(p.addr, 0, 120, 32, 2) && attempted && !p.valid &&
          p.baid[0] == 0xff && !dev->_reorder.is_open(3) && dev->_nic_locks == 1,
          "legacy REMOVE failure clears local state and still attempts ADD");
    dev->_open = false;
  }
  enum class Remove { Be201Rejected, FirmwareDown, QueueFull, BzRejected };
  for (auto outcome : {Remove::Be201Rejected, Remove::FirmwareDown, Remove::QueueFull, Remove::BzRejected}) {
    bool add_attempted = false;
    auto dev = std::make_unique<IwxDevice>([&](const std::string &line) {
      if (line.find("BAID add refused") != std::string::npos) add_attempted = true;
    });
    dev->_be201_txagg = outcome == Remove::Be201Rejected;
    dev->_card.bz = true;
    dev->_mac_added = true;
    dev->_nic_locks = 1;
    dev->_open = true;
    dev->_fw_error = outcome == Remove::FirmwareDown;
    dev->_cmd_slots.resize(2);
    dev->_cmdq.count = 2;
    dev->_cmdq.queued = 1; // Force ENOSPC on any real submission, including the retry.
    auto &p = dev->_bz_peers[0];
    p.used = true;
    p.addr[0] = 2;
    p.valid = 1;
    p.baid[0] = 3;
    p.token[0] = 1;
    p.ssn[0] = 99;
    p.window[0] = 64;
    dev->open_rx_reorder(3, 109, 64, RxReorder::kAwdlTimeoutUs);
    uint16_t head = 0, window = 0;
    dev->_last_cmd_rx_seq = 7;
    if (outcome == Remove::QueueFull) {
      CHECK(dev->add_rx_ba(p.addr, 0, 120, 32, 1) && p.ssn[0] == 99 && p.window[0] == 64,
            "other Bz cards keep a same-token agreement despite changed SSN and window");
      dev->_be201_txagg = true;
      CHECK(!dev->add_rx_ba(p.addr, 0, 120, 32, 1),
            "BE201 attempts replacement even if the token is reused");
      dev->_be201_txagg = false;
    }
    if (outcome == Remove::Be201Rejected || outcome == Remove::BzRejected) {
      auto &slot = dev->_cmd_slots.front();
      slot.pending = slot.want_resp = true;
      std::vector<uint8_t> reply(sizeof(iwx_rx_packet));
      auto *pkt = reinterpret_cast<iwx_rx_packet *>(reply.data());
      pkt->len_n_flags = htole32(sizeof(pkt->hdr));
      pkt->hdr.qid = IWX_DQA_CMD_QUEUE;
      pkt->hdr.group_id = IWX_DATA_PATH_GROUP | IWX_CMD_FAILED_MSK;
      pkt->hdr.cmd = IWX_RX_BAID_ALLOCATION_CONFIG_CMD;
      dev->_deferred_rx_seq = 12;
      dev->handle_packet(reply.data(), reply.size());
      dev->_deferred_rx_seq = 13;
      const int result = dev->take_cmd_response(slot, nullptr);
      CHECK(!slot.pending && result == IwxDevice::kBaidRejected && dev->_last_cmd_rx_seq == 12,
            "failed BAID reply captures its own RX boundary");
      CHECK(dev->retire_bz_rx_ba_for_add(p, 0, result) == (outcome == Remove::BzRejected),
            "only other Bz cards retry ADD after explicit firmware rejection");
      dev->_cmdq.queued = 1;
    }
    if (outcome != Remove::Be201Rejected) {
      CHECK(!dev->add_rx_ba(p.addr, 0, 120, 32, 2) && dev->_nic_locks == 1,
            "failed firmware commands reject replacement and balance the NIC lock");
    }
    dev->_open = false;
    if (outcome != Remove::BzRejected) {
      CHECK(!add_attempted && p.valid == 1 && p.baid[0] == 3 && p.token[0] == 1 &&
            p.ssn[0] == 99 && p.window[0] == 64 &&
            dev->_reorder.session_state(3, head, window) && head == 109 && window == 64,
            "BE201 rejection or unsubmitted REMOVE preserves the RX agreement and reorder head");
    } else {
      CHECK(add_attempted && !p.valid && !dev->_reorder.is_open(3),
            "other Bz cards close local reorder and retry ADD after explicit rejection");
    }
  }
  for (bool bar : {false, true}) {
    auto dev = std::make_unique<IwxDevice>([](const std::string &) {});
    std::vector<uint16_t> delivered;
    dev->set_rx_handler([&](const RxFrame &f) {
      delivered.push_back(f.len >= 24 ? (f.data[22] | (f.data[23] << 8)) >> 4 : 0xffff);
    });
    const auto receive = [&](uint16_t sn, uint16_t nssn) {
      auto frame = mpdu;
      frame[22] = static_cast<uint8_t>(sn << 4);
      frame[23] = static_cast<uint8_t>(sn >> 4);
      const auto bytes = legacy_mpdu(frame, (3u << 24) | (uint32_t(sn) << 12) | nssn);
      dev->handle_mpdu(bytes.data(), bytes.size(), false);
    };

    // Simulate successful removal before a replacement ADD reuses the BAID.
    dev->open_rx_reorder(3, 109, 64, RxReorder::kAwdlTimeoutUs);
    dev->close_rx_reorder(3);

    // Firmware still reports the old session while ADD waits for its response.
    dev->_cmd_depth = 1;
    receive(110, 109);
    send_release(*dev, bar, 120);
    dev->_cmd_depth = 0;
    const auto &pending = dev->_deferred_rx;
    CHECK(pending.size() == 2 && pending.front().raw && pending.back().release && delivered.empty(),
          "AWDL ADD wait queues old MPDU and release after close");
    dev->open_rx_reorder(3, 99, 64, RxReorder::kAwdlTimeoutUs);
    CHECK(pending.size() == 2 && !pending.front().raw && pending.back().cancelled,
          "AWDL BAID reuse bypasses reorder for old MPDU and cancels release");
    dev->deliver_deferred();
    uint16_t head = 0, window = 0;
    const auto &ro = dev->_reorder;
    CHECK(pending.empty() && delivered == std::vector<uint16_t>{110} &&
          ro.session_state(3, head, window) && head == 99 && !ro.stats().notifications,
          "old AWDL RX leaves the negotiated SSN intact");
    for (uint16_t sn = 99; sn <= 105; ++sn) receive(sn, sn + 1);
    CHECK(delivered == std::vector<uint16_t>({110, 99, 100, 101, 102, 103, 104, 105}) &&
          ro.session_state(3, head, window) && head == 106 && !ro.stats().dropped_old,
          "replacement AWDL session delivers SN 99 through 105 in order without drops");

    dev->close_rx_reorder(3);
    delivered.clear();
    // Model one command poll. RX on either side of the reply shares the same queue.
    dev->_cmd_slots.resize(1);
    auto &slot = dev->_cmd_slots.front();
    slot.pending = slot.want_resp = true;
    dev->_cmd_depth = 1;
    receive(110, 109);
    send_release(*dev, bar, 120);
    std::vector<uint8_t> reply(sizeof(iwx_rx_packet) + sizeof(uint32_t));
    auto *pkt = reinterpret_cast<iwx_rx_packet *>(reply.data());
    pkt->len_n_flags = htole32(sizeof(pkt->hdr) + sizeof(uint32_t));
    pkt->hdr.qid = IWX_DQA_CMD_QUEUE;
    pkt->hdr.group_id = IWX_DATA_PATH_GROUP;
    pkt->hdr.cmd = IWX_RX_BAID_ALLOCATION_CONFIG_CMD;
    pkt->data[0] = 3;
    dev->handle_packet(reply.data(), reply.size());
    receive(100, 99);
    send_release(*dev, bar, 101);
    dev->_cmd_depth = 0;
    std::vector<uint8_t> response;
    CHECK(!slot.pending && !dev->take_cmd_response(slot, &response) && response == reply &&
          pending.size() == 4 && pending[1].seq == dev->_last_cmd_rx_seq &&
          pending[2].seq > dev->_last_cmd_rx_seq, "ADD captures the RX boundary before poll returns");
    dev->open_rx_reorder(3, 99, 64, RxReorder::kAwdlTimeoutUs, false, dev->_last_cmd_rx_seq);
    CHECK(pending.size() == 4 && !pending[0].raw && !pending[0].cancelled && pending[1].cancelled &&
          !pending[1].release && pending[2].raw && pending[3].release && !pending[3].cancelled,
          "only the pre-ADD MPDU and release are retired");
    const auto before = ro.stats();
    dev->deliver_deferred();
    CHECK(pending.empty() && delivered == std::vector<uint16_t>({110, 100}) &&
          ro.stats().held == before.held + 1 && ro.stats().released == before.released + 1 &&
          ro.stats().notifications == before.notifications + 1 &&
          ro.session_state(3, head, window) && head == 101,
          "post-ADD release delivers buffered SN 100 and advances the new head to 101");
  }
}

void IwxRxTest::close_reorder(const std::vector<uint8_t> &mpdu) {
  auto dev = std::make_unique<IwxDevice>([](const std::string &) {});
  std::vector<uint16_t> delivered;
  dev->set_rx_handler([&](const RxFrame &f) {
    delivered.push_back(f.len >= 24 ? (f.data[22] | (f.data[23] << 8)) >> 4 : 0xffff);
  });
  const auto receive = [&](uint16_t sn, uint16_t nssn, uint32_t flags = 0, uint32_t baid = 3) {
    auto frame = mpdu;
    frame[22] = static_cast<uint8_t>(sn << 4);
    frame[23] = static_cast<uint8_t>(sn >> 4);
    const auto bytes = legacy_mpdu(frame, flags | (baid << 24) | (uint32_t(sn) << 12) | nssn);
    dev->handle_mpdu(bytes.data(), bytes.size(), false);
  };

  dev->open_rx_reorder(3, 99, 64);
  receive(100, 99);
  CHECK(delivered.empty() && dev->_deferred_rx.empty(), "SN 100 waits in reorder for SN 99");
  dev->_cmd_depth = 1;
  receive(101, 99);
  receive(100, 99);
  dev->close_rx_reorder(3);
  CHECK(delivered.empty(), "REMOVE cannot deliver RX inside the command wait");
  dev->_cmd_depth = 0;
  dev->deliver_deferred();
  CHECK(delivered == std::vector<uint16_t>({100, 101}) && dev->_deferred_rx.empty(),
        "close merges buffered and deferred MPDUs in order and drops duplicate SN 100");

  dev->open_rx_reorder(3, 99, 64);
  receive(99, 100);
  receive(100, 101);
  receive(101, 102);
  uint16_t head = 0, window = 0;
  CHECK(delivered == std::vector<uint16_t>({100, 101, 99, 100, 101}) &&
        dev->_reorder.session_state(3, head, window) && head == 102,
        "reused BAID accepts the same sequence numbers independently");

  const auto recycle = [&](uint16_t start, uint16_t buffered, uint16_t deferred, uint16_t next, uint16_t size) {
    delivered.clear();
    dev->open_rx_reorder(3, start, size, RxReorder::kAwdlTimeoutUs);
    receive(buffered, start);
    CHECK(delivered.empty() && dev->_deferred_rx.empty(), "missing head holds the first MPDU");
    dev->_cmd_depth = 1;
    receive(deferred, start);
    CHECK(dev->_deferred_rx.size() == 1 && dev->_deferred_rx.front().raw,
          "BAID REMOVE wait defers the second MPDU");
    uint16_t final_ssn = 0, final_window = 0;
    CHECK(dev->close_rx_reorder(3, &final_ssn, &final_window) &&
          final_ssn == next && final_window == size && delivered.empty(),
          "TLC snapshot includes REMOVE-time MPDUs before close flushes the window");
    dev->open_rx_reorder(3, final_ssn, final_window, RxReorder::kAwdlTimeoutUs, true);
    dev->_cmd_depth = 0;
    dev->deliver_deferred();
    CHECK(delivered == std::vector<uint16_t>({buffered, deferred}),
          "TLC recycle delivers both old MPDUs in order");
    const auto old = dev->_reorder.stats().dropped_old;
    receive(deferred, next, IWX_RX_MPDU_REORDER_BA_OLD_SN);
    CHECK(dev->_reorder.stats().dropped_old == old + 1 && delivered.size() == 2,
          "first BA_OLD_SN retransmission after TLC restore is dropped");
    receive(deferred, next);
    CHECK(dev->_reorder.stats().dropped_old == old + 2 && delivered.size() == 2,
          "restored session drops a retransmission of the deferred MPDU");
    receive(next, next + 1);
    CHECK(delivered == std::vector<uint16_t>({buffered, deferred, next}),
          "restored session delivers the next MPDU immediately");
  };
  recycle(99, 100, 101, 102, 64);
  recycle(4094, 4095, 0, 1, 64);
  recycle(4094, 4095, 0, 1, 48);

  dev->close_rx_reorder(3);
  delivered.clear();
  dev->open_rx_reorder(3, 99, 64);
  receive(100, 99);
  dev->_cmd_depth = 1;
  const uint64_t rm_seq = dev->_deferred_rx_seq;
  receive(101, 0, 0, IWX_RX_REORDER_DATA_INVALID_BAID);
  CHECK(delivered.empty() && dev->_deferred_rx.size() == 1 && dev->_deferred_rx.front().seq > rm_seq,
        "only non-BAID SN 101 follows REMOVE in the same poll");
  dev->close_rx_reorder(3, nullptr, nullptr, UINT64_MAX, rm_seq);
  dev->_cmd_depth = 0;
  dev->deliver_deferred();
  CHECK(delivered == std::vector<uint16_t>({100, 101}), "REMOVE flushes SN 100 before non-BAID SN 101");

  // Failed REMOVE with no RX before the ADD reply, with and without BAID reuse.
  const auto replace = [&](uint8_t old_baid, bool late_old, const std::vector<uint16_t> &expected) {
    dev->close_rx_reorder(3);
    delivered.clear();
    dev->open_rx_reorder(old_baid, 99, 64, RxReorder::kStaTimeoutUs);
    dev->_sta_sta_added = true;
    dev->_sta_ba_tids = 1;
    dev->_sta_baid[0] = old_baid;
    const auto held = dev->_reorder.stats().held;
    receive(100, 99, 0, old_baid);
    dev->_fw_error = true;
    dev->_nic_locks = 1; // Fail REMOVE without hardware access.
    CHECK(!dev->sta_remove_rx_ba(0) && delivered.empty() && dev->_deferred_rx.empty() &&
          dev->_reorder.stats().held == held + 1 && dev->_reorder.is_open(old_baid),
          "failed STA REMOVE leaves SN 100 buffered behind missing SN 99");
    dev->_fw_error = false;
    dev->_nic_locks = 0;
    dev->_cmd_depth = 1;
    dev->_last_cmd_rx_seq = dev->_deferred_rx_seq;
    receive(101, 102); // Same poll, after the ADD reply.
    if (late_old) receive(99, 100, 0, old_baid); // Fill the old hole after new RX is queued.
    dev->_cmd_depth = 0;
    const auto &pending = dev->_deferred_rx;
    CHECK(pending.size() == (late_old ? 2u : 1u) && pending.front().raw &&
          pending.front().seq > dev->_last_cmd_rx_seq,
          "STA replacement has only post-ADD deferred RX");
    dev->sta_commit_rx_ba(0, 3, 101, 64, true, old_baid);
    if (late_old) {
      CHECK(!dev->_reorder.is_open(old_baid) && pending.size() == 3 &&
            pending.back().raw && pending.back().seq == dev->_last_cmd_rx_seq + 1,
            "STA replacement consumes late old-BAID RX before deferred delivery");
    }
    dev->deliver_deferred();
    CHECK(delivered == expected && pending.empty() &&
          dev->_reorder.session_state(3, head, window) && head == 102,
          "STA flush delivers old frames in order before post-ADD SN 101 and advances to 102");
  };
  replace(3, false, {100, 101});
  replace(4, false, {100, 101});
  replace(4, true, {99, 100, 101});

  dev->close_rx_reorder(3);
  delivered.clear();
  dev->open_rx_reorder(3, 100, 64);
  dev->_cmd_depth = 1;
  dev->handle_frame_release(5, 1);
  dev->retire_deferred_rx_baid(5, dev->_deferred_rx_seq);
  receive(50, 51, 0, 4);
  const auto prefix = dev->_deferred_rx_seq;
  for (uint16_t sn = 100; sn < 612; ++sn) receive(sn, sn + 1);
  receive(60, 61, 0, 4);
  const auto suffix = dev->_deferred_rx_seq;
  const auto &queue = dev->_deferred_rx;
  CHECK(queue.size() == 515 && queue.front().cancelled, "REMOVE has 512 raw MPDUs and a retired release");
  dev->close_rx_reorder(3);
  CHECK(queue.size() == 514 && queue.front().seq == prefix && queue.back().seq == suffix &&
        std::none_of(queue.begin(), queue.end(), [](const auto &d) { return d.cancelled; }) &&
        std::all_of(queue.begin() + 1, queue.end() - 1, [](const auto &d) { return !d.raw && !d.seq; }),
        "REMOVE frees all replay slots and preserves the original RX boundary and survivor sequences");
  const auto notifications = dev->_reorder.stats().notifications;
  for (uint16_t sn = 701; sn < 1211; sn += 2) {
    receive(sn, sn - 1);
    send_release(*dev, false, sn + 1);
  }
  CHECK(queue.size() == 1024 && queue[514].raw && queue.back().release && queue.back().seq == suffix + 510,
        "ADD poll fits 255 new MPDUs and FRAME_RELEASE pairs up to the queue limit");
  dev->open_rx_reorder(3, 700, 64, RxReorder::kStaTimeoutUs, false, suffix);
  dev->_cmd_depth = 0;
  dev->deliver_deferred();
  std::vector<uint16_t> expected{50};
  for (uint16_t sn = 100; sn < 612; ++sn) expected.push_back(sn);
  expected.push_back(60);
  for (uint16_t sn = 701; sn < 1211; sn += 2) expected.push_back(sn);
  CHECK(queue.empty() && delivered == expected && dev->_reorder.stats().notifications == notifications + 255 &&
        dev->_reorder.session_state(3, head, window) && head == 1210,
        "all old and new MPDUs arrive in order and every new release advances the reused BAID");
}

void IwxRxTest::releases(const std::vector<uint8_t> &mpdu) {
  for (bool bar : {false, true}) {
    {
      unsigned data_logs = 0, release_logs = 0;
      auto dev = std::make_unique<IwxDevice>([&](const std::string &line) {
        if (line.find("deferred RX overflow: dropping data") != std::string::npos) ++data_logs;
        if (line.find("deferred RX overflow: dropping FRAME_RELEASE") != std::string::npos) ++release_logs;
      });
      constexpr auto data = IwxDevice::kMaxDeferredRxData;
      constexpr auto total = IwxDevice::kMaxDeferredRxTotal;
      const auto filler = legacy_mpdu(mpdu, 0x7f000000u);
      const auto held = legacy_mpdu(mpdu, (3u << 24) | (100u << 12) | 99u);
      auto &ro = dev->_reorder;
      ro.open(3, 99, 64);
      unsigned delivered = 0;
      dev->set_rx_handler([&](const RxFrame &) { ++delivered; });
      dev->_cmd_depth = 1;
      for (size_t i = 1; i < data; ++i) dev->handle_mpdu(filler.data(), filler.size(), false);
      dev->handle_mpdu(held.data(), held.size(), false);
      dev->handle_mpdu(filler.data(), filler.size(), false);
      RxFrame ready{};
      ready.data = mpdu.data();
      ready.len = mpdu.size();
      dev->emit_rx(ready);
      const auto &q = dev->_deferred_rx;
      CHECK(q.size() == 1024 && dev->_deferred_rx_data_drops == 2 && data_logs == 1,
            "raw and delivered data share the bounded budget and log only the first drop");
      send_release(*dev, bar, 101);
      CHECK(q.size() == data + 1 && q[data - 1].raw && q.back().release &&
            q.back().release_nssn == 101 && q.back().seq == q[data - 1].seq + 1 &&
            !dev->_deferred_rx_release_drops && !delivered,
            "release after 1024 MPDUs retains its FIFO position in reserved space");
      constexpr auto reserve = total - data;
      for (size_t i = 1; i < reserve + 2; ++i) send_release(*dev, bar, uint16_t(101 + i));
      CHECK(q.size() == total && q.back().release_nssn == 100 + reserve &&
            dev->_deferred_rx_release_drops == 2 && release_logs == 1,
            "release overflow preserves the FIFO, counts both drops and logs once");
      dev->_cmd_depth = 0;
      dev->deliver_deferred();
      uint16_t head = 0, window = 0;
      CHECK(q.empty() && delivered == data && !ro.stats().dropped_old &&
            ro.stats().notifications == reserve && ro.session_state(3, head, window) &&
            head == 100 + reserve,
            "full FIFO releases held SN 100 and applies every admitted notification in order");
    }
    for (bool release_first : {false, true}) {
      auto dev = std::make_unique<IwxDevice>([](const std::string &) {});
      unsigned delivered = 0, empty = 0;
      dev->set_rx_handler([&](const RxFrame &f) {
        if (!f.len) ++empty;
        else if (f.len == mpdu.size() && !std::memcmp(f.data, mpdu.data(), f.len)) ++delivered;
      });
      const auto release = [&](uint16_t nssn) { send_release(*dev, bar, nssn); };
      const auto bytes = legacy_mpdu(mpdu, (3u << 24) | (100u << 12) | 99u);

      auto &ro = dev->_reorder;
      ro.open(3, 99, 64); // Leave a hole so only the release can deliver SN 100.
      dev->_cmd_depth = 1;
      if (release_first) release(101);
      dev->handle_mpdu(bytes.data(), bytes.size(), false);
      if (!release_first) release(101);
      uint16_t head = 0, window = 0;
      CHECK(dev->_deferred_rx.size() == 2 && !delivered && ro.session_state(3, head, window) && head == 99,
            "command defers both MPDU and release");
      dev->_cmd_depth = 0;
      dev->deliver_deferred();
      CHECK(ro.session_state(3, head, window) && head == 101 && !empty &&
            delivered == unsigned(!release_first) && ro.stats().dropped_old == unsigned(release_first),
            release_first ? "release before MPDU drops stale SN 100" : "MPDU before release delivers SN 100");

      dev->_cmd_depth = 1;
      release(150);
      dev->close_rx_reorder(3);
      CHECK(dev->_deferred_rx.empty(), "BAID retirement immediately removes the replayed notification");
      ro.open(3, 10, 64);
      dev->_cmd_depth = 0;
      dev->deliver_deferred();
      CHECK(dev->_deferred_rx.empty() && !empty && ro.session_state(3, head, window) && head == 10,
            "REMOVE cancels deferred release without empty delivery or advancing reused BAID");

      // Exercise a failed firmware REMOVE, then commit the successful ADD
      // response shared by MLD and legacy. BAID 3 may be reused or reassigned.
      const uint8_t old = release_first ? 4 : 3;
      if (old != 3) {
        ro.close(3);
        ro.open(old, 10, 64);
      }
      dev->_sta_sta_added = true;
      dev->_sta_ba_tids = 1;
      dev->_sta_baid[0] = old;
      dev->_cmd_depth = 1;
      dev->_fw_error = true;
      dev->_nic_locks = 1; // Avoid hardware access while send_cmd returns ENXIO.
      dev->handle_mpdu(bytes.data(), bytes.size(), false);
      release(120);
      CHECK(!dev->sta_remove_rx_ba(0) && dev->_sta_ba_tids == 1 && dev->_sta_baid[0] == old,
            "failed REMOVE leaves the original TID open");
      dev->sta_commit_rx_ba(0, 3, 99, 64, dev->_sta_ba_tids & 1, dev->_sta_baid[0]);
      // Only reuse replays the MPDU and release during close. Otherwise
      // open invalidates the new BAID's old RX for plain delivery.
      const auto &pending = dev->_deferred_rx;
      CHECK(pending.size() == (old == 3 ? 1u : 2u) && !pending.front().raw &&
            !pending.front().cancelled && !pending.back().release &&
            (old == 3 ? !pending.front().seq : pending.back().cancelled && !ro.session_state(old, head, window)),
            "ADD retires the previous session and invalidates queued RX for its allocated BAID");
      dev->_cmd_depth = 0;
      dev->deliver_deferred();
      CHECK(ro.session_state(3, head, window) && head == 99 && !empty && delivered == 1u + !release_first,
            "old MPDU bypasses new reorder session and stale release cannot advance it");

      // After failed REMOVE, closing the old window must also respect the ADD boundary.
      dev->_cmd_depth = 1;
      release(120);
      dev->_last_cmd_rx_seq = dev->_deferred_rx_seq;
      dev->handle_mpdu(bytes.data(), bytes.size(), false);
      release(101);
      dev->sta_commit_rx_ba(0, 3, 99, 64, true, 3);
      CHECK(pending.size() == 2 && pending[0].raw && pending[1].release,
            "STA close leaves post-ADD RX for the reused BAID");
      dev->_cmd_depth = 0;
      dev->deliver_deferred();
      CHECK(ro.session_state(3, head, window) && head == 101 && delivered == 2u + !release_first,
            "STA replacement window processes the new MPDU and release");

      auto &peer = dev->_bz_peers[0];
      peer.used = true;
      peer.valid = 0x81;
      peer.baid[0] = 3;
      peer.baid[7] = 5;
      ro.open(5, 99, 64);
      dev->_cmd_depth = 1;
      release(101);
      dev->handle_frame_release(5, 101);
      CHECK(!dev->late_listener() && dev->bz_peer_remove(0, false) && !peer.used &&
            !ro.session_state(3, head, window) && !ro.session_state(5, head, window) &&
            dev->_deferred_rx.empty(), "peer discard retires all failed BAID removals");
    }
  }
}

void IwxRxTest::batch(const std::vector<uint8_t> &mpdu) {
  auto dev = std::make_unique<IwxDevice>([](const std::string &) {});
  uint64_t free_ring[2]{};
  uint8_t buffers[2][512]{};
  dev->_rx_free.va = reinterpret_cast<uint8_t *>(free_ring);
  dev->_rx_buf_bytes = sizeof(buffers[0]);
  for (auto &buf : buffers) dev->_rx_bufs.push_back({buf, 0, sizeof(buf)});
  const auto packet = [](uint8_t *dst, uint8_t cmd, const void *data, size_t size) {
    auto *pkt = reinterpret_cast<iwx_rx_packet *>(dst);
    pkt->len_n_flags = htole32(static_cast<uint32_t>(sizeof(pkt->hdr) + size));
    pkt->hdr.qid = 0x80;
    pkt->hdr.cmd = cmd;
    std::memcpy(pkt->data, data, size);
    return roundup(sizeof(*pkt) + size, IWX_FH_RSCSR_FRAME_ALIGN);
  };
  std::vector<uint8_t> mgmt(24);
  mgmt[0] = 0xd0; // Action frame
  const auto first = legacy_mpdu(mgmt, 0x7f000000u);
  const auto second = legacy_mpdu(mpdu, (3u << 24) | (100u << 12) | 99u);
  const auto next = packet(buffers[0], IWX_REPLY_RX_MPDU_CMD, first.data(), first.size());
  packet(buffers[0] + next, IWX_REPLY_RX_MPDU_CMD, second.data(), second.size());
  const iwx_frame_release release{3, 0, htole16(101)};
  packet(buffers[1], IWX_FRAME_RELEASE, &release, sizeof(release));

  auto &ro = dev->_reorder;
  ro.open(3, 99, 64);
  unsigned actions = 0, delivered = 0;
  dev->set_rx_handler([&](const RxFrame &f) {
    if (f.len == mgmt.size() && f.data[0] == 0xd0) {
      ++actions;
      ++dev->_cmd_depth;
      dev->handle_rb(1);
      --dev->_cmd_depth;
      CHECK(dev->_deferred_rx.size() == 2 && dev->_deferred_rx.front().raw &&
            dev->_deferred_rx.back().release, "nested release follows SN 100 in hardware order");
    } else if (actions == 1 && f.len == mpdu.size() && !std::memcmp(f.data, mpdu.data(), f.len)) {
      ++delivered;
    }
  });
  dev->handle_rb(0);
  CHECK(!actions && dev->_deferred_rx.size() == 2, "both packets queued before the first callback");
  dev->deliver_deferred();
  uint16_t head = 0, window = 0;
  CHECK(actions == 1 && delivered == 1 && !ro.stats().dropped_old && dev->_deferred_rx.empty() &&
        ro.session_state(3, head, window) && head == 101, "nested release delivers SN 100 after the batch");

  const auto encoded = [&](unsigned sn, unsigned nssn) {
    auto frame = mpdu;
    frame[22] = static_cast<uint8_t>(sn << 4);
    frame[23] = static_cast<uint8_t>(sn >> 4);
    return legacy_mpdu(frame, (3u << 24) | (sn << 12) | nssn);
  };
  const auto receive = [&](unsigned sn, unsigned nssn) {
    const auto bytes = encoded(sn, nssn);
    dev->handle_mpdu(bytes.data(), bytes.size(), false);
  };
  iwx_rb_status status{};
  dev->_rx_stat.va = reinterpret_cast<uint8_t *>(&status);
  dev->_last_rx_doorbell = 0; // One completion, no MMIO.
  const auto nested = encoded(102, 103);
  std::memset(buffers[0], 0, sizeof(buffers[0]));
  packet(buffers[0], IWX_REPLY_RX_MPDU_CMD, nested.data(), nested.size());
  std::vector<unsigned> order;
  dev->set_rx_handler([&](const RxFrame &f) {
    const unsigned sn = (f.data[22] | (f.data[23] << 8)) >> 4;
    order.push_back(sn);
    if (sn == 100 && !dev->_rx_cur) {
      ++dev->_cmd_depth;
      status.closed_rb_num = htole16(1);
      CHECK(dev->poll() == 1, "nested command polls SN 102");
      --dev->_cmd_depth;
    }
  });
  ro.open(3, 99, 64);
  receive(100, 99);
  receive(101, 99);
  dev->handle_frame_release(3, 102);
  CHECK(order == std::vector<unsigned>({100, 101, 102}), "nested poll follows the entire direct release");

  for (bool hole_fill : {false, true}) {
    order.clear();
    ro.open(3, hole_fill ? 100 : 99, 64);
    if (!hole_fill) receive(100, 99);
    receive(101, hole_fill ? 100 : 99);
    ++dev->_cmd_depth;
    if (hole_fill) receive(100, 102);
    else dev->handle_frame_release(3, 102);
    receive(103, 104);
    --dev->_cmd_depth;
    dev->deliver_deferred();
    CHECK(order == std::vector<unsigned>({100, 101, 103}) && dev->_deferred_rx.empty(),
          "deferred release or hole fill precedes the next queued MPDU");
  }
  dev->_rx_stat = {};
}
