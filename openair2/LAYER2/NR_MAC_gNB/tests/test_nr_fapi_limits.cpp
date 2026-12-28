/*
 * SPDX-License-Identifier: LicenseRef-CSSL-1.0
 */

#include "gtest/gtest.h"

extern "C" {
int test_ssb_without_beam(void);
int test_prach_without_beam(void);
}

// two SSBs in one slot with a single beam per period: only the first one is transmitted
TEST(FapiLimits, SsbWithoutBeam)
{
  EXPECT_EQ(test_ssb_without_beam(), 1);
}

// the beam of the PRACH slot is taken by another one: no PRACH PDU
TEST(FapiLimits, PrachWithoutBeam)
{
  EXPECT_EQ(test_prach_without_beam(), 0);
}
