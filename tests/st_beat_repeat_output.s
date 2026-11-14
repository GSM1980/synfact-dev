| SPDX-License-Identifier: GPL-2.0-or-later
| Test-only C ABI adapter to the real native physical DIRECT loop. The test
| loads the user's stock bytes and replaces only the loop's exit with RTS.
.text
.globl br_probe_native_direct
br_probe_native_direct:
 lea -44(%sp),%sp
 movem.l %d2-%d7/%a2-%a6,(%sp)
 movea.l 48(%sp),%a1
 movea.l 52(%sp),%a0
 move.l 56(%sp),%d0
 moveq #3,%d1
 sub.l %d0,%d1
 move.l #0x80000000,%d2
 asr.l %d1,%d2
 move.l #0x80000000,%d1
 moveq #0,%d0
 moveq #0,%d4
 movea.l #0x8000e1b0,%a3
 lea br_probe_zeros,%a4
 moveq #32,%d3
 jsr 0x4008fd32
 movem.l (%sp),%d2-%d7/%a2-%a6
 lea 44(%sp),%sp
 rts
