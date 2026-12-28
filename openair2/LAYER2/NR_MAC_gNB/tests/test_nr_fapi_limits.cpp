/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 */

#include "gtest/gtest.h"

extern "C" {
int test_ssb_without_beam(void);
int test_sib1_tx_req_full(void);
int test_prach_without_beam(void);
int test_dci_per_coreset(int num_ue, int *num_ul_dci, int *num_dl_dci, int *num_tx_req);
}

// two SSBs in one slot with a single beam per period: only the first one is transmitted
TEST(FapiLimits, SsbWithoutBeam)
{
  EXPECT_EQ(test_ssb_without_beam(), 1);
}

// no room left in TX_data.request: no SIB1
TEST(FapiLimits, Sib1TxReqFull)
{
  EXPECT_EQ(test_sib1_tx_req_full(), 0);
}

// the beam of the PRACH slot is taken by another one: no PRACH PDU
TEST(FapiLimits, PrachWithoutBeam)
{
  EXPECT_EQ(test_prach_without_beam(), 0);
}

/* 4 UEs per beam and 4 beams: more than the 12 DCIs of a PDCCH PDU. In DL, the 32 PDUs of DL_TTI.request limit to
 * 16 PDSCHs, and TX_data.request too */
TEST(FapiLimits, DciPerCoreset)
{
  int ul_dci = 0, dl_dci = 0, tx_req = 0;
  ASSERT_EQ(test_dci_per_coreset(16, &ul_dci, &dl_dci, &tx_req), 0);
  EXPECT_EQ(ul_dci, 16);
  EXPECT_EQ(dl_dci, 16);
  EXPECT_EQ(tx_req, dl_dci);
}
