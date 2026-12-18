| Chorus tables: the Digitone's bytes, rebuilt from the owner's OS file by
| tools/import_digitone.py into imported/. Labels are ours.
        .include "rate.inc"
        .section .rodata,"a"
        .balign 4
        .globl chorus24_lut,chorus_hpf_coeffs,chorus_sample_rate,chorus_ring_words
chorus_sample_rate:
        .long CHORUS_RATE
chorus_ring_words:
        .long RING_WORDS
| 32 entries of the delay modulation's shaping curve (Q31)
chorus24_lut:
        .incbin "imported/lut.bin"
| 128 one-pole HPF coefficients for HPF 0..127 at the chosen rate (Q31).
chorus_hpf_coeffs:
        .if CHORUS_NATIVE_48
        .incbin "imported/hpf.bin"
        .else
        .incbin "imported/hpf24.bin"
        .endif

        .section .data,"aw"
        .balign 16
        .globl chorus_ring
chorus_ring:
        .space 4*RING_WORDS
