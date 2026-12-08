# The secure firmware GammaOS Pico installs

`tee_kpa_gammaos.img` (Konkr Pocket Advance): the console's stock `tee.img` (`tools/konkr/stock`)
after `../gammaos_cpc_patch.py` with its profile, which lets the bootloader power the other CPU
cores (see `../README.md`). It differs from the stock file in one instruction and in the
certificate that covers it.

It is kept here, and not made again, because the tool signs with a random salt: each run gives a
file that is as valid but not the same bytes, and these are the bytes that were started on the
console. `SHA256SUMS` holds its checksum. The Pico Advance flash package does not carry it (it
writes `lk_a` only).
