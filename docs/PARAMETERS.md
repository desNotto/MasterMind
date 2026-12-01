# MasterMind parameters

Generated from `Source/state/Parameters.cpp`. The IDs are frozen since M1 (spec section 9): never rename or remove an ID and never change the meaning of a choice index.

| ID | Name | Range or choices | Default | Automatable |
| --- | --- | --- | --- | --- |
| `quality` | Quality | Auto, Normal, High | Auto | no |
| `in_on` | Input On | Off / On | On | yes |
| `in_trim` | Input Trim | −24.0 dB to 24.0 dB | 0.0 dB | yes |
| `in_pol_l` | Input Polarity L | Off / On | Off | yes |
| `in_pol_r` | Input Polarity R | Off / On | Off | yes |
| `hpf_on` | Subsonic On | Off / On | Off | yes |
| `hpf_freq` | Subsonic Freq | 15 Hz to 60 Hz | 25 Hz | yes |
| `hpf_slope` | Subsonic Slope | 12 dB/oct, 24 dB/oct, 48 dB/oct | 24 dB/oct | yes |
| `eq_on` | Pultec EQ On | Off / On | Off | yes |
| `eq_phase` | EQ Phase Mode (unused) | Minimum phase, Linear phase | Minimum phase | no |
| `eq_b1_on` | EQ 1 (unused) On | Off / On | Off | yes |
| `eq_b1_type` | EQ 1 (unused) Type | Low shelf, Low cut | Low shelf | yes |
| `eq_b1_slope` | EQ 1 (unused) Slope | 6 dB/oct, 12 dB/oct, 18 dB/oct, 24 dB/oct, 36 dB/oct, 48 dB/oct | 24 dB/oct | yes |
| `eq_b1_freq` | EQ 1 (unused) Freq | 20 Hz to 20.0 kHz | 30 Hz | yes |
| `eq_b1_gain` | EQ 1 (unused) Gain | −18.0 dB to 18.0 dB | 0.0 dB | yes |
| `eq_b1_q` | EQ 1 (unused) Q | 0.10 to 18.0 | 0.71 | yes |
| `eq_b1_place` | EQ 1 (unused) Placement | Stereo, Mid, Side, Left, Right | Stereo | yes |
| `eq_b1_dyn` | EQ 1 (unused) Dynamic | Off / On | Off | yes |
| `eq_b1_thr` | EQ 1 (unused) Threshold | −60.0 dB to 0.0 dB | −24.0 dB | yes |
| `eq_b1_range` | EQ 1 (unused) Range | 0.0 dB to 18.0 dB | 6.0 dB | yes |
| `eq_b1_mode` | EQ 1 (unused) Dyn Mode | Compress, Expand | Compress | yes |
| `eq_b1_att` | EQ 1 (unused) Attack | 0.1 ms to 100 ms | 10 ms | yes |
| `eq_b1_rel` | EQ 1 (unused) Release | 5.0 ms to 1.00 s | 100 ms | yes |
| `eq_b2_on` | EQ 2 (unused) On | Off / On | Off | yes |
| `eq_b2_type` | EQ 2 (unused) Type | Bell, Low shelf, High shelf, Notch | Bell | yes |
| `eq_b2_freq` | EQ 2 (unused) Freq | 20 Hz to 20.0 kHz | 60 Hz | yes |
| `eq_b2_gain` | EQ 2 (unused) Gain | −18.0 dB to 18.0 dB | 0.0 dB | yes |
| `eq_b2_q` | EQ 2 (unused) Q | 0.10 to 18.0 | 0.71 | yes |
| `eq_b2_place` | EQ 2 (unused) Placement | Stereo, Mid, Side, Left, Right | Stereo | yes |
| `eq_b2_dyn` | EQ 2 (unused) Dynamic | Off / On | Off | yes |
| `eq_b2_thr` | EQ 2 (unused) Threshold | −60.0 dB to 0.0 dB | −24.0 dB | yes |
| `eq_b2_range` | EQ 2 (unused) Range | 0.0 dB to 18.0 dB | 6.0 dB | yes |
| `eq_b2_mode` | EQ 2 (unused) Dyn Mode | Compress, Expand | Compress | yes |
| `eq_b2_att` | EQ 2 (unused) Attack | 0.1 ms to 100 ms | 10 ms | yes |
| `eq_b2_rel` | EQ 2 (unused) Release | 5.0 ms to 1.00 s | 100 ms | yes |
| `eq_b3_on` | EQ 3 (unused) On | Off / On | Off | yes |
| `eq_b3_type` | EQ 3 (unused) Type | Bell, Low shelf, High shelf, Notch | Bell | yes |
| `eq_b3_freq` | EQ 3 (unused) Freq | 20 Hz to 20.0 kHz | 120 Hz | yes |
| `eq_b3_gain` | EQ 3 (unused) Gain | −18.0 dB to 18.0 dB | 0.0 dB | yes |
| `eq_b3_q` | EQ 3 (unused) Q | 0.10 to 18.0 | 0.71 | yes |
| `eq_b3_place` | EQ 3 (unused) Placement | Stereo, Mid, Side, Left, Right | Stereo | yes |
| `eq_b3_dyn` | EQ 3 (unused) Dynamic | Off / On | Off | yes |
| `eq_b3_thr` | EQ 3 (unused) Threshold | −60.0 dB to 0.0 dB | −24.0 dB | yes |
| `eq_b3_range` | EQ 3 (unused) Range | 0.0 dB to 18.0 dB | 6.0 dB | yes |
| `eq_b3_mode` | EQ 3 (unused) Dyn Mode | Compress, Expand | Compress | yes |
| `eq_b3_att` | EQ 3 (unused) Attack | 0.1 ms to 100 ms | 10 ms | yes |
| `eq_b3_rel` | EQ 3 (unused) Release | 5.0 ms to 1.00 s | 100 ms | yes |
| `eq_b4_on` | EQ 4 (unused) On | Off / On | Off | yes |
| `eq_b4_type` | EQ 4 (unused) Type | Bell, Low shelf, High shelf, Notch | Bell | yes |
| `eq_b4_freq` | EQ 4 (unused) Freq | 20 Hz to 20.0 kHz | 250 Hz | yes |
| `eq_b4_gain` | EQ 4 (unused) Gain | −18.0 dB to 18.0 dB | 0.0 dB | yes |
| `eq_b4_q` | EQ 4 (unused) Q | 0.10 to 18.0 | 0.71 | yes |
| `eq_b4_place` | EQ 4 (unused) Placement | Stereo, Mid, Side, Left, Right | Stereo | yes |
| `eq_b4_dyn` | EQ 4 (unused) Dynamic | Off / On | Off | yes |
| `eq_b4_thr` | EQ 4 (unused) Threshold | −60.0 dB to 0.0 dB | −24.0 dB | yes |
| `eq_b4_range` | EQ 4 (unused) Range | 0.0 dB to 18.0 dB | 6.0 dB | yes |
| `eq_b4_mode` | EQ 4 (unused) Dyn Mode | Compress, Expand | Compress | yes |
| `eq_b4_att` | EQ 4 (unused) Attack | 0.1 ms to 100 ms | 10 ms | yes |
| `eq_b4_rel` | EQ 4 (unused) Release | 5.0 ms to 1.00 s | 100 ms | yes |
| `eq_b5_on` | EQ 5 (unused) On | Off / On | Off | yes |
| `eq_b5_type` | EQ 5 (unused) Type | Bell, Low shelf, High shelf, Notch | Bell | yes |
| `eq_b5_freq` | EQ 5 (unused) Freq | 20 Hz to 20.0 kHz | 500 Hz | yes |
| `eq_b5_gain` | EQ 5 (unused) Gain | −18.0 dB to 18.0 dB | 0.0 dB | yes |
| `eq_b5_q` | EQ 5 (unused) Q | 0.10 to 18.0 | 0.71 | yes |
| `eq_b5_place` | EQ 5 (unused) Placement | Stereo, Mid, Side, Left, Right | Stereo | yes |
| `eq_b5_dyn` | EQ 5 (unused) Dynamic | Off / On | Off | yes |
| `eq_b5_thr` | EQ 5 (unused) Threshold | −60.0 dB to 0.0 dB | −24.0 dB | yes |
| `eq_b5_range` | EQ 5 (unused) Range | 0.0 dB to 18.0 dB | 6.0 dB | yes |
| `eq_b5_mode` | EQ 5 (unused) Dyn Mode | Compress, Expand | Compress | yes |
| `eq_b5_att` | EQ 5 (unused) Attack | 0.1 ms to 100 ms | 10 ms | yes |
| `eq_b5_rel` | EQ 5 (unused) Release | 5.0 ms to 1.00 s | 100 ms | yes |
| `eq_b6_on` | EQ 6 (unused) On | Off / On | Off | yes |
| `eq_b6_type` | EQ 6 (unused) Type | Bell, Low shelf, High shelf, Notch | Bell | yes |
| `eq_b6_freq` | EQ 6 (unused) Freq | 20 Hz to 20.0 kHz | 1.00 kHz | yes |
| `eq_b6_gain` | EQ 6 (unused) Gain | −18.0 dB to 18.0 dB | 0.0 dB | yes |
| `eq_b6_q` | EQ 6 (unused) Q | 0.10 to 18.0 | 0.71 | yes |
| `eq_b6_place` | EQ 6 (unused) Placement | Stereo, Mid, Side, Left, Right | Stereo | yes |
| `eq_b6_dyn` | EQ 6 (unused) Dynamic | Off / On | Off | yes |
| `eq_b6_thr` | EQ 6 (unused) Threshold | −60.0 dB to 0.0 dB | −24.0 dB | yes |
| `eq_b6_range` | EQ 6 (unused) Range | 0.0 dB to 18.0 dB | 6.0 dB | yes |
| `eq_b6_mode` | EQ 6 (unused) Dyn Mode | Compress, Expand | Compress | yes |
| `eq_b6_att` | EQ 6 (unused) Attack | 0.1 ms to 100 ms | 10 ms | yes |
| `eq_b6_rel` | EQ 6 (unused) Release | 5.0 ms to 1.00 s | 100 ms | yes |
| `eq_b7_on` | EQ 7 (unused) On | Off / On | Off | yes |
| `eq_b7_type` | EQ 7 (unused) Type | Bell, Low shelf, High shelf, Notch | Bell | yes |
| `eq_b7_freq` | EQ 7 (unused) Freq | 20 Hz to 20.0 kHz | 2.00 kHz | yes |
| `eq_b7_gain` | EQ 7 (unused) Gain | −18.0 dB to 18.0 dB | 0.0 dB | yes |
| `eq_b7_q` | EQ 7 (unused) Q | 0.10 to 18.0 | 0.71 | yes |
| `eq_b7_place` | EQ 7 (unused) Placement | Stereo, Mid, Side, Left, Right | Stereo | yes |
| `eq_b7_dyn` | EQ 7 (unused) Dynamic | Off / On | Off | yes |
| `eq_b7_thr` | EQ 7 (unused) Threshold | −60.0 dB to 0.0 dB | −24.0 dB | yes |
| `eq_b7_range` | EQ 7 (unused) Range | 0.0 dB to 18.0 dB | 6.0 dB | yes |
| `eq_b7_mode` | EQ 7 (unused) Dyn Mode | Compress, Expand | Compress | yes |
| `eq_b7_att` | EQ 7 (unused) Attack | 0.1 ms to 100 ms | 10 ms | yes |
| `eq_b7_rel` | EQ 7 (unused) Release | 5.0 ms to 1.00 s | 100 ms | yes |
| `eq_b8_on` | EQ 8 (unused) On | Off / On | Off | yes |
| `eq_b8_type` | EQ 8 (unused) Type | Bell, Low shelf, High shelf, Notch | Bell | yes |
| `eq_b8_freq` | EQ 8 (unused) Freq | 20 Hz to 20.0 kHz | 4.80 kHz | yes |
| `eq_b8_gain` | EQ 8 (unused) Gain | −18.0 dB to 18.0 dB | 0.0 dB | yes |
| `eq_b8_q` | EQ 8 (unused) Q | 0.10 to 18.0 | 0.71 | yes |
| `eq_b8_place` | EQ 8 (unused) Placement | Stereo, Mid, Side, Left, Right | Stereo | yes |
| `eq_b8_dyn` | EQ 8 (unused) Dynamic | Off / On | Off | yes |
| `eq_b8_thr` | EQ 8 (unused) Threshold | −60.0 dB to 0.0 dB | −24.0 dB | yes |
| `eq_b8_range` | EQ 8 (unused) Range | 0.0 dB to 18.0 dB | 6.0 dB | yes |
| `eq_b8_mode` | EQ 8 (unused) Dyn Mode | Compress, Expand | Compress | yes |
| `eq_b8_att` | EQ 8 (unused) Attack | 0.1 ms to 100 ms | 10 ms | yes |
| `eq_b8_rel` | EQ 8 (unused) Release | 5.0 ms to 1.00 s | 100 ms | yes |
| `eq_b9_on` | EQ 9 (unused) On | Off / On | Off | yes |
| `eq_b9_type` | EQ 9 (unused) Type | Bell, Low shelf, High shelf, Notch | Bell | yes |
| `eq_b9_freq` | EQ 9 (unused) Freq | 20 Hz to 20.0 kHz | 8.00 kHz | yes |
| `eq_b9_gain` | EQ 9 (unused) Gain | −18.0 dB to 18.0 dB | 0.0 dB | yes |
| `eq_b9_q` | EQ 9 (unused) Q | 0.10 to 18.0 | 0.71 | yes |
| `eq_b9_place` | EQ 9 (unused) Placement | Stereo, Mid, Side, Left, Right | Stereo | yes |
| `eq_b9_dyn` | EQ 9 (unused) Dynamic | Off / On | Off | yes |
| `eq_b9_thr` | EQ 9 (unused) Threshold | −60.0 dB to 0.0 dB | −24.0 dB | yes |
| `eq_b9_range` | EQ 9 (unused) Range | 0.0 dB to 18.0 dB | 6.0 dB | yes |
| `eq_b9_mode` | EQ 9 (unused) Dyn Mode | Compress, Expand | Compress | yes |
| `eq_b9_att` | EQ 9 (unused) Attack | 0.1 ms to 100 ms | 10 ms | yes |
| `eq_b9_rel` | EQ 9 (unused) Release | 5.0 ms to 1.00 s | 100 ms | yes |
| `eq_b10_on` | EQ 10 (unused) On | Off / On | Off | yes |
| `eq_b10_type` | EQ 10 (unused) Type | High shelf, High cut | High shelf | yes |
| `eq_b10_slope` | EQ 10 (unused) Slope | 6 dB/oct, 12 dB/oct, 18 dB/oct, 24 dB/oct, 36 dB/oct, 48 dB/oct | 24 dB/oct | yes |
| `eq_b10_freq` | EQ 10 (unused) Freq | 20 Hz to 20.0 kHz | 16.0 kHz | yes |
| `eq_b10_gain` | EQ 10 (unused) Gain | −18.0 dB to 18.0 dB | 0.0 dB | yes |
| `eq_b10_q` | EQ 10 (unused) Q | 0.10 to 18.0 | 0.71 | yes |
| `eq_b10_place` | EQ 10 (unused) Placement | Stereo, Mid, Side, Left, Right | Stereo | yes |
| `eq_b10_dyn` | EQ 10 (unused) Dynamic | Off / On | Off | yes |
| `eq_b10_thr` | EQ 10 (unused) Threshold | −60.0 dB to 0.0 dB | −24.0 dB | yes |
| `eq_b10_range` | EQ 10 (unused) Range | 0.0 dB to 18.0 dB | 6.0 dB | yes |
| `eq_b10_mode` | EQ 10 (unused) Dyn Mode | Compress, Expand | Compress | yes |
| `eq_b10_att` | EQ 10 (unused) Attack | 0.1 ms to 100 ms | 10 ms | yes |
| `eq_b10_rel` | EQ 10 (unused) Release | 5.0 ms to 1.00 s | 100 ms | yes |
| `rs_on` | Resonance Suppressor On (unused) | Off / On | Off | no |
| `rs_low` | Resonance Low (unused) | 150 Hz to 12.0 kHz | 150 Hz | yes |
| `rs_high` | Resonance High (unused) | 150 Hz to 12.0 kHz | 12.0 kHz | yes |
| `rs_depth` | Resonance Depth (unused) | 0.0 dB to 20.0 dB | 6.0 dB | yes |
| `rs_sharp` | Resonance Sharpness (unused) | 0% to 100% | 50% | yes |
| `rs_speed` | Resonance Speed (unused) | 0% to 100% | 50% | yes |
| `rs_mix` | Resonance Mix (unused) | 0% to 100% | 100% | yes |
| `rs_delta` | Resonance Delta Listen (unused) | Off / On | Off | yes |
| `mb_on` | Multiband On | Off / On | Off | yes |
| `mb_xover_type` | Multiband Crossover | Linkwitz-Riley, Linear phase | Linkwitz-Riley | no |
| `mb_xo1_freq` | Crossover 1 | 30 Hz to 16.0 kHz | 120 Hz | yes |
| `mb_xo2_freq` | Crossover 2 | 30 Hz to 16.0 kHz | 650 Hz | yes |
| `mb_xo3_freq` | Crossover 3 | 30 Hz to 16.0 kHz | 5.50 kHz | yes |
| `mb_xo4_freq` | Crossover 4 (unused) | 30 Hz to 16.0 kHz | 5.50 kHz | yes |
| `mb_b1_thr` | MB 1 Threshold | −60.0 dB to 0.0 dB | −20.0 dB | yes |
| `mb_b1_ratio` | MB 1 Ratio | 1.5:1 to 2:1 | 1.8:1 | yes |
| `mb_b1_att` | MB 1 Attack | 30 ms to 70 ms | 50 ms | yes |
| `mb_b1_rel` | MB 1 Release | 150 ms to 300 ms | 200 ms | yes |
| `mb_b1_rel_auto` | MB 1 Release Auto | Off / On | On | yes |
| `mb_b1_knee` | MB 1 Knee | 0.0 dB to 12.0 dB | 6.0 dB | yes |
| `mb_b1_makeup` | MB 1 Makeup | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `mb_b1_mix` | MB 1 Mix | 0% to 100% | 100% | yes |
| `mb_b1_link` | MB 1 Stereo Link | 0% to 100% | 100% | yes |
| `mb_b1_mode` | MB 1 Mode | Stereo, Mid/Side | Stereo | yes |
| `mb_b1_solo` | MB 1 Solo | Off / On | Off | yes |
| `mb_b1_bypass` | MB 1 Bypass | Off / On | Off | yes |
| `mb_b1_trim` | MB 1 Gain Trim | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `mb_b2_thr` | MB 2 Threshold | −60.0 dB to 0.0 dB | −20.0 dB | yes |
| `mb_b2_ratio` | MB 2 Ratio | 1.3:1 to 1.8:1 | 1.5:1 | yes |
| `mb_b2_att` | MB 2 Attack | 20 ms to 50 ms | 35 ms | yes |
| `mb_b2_rel` | MB 2 Release | 100 ms to 200 ms | 150 ms | yes |
| `mb_b2_rel_auto` | MB 2 Release Auto | Off / On | Off | yes |
| `mb_b2_knee` | MB 2 Knee | 0.0 dB to 12.0 dB | 6.0 dB | yes |
| `mb_b2_makeup` | MB 2 Makeup | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `mb_b2_mix` | MB 2 Mix | 0% to 100% | 100% | yes |
| `mb_b2_link` | MB 2 Stereo Link | 0% to 100% | 100% | yes |
| `mb_b2_mode` | MB 2 Mode | Stereo, Mid/Side | Stereo | yes |
| `mb_b2_solo` | MB 2 Solo | Off / On | Off | yes |
| `mb_b2_bypass` | MB 2 Bypass | Off / On | Off | yes |
| `mb_b2_trim` | MB 2 Gain Trim | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `mb_b3_thr` | MB 3 Threshold | −60.0 dB to 0.0 dB | −20.0 dB | yes |
| `mb_b3_ratio` | MB 3 Ratio | 1.2:1 to 1.5:1 | 1.4:1 | yes |
| `mb_b3_att` | MB 3 Attack | 10 ms to 30 ms | 20 ms | yes |
| `mb_b3_rel` | MB 3 Release | 50 ms to 150 ms | 100 ms | yes |
| `mb_b3_rel_auto` | MB 3 Release Auto | Off / On | Off | yes |
| `mb_b3_knee` | MB 3 Knee | 0.0 dB to 12.0 dB | 6.0 dB | yes |
| `mb_b3_makeup` | MB 3 Makeup | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `mb_b3_mix` | MB 3 Mix | 0% to 100% | 100% | yes |
| `mb_b3_link` | MB 3 Stereo Link | 0% to 100% | 100% | yes |
| `mb_b3_mode` | MB 3 Mode | Stereo, Mid/Side | Stereo | yes |
| `mb_b3_solo` | MB 3 Solo | Off / On | Off | yes |
| `mb_b3_bypass` | MB 3 Bypass | Off / On | Off | yes |
| `mb_b3_trim` | MB 3 Gain Trim | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `mb_b4_thr` | MB 4 Threshold | −60.0 dB to 0.0 dB | −20.0 dB | yes |
| `mb_b4_ratio` | MB 4 Ratio | 1.1:1 to 1.5:1 | 1.3:1 | yes |
| `mb_b4_att` | MB 4 Attack | 1.0 ms to 10 ms | 5.0 ms | yes |
| `mb_b4_rel` | MB 4 Release | 20 ms to 80 ms | 50 ms | yes |
| `mb_b4_rel_auto` | MB 4 Release Auto | Off / On | Off | yes |
| `mb_b4_knee` | MB 4 Knee | 0.0 dB to 12.0 dB | 6.0 dB | yes |
| `mb_b4_makeup` | MB 4 Makeup | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `mb_b4_mix` | MB 4 Mix | 0% to 100% | 100% | yes |
| `mb_b4_link` | MB 4 Stereo Link | 0% to 100% | 100% | yes |
| `mb_b4_mode` | MB 4 Mode | Stereo, Mid/Side | Stereo | yes |
| `mb_b4_solo` | MB 4 Solo | Off / On | Off | yes |
| `mb_b4_bypass` | MB 4 Bypass | Off / On | Off | yes |
| `mb_b4_trim` | MB 4 Gain Trim | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `mb_b5_thr` | MB 5 (unused) Threshold | −60.0 dB to 0.0 dB | −20.0 dB | yes |
| `mb_b5_ratio` | MB 5 (unused) Ratio | 1:1 to 10:1 | 1.5:1 | yes |
| `mb_b5_att` | MB 5 (unused) Attack | 0.5 ms to 200 ms | 20 ms | yes |
| `mb_b5_rel` | MB 5 (unused) Release | 10 ms to 1.00 s | 200 ms | yes |
| `mb_b5_rel_auto` | MB 5 (unused) Release Auto | Off / On | Off | yes |
| `mb_b5_knee` | MB 5 (unused) Knee | 0.0 dB to 12.0 dB | 6.0 dB | yes |
| `mb_b5_makeup` | MB 5 (unused) Makeup | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `mb_b5_mix` | MB 5 (unused) Mix | 0% to 100% | 100% | yes |
| `mb_b5_link` | MB 5 (unused) Stereo Link | 0% to 100% | 100% | yes |
| `mb_b5_mode` | MB 5 (unused) Mode | Stereo, Mid/Side | Stereo | yes |
| `mb_b5_solo` | MB 5 (unused) Solo | Off / On | Off | yes |
| `mb_b5_bypass` | MB 5 (unused) Bypass | Off / On | Off | yes |
| `mb_b5_trim` | MB 5 (unused) Gain Trim | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `lem_on` | Low-End On | Off / On | Off | yes |
| `lem_mono_on` | Mono Maker On | Off / On | On | yes |
| `lem_mono_freq` | Mono Freq | 40 Hz to 300 Hz | 120 Hz | yes |
| `lem_mono_slope` | Mono Slope | 12 dB/oct, 24 dB/oct, 48 dB/oct | 24 dB/oct | yes |
| `lem_mono_amount` | Mono Amount | 0% to 100% | 100% | yes |
| `lem_rot_on` | Phase Rotator On | Off / On | Off | yes |
| `lem_rot_freq` | Rotator Freq | 30 Hz to 200 Hz | 80 Hz | yes |
| `lem_rot_angle` | Rotation | 0° to 360° | 0° | yes |
| `lem_tr_on` | Translator On | Off / On | Off | yes |
| `lem_tr_amount` | Translator Amount | 0% to 100% | 0% | yes |
| `lem_tr_mix` | Translator 2nd/3rd | 0% to 100% | 50% | yes |
| `bus_on` | Bus Comp On | Off / On | Off | yes |
| `bus_model` | Bus Comp Model | VCA, Punch | VCA | yes |
| `bus_thr` | Bus Comp Threshold | −40.0 dB to 0.0 dB | −12.0 dB | yes |
| `bus_ratio` | Bus Comp Ratio (unused) | 1.5:1, 2:1, 3:1, 4:1, 6:1, 10:1 | 2:1 | yes |
| `bus_att` | Bus Comp Attack | 10 ms to 50 ms | 25 ms | yes |
| `bus_rel` | Bus Comp Release | 100 ms to 400 ms | 200 ms | yes |
| `bus_rel_auto` | Bus Comp Release Auto | Off / On | On | yes |
| `bus_knee` | Bus Comp Knee | Soft, Medium | Soft | yes |
| `bus_sc_hpf` | Bus Comp SC HPF | 40 Hz to 150 Hz | 90 Hz | yes |
| `bus_mix` | Bus Comp Mix | 70% to 100% | 100% | yes |
| `bus_detect` | Bus Comp Peak/RMS | 0% to 100% | 50% | yes |
| `bus_link` | Bus Comp Stereo Link | 70% to 100% | 100% | yes |
| `bus_makeup_auto` | Bus Comp Auto Makeup | Off / On | Off | yes |
| `sat_on` | Saturation On | Off / On | Off | yes |
| `sat_xo1_freq` | Saturation Old Low/Mid | 60 Hz to 500 Hz | 150 Hz | yes |
| `sat_xo2_freq` | Saturation Old Mid/High | 1.00 kHz to 10.0 kHz | 3.00 kHz | yes |
| `sat_b1_drive` | Saturation Sub Drive | 0.0 dB to 24.0 dB | 0.0 dB | yes |
| `sat_b1_type` | Saturation Sub Type | Tube, Tape, Transformer, Diode | Tube | yes |
| `sat_b1_bias` | Saturation Sub Asymmetry | 0% to 100% | 0% | yes |
| `sat_b1_mix` | Saturation Sub Mix | 0% to 100% | 100% | yes |
| `sat_b1_out` | Saturation Sub Output | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `sat_b2_drive` | Saturation Bass Drive | 0.0 dB to 24.0 dB | 0.0 dB | yes |
| `sat_b2_type` | Saturation Bass Type | Tube, Tape, Transformer, Diode | Tube | yes |
| `sat_b2_bias` | Saturation Bass Asymmetry | 0% to 100% | 0% | yes |
| `sat_b2_mix` | Saturation Bass Mix | 0% to 100% | 100% | yes |
| `sat_b2_out` | Saturation Bass Output | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `sat_b3_drive` | Saturation Low-mid Drive | 0.0 dB to 24.0 dB | 0.0 dB | yes |
| `sat_b3_type` | Saturation Low-mid Type | Tube, Tape, Transformer, Diode | Tube | yes |
| `sat_b3_bias` | Saturation Low-mid Asymmetry | 0% to 100% | 0% | yes |
| `sat_b3_mix` | Saturation Low-mid Mix | 0% to 100% | 100% | yes |
| `sat_b3_out` | Saturation Low-mid Output | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `st_on` | Stereo On | Off / On | Off | yes |
| `st_split_freq` | Stereo Mid/High Split | 1.00 kHz to 10.0 kHz | 4.00 kHz | yes |
| `st_mid_width` | Mid Width | 0% to 200% | 100% | yes |
| `st_high_width` | High Width | 0% to 200% | 100% | yes |
| `st_ms_balance` | Mid/Side Balance | −6.0 dB to 6.0 dB | 0.0 dB | yes |
| `st_guard_on` | Correlation Guard | Off / On | Off | yes |
| `st_guard_thr` | Guard Threshold | -1.00 to 1.00 | 0.00 | yes |
| `clip_on` | Inflator On | Off / On | Off | yes |
| `clip_type` | Clipper Type | Hard, Soft, Soft knee, Diode | Soft | yes |
| `clip_thr` | Clipper Threshold | −12.0 dBFS to 0.0 dBFS | −1.0 dBFS | yes |
| `clip_shape` | Clipper Shape | 0% to 100% | 50% | yes |
| `clip_mix` | Clipper Mix | 0% to 100% | 100% | yes |
| `clip_lowprot` | Clipper Low Protect | Off / On | On | yes |
| `lim_on` | Limiter On | Off / On | Off | yes |
| `lim_lookahead` | Limiter Lookahead | 0.5 ms to 10 ms | 2.0 ms | no |
| `lim_rel` | Limiter Release | 10 ms to 500 ms | 100 ms | yes |
| `lim_rel_auto` | Limiter Release Auto | Off / On | On | yes |
| `lim_mode` | Limiter Mode | Transparent, Balanced, Aggressive | Balanced | yes |
| `lim_drive` | Limiter Drive | 0.0 dB to 24.0 dB | 0.0 dB | yes |
| `lim_ceiling` | Limiter Ceiling | −3.0 dBTP to 0.0 dBTP | −1.0 dBTP | yes |
| `lim_link` | Limiter Stereo Link | 0% to 100% | 100% | yes |
| `lim_transient` | Limiter Transients | 0% to 100% | 0% | yes |
| `out_on` | Output On (unused) | Off / On | On | yes |
| `out_gain` | Limiter Last Stand | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `out_dither` | Dither | Off, TPDF, Noise-shaped | Off | yes |
| `out_bits` | Dither Bits | 16 bit, 24 bit | 24 bit | yes |
| `sat_b1_solo` | Saturation Sub Solo | Off / On | Off | yes |
| `sat_b1_mute` | Saturation Sub Mute | Off / On | Off | yes |
| `sat_b2_solo` | Saturation Bass Solo | Off / On | Off | yes |
| `sat_b2_mute` | Saturation Bass Mute | Off / On | Off | yes |
| `sat_b3_solo` | Saturation Low-mid Solo | Off / On | Off | yes |
| `sat_b3_mute` | Saturation Low-mid Mute | Off / On | Off | yes |
| `clip_drive` | Clipper Drive | 0.0 dB to 24.0 dB | 0.0 dB | yes |
| `out_target` | Output Target Loudness (unused) | −30.0 LUFS to −3.0 LUFS | −9.0 LUFS | no |
| `infl_input` | Inflator Input | −6.0 dB to 12.0 dB | 0.0 dB | yes |
| `infl_effect` | Inflator Effect | 0% to 100% | 30% | yes |
| `infl_curve` | Inflator Curve | -50.0 to 50.0 | 0.00 | yes |
| `infl_output` | Inflator Output | −12.0 dB to 0.0 dB | 0.0 dB | yes |
| `infl_clip` | Inflator Clip 0 dB | Off / On | On | yes |
| `infl_split` | Inflator Band Split | Off / On | Off | yes |
| `lim_bands` | Limiter Bands | Classic, 8, 16, 26 | 26 | no |
| `lim_adapt_gain` | Limiter Adaptive Gain | 0.0 dB to 12.0 dB | 3.0 dB | yes |
| `lim_adapt_speed` | Limiter Adaptive Speed | 0% to 100% | 70% | yes |
| `lim_adapt_trans` | Limiter Adaptive Transients | 0% to 100% | 50% | yes |
| `lim_clip` | Limiter Clip | 0.0 dB to 9.0 dB | 0.0 dB | yes |
| `lim_leveler` | Limiter Leveler | 0% to 100% | 0% | yes |
| `lim_soften` | Limiter Soften | 0% to 100% | 0% | yes |
| `lim_density` | Limiter Density | 0% to 100% | 0% | yes |
| `lim_out_clip` | Limiter Output Clip | 0.0 dB to 6.0 dB | 0.0 dB | yes |
| `sat_b4_drive` | Saturation Mid Drive | 0.0 dB to 24.0 dB | 0.0 dB | yes |
| `sat_b4_type` | Saturation Mid Type | Tube, Tape, Transformer, Diode | Tube | yes |
| `sat_b4_bias` | Saturation Mid Asymmetry | 0% to 100% | 0% | yes |
| `sat_b4_mix` | Saturation Mid Mix | 0% to 100% | 100% | yes |
| `sat_b4_out` | Saturation Mid Output | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `sat_b4_solo` | Saturation Mid Solo | Off / On | Off | yes |
| `sat_b4_mute` | Saturation Mid Mute | Off / On | Off | yes |
| `sat_b5_drive` | Saturation Presence Drive | 0.0 dB to 24.0 dB | 0.0 dB | yes |
| `sat_b5_type` | Saturation Presence Type | Tube, Tape, Transformer, Diode | Tube | yes |
| `sat_b5_bias` | Saturation Presence Asymmetry | 0% to 100% | 0% | yes |
| `sat_b5_mix` | Saturation Presence Mix | 0% to 100% | 100% | yes |
| `sat_b5_out` | Saturation Presence Output | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `sat_b5_solo` | Saturation Presence Solo | Off / On | Off | yes |
| `sat_b5_mute` | Saturation Presence Mute | Off / On | Off | yes |
| `sat_b6_drive` | Saturation Air Drive | 0.0 dB to 24.0 dB | 0.0 dB | yes |
| `sat_b6_type` | Saturation Air Type | Tube, Tape, Transformer, Diode | Tube | yes |
| `sat_b6_bias` | Saturation Air Asymmetry | 0% to 100% | 0% | yes |
| `sat_b6_mix` | Saturation Air Mix | 0% to 100% | 100% | yes |
| `sat_b6_out` | Saturation Air Output | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `sat_b6_solo` | Saturation Air Solo | Off / On | Off | yes |
| `sat_b6_mute` | Saturation Air Mute | Off / On | Off | yes |
| `bus_ratio_v` | Bus Comp Ratio | 1.2:1 to 4:1 | 2:1 | yes |
| `bus_makeup` | Bus Comp Makeup | 0.0 dB to 4.0 dB | 0.0 dB | yes |
| `mb_b1_auto_gain` | MB 1 Auto Gain | Off / On | Off | yes |
| `mb_b2_auto_gain` | MB 2 Auto Gain | Off / On | Off | yes |
| `mb_b3_auto_gain` | MB 3 Auto Gain | Off / On | Off | yes |
| `mb_b4_auto_gain` | MB 4 Auto Gain | Off / On | Off | yes |
| `pq_lo_freq` | Pultec Low Freq | 20 Hz, 30 Hz, 60 Hz, 100 Hz | 60 Hz | yes |
| `pq_lo_boost` | Pultec Low Boost | 0.00 to 10.0 | 0.00 | yes |
| `pq_lo_atten` | Pultec Low Atten | 0.00 to 10.0 | 0.00 | yes |
| `pq_hi_freq` | Pultec High Boost Freq | 3 kHz, 4 kHz, 5 kHz, 8 kHz, 10 kHz, 12 kHz, 16 kHz | 10 kHz | yes |
| `pq_hi_boost` | Pultec High Boost | 0.00 to 10.0 | 0.00 | yes |
| `pq_hi_bw` | Pultec Bandwidth | 0.00 to 10.0 | 5.00 | yes |
| `pq_hi_atten_freq` | Pultec High Atten Freq | 5 kHz, 10 kHz, 20 kHz | 20 kHz | yes |
| `pq_hi_atten` | Pultec High Atten | 0.00 to 10.0 | 0.00 | yes |
| `pq_out` | Pultec Output | −12.0 dB to 12.0 dB | 0.0 dB | yes |
| `lem_mono_solo` | Low-End Mono Solo | Off / On | Off | no |
| `lem_sub_on` | Sub Synth On | Off / On | Off | yes |
| `lem_sub_mode` | Sub Synth Mode | Kick, Follow | Kick | yes |
| `lem_sub_amount` | Sub Synth Amount | 0% to 100% | 0% | yes |
| `lem_sub_tune` | Sub Synth Tune | 30 Hz to 90 Hz | 45 Hz | yes |
| `lem_sub_decay` | Sub Synth Decay | 40 ms to 600 ms | 220 ms | yes |
| `lem_sub_octave` | Sub Synth Octave Down | Off / On | Off | yes |
| `lem_lift_db` | Bass Lift | 0.0 dB to 6.0 dB | 0.0 dB | yes |
| `lem_lift_freq` | Bass Lift Freq | 60 Hz to 200 Hz | 110 Hz | yes |
| `lem_harm_char` | Harmonics Character | Clean, Warm, Growl, Tape | Clean | yes |
| `lem_harm_tone` | Harmonics Tone | -100% to 100% | 0% | yes |
| `lem_tight_amount` | Tighten Amount | 0% to 100% | 0% | yes |
| `lem_tight_speed` | Tighten Speed | 0% to 100% | 50% | yes |
| `lem_delta` | Low-End Delta | Off / On | Off | no |
| `pq_lowcut` | Pultec Low Cut | Off to 300 Hz | Off | yes |
| `pq_highcut` | Pultec High Cut | 3.00 kHz to Off | Off | yes |
| `lem_lift_on` | Bass Lift On | Off / On | On | yes |
| `lem_tight_on` | Tighten On | Off / On | On | yes |
| `lem_sub_decay_sync` | Sub Synth Decay Sync | Free, 1/1, 1/2, 1/4, 1/8, 1/16 | Free | yes |
