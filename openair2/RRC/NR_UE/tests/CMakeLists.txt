# SPDX-License-Identifier: LicenseRef-CSSL-1.0

add_executable(test_rrc_uecap test_rrc_uecap.c ../rrc_UEcap.c)
target_link_libraries(test_rrc_uecap PRIVATE nr_common asn1_nr_rrc asn1_lte_rrc_hdrs LOG CONFIG_LIB minimal_lib)
add_dependencies(tests test_rrc_uecap)
add_test(NAME test_rrc_uecap COMMAND test_rrc_uecap)
