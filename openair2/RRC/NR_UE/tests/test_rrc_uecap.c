/* SPDX-License-Identifier: LicenseRef-CSSL-1.0 */

#include "common/utils/LOG/log.h"
#include "common/utils/nr/nr_common.h"
#include "openair2/RRC/NR_UE/rrc_defs.h"
#include "openair2/RRC/NR_UE/rrc_proto.h"
#include "openair2/RRC/NR_UE/uecap_config.h"

extern const nr_bandentry_t nr_bandtable[];

static void get_bandwidth(int band, int scs, NR_SupportedBandwidth_t *dl, NR_SupportedBandwidth_t *ul)
{
  const nr_uecap_config_t cfg = {.release = 15};
  OAI_NR_UECapability_t cap = {0};
  nr_rrc_ue_update_capability(&cap, &cfg, band, scs, NULL, NULL);
  const NR_FeatureSets_t *fs = cap.UE_NR_Capability->featureSets;
  *dl = fs->featureSetsDownlinkPerCC->list.array[0]->supportedBandwidthDL;
  *ul = fs->featureSetsUplinkPerCC->list.array[0]->supportedBandwidthUL;

  // the gNB has to be able to decode it
  uint8_t buf[4096];
  asn_enc_rval_t enc = uper_encode_to_buffer(&asn_DEF_NR_UE_NR_Capability, NULL, cap.UE_NR_Capability, buf, sizeof(buf));
  AssertFatal(enc.encoded > 0, "band %d SCS %d: cannot encode the capability\n", band, scs);
  ASN_STRUCT_FREE(asn_DEF_NR_UE_NR_Capability, cap.UE_NR_Capability);
}

static void check_fr1(int band, int scs, long dl_exp, long ul_exp)
{
  NR_SupportedBandwidth_t dl, ul;
  get_bandwidth(band, scs, &dl, &ul);
  AssertFatal(dl.present == NR_SupportedBandwidth_PR_fr1 && dl.choice.fr1 == dl_exp && ul.choice.fr1 == ul_exp,
              "band %d SCS %d: DL %ld UL %ld, expected %ld %ld\n",
              band,
              scs,
              dl.choice.fr1,
              ul.choice.fr1,
              dl_exp,
              ul_exp);
}

int main(void)
{
  logInit();
  // every FR1 band the UE can synchronize to has a bandwidth; the smallest one, 5 MHz, is right for a few bands only
  for (const nr_bandentry_t *b = nr_bandtable; b->band < 257; b++) {
    NR_SupportedBandwidth_t dl, ul;
    get_bandwidth(b->band, 0, &dl, &ul);
    const bool is_5mhz = b->band == 51 || b->band == 76 || b->band == 91 || b->band == 93 || b->band == 100;
    AssertFatal(is_5mhz == (dl.choice.fr1 == NR_SupportedBandwidth__fr1_mhz5), "band %d: no bandwidth\n", b->band);
  }
  check_fr1(78, 1, NR_SupportedBandwidth__fr1_mhz100, NR_SupportedBandwidth__fr1_mhz100);
  check_fr1(48, 1, NR_SupportedBandwidth__fr1_mhz40, NR_SupportedBandwidth__fr1_mhz40);
  check_fr1(26, 0, NR_SupportedBandwidth__fr1_mhz30, NR_SupportedBandwidth__fr1_mhz20);
  // no 60 kHz in band 5: the smallest bandwidth
  check_fr1(5, 2, NR_SupportedBandwidth__fr1_mhz5, NR_SupportedBandwidth__fr1_mhz5);
  logTerm();
  return 0;
}
