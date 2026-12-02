# 1200PT hydraulic solenoid tables

The accompanying CSV records the owner-confirmed mappings supplied for this
change. The original hydraulic sheets were not present in this repository.
Solenoid numbers are one-based; listed solenoids are energized at 12 V.

Group A (1, 3, 7, 12, 15, 16, 17, 18) is on for every active function.
The first sheet row marked "18" is solenoid 15; solenoid 13 is never on.
The unlabeled sixth UNFOLD sheet column is disregarded. FOLD and UNFOLD use
the same valve combinations because the tractor lever determines oil direction.

| Function | Solenoids in addition to group A |
| --- | --- |
| ROTATE | 5, 6, 8, 9 |
| ROTATE LOCK | 5, 9, 10, 14 |
| TONGUE | 10, 11, 14 |
| SET TONGUE LOCK | 10, 14 |
| INNER | none |
| LIMITED LIFT | 2, 4 |
| FULL LIFT | 2, 4 |

The PLANT reference row records the single lift output state shared by limited
and full lift; it is not a VT screen or a direct output control.

## Frame-height lift cutoff

UNFOLD row 6 (LIMITED LIFT) and FOLD row 1 (FULL LIFT) are armed lift modes.
While the frame-height count is on the safe side of the selected saved mark,
the complete output set is group A plus solenoids 2 and 4. LIMITED uses the
saved `limited_cnt`; FULL uses `full_raise_cnt`. The safe direction is derived
from `full_raise_cnt - stop_plant_cnt`; missing marks or a separation under
200 counts prevent arming.

At the selected limit, **only solenoids 2 and 4 turn off**. Group A and all
other outputs remain energized. Solenoids 2 and 4 turn back on only after the
count moves 40 counts past the limit in the return direction. Starting LIMITED
above its mark therefore starts with 2 and 4 off. The output cutoff is applied
through the same shared output writer as the other hydraulic actions.

The frame sensor fault conditions and operator recovery are documented in the
[hardware bring-up guide](../WIRING_GUIDE.md). A fault clears all outputs and
the active selection; it does not resume a lift when readings recover.
`start_plant_cnt` and `stop_plant_cnt` are saved as raw counts and used only to
validate sensor direction. They do not operate any outputs in this change.

UNFOLD row 6 and FOLD row 1 remain active across page changes. A different
action replaces the active action; pressing the same action switches it off.
An output-board fault or VT disconnect clears the selection and requests all
outputs off. An output-board write failure can prevent software from ensuring physical
de-energization; the existing board fault/inhibit remains in force.

VT loss is currently detected by polling the client's connected state. The VT
client implementation is not present locally, so its disconnect transitions and
whether a brief loss can be missed between polls have not been verified.

## Cancellation paths

The four softkeys and four top tabs previously cancelled all actions; they now
release only non-latched actions. Active-mask changes use the same release path.
Action replacement and press-again-off go through the shared selection instead
of cancelling separately. The output-fault path and observed VT loss are explicit
safety clears. Removed CAL handlers: `Button_PlantLower`,
`Button_PlantLimitedLift`, and `Button_PlantFullLift`. Removed the
`plant_control_init`, `plant_control_get_mode`, `plant_control_get_status`,
`plant_control_set_limited_lift`, `plant_control_set_full_lift`,
`plant_control_set_lowered`, `plant_control_update_sbin`,
`plant_control_apply_current_mode`, `plant_control_all_off`,
`plant_control_get_mode_string`, and `plant_control_get_sbin_string` entry
points, along with their plant-mode/status types and the now-unused S-bin
poll/update. The plant lift table remains as shared valve-function references
and does not drive outputs.

`fold_sequence_cancel` now preserves the two latched lifts. The unused legacy
start/next/previous sequence APIs, including the completion all-off, were removed.
Reapplying a step no longer turns outputs off first. No step timeout or timer
cancel was found in the repository; screen refresh and reconnect redraw from the
selection rather than clearing it.
