/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 */

/* The scheduler must stay within the size of the FAPI messages, and go without a transmission when no beam
 * is free, whatever the number of beams and UEs. */

#include <stdio.h>
#include <stdlib.h>

#include "common/ran_context.h"
#include "common/utils/assertions.h"
#include "common/utils/oai_asn1.h"
#include "executables/softmodem-common.h"
#include "LAYER2/NR_MAC_gNB/mac_proto.h"
#include "LAYER2/NR_MAC_gNB/nr_mac_cell.h"
#include "LAYER2/NR_MAC_gNB/nr_mac_gNB.h"
#include "LAYER2/NR_MAC_gNB/nr_radio_config.h"
#include "NR_PHY_INTERFACE/NR_IF_Module.h"

// nr_unitary_defs.h defines functions: it can be included only once in the test
void fill_scc_sim(NR_ServingCellConfigCommon_t *scc, uint64_t *ssb_bitmap, int N_RB_DL, int N_RB_UL, int mu_dl, int mu_ul);
void prepare_scc(NR_ServingCellConfigCommon_t *scc);
void fix_scc(NR_ServingCellConfigCommon_t *scc, uint64_t ssbmap);
// in test_nr_mac_gnb_common.c
void add_common_search_spaces(NR_ServingCellConfigCommon_t *scc);

static nr_cell_sched_t *create_cell(uint64_t ssb_bitmap, int beams_per_period, bool ue_without_ra)
{
  NR_ServingCellConfigCommon_t *scc = calloc_or_fail(1, sizeof(*scc));
  prepare_scc(scc);
  uint64_t sim_bitmap;
  fill_scc_sim(scc, &sim_bitmap, 106, 106, 1, 1);
  fix_scc(scc, ssb_bitmap);
  add_common_search_spaces(scc);

  const nr_mac_config_t conf = {
      .pdsch_AntennaPorts = {.N1 = 1, .N2 = 1, .XP = 1},
      .pusch_AntennaPorts = 1,
      .min_k1 = 6,
      .min_k2 = 6,
      .num_dlharq = 16,
      .num_ulharq = 16,
      .max_num_rsrp = 1,
      .maxMIMO_layers = 1,
      .timer_config = {.sr_TransMax = 64, .t300 = 400, .t301 = 400, .t304 = 2000, .t310 = 2000, .n310 = 10, .t311 = 3000, .n311 = 1, .t319 = 400},
      .num_agg_level_candidates = {0, 6, 0, 0, 0},
      .spatial_stream_index = {0, 1, 2, 3},
      .beam_config = {.beam_duration = 1, .beams_per_period = beams_per_period, .bf_method = BF_METHOD_DAS},
  };

  const nr_rlc_configuration_t rlc_config = {0};
  RC.nb_nr_macrlc_inst = 1;
  gNB_MAC_INST *mac = mac_top_init_gNB(ngran_gNB, &rlc_config);
  get_softmodem_params()->phy_test = ue_without_ra; // after the MAC has chosen the default schedulers
  nr_cell_sched_t *cell = nr_mac_cell_alloc(mac, scc);
  nr_mac_cell_config_scc(cell, scc, &conf);
  return cell;
}

int test_ssb_without_beam(void)
{
  nr_cell_sched_t *cell = create_cell(0x3, 1, false);
  nfapi_nr_dl_tti_request_t *dl_req = calloc_or_fail(1, sizeof(*dl_req));
  schedule_nr_mib(cell, 0, 0, dl_req);
  const int num_ssb = dl_req->dl_tti_request_body.nPDUs;
  free(dl_req);
  return num_ssb;
}

int test_sib1_tx_req_full(void)
{
  nr_cell_sched_t *cell = create_cell(0x1, 1, false);
  const plmn_id_t plmn = {.mcc = 1, .mnc = 1, .mnc_digit_length = 2};
  nr_mac_configure_sib1(cell, &plmn, 12345678, 1);

  NR_Sched_Rsp_t *rsp = calloc_or_fail(1, sizeof(*rsp));
  int num_sib1[2] = {0};
  for (int full = 0; full < 2; full++) {
    for (int slot = 0; slot < 4 * cell->frame_structure.numb_slots_frame; slot++) {
      const int f = slot / cell->frame_structure.numb_slots_frame;
      const int s = slot % cell->frame_structure.numb_slots_frame;
      reset_sched_response(rsp, f, s, 0, 0);
      clear_nr_nfapi_information(cell, f, s);
      const int used = full ? NFAPI_NR_MAX_TX_REQUEST_PDUS : 0;
      rsp->TX_req.Number_of_PDUs = used;
      memset(cell->common_channels.vrb_map[0], 0, sizeof(uint16_t) * MAX_BWP_SIZE);
      schedule_nr_mib(cell, f, s, &rsp->DL_req);
      schedule_nr_sib1(cell, f, s, &rsp->DL_req, &rsp->TX_req);
      num_sib1[full] += rsp->TX_req.Number_of_PDUs - used;
    }
  }
  free(rsp);
  AssertFatal(num_sib1[0] > 0, "no SIB1 even with room for it\n");
  return num_sib1[1];
}

