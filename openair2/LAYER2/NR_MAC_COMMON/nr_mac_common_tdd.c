/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 */

#include "nr_mac_common.h"
#include "common/utils/nr/nr_common.h"

#define MAX_NUM_PERIODS 8

uint16_t get_ul_bitmap(const frame_structure_t *fs, int slot)
{
  const int slot_period = slot % fs->numb_slots_period;
  const tdd_bitmap_t *bm = &fs->period_cfg.tdd_slot_bitmap[slot_period];
  /* For some reason, we only store the number of symbols if it's mixed */
  const int num_ul_symbols = bm->slot_type == TDD_NR_MIXED_SLOT ? bm->num_ul_symbols : 14;
  return SL_to_bitmap(14 - num_ul_symbols, num_ul_symbols);
}

int get_slots_per_frame_from_scs(int scs)
{
  const int nr_slots_per_frame[5] = {10, 20, 40, 80, 160};
  return nr_slots_per_frame[scs];
}

const float tdd_ms_period_pattern[] = {0.5, 0.625, 1.0, 1.25, 2.0, 2.5, 5.0, 10.0};
const float tdd_ms_period_ext[] = {3.0, 4.0};

/**
 * @brief Retrieves the periodicity in milliseconds for the given TDD pattern
 *        depending on the presence of the extension
 * @param pattern Pointer to the NR_TDD_UL_DL_Pattern_t pattern structure
 * @return Periodicity value in milliseconds.
 */
static float get_tdd_periodicity(const NR_TDD_UL_DL_Pattern_t *pattern)
{
  if (!pattern->ext1 || !pattern->ext1->dl_UL_TransmissionPeriodicity_v1530) {
    LOG_D(NR_MAC, "Setting TDD configuration period to dl_UL_TransmissionPeriodicity %ld\n", pattern->dl_UL_TransmissionPeriodicity);
    return tdd_ms_period_pattern[pattern->dl_UL_TransmissionPeriodicity];
  } else {
    LOG_D(NR_MAC,
          "Setting TDD configuration period to dl_UL_TransmissionPeriodicity_v1530 %ld\n",
          *pattern->ext1->dl_UL_TransmissionPeriodicity_v1530);
    return tdd_ms_period_ext[*pattern->ext1->dl_UL_TransmissionPeriodicity_v1530];
  }
}

/**
 * @brief Determines the TDD period index based on pattern periodicities
 * @note  Not applicabile to pattern extension
 * @param tdd Pointer to the NR_TDD_UL_DL_ConfigCommon_t containing patterns
 * @return Index of the TDD period in tdd_ms_period_pattern, -1 if the period is not supported
 */
int get_tdd_period_idx(NR_TDD_UL_DL_ConfigCommon_t *tdd)
{
  int tdd_period_idx = -1;
  float pattern1_ms = get_tdd_periodicity(&tdd->pattern1);
  float pattern2_ms = tdd->pattern2 ? get_tdd_periodicity(tdd->pattern2) : 0.0;
  // Find matching TDD period in the predefined list of periodicities
  for (int i = 0; i < MAX_NUM_PERIODS; i++) {
    if ((pattern1_ms + pattern2_ms) == tdd_ms_period_pattern[i]) {
      tdd_period_idx = i;
      LOG_I(NR_MAC,
            "TDD period index = %d, based on the sum of dl_UL_TransmissionPeriodicity "
            "from Pattern1 (%f ms) and Pattern2 (%f ms): Total = %f ms\n",
            tdd_period_idx,
            pattern1_ms,
            pattern2_ms,
            pattern1_ms + pattern2_ms);
      break;
    }
  }
  if (tdd_period_idx < 0)
    LOG_E(NR_MAC, "TDD period of %f ms + %f ms not supported\n", pattern1_ms, pattern2_ms);
  return tdd_period_idx;
}

