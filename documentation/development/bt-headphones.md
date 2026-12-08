# Bluetooth headphones

The console sends its sound to Bluetooth headphones as an A2DP source: classic Bluetooth (BR/EDR),
SBC at 48 kHz, joint stereo, 8 subbands, 16 blocks, loudness allocation. The code:

- `platform/common/pico/pico_sbc.c`: the SBC encoder, from the A2DP specification. Checked on the
  PC against ffmpeg's SBC decoder and encoder (`bench/sbc` in the project folder): the same delay
  (73 samples), gain 1.000 and the same SNR as ffmpeg's own encoder at bitpools 2, 35 and 53.
- `platform/common/pico/pico_bt_audio.inc`: HCI, pairing, L2CAP, AVDTP and the media packets. It
  runs on the Bluetooth service thread of `pico_bt.inc` (`svc_frame`, `svc_step`). While it is on,
  the console to console link is off.
- `platform/common/pico/pico_audio_stream.inc` (`ayaneo_audio_take`): the samples come from the
  console's 48 kHz ring as the cores write it, with the volume applied. The speaker amplifiers (or
  the jack's headphone driver) are muted while a stream plays (`ayaneo_audio_bt_quiet`).

What is not there: LE Audio (the controller has no isochronous channels), AAC, aptX, LDAC, AVRCP
(the headphones' own buttons and volume stay on the headphones), an SDP server (the console always
opens the audio channel itself, so the headphones need not look it up).

## The controller

MediaTek, Bluetooth 5.2: BR/EDR with EDR 2M and 3M, Secure Simple Pairing, extended inquiry
results; 6 ACL buffers of 1021 bytes. The firmware's default address (00:00:46:76:63:01) is the
same on every console: the console sets its own from its serial number (vendor command 0xFC1A,
locally administered), read back with Read BD_ADDR into the log.

## Sequences

Every HCI command waits for its Command Complete or Command Status before the next goes (one in
flight, a queue of 16).

Turning on (`oem bta:on`):

| # | Console | Controller / headphones |
|---|---------|-------------------------|
| 1 | The service thread up (`pico_bt_service_start`): firmware, LE set-up as before | |
| 2 | Set BD_ADDR (0xFC1A), Read BD_ADDR, Read Buffer Size, Set Event Mask (all to 0x3E), Host Buffer Size (290 byte ACL in), Simple Pairing Mode on, Inquiry Mode 2 (EIR), Class of Device 0x000814 (toy, game), Local Name "Pico Advance", Scan Enable 2 (page scan: known headphones may connect) | each answered |
| 3 | The keys from `/gammaos/BTKEYS.DAT`; a known pair: Create Connection to the newest | |

Finding headphones (`oem bta:scan`, then `oem bta:list`):

| # | Console | Controller / headphones |
|---|---------|-------------------------|
| 1 | Inquiry, general access code, 10.24 s | Inquiry Result (0x02), with RSSI (0x22) or Extended (0x2F, the name in the EIR) |
| 2 | | Inquiry Complete |
| 3 | Remote Name Request, one at a time, for each found without a name | Remote Name Request Complete |

Pairing and connecting (`oem bta:pair:N` new, `oem bta:conn[:N]` known):

| # | Console | Headphones |
|---|---------|------------|
| 1 | Create Connection (DM1..DH5, role switch allowed) | Command Status, then Connection Complete |
| 2 | Authentication Requested | |
| 3 | Link Key Request: Reply with the stored key, or Negative Reply | |
| 4 | (no key) IO Capability Request: Reply NoInputNoOutput, no OOB, general bonding without MITM | IO Capability Response |
| 5 | User Confirmation Request: Reply (Just Works); an old device: PIN Code Request, Reply "0000" | Simple Pairing Complete |
| 6 | Link Key Notification: stored on the card, newest first, four kept | Authentication Complete |
| 7 | Set Connection Encryption | Encryption Change |
| 8 | L2CAP Connection Request, PSM 0x19 (AVDTP) | Connection Response (pending, then success) |
| 9 | Configuration Request (MTU 672 in, L2CAP's default; a pair of headphones refused 255 as "unacceptable parameters") | Configuration Response; their Configuration Request: Response success (their MTU kept) |
| 10 | AVDTP DISCOVER | the end points: a free audio sink chosen |
| 11 | GET_CAPABILITIES for each sink until one has SBC | |
| 12 | SET_CONFIGURATION: 48 kHz, joint stereo, 16 blocks, 8 subbands, loudness, bitpool their min to min(their max, 51) | accept |
| 13 | OPEN | accept |
| 14 | L2CAP Connection Request, PSM 0x19 again: the media channel, configured as in 9 | |
| 15 | START | accept: the stream plays, the speaker is muted |

A stored key the headphones lost: Authentication Complete fails (0x05 or 0x06): the key is
forgotten, the link dropped, and `pair` makes a new one.

The headphones connect (they were paired before and come on):

| # | Headphones | Console |
|---|------------|---------|
| 1 | Connection Request | Accept (stay peripheral) if the address has a stored key, else Reject (0x0F) |
| 2 | Connection Complete | Authentication Requested, then as above from 3 |
| 3 | Either side opens the AVDTP signalling channel. As acceptor the console answers DISCOVER (one SBC source, SEID 1), GET_(ALL_)CAPABILITIES (48 kHz, joint stereo, 16 blocks, 8 subbands, loudness, bitpool 2 to 53), SET_CONFIGURATION, GET_CONFIGURATION, OPEN, START, SUSPEND, CLOSE, ABORT, DELAY_REPORT | No signalling channel 1.5 s after encryption: the console opens it and goes on as at 10 |
| 4 | The media channel open | the console sends START (a START of theirs is accepted too) |

Both sides may start the set-up at once: their SET_CONFIGURATION wins, and the answers to the
console's own commands from then on are ignored. A START before OPEN is refused (bad state).

Time limits: an AVDTP command 3 s, a channel's set-up 5 s (then the link drops), a page 20 s.
A channel or configuration refused drops the link. A link being dropped opens and accepts no
channel and ignores late security events; its Disconnect goes again every 3 s until the
Disconnection Complete, or until the controller answers "unknown connection" (the event was
lost on the way).

Ending: SUSPEND or CLOSE from the headphones stops the stream (the speaker comes back); a
Disconnection Complete clears every channel; `oem bta:off` disconnects (reason 0x13), then the
service thread ends and the radio powers off. The service stopped from elsewhere (the link
screen) ends the stream the same way, and sends the headphones a Disconnect (Wi-Fi may keep the
radio on). While the headphones' side is on, the console to console link is closed (an LE
connect in progress is cancelled) and its requests are dropped.

