# Open5GS NB-IoT extensions (research fork)

This repository is a fork of [Open5GS](https://github.com/open5gs/open5gs) **v2.7.5**
(`7dfd9a39649700c24c22f1978ed7a35541a72cca`) that adds NB-IoT (NB-S1 mode) handling to the
EPC. It is a research prototype developed for a paper on NB-IoT support in an open-source EPC.
It is **not** a production release. A SIM7000G attached over the air on 2026-12-16, through the OAI
eNB, to an earlier version of this fork (the NB-IoT mark, the CP-CIoT announcement and the uplink
probe described at the end). R11 to R14 have **not** been tried with a real module.

The upstream `README.md` is unchanged. Everything specific to this fork is on the `main` branch.

## Scope

Stock Open5GS treats every UE as an LTE handset: RAT type EUTRAN everywhere, handset NAS
timers, no PSM, no eDRX, no access-type restrictions, and user data only over radio bearers. This
fork teaches the **MME** (and, where unavoidable, the SMF) to recognise UEs that arrive through
NB-IoT eNBs and to apply the NAS-level behaviour defined for them in 3GPP TS 24.301 (Release 13),
including user data inside NAS messages (Control plane CIoT EPS optimization).

Out of scope: user-plane CIoT optimisation, SCEF/T6a, IP-less bearers, SMS inside the control plane
service request, header compression, and applying the extended DRX cycle to RAN paging.

## Requirements and status

| ID | Change | Status |
|----|--------|--------|
| R1 | Mark eNBs as NB-IoT from configuration (`mme.nbiot.enb_id`) | Implemented, tested |
| R2 | Send RAT type EUTRAN-NB-IoT on S6a (ULR) and S11 (Create Session); the SMF accepts it on S5/S8 and reports it on Gx and Gy | Implemented, tested on S6a, S11 and Gx. Gy not exercised (no OCS in the lab). Gn unchanged (GTPv1 defines no NB-IoT RAT type) |
| R3 | NB-S1 NAS timers: +240 s for T3422/T3450/T3460/T3470, +180 s for T3489 (TS 24.301 §4.7) | Implemented. Measured on T3450, T3460, T3470 and T3489. T3422 not measured (needs a network-initiated detach, which the lab cannot trigger). T3413 intentionally unchanged (table 10.2.2, NOTE 8: network dependent) |
| R4 | Optionally announce *S1-U data transfer* in EPS network feature support (`mme.nbiot.s1u_data`) | Implemented, off by default. Whether a real module needs it is **unverified** |
| R5 | PSM: negotiate T3324 and extended T3412 in Attach and TAU (`mme.psm.enabled`) | Implemented, tested (Attach, TAU, reachability timer) |
| R6 | Do not page a UE whose T3324 has expired | Implemented, tested (also: reachable again after TAU or Service Request; T3324 in decihours) |
| R7 | eDRX: negotiate Extended DRX parameters in Attach and TAU (`mme.edrx.enabled`) | NAS negotiation only; the cycle is not applied to paging |
| R8 | Reject NB-IoT access for subscribers with *NB-IoT not allowed* (Access-Restriction-Data) | Implemented, tested for Attach and for TAU with a valid NAS security context (the restriction is kept from the last ULA) |
| R9 | NB-S1 mode: deny network-initiated dedicated bearers (TS 24.301 §5.5.1.1) | Implemented, tested (Create Bearer Request answered with *Denied in RAT*) |
| R10 | Announce Control plane CIoT EPS optimization in Attach and TAU, and mark the default bearer as *control plane only* | Implemented, tested. Always on behind a marked eNB, so enable R11 too: without it the MME announces something that it cannot carry |
| R11 | User data in NAS, both ways: CONTROL PLANE SERVICE REQUEST, SERVICE ACCEPT and ESM DATA TRANSPORT, with the MME as the GTP-U endpoint towards the SGW (`mme.gtpu`) | Implemented, off by default, tested |
| R12 | With R11: Attach, TAU and bearer messages without Initial Context Setup or E-RABs. The connection survives a TAU if the UE asks for it (*signalling active*) or was being paged | Implemented, tested |
| R13 | With R11: Release assistance indication. The MME releases the connection as soon as the UE says that it has finished, or after the one answer that it expects (TS 24.301 §6.6.4.2). Downlink data that was waiting for the UE, also while it was in PSM, is delivered first | Implemented, tested |
| R14 | Mark a tracking area as NB-IoT when the eNB declares it (*RAT-Type* in *Supported TAs*, S1 SETUP REQUEST and ENB CONFIGURATION UPDATE, TS 36.413 Release 13) | Implemented, tested |

## Configuration

All new options are off or empty by default; with none of them set, the MME behaves like
upstream v2.7.5.

```yaml
mme:
  gtpu:                # R11 to R13: user data in NAS for NB-IoT UEs
    server:
      - address: 127.0.0.2   # GTP-U address of the MME
  nbiot:
    enb_id:            # eNB IDs (decimal or hex) that connect through NB-IoT
      - 0x1A2B3
    s1u_data: false    # R4: announce S1-U data transfer to NB-IoT UEs
  psm:
    enabled: false     # R5/R6: grant the T3324 and extended T3412 requested by the UE
  edrx:
    enabled: false     # R7: echo the Extended DRX parameters requested by the UE
```

An eNB that declares a tracking area as NB-IoT needs no configuration (R14): the mark applies to
the UEs that enter through that tracking area, so one eNB can serve LTE and NB-IoT cells with
different TACs. `mme.nbiot.enb_id` is for eNBs that cannot declare it, such as those with S1AP
Release 10.5, and marks all of their UEs. The NB-IoT behaviour of R2, R3, R4, R8 and R10 to R13
applies only to UEs that attach through a marked eNB or tracking area.

Since R14, an eNB that declares NB-IoT gets that behaviour even with none of the options above set.
Enable `mme.gtpu` (R11) for such an eNB: R10 announces Control plane CIoT, and without R11 the MME
cannot carry the data.

## User data over the control plane (R11 to R13)

```
UE <--ESM DATA TRANSPORT (NAS)--> eNB <--S1AP--> MME <--GTP-U--> SGW-U <--GTP-U--> UPF
```

- **No radio bearers.** The eNB only carries NAS messages, which is all that a control-plane-only
  module such as the SIM7000G needs.
- **An idle UE** comes back, or answers a paging, with a CONTROL PLANE SERVICE REQUEST that may
  already carry its first data. The MME answers with a SERVICE ACCEPT, sent before any downlink data.
- **Integrity is mandatory.** A data message or service request that fails the check is not
  processed, and it does not move the UE's uplink NAS count.
- **LTE UEs on the same MME** keep their radio bearers.
- **It is not S11-U.** The standard defines separate F-TEID types for that interface. Here the MME
  puts its own address where that of the eNB would go (S1-U, in the Modify Bearer Request), so the
  SGW needs no changes.
- **The address** must be a specific one that the SGW-U can reach, not `0.0.0.0`: it is the one the
  MME gives to the SGW. It cannot be shared with an SGW-U or UPF on the same host (port 2152).

The code is in `src/mme/cp-ciot.c`.

## Fixes to stock Open5GS

These apply to every UE, not only to NB-IoT.

**A SERVICE REQUEST shorter than its 4 bytes no longer stops the MME.** It hit an assertion in the
NAS decoder or, if the MME knew the UE, in the integrity check. No valid integrity was needed. The MME
now discards the message, and also any other one too short for its header, which it read past the end.

**A registered UE can no longer stop the core with one message.** Backported from the Open5GS `main`
branch, not yet in a release when this was done (except the packet filter, in v2.7.7):

| Message | What stopped | Upstream commit |
|---|---|---|
| DEACTIVATE EPS BEARER CONTEXT ACCEPT that nobody asked for | MME | `cb095c116` |
| ACTIVATE DEDICATED EPS BEARER CONTEXT ACCEPT or REJECT that nobody asked for | MME | `c52227704` |
| BEARER RESOURCE MODIFICATION REQUEST with a packet filter cut short | SMF | `3c8178cff` |
| BEARER RESOURCE MODIFICATION REQUEST with an empty packet filter | MME | `0dab48457` |

**Session management (ESM) messages that fail the integrity check are discarded** (TS 24.301
§4.4.4.3), and they do not move the uplink NAS count. Before, the MME acted on them: a PDN DISCONNECT
REQUEST in clear text closed the UE's data connection. With EIA0 there is nothing to check.

**A replayed ciphered message no longer releases the UE's connection.** Deciphered with the wrong count
it turned into garbage, and the MME released the S1 context. It is now discarded.

## Verification

Each requirement was checked against a running MME with an emulated eNB/UE (pycrate-encoded
S1AP and NAS) and, for R2, a packet capture of S6a and S11. Every case was run against stock
v2.7.5 (expected to show the gap), the fork with the option off (expected to be identical to
upstream), and the fork with the option on.

Limits of that evidence:

- The UE is an emulated LTE UE, not an NB-IoT module. No real NB-IoT hardware was used.
- The test bench lives in the lab repository: https://github.com/franco0209/Narrowcast-NB/tree/docs/fork-mme-requisitos/conformance
- T3422 and the Gy RAT type were not measured; see the table above.

R11 to R13 were checked separately, against the whole core (MME, HSS, SGW, SMF, PCRF and UPF), with
two tools of [NextGENBIoT](https://github.com/franco0209/NextGENBIoT). R14 is checked with both: the
`declarado` test of the first (eNBs outside `mme.nbiot.enb_id`, one of them with an LTE and an
NB-IoT tracking area) and the second with the list removed.

- **`tools/nucleo-banco.py`, without radio.** An eNB and UEs built on pycrate, independent of this code.
  They check the integrity and order of everything that the MME sends, and that every ping (28 to 1500
  bytes) comes back unchanged. They also check what must be rejected without the real UE noticing: bad
  integrity, replays, unknown UEs. Then come about 2,300 NAS messages cut at every byte, about 9,000
  altered ones, most of them correctly signed, and more than 60,000 random GTP-U packets. Run with EEA0
  and EEA2, and with every daemon built with AddressSanitizer: no memory error in these tests. The
  `sinfirma`, `sueltos` and `filtro` tests cover the fixes to stock Open5GS (`sueltos` also sends every
  session message type), and the random messages include them.
- **`tools/ue-avisos.py`, with a complete eNB** and simulated NB-IoT UEs that sleep. The network pings
  them, the MME pages them, and they return the ping over the control plane. With good
  signal every ping comes back, with 1 to 20 UEs at once (60 out of 60 with 20).
- **With `mme.gtpu` unset**, the MME gives the same answers as the previous version of this fork, step by
  step, to a UE that tries each of the new messages.

## Known limitations

- **Not a complete NB-S1 network.** Control plane CIoT EPS optimization, mandatory in NB-S1 mode
  (TS 24.301 §5.3.15), needs `mme.gtpu`. Of it, SMS and header compression are missing, and so are
  the serving PLMN and APN rate control (TS 24.301 §6.3.8 and §6.3.9) and the congestion control with
  timer T3448 (§5.3.9A).
- **A UE that asks for radio bearers** (*active flag* in the service request or in the TAU) stays on
  the control plane: with `mme.gtpu` set, the MME sets up no radio bearers for NB-IoT UEs.
- The OAI `develop-nb-iot` eNB does not handle the S1AP Paging message (its handler is empty), so with
  that eNB an idle device does not receive downlink data even though the MME pages it correctly.
  [NextGENBIoT](https://github.com/franco0209/NextGENBIoT) does page.
- **Downlink data for a UE that missed all its pagings waits until the UE itself transmits.** The SGW
  keeps the packet and does not ask for another paging until it is delivered. This is how Open5GS works.
- The SGW-C does not answer a Release Access Bearers Request for a UE with no PDN connection left (it
  disconnected the last one); the MME sends it again and gives up. This is how stock Open5GS works.
- An ATTACH REQUEST from a UE that is already registered and connected can leave one bearer context
  unreleased in the MME. This also happens on stock Open5GS. When the MME is then shut down,
  AddressSanitizer reports a use after free.
- **The SGW-C stopped once** in these tests, in `sgwc_sxa_handle_session_modification_response()`
  (assertion `sess`), on an overloaded PC with AddressSanitizer. It did not happen again in three runs of
  that test on an idle PC. The cause is not known. This work does not change the SGW-C.
- R9 rejects a dedicated bearer with Open5GS's generic GTP error message (cause only); the SMF logs
  `No Bearer` on receipt but keeps working. Including the bearer context with the cause would be cleaner.

- A stock SMF rejects RAT type 8 (`Unknown RAT Type [8]`); this fork's SMF change is required
  for R2.
- R8 rejects with EMM cause #13, one of the three causes TS 29.272 Annex A allows for
  `DIAMETER_ERROR_RAT_NOT_ALLOWED` (#15, #13 or #12, operator's choice).
- A re-attach of the same IMSI a few milliseconds after a Detach, while the previous session is
  still being deleted, is released by the MME (GTP timeout ~7 s later). This also happens on stock
  v2.7.5 (10 out of 10 runs); it is not introduced by this fork.

## License

Open5GS is licensed under the GNU Affero General Public License v3.0 (see `LICENSE`). The
changes in this fork are distributed under the same license. Modified files carry the changes
described above; see `git log 7dfd9a3..main` for the complete list.

Copyright (c) 2026 Franco Jesús Cahua Soto, for the changes made in this fork. Original Open5GS
code remains copyright of its respective authors (see the headers of each file).

## Narrowcast connected-mode uplink probe (superseded by R11)

This probe came before R11 and is kept only to repeat the field test of 2026-12-16. It does nothing
when `mme.gtpu` is set.

CP1 advertises CP-CIoT in Attach/TAU for NB-IoT. To test uplink delivery, set
`NARROWCAST_CP_PROBE=1` on the MME. This opt-in lab adapter accepts the
ESM DATA TRANSPORT message for a registered UE on an active IPv4 bearer.
It checks the NAS integrity context, increasing count, assigned source address,
UDP destination 10.58.0.1:7777 and a 20-byte NB1 test token. Only the receiver
at the PGW can confirm delivery. The MME log records forwarding, not delivery.

This uses the bearer’s existing GTP-U endpoint at SGW-U. It does not negotiate
S11-U, implement idle control-plane service requests, downlink or general IP
routing. The lab uses EIA2/EEA0, so test only with non-sensitive messages.
See Narrowcast-NB docs/udp-cp.md for the test procedure.