/**
 * @brief Fills the slot bitmap for one TDD pattern
 *
 * The DL symbols start at the beginning of the pattern and the UL symbols stop at its end. What is
 * between them is flexible: the slots that are not fully DL or UL are mixed slots.
 *
 * @param pattern NR_TDD_UL_DL_Pattern_t configuration containing TDD slots and symbols configuration
 * @param scs_shift subcarrier spacing of the carrier relative to the reference one of the pattern
 * @param pc period configuration to update
 * @param first_slot position in the slot bitmap to start from
 * @param num_slots number of slots of the pattern
 *
 * @return false if the DL and UL symbols do not fit in the pattern
 */
static bool set_tdd_bmap_period(const NR_TDD_UL_DL_Pattern_t *pattern,
                                int scs_shift,
                                tdd_period_config_t *pc,
                                int first_slot,
                                int num_slots)
{
  const int dl_symbols = (pattern->nrofDownlinkSlots * NR_SYMBOLS_PER_SLOT + pattern->nrofDownlinkSymbols) << scs_shift;
  const int ul_symbols = (pattern->nrofUplinkSlots * NR_SYMBOLS_PER_SLOT + pattern->nrofUplinkSymbols) << scs_shift;

  for (int i = 0; i < num_slots; i++) {
    const int dl = min(max(dl_symbols - i * NR_SYMBOLS_PER_SLOT, 0), NR_SYMBOLS_PER_SLOT);
    const int ul = min(max(ul_symbols - (num_slots - 1 - i) * NR_SYMBOLS_PER_SLOT, 0), NR_SYMBOLS_PER_SLOT - dl);
    tdd_bitmap_t *bitmap = &pc->tdd_slot_bitmap[first_slot + i];
    *bitmap = (tdd_bitmap_t){.slot_type = TDD_NR_MIXED_SLOT, .num_dl_symbols = dl, .num_ul_symbols = ul};
    if (dl == NR_SYMBOLS_PER_SLOT)
      bitmap->slot_type = TDD_NR_DOWNLINK_SLOT;
    else if (ul == NR_SYMBOLS_PER_SLOT)
      bitmap->slot_type = TDD_NR_UPLINK_SLOT;
    // mixed slots with DL symbols are counted as DL slots, mixed slots with UL symbols are counted as UL slots
    pc->num_dl_slots += dl > 0;
    pc->num_ul_slots += ul > 0;
  }

  LOG_I(NR_MAC,
        "Set TDD configuration period to: %d DL slots, %d UL slots, %d slots per period (NR_TDD_UL_DL_Pattern is %ld DL slots, %ld "
        "UL slots, %ld DL symbols, %ld UL symbols)\n",
        pc->num_dl_slots,
        pc->num_ul_slots,
        num_slots,
        pattern->nrofDownlinkSlots,
        pattern->nrofUplinkSlots,
        pattern->nrofDownlinkSymbols,
        pattern->nrofUplinkSymbols);
  return dl_symbols + ul_symbols <= num_slots * NR_SYMBOLS_PER_SLOT;
}

/**
 * @brief Configures TDD patterns (1 or 2) in the frame structure
 *
 * @param mu numerology
 * @param tdd NR_TDD_UL_DL_ConfigCommon_t pointer containing pattern1 and pattern2
 * @param fs  Pointer to the frame structure to update with the configured TDD patterns.
 *
 * @return false if the patterns do not fit in the TDD period
 */
static bool config_tdd_patterns(int mu, const NR_TDD_UL_DL_ConfigCommon_t *tdd, frame_structure_t *fs)
{
  tdd_period_config_t *pc = &fs->period_cfg;
  pc->num_dl_slots = 0;
  pc->num_ul_slots = 0;
  const int scs_shift = max(mu - (int)tdd->referenceSubcarrierSpacing, 0);
  int slots_p1 = fs->numb_slots_period;
  if (tdd->pattern2)
    slots_p1 = min(slots_p1, get_tdd_periodicity(&tdd->pattern1) * fs->numb_slots_frame / 10);
  bool valid = set_tdd_bmap_period(&tdd->pattern1, scs_shift, pc, 0, slots_p1);
  if (tdd->pattern2)
    valid &= set_tdd_bmap_period(tdd->pattern2, scs_shift, pc, slots_p1, fs->numb_slots_period - slots_p1);
  return valid;
}