## The stream

Each service wake (every 4 ms while a stream plays): the samples the ring has gained, encoded 128
stereo frames at a time; a packet when 5 frames are ready (13.3 ms at 48 kHz; 588 bytes at bitpool
51), fewer if the headphones' MTU or the ACL buffer is smaller. RTP header (payload type 96,
timestamp in samples), the SBC header byte (frame count), the frames. A packet goes only while
more than two controller buffers are free (two stay for signalling); otherwise it is dropped and
counted (`oem bta:st`), so a weak link costs sound, not delay. Buffers out and none back for
1 s: the console sends HCI Flush (the controller gives flushed packets back through Number of
Completed Packets). None back 2 s after that: the event itself was lost (the byte pipe can
overrun), and all buffers are taken back. With the console's audio off or paused (fast forward) the stream carries silence at the
13 MHz timer's pace. So does a ring with nothing new for 40 ms (the shelf between two cart
sounds): headphones fed nothing run dry, and a short sound after the gap is lost while they
start again. The stream counts the sound it sent, so that silence also makes up the wait and
any time missed at a sound's start or end: the headphones get real time. The ring is read 64 frames behind the writer (the cores may run on the
other CPU core).

## Commands (fastboot, `oem bta:...`)

`on` (`on:1`: on by itself, off when no headphones answer), `off`, `scan`, `list`, `pair:N`, `conn[:N]` (a stored pair, 0 the newest), `drop`,
`forget:N`, `tone:1` / `tone:0` (a 1 kHz tone in place of the console's sound), `st` (the state).
One request waits at a time: another one fails with "busy" until the service thread takes it
(after `on`, the radio's firmware loads first). With the service not running, every request
but `on` fails ("off"), so none is left over for a later start. `off` takes the place of a
waiting request; `off` over a waiting `on` turns the radio off again when `on` started it. The steps go into `oem btlog`.

## Settings page

Settings > Headphones (emu/gba/pico_net_ui.c, screen NUI_BTA) makes the same requests through
`pico_bta_ask` (pico_bta.h) and reads `pico_bta_get` each frame. Rows: Headphones On/Off; when on,
the paired ones (A connects or disconnects, X twice forgets), Find headphones, and the audio
devices found that are not paired (A pairs). One pair at a time: A on another one while one is
connected says to disconnect it first. The status line shows the last failure in words.

The row's On or Off goes to `/gammaos/net/bt.on`. With On there, the headphones go on again at
power on (`on:1`; the radio starts 2 s later, after the menu's first frames and a resumed game's
load) and connect to the newest pair. The newest pair is paged again 2 s after each page that
fails, for a minute (headphones that were on at the console's power off still hold the old link
for up to 20 s); then Bluetooth goes off, and `bt.on` stays On for the next power on. With none
paired it goes off at once. A link the headphones end, or one that fades, starts the same minute
(between pages, page scan lets them connect by themselves; a request while a page runs is
refused). A link that drops again inside its minute does not start a new one. A link that
connects and is not secured in 10 s (an event lost) is let go. A request from the page (Find, pair, connect,
disconnect, forget) ends this, so the page can be used with no headphones near. Only the row's
Off, a power off, or no headphones answering turns the headphones off: the menu, an eject, and the
Link screen's or Netplay's own off leave the service on while the headphones have it.