// number of PRACH PDUs in 16 frames, when the only beam of each slot is taken by another direction or not
static int count_prach(nr_cell_sched_t *cell, bool taken)
{
  const int slots_frame = cell->frame_structure.numb_slots_frame;
  int num_prach = 0;
  for (int frame = 0; frame < 16; frame++) {
    for (int slot = 0; slot < slots_frame; slot++) {
      cell->beam_info.beam_allocation[0][slot] = -1;
      if (taken)
        beam_allocation_procedure(&cell->beam_info, frame, slot, 5, slots_frame);
      nfapi_nr_ul_tti_request_t *req = &cell->UL_tti_req_ahead[ul_buffer_index(frame, slot, slots_frame, cell->UL_tti_req_ahead_size)];
      req->n_pdus = 0;
      schedule_nr_prach(RC.nrmac[0], cell, frame, slot);
      num_prach += req->n_pdus;
      memset(cell->common_channels.vrb_map_UL[0], 0, sizeof(uint16_t) * MAX_BWP_SIZE * cell->vrb_map_UL_size);
    }
  }
  return num_prach;
}

int test_prach_without_beam(void)
{
  nr_cell_sched_t *cell = create_cell(0x1, 1, false);
  AssertFatal(count_prach(cell, false) > 0, "no PRACH even with a free beam\n");
  return count_prach(cell, true);
}

/* num_ue UEs over 4 beams, all with UL and DL to schedule in the same slot */
int test_dci_per_coreset(int num_ue, int *num_ul_dci, int *num_dl_dci, int *num_tx_req)
{
  const int num_beams = 4;
  nr_cell_sched_t *cell = create_cell(0xf, num_beams, true);
  gNB_MAC_INST *mac = RC.nrmac[0];
  NR_ServingCellConfigCommon_t *scc = cell->common_channels.ServingCellConfigCommon;
  NR_UE_NR_Capability_t *cap = calloc_or_fail(1, sizeof(*cap));
  prepare_sim_uecap(cap, scc, 1, 106, 0, 0);
  const NR_feature_set_ids_t fs_ids = {.dl_feature_set_percc_id = 1, .ul_feature_set_percc_id = 1};

  for (int i = 0; i < num_ue; i++) {
    const rnti_t rnti = 0x1000 + i;
    const int beam = i % num_beams;
    NR_CellGroupConfig_t *cg = get_default_secondaryCellGroup(scc, cap, &fs_ids, 0, 1, &cell->radio_config, cell, i, beam);
    cg->spCellConfig->reconfigurationWithSync = get_reconfiguration_with_sync(rnti, i, cell, 0);
    if (!nr_mac_add_test_ue(mac, cell, rnti, cg))
      return -1;
    NR_UE_info_t *UE = find_connected_nr_ue(&mac->UE_info, rnti);
    UE->UE_beam_index = beam;
    UE->UE_sched_ctrl.sr_cnt = 1;
    UE->UE_sched_ctrl.ta_apply = true;
  }
  get_softmodem_params()->phy_test = 0;
  cell->min_grant_prb = 5;
  cell->dl_bler.harq_round_max = 4;
  cell->ul_bler.harq_round_max = 4;

  NR_Sched_Rsp_t *rsp = calloc_or_fail(1, sizeof(*rsp));
  const nr_sched_slot_ctx_t slot_ctx = nr_mac_get_slot_ctx(cell);
  NR_SCHED_LOCK(&mac->sched_lock);
  const int slot = 1; // neither SSB nor SIB1
  reset_sched_response(rsp, 0, slot, 0, 0);
  clear_nr_nfapi_information(cell, 0, slot);
  for (int b = 0; b < num_beams; b++)
    memset(cell->common_channels.vrb_map[b], 0, sizeof(uint16_t) * MAX_BWP_SIZE);
  nr_schedule_ulsch(mac, cell, 0, slot, &rsp->UL_dci_req);
  nr_schedule_ue_spec(mac, cell, &slot_ctx, 0, slot, &rsp->DL_req, &rsp->TX_req);
  NR_SCHED_UNLOCK(&mac->sched_lock);

  for (int i = 0; i < rsp->UL_dci_req.numPdus; i++)
    *num_ul_dci += rsp->UL_dci_req.ul_dci_pdu_list[i].pdcch_pdu.pdcch_pdu_rel15.numDlDci;
  const nfapi_nr_dl_tti_request_body_t *dl = &rsp->DL_req.dl_tti_request_body;
  for (int i = 0; i < dl->nPDUs; i++)
    if (dl->dl_tti_pdu_list[i].PDUType == NFAPI_NR_DL_TTI_PDCCH_PDU_TYPE)
      *num_dl_dci += dl->dl_tti_pdu_list[i].pdcch_pdu.pdcch_pdu_rel15.numDlDci;
  *num_tx_req = rsp->TX_req.Number_of_PDUs;
  free(rsp);
  return 0;
}
