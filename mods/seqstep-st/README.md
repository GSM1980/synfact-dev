# Sequencer step service (seqstep-st 1.0.0)

Internal MAIN service: the five places where the OS 1.42 sequencer uses a
track's step, shared by every module that changes which step a track plays.
The native builder includes it once, before its first client
(`smz_module.services: ["seqstep-st"]`); it is never a choice of its own.

| site | what uses the step |
|---|---|
| `4008cf78`, `4008cf8c` | the trig preparation at a step's tick 0 |
| `4008c27c` | the trig of a pattern started mid-way |
| `4008d230` | each tick's copy of the step and the step before for the UI |
| `4008b7be` | the step the trig and page LEDs show |

The sequencer keeps counting forwards, as stock; each site hands on what the
clients make of that count, in this order:

1. **The length.** A track of `st_steps_pattern` (any of the 13, the FX track
   too) with `st_steps_len[t]` set
   counts to that length (up to 128); any other track to its stock length.
2. **The order.** Playhead's mode for the track (`playhead_step`,
   `seq-direction.c`) maps the count to the step it plays, over that length.
3. **The half.** When `st_steps_half` is set, it gives the trig preparation
   the pattern image of the step's half and the step in it, and the UI the
   step & 63; `st_steps_shown` gives the LEDs' step, and `st_steps_loop`,
   if set, the client's page loop: the UI copy runs a long track's step
   through it before the & 63 (the UI's own loop remap leaves these tracks
   to the client), and keeps the steps before the & 63 in
   `st_steps_ui_real` (a client's live recording reads the real step).

The sites go in while some kit has a Playhead mode or a client has called
`st_steps_use_halves(1)`, and come out when neither holds; with none of them
the sequencer runs the stock code. Before the first write the service checks
each site's stock words and the CRC of the code around them, and refuses
(writing nothing) if they differ. `seq-direction.s` documents each site and
its registers.

Clients: Playhead (`mods/playhead-st`, the step orders) and the 128-step
prototype (`tools/probes/seq128-proto-st`, the second halves).
