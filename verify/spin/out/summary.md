| Run | model flags (`spin -o2 -a ...`) | cc flags (plus `-O2 -w -DMEMLIM=4096 -DNOREDUCE`) | pan args | errors | states stored | transitions | depth reached | pan time (s) | pan memory (MB) | wrapper wall / peak RSS | finished |
| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | --- | --- |
| r50_S0 | `-DS0` | `-DSAFETY` | `-m10000` | 0 | 883 | 2843 | 16 | 0.01 | 128.653 | 0.2s / 0.00GB | yes |
| r50_S0_K1 | `-DS0 -DMAJ=1` | `-DSAFETY` | `-m10000` | 0 | 7927 | 36218 | 16 | 0.01 | 129.337 | 0.2s / 0.00GB | yes |
| r50_S0_dump | `-DS0 -DDUMP` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 883 | 2843 | 16 | 0.01 | 128.653 | 0.2s / 0.00GB | yes |
| r50_S0_spin_default | `-DS0 (spin without -o2)` | `-DSAFETY` | `-m10000` | 0 | 883 | 2843 | 16 | 0 | 128.653 | 0.2s / 0.00GB | yes |
| r50_S1B | `-DS1B` | `-DSAFETY` | `-m10000` | 0 | 2305022 | 14283574 | 32 | 2.73 | 374.845 | 2.9s / 0.38GB | yes |
| r50_S1B_local | `-DS1B` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 2305022 | 14283574 | 32 | 38.3 | 374.845 | 38.5s / 0.40GB | yes |
| r50_S1C | `-DS1C` | `-DSAFETY` | `-m10000` | 0 | 847 | 2747 | 16 | 0 | 128.653 | 0.2s / 0.00GB | yes |
| r50_S1C_dump | `-DS1C -DDUMP` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 847 | 2747 | 16 | 0.02 | 128.653 | 0.2s / 0.00GB | yes |
| r50_S2A | `-DS2A` | `-DSAFETY` | `-m10000` | 0 | 152462 | 796737 | 23 | 0.15 | 144.864 | 0.2s / 0.00GB | yes |
| r50_S2A_local | `-DS2A` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 152462 | 796737 | 23 | 2.15 | 144.864 | 2.4s / 0.15GB | yes |
| r50_S2C | `-DS2C` | `-DSAFETY` | `-m10000` | 0 | 5149125 | 31935105 | 32 | 6.34 | 678.751 | 6.6s / 0.73GB | yes |
| r50_S2C_local | `-DS2C` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 5149125 | 31935105 | 32 | 87.5 | 678.751 | 87.6s / 0.73GB | yes |
| r50_S3 | `-DS3` | `-DSAFETY` | `-m10000` | 0 | 23 | 34 | 11 | 0 | 128.653 | 0.2s / 0.00GB | yes |
| r50_S3R | `-DS3R` | `-DSAFETY` | `-m10000` | 0 | 1114 | 2990 | 22 | 0 | 128.751 | 0.2s / 0.00GB | yes |
| r50_S3R_local | `-DS3R` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 1114 | 2990 | 22 | 0.01 | 128.751 | 0.2s / 0.00GB | yes |
| r50_S3_dump | `-DS3 -DDUMP` | `-DSAFETY -DPRINTF` | `-m10000` | 0 | 23 | 34 | 11 | 0.01 | 128.653 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p1 | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=1` | `-DSAFETY` | `-m10000 -c0` | 0 | 7927 | 36218 | 16 | 0.01 | 129.434 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p2 | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=2` | `-DSAFETY` | `-m10000 -c0` | 0 | 7927 | 36218 | 16 | 0.01 | 129.434 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p3 | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=3` | `-DSAFETY` | `-m10000 -c0` | 0 | 7927 | 36218 | 16 | 0.01 | 129.434 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p4 | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=4` | `-DSAFETY` | `-m10000 -c0` | 0 | 7927 | 36218 | 16 | 0.01 | 129.434 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p5 | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=5` | `-DSAFETY` | `-m10000 -c0` | 1011 | 7927 | 36218 | 16 | 0.01 | 129.434 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p5_shortest | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=5` | `-DSAFETY -DREACH` | `-i -m10000` | 27 | 99 | 509 | 5 | 0.01 | 128.653 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p6 | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=6` | `-DSAFETY` | `-m10000 -c0` | 87 | 7927 | 36218 | 16 | 0.01 | 129.434 | 0.2s / 0.00GB | yes |
| r51_S0_K1_p6_shortest | `-DS0 -DHIST -DMAJ=1 -DPROPSEL=6` | `-DSAFETY -DREACH` | `-i -m10000` | 9 | 36 | 161 | 4 | 0 | 128.653 | 0.2s / 0.00GB | yes |
| r51_S0_all | `-DS0 -DHIST` | `-DSAFETY` | `-m10000` | 0 | 883 | 2843 | 16 | 0 | 128.653 | 0.2s / 0.00GB | yes |
| r51_S1B_all | `-DS1B -DHIST` | `-DSAFETY` | `-m10000` | 0 | 2791349 | 16894452 | 32 | 4.16 | 491.153 | 4.4s / 0.52GB | yes |
| r51_S1C_all | `-DS1C -DHIST` | `-DSAFETY` | `-m10000` | 0 | 847 | 2747 | 16 | 0 | 128.653 | 0.2s / 0.00GB | yes |
| r51_S2A_all | `-DS2A -DHIST` | `-DSAFETY` | `-m10000` | 0 | 152462 | 796737 | 23 | 0.18 | 147.306 | 0.4s / 0.15GB | yes |
| r51_S2C_all | `-DS2C -DHIST` | `-DSAFETY` | `-m10000` | 0 | 5594377 | 34367825 | 32 | 8.77 | 855.216 | 9.0s / 0.92GB | yes |
| r51_S3R_all | `-DS3R -DHIST` | `-DSAFETY` | `-m10000` | 0 | 1154 | 3062 | 22 | 0 | 128.849 | 0.2s / 0.00GB | yes |
| r52_r2_DQW | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m100000` | 0 | 617 | 16231 | 67 | 0 | 133.941 | 0.2s / 0.00GB | yes |
| r52_r2_DQW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m24` | 0 | 139 | 3178 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DQW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m36` | 0 | 331 | 7708 | 35 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DQW_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m52` | 0 | 579 | 14531 | 51 | 0.01 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DQ_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m24` | 1 | 59 | 677 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DQ_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET` | `` | `-a -f -m24` | 1 | 59 | 684 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DQ_nowait | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DNOWAIT` | `` | `-a -f -m100000` | 0 | 41 | 588 | 27 | 0 | 133.634 | 0.2s / 0.00GB | yes |
| r52_r2_DTQW | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m100000` | 0 | 925 | 33552 | 71 | 0.02 | 133.941 | 0.2s / 0.00GB | yes |
| r52_r2_DTQW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m24` | 0 | 209 | 6049 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m36` | 0 | 496 | 15236 | 35 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQW_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m52` | 0 | 868 | 29705 | 51 | 0.01 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQ_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 139 | 3022 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQ_exh_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m36` | 0 | 247 | 5969 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQ_exh_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m52` | 0 | 273 | 6924 | 49 | 0 | 128.503 | 0.2s / 0.00GB | yes |
| r52_r2_DTQ_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET` | `` | `-a -f -m24` | 0 | 139 | 3035 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQ_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET` | `` | `-a -f -m36` | 0 | 331 | 7638 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTQ_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET` | `` | `-a -f -m52` | 1 | 195 | 3775 | 51 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTW_exh | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m100000` | 0 | 12175 | 441644 | 55 | 0.16 | 135.797 | 0.2s / 0.00GB | yes |
| r52_r2_DTW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 5154 | 154240 | 23 | 0.04 | 129.284 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTW_exh_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m36` | 0 | 11221 | 377580 | 35 | 0.13 | 130.358 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTW_exh_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m52` | 0 | 12175 | 441639 | 51 | 0.15 | 130.456 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3` | `` | `-a -f -m24` | 0 | 40495 | 1974767 | 23 | 0.51 | 135.241 | 0.7s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3` | `` | `-a -f -m36` | 0 | 219033 | 12586787 | 35 | 3.65 | 165.319 | 3.7s / 0.17GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DTW_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3` | `` | `-a -f -m52` | 1 | 24308 | 1165823 | 51 | 0.36 | 132.507 | 0.4s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DT_exh | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m100000` | 0 | 8215 | 219814 | 51 | 0.08 | 135.211 | 0.2s / 0.00GB | yes |
| r52_r2_DT_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 3451 | 78306 | 23 | 0.02 | 128.991 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DT_exh_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m36` | 0 | 7565 | 190364 | 35 | 0.07 | 129.772 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DT_exh_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m52` | 0 | 8215 | 219814 | 51 | 0.08 | 129.870 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DT_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2` | `` | `-a -f -m24` | 0 | 26997 | 1003377 | 23 | 0.26 | 132.995 | 0.4s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DT_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2` | `` | `-a -f -m36` | 0 | 146025 | 6429132 | 35 | 1.95 | 153.014 | 2.2s / 0.15GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DT_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2` | `` | `-a -f -m52` | 1 | 16173 | 587576 | 51 | 0.18 | 131.139 | 0.4s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 3397 | 80216 | 23 | 0.02 | 128.991 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DW_exh_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m36` | 1 | 3640 | 87579 | 35 | 0.02 | 129.089 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3` | `` | `-a -f -m24` | 0 | 26785 | 1034593 | 23 | 0.27 | 132.995 | 0.4s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_DW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3` | `` | `-a -f -m36` | 1 | 46315 | 1864548 | 35 | 0.5 | 136.218 | 0.7s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_D_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DGOAL_EXH` | `` | `-a -f -m24` | 1 | 400 | 4890 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_D_m24 | `-DLIVE -DDUMP -DRETRIES=2` | `` | `-a -f -m24` | 1 | 1052 | 19548 | 23 | 0.01 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_D_nowait | `-DLIVE -DDUMP -DRETRIES=2 -DNOWAIT` | `` | `-a -f -m100000` | 1 | 9061 | 191993 | 67 | 0.06 | 135.099 | 0.2s / 0.00GB | yes |
| r52_r2_QW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 19 | 41 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_QW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 1 | 19 | 41 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_Q_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -m24` | 1 | 16 | 35 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_Q_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET` | `` | `-a -m24` | 1 | 16 | 35 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_TQW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 16 | 53 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_TQW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 1 | 16 | 53 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_TQ_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -m24` | 1 | 16 | 45 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_TQ_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET` | `` | `-a -m24` | 1 | 16 | 45 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_TW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 23 | 253 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_TW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3` | `` | `-a -m24` | 1 | 23 | 295 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_T_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DGOAL_EXH` | `` | `-a -m24` | 1 | 23 | 185 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_T_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2` | `` | `-a -m24` | 1 | 23 | 213 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_W_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 32 | 184 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_W_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3` | `` | `-a -m24` | 1 | 32 | 213 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_none_exh_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DGOAL_EXH` | `` | `-a -m24` | 1 | 23 | 119 | 23 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r2_none_m24 | `-DLIVE -DDUMP -DRETRIES=2` | `` | `-a -m24` | 1 | 23 | 134 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DQW | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m100000` | 0 | 1321 | 34807 | 85 | 0.02 | 134.039 | 0.2s / 0.00GB | yes |
| r52_r3_DQW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m24` | 0 | 139 | 3178 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DQW_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m36` | 0 | 338 | 7802 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DQW_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m52` | 0 | 812 | 19607 | 51 | 0.01 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DQ_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m24` | 1 | 59 | 684 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DQ_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET` | `` | `-a -f -m24` | 1 | 59 | 684 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DQ_nowait | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DNOWAIT` | `` | `-a -f -m100000` | 0 | 41 | 588 | 27 | 0 | 133.634 | 0.2s / 0.00GB | yes |
| r52_r3_DTQW | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m100000` | 0 | 1981 | 72144 | 89 | 0.03 | 134.136 | 0.2s / 0.00GB | yes |
| r52_r3_DTQW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m24` | 0 | 209 | 6049 | 23 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQW_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m36` | 0 | 507 | 15407 | 35 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQW_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -f -m52` | 0 | 1219 | 39632 | 51 | 0.01 | 128.698 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQ_exh | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m100000` | 0 | 633 | 16276 | 67 | 0 | 133.941 | 0.2s / 0.00GB | yes |
| r52_r3_DTQ_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 139 | 3035 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQ_exh_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m36` | 0 | 333 | 7639 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQ_exh_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -f -m52` | 0 | 593 | 14554 | 51 | 0.01 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQ_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET` | `` | `-a -f -m24` | 0 | 139 | 3035 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQ_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET` | `` | `-a -f -m36` | 0 | 338 | 7719 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTQ_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET` | `` | `-a -f -m52` | 1 | 691 | 15584 | 51 | 0.01 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTW_exh | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m100000` | 0 | 788313 | 36743320 | 75 | 12.1 | 266.265 | 12.3s / 0.28GB | yes |
| r52_r3_DTW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 63468 | 2287647 | 23 | 0.6 | 139.147 | 0.9s / 0.14GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTW_exh_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m36` | 0 | 381704 | 14785451 | 35 | 4.27 | 192.663 | 4.5s / 0.20GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTW_exh_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m52` | 0 | 765640 | 34531762 | 51 | 11.1 | 257.116 | 11.1s / 0.27GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3` | `` | `-a -f -m24` | 0 | 255094 | 15026345 | 23 | 3.39 | 171.374 | 3.5s / 0.17GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTW_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3` | `` | `-a -f -m36` | 0 | 4639923 | 3.0115748e+08 | 35 | 76.8 | 908.386 | 76.9s / 0.98GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DTW_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3` | `` | `-a -f -m52` | 1 | 8672223 | 6.2427644e+08 | 51 | 177 | 2082.104 | 176.8s / 2.21GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DT_exh | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m100000` | 0 | 533433 | 18421346 | 71 | 6.15 | 223.492 | 6.4s / 0.23GB | yes |
| r52_r3_DT_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 42410 | 1161915 | 23 | 0.32 | 135.632 | 0.7s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DT_exh_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m36` | 0 | 256919 | 7556808 | 35 | 2.25 | 171.667 | 2.4s / 0.17GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DT_exh_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DGOAL_EXH` | `` | `-a -f -m52` | 0 | 517927 | 17412098 | 51 | 5.76 | 215.514 | 5.9s / 0.22GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DT_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2` | `` | `-a -f -m24` | 0 | 170063 | 7400860 | 23 | 1.79 | 157.018 | 2.0s / 0.16GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DT_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2` | `` | `-a -f -m36` | 0 | 3093285 | 1.5376778e+08 | 35 | 41.9 | 648.425 | 42.1s / 0.70GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DT_m52 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2` | `` | `-a -f -m52` | 1 | 5783074 | 3.1964412e+08 | 51 | 93.6 | 1100.475 | 93.7s / 1.19GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m24` | 0 | 41729 | 1197469 | 23 | 0.33 | 135.436 | 0.4s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DW_exh_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A3 -DGOAL_EXH` | `` | `-a -f -m36` | 1 | 76663 | 2190357 | 35 | 0.62 | 141.296 | 0.9s / 0.14GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A3` | `` | `-a -f -m24` | 0 | 167766 | 7425318 | 23 | 1.81 | 156.628 | 2.0s / 0.16GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_DW_m36 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A3` | `` | `-a -f -m36` | 1 | 541814 | 24662927 | 35 | 6.23 | 219.518 | 6.4s / 0.23GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_D_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DGOAL_EXH` | `` | `-a -f -m24` | 1 | 1330 | 21913 | 23 | 0.01 | 128.698 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_D_m24 | `-DLIVE -DDUMP -DRETRIES=3` | `` | `-a -f -m24` | 1 | 1872 | 42799 | 23 | 0.02 | 128.796 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_D_nowait | `-DLIVE -DDUMP -DRETRIES=3 -DNOWAIT` | `` | `-a -f -m100000` | 1 | 527012 | 13793115 | 87 | 4.12 | 222.208 | 4.3s / 0.23GB | yes |
| r52_r3_QW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 19 | 41 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_QW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 1 | 19 | 41 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_Q_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET -DGOAL_EXH` | `` | `-a -m24` | 1 | 16 | 35 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_Q_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DONLYQUIET` | `` | `-a -m24` | 1 | 16 | 35 | 23 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_TQW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 16 | 53 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_TQW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 1 | 16 | 53 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_TQ_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET -DGOAL_EXH` | `` | `-a -m24` | 1 | 16 | 45 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_TQ_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DONLYQUIET` | `` | `-a -m24` | 1 | 16 | 45 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_TW_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 23 | 301 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_TW_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DPREM_A3` | `` | `-a -m24` | 1 | 23 | 301 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_T_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2 -DGOAL_EXH` | `` | `-a -m24` | 1 | 23 | 217 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_T_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A2` | `` | `-a -m24` | 1 | 23 | 217 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_W_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 32 | 217 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_W_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DPREM_A3` | `` | `-a -m24` | 1 | 32 | 217 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_none_exh_m24 | `-DLIVE -DDUMP -DRETRIES=3 -DGOAL_EXH` | `` | `-a -m24` | 1 | 23 | 136 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52_r3_none_m24 | `-DLIVE -DDUMP -DRETRIES=3` | `` | `-a -m24` | 1 | 23 | 136 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DQW | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DONLYQUIET -DPREM_A3` | `` | `-a -m100000` | 0 | 658 | 4727 | 61 | 0 | 133.941 | 0.2s / 0.00GB | yes |
| r52x_r2_DQW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 0 | 151 | 1169 | 23 | 0.01 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DQW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DONLYQUIET -DPREM_A3` | `` | `-a -m36` | 0 | 350 | 2675 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DQW_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DONLYQUIET -DPREM_A3` | `` | `-a -m52` | 0 | 618 | 4511 | 51 | 0 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DQ_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DONLYQUIET` | `` | `-a -m24` | 1 | 22 | 56 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTQW | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m100000` | 0 | 1233 | 9126 | 64 | 0.01 | 134.039 | 0.2s / 0.00GB | yes |
| r52x_r2_DTQW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 0 | 266 | 1911 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTQW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m36` | 0 | 596 | 4423 | 35 | 0 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTQW_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m52` | 0 | 1124 | 8395 | 51 | 0.01 | 128.600 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTQ_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET` | `` | `-a -m24` | 0 | 150 | 824 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTQ_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET` | `` | `-a -m36` | 0 | 349 | 2352 | 35 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTQ_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DONLYQUIET` | `` | `-a -m52` | 1 | 146 | 651 | 51 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DPREM_A3` | `` | `-a -m24` | 0 | 53993 | 763087 | 23 | 0.22 | 137.487 | 0.5s / 0.13GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DPREM_A3` | `` | `-a -m36` | 0 | 292046 | 3893961 | 35 | 1.27 | 177.526 | 1.3s / 0.17GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DTW_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2 -DPREM_A3` | `` | `-a -m52` | 1 | 8368 | 32454 | 51 | 0.02 | 129.870 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DT_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2` | `` | `-a -m24` | 0 | 27011 | 228237 | 23 | 0.07 | 132.995 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DT_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2` | `` | `-a -m36` | 0 | 146085 | 1177009 | 35 | 0.39 | 153.014 | 0.4s / 0.14GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DT_m52 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A2` | `` | `-a -m52` | 1 | 8144 | 31124 | 51 | 0.01 | 129.870 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A3` | `` | `-a -m24` | 0 | 27012 | 447907 | 23 | 0.14 | 132.995 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_DW_m36 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1 -DPREM_A3` | `` | `-a -m36` | 1 | 25088 | 155127 | 35 | 0.05 | 132.702 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_D_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A1` | `` | `-a -m24` | 1 | 30 | 121 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_QW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 1 | 19 | 41 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_Q_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DONLYQUIET` | `` | `-a -m24` | 1 | 16 | 35 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_TQW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET -DPREM_A3` | `` | `-a -m24` | 1 | 16 | 53 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_TQ_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DONLYQUIET` | `` | `-a -m24` | 1 | 16 | 45 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_TW_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2 -DPREM_A3` | `` | `-a -m24` | 1 | 23 | 295 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_T_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A2` | `` | `-a -m24` | 1 | 23 | 213 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_W_m24 | `-DLIVE -DDUMP -DRETRIES=2 -DPREM_A3` | `` | `-a -m24` | 1 | 32 | 213 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r52x_r2_none_m24 | `-DLIVE -DDUMP -DRETRIES=2` | `` | `-a -m24` | 1 | 23 | 134 | 23 | 0 | 128.503 | 0.2s / 0.00GB | yes (depth-bounded search, not exhaustive) |
| r53_b3_any | `-DLOCK -DBCAP=3 -DSCAP=3 -DPOOLSZ=8` | `-DNOSTUTTER` | `-a -m80` | 1 | 4009432 | 29901827 | 79 | 7.41 | 556.613 | 7.7s / 0.60GB | yes (depth-bounded search, not exhaustive) |
| r53_b3_fair | `-DLOCK -DBCAP=3 -DSCAP=3 -DPOOLSZ=8 -DMARKS -DNOWAIT` | `-DNOSTUTTER` | `-a -m80` | 1 | 8331225 | 39235972 | 79 | 10.4 | 1018.332 | 10.6s / 1.10GB | yes (depth-bounded search, not exhaustive) |
| r53_b3_fair_trej | `-DLOCK -DBCAP=3 -DSCAP=3 -DPOOLSZ=8 -DMARKS -DNOWAIT -DTREJ` | `-DNOSTUTTER` | `-a -m80` | 1 | 2006987 | 13074583 | 79 | 3.47 | 342.551 | 3.6s / 0.35GB | yes (depth-bounded search, not exhaustive) |
| r53_b3_p12_fair_trej_dnf | `-DLOCK -DBCAP=3 -DSCAP=3 -DMARKS -DNOWAIT -DTREJ` | `-DNOSTUTTER -DCOLLAPSE` | `-a -m100000` | 0 | 27242678 | 74235506 | 186 | 54.4 | 4095.927 | 54.6s / 4.41GB | NO: did not finish (pan reached -DMEMLIM=4096) |
| r53_b3_quiet | `-DLOCK -DBCAP=3 -DSCAP=3 -DPOOLSZ=8 -DONLYQUIET` | `-DNOSTUTTER` | `-a -m100000` | 0 | 1698 | 3828 | 28 | 0 | 133.731 | 0.2s / 0.00GB | yes |
| r53_b3_quiet_p12 | `-DLOCK -DBCAP=3 -DSCAP=3 -DPOOLSZ=12 -DONLYQUIET` | `-DNOSTUTTER` | `-a -m100000` | 0 | 1698 | 3828 | 28 | 0.01 | 134.029 | 0.2s / 0.00GB | yes |
| r53_b4_fair | `-DLOCK -DBCAP=4 -DSCAP=4 -DPOOLSZ=8 -DMARKS -DNOWAIT` | `-DNOSTUTTER` | `-a -m80` | 1 | 15903693 | 71898146 | 79 | 19.5 | 1827.414 | 19.7s / 1.98GB | yes (depth-bounded search, not exhaustive) |
| r53_b4_fair_trej | `-DLOCK -DBCAP=4 -DSCAP=4 -DPOOLSZ=8 -DMARKS -DNOWAIT -DTREJ` | `-DNOSTUTTER` | `-a -m80` | 1 | 4535740 | 31685222 | 79 | 8.4 | 612.766 | 8.6s / 0.65GB | yes (depth-bounded search, not exhaustive) |
| r53_b4_quiet | `-DLOCK -DBCAP=4 -DSCAP=4 -DPOOLSZ=8 -DONLYQUIET` | `-DNOSTUTTER` | `-a -m100000` | 0 | 1698 | 3828 | 28 | 0 | 133.731 | 0.2s / 0.00GB | yes |