/**
 * @brief Configures the frame structure and the NFAPI config request
 *        depending on the duplex mode. If TDD, does the TDD patterns
 *        and TDD periods configuration.
 *
 * @param mu numerology
 * @param scc pointer to scc
 * @param tdd_period TDD period
 * @param frame_type type of frame structure (FDD or TDD)
 * @param fs  pointer to the frame structure to update
 *
 * @return false if the TDD configuration is wrong: fs is then usable, but does not follow it
 */
bool config_frame_structure(int mu,
                            const NR_TDD_UL_DL_ConfigCommon_t *tdd_UL_DL_ConfigurationCommon,
                            uint8_t tdd_period,
                            uint8_t frame_type,
                            frame_structure_t *fs)
{
  fs->numb_slots_frame = get_slots_per_frame_from_scs(mu);
  fs->frame_type = frame_type;
  bool valid = true;
  if (frame_type == TDD) {
    fs->numb_period_frame = get_nb_periods_per_frame(tdd_period);
    if (fs->numb_slots_frame % fs->numb_period_frame) { // period too short for this numerology
      fs->numb_period_frame = 1;
      valid = false;
    }
    fs->numb_slots_period = fs->numb_slots_frame / fs->numb_period_frame;
    AssertFatal(fs->numb_slots_period <= MAX_NUM_SLOTS_ALLOWED, "numerology %d not supported\n", mu);
    valid &= config_tdd_patterns(mu, tdd_UL_DL_ConfigurationCommon, fs);
    if (!valid)
      LOG_E(NR_MAC, "Wrong TDD configuration for numerology %d\n", mu);
  } else { // FDD
    fs->numb_period_frame = 1;
    fs->numb_slots_period = fs->numb_slots_frame;
  }
  AssertFatal(fs->numb_period_frame > 0, "Frame configuration cannot be configured!\n");
  return valid;
}

/**
 * @brief Returns true for:
 *        (1) FDD
 *        (2) Mixed slot with UL symbols
 *        (3) Full UL slot
 */
bool is_ul_slot(const slot_t slot, const frame_structure_t *fs)
{
  if (fs->frame_type == FDD)
    return true;
  const tdd_period_config_t *pc = &fs->period_cfg;
  slot_t s = get_slot_idx_in_period(slot, fs);
  return ((is_mixed_slot(s, fs) && pc->tdd_slot_bitmap[s].num_ul_symbols)
          || (pc->tdd_slot_bitmap[s].slot_type == TDD_NR_UPLINK_SLOT));
}

/**
 * @brief Returns true for:
 *        (1) FDD
 *        (2) Mixed slot with DL symbols
 *        (3) Full DL slot
 */
bool is_dl_slot(const slot_t slot, const frame_structure_t *fs)
{
  if (fs->frame_type == FDD)
    return true;
  const tdd_period_config_t *pc = &fs->period_cfg;
  slot_t s = get_slot_idx_in_period(slot, fs);
  return ((is_mixed_slot(s, fs) && pc->tdd_slot_bitmap[s].num_dl_symbols)
          || (pc->tdd_slot_bitmap[s].slot_type == TDD_NR_DOWNLINK_SLOT));
}

/**
 * @brief Returns true for:
 *        (1) Mixed slot with DL and/or UL symbols
 */
bool is_mixed_slot(const slot_t slot, const frame_structure_t *fs)
{
  if (fs->frame_type == FDD)
    return false;
  slot_t s = get_slot_idx_in_period(slot, fs);
  const tdd_period_config_t *pc = &fs->period_cfg;
  return pc->tdd_slot_bitmap[s].slot_type == TDD_NR_MIXED_SLOT;
}

/* True if the slot can carry any uplink reception: an UL slot, or any MIXED one.
 * is_ul_slot() alone is not enough because it also requires num_ul_symbols > 0
 * on a MIXED slot, so a MIXED slot with none would be missed -- the PHY treats
 * every UL/MIXED slot as an uplink slot, and anything that must line up with it
 * (e.g. the sensing publish) needs the same predicate. */
bool is_ul_or_mixed_slot(const slot_t slot, const frame_structure_t *fs)
{
  return is_ul_slot(slot, fs) || is_mixed_slot(slot, fs);
}
