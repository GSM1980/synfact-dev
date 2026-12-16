# Core parameter storage (state-st 1.0.0)

Internal MAIN service for Sound/Kit metadata, native object lifetimes,
project codecs, +Drive Sound extensions and shared parameter-lock lanes.
The native SDK includes it once before any LFO3, ARP or Playhead consumer.
The browser catalog always includes it and does not offer it as a feature.
It requires core 2.9 / host API 20.

LFO3 2.0 is a separate feature initializer. Without that initializer the
service exposes no third LFO page or parameter metadata, installs no LFO
renderer into SRAM and subscribes to no LFO render operation. ARP retains
its existing locks and Sound persistence without selecting LFO3; Playhead
receives the same lifecycle notifications independently. The service keeps
the established `lfo3_*` backend symbols/source paths for lock/provenance
compatibility; these names no longer identify an optional feature dependency.

The core supplies full Kit-slot capacity, full-project mirror context and
the actual application-owned KitActive notifier. LFO3/Playhead keep their
existing inline Kit records. ARP keeps the existing APC1 carrier in the
associated pattern slot; individual live-Kit mirrors use their registered
full-project mirror and validate each native Sound binding before restore.
Short exports, foreign temporary Kits and unrecognized slots never authorize
out-of-bounds metadata access. No saved project layout or lock format changes.

**Lane limit (1.1.0).** The lanes one pattern half may hold, native and
sparse together, are `lfo3_lane_limit` (80, the stock block). A module that
keeps the native lanes past the block elsewhere may raise it: the 128-step
prototype sets 158. At 80 every check decides as before. Each compress
also sets `lfo3_native_keep`, the native lanes the block keeps (79, or 80
less the sparse lanes), for a module that patches the stock compress's
lane cap (400a81f4); without one the stock keeps 79.

**A pattern's second half (1.1.0).** For a module that keeps a second half
of a pattern in an image of its own, registered with `lfo3_owned_register`
(the 128-step prototype): `lfo3_owned_lanes_get(matrix, track, buf)` copies
a track's 16 LFO3/ARP lanes (16 x 64 values, `FFFFh` where there is none;
`buf` 0: none copied) and gives their mask; `lfo3_owned_lanes_put(matrix,
track, buf, mask)` replaces them in one publication and refuses a store it
does not own, a busy context or a store past 79 lanes. `lfo3_lane_census`,
when a module sets it, gives the native count for an LFO3/ARP lane's
limit check from the live store's matrix, the track and the native lanes:
the module counts the half the edit goes to. Unset, every check decides as
before.
