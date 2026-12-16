# Open5GS NB-IoT extensions (research fork)

This repository is a fork of [Open5GS](https://github.com/open5gs/open5gs) **v2.7.5**
(`7dfd9a39649700c24c22f1978ed7a35541a72cca`) that adds NB-IoT (NB-S1 mode) handling to the
EPC. It is a research prototype developed for a paper on NB-IoT support in an open-source EPC.
It is **not** a production release and has **not** been validated with a real NB-IoT module.

The upstream `README.md` is unchanged. Everything specific to this fork lives on the
`nbiot/v2.7.5` branch, one commit per requirement.

## Scope

Stock Open5GS treats every UE as an LTE handset: RAT type EUTRAN everywhere, handset NAS
timers, no PSM, no eDRX, no access-type restrictions. This fork teaches the **MME** (and, where
unavoidable, the SMF) to recognise UEs that arrive through NB-IoT eNBs and to apply the NAS-level
behaviour defined for them in 3GPP TS 24.301 (Release 13).

Out of scope: CIoT data transfer (control-plane or user-plane optimisation), SCEF/T6a, IP-less
bearers, and applying the extended DRX cycle to RAN paging.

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

## Configuration

All new options are off or empty by default; with none of them set, the MME behaves like
upstream v2.7.5.

```yaml
mme:
  nbiot:
    enb_id:            # eNB IDs (decimal or hex) that connect through NB-IoT
      - 0x1A2B3
    s1u_data: false    # R4: announce S1-U data transfer to NB-IoT UEs
  psm:
    enabled: false     # R5/R6: grant the T3324 and extended T3412 requested by the UE
  edrx:
    enabled: false     # R7: echo the Extended DRX parameters requested by the UE
```

S1AP Release 10.5 eNBs cannot declare themselves NB-IoT, which is why the mark comes from the
MME configuration. The NB-IoT behaviour of R2, R3, R4 and R8 applies only to UEs that attach
through a marked eNB.

## Verification

Each requirement was checked against a running MME with an emulated eNB/UE (pycrate-encoded
S1AP and NAS) and, for R2, a packet capture of S6a and S11. Every case was run against stock
v2.7.5 (expected to show the gap), the fork with the option off (expected to be identical to
upstream), and the fork with the option on.

Limits of that evidence:

- The UE is an emulated LTE UE, not an NB-IoT module. No real NB-IoT hardware was used.
- The test bench lives in the lab repository: https://github.com/franco0209/Narrowcast-NB/tree/docs/fork-mme-requisitos/conformance
- T3422 and the Gy RAT type were not measured; see the table above.

## Known limitations

- **Not yet a conformant NB-S1 network.** TS 24.301 §5.3.15 makes control plane CIoT EPS optimization
  mandatory for the network in NB-S1 mode; this fork does not implement it yet. A test with the
  OAI NB-IoT eNB (fake radio) showed that it carries a NAS-only connection end to end (uplink NAS,
  downlink NAS and release without Initial Context Setup), so the remaining work is mainly in the core.
- The OAI `develop-nb-iot` eNB used in the lab does not handle the S1AP Paging message (its handler is
  empty), so with that eNB an idle device does not receive downlink data even though the MME pages it
  correctly. R6 was verified with an emulated eNB.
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

## Narrowcast connected-mode uplink probe (experimental)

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
