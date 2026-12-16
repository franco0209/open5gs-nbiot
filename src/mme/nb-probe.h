/* Narrowcast: one bounded uplink test over an already active EPS bearer.
 * This is a lab adapter to the existing SGW-U endpoint, not S11-U negotiation.
 * The receive socket at the PGW confirms delivery independently. */
#ifndef MME_NB_PROBE_H
#define MME_NB_PROBE_H

#include "mme-sm.h"

static unsigned nb_probe_u16(const uint8_t *p)
{
    return ((unsigned)p[0] << 8) | p[1];
}

/* TS 24.301 8.3.25, ESM DATA TRANSPORT. Only accept the dedicated
 * 10.58.0.1:7777 IPv4 UDP test and a session token, never arbitrary IP. */
static bool nb_probe_valid(const uint8_t *p, size_t len, uint32_t src)
{
    size_t i;
    const uint8_t *ip;
    const uint8_t dest[] = {10,58,0,1};
    if ((len != 53 && len != 54) || (p[0] & 15) != 2 ||
        p[1] || p[2] != 0xeb || nb_probe_u16(p+3) != 48)
        return false;
    if (len == 54 && (p[53] < 0xf0 || p[53] > 0xf2))
        return false;
    ip = p+5;
    if (ip[0] != 0x45 || nb_probe_u16(ip+2) != 48 ||
        (nb_probe_u16(ip+6) & 0xbfff) || !ip[8] || ip[9] != 17 ||
        memcmp(ip+12, &src, 4) || memcmp(ip+16, dest, 4) ||
        nb_probe_u16(ip+22) != 7777 || nb_probe_u16(ip+24) != 28 ||
        memcmp(ip+28, "NB1-", 4))
        return false;
    for (i = 32; i < 48; i++)
        if (!(ip[i] >= '0' && ip[i] <= '9') &&
            !(ip[i] >= 'a' && ip[i] <= 'f'))
            return false;
    return true;
}

static bool nb_probe_forward(mme_ue_t *ue, ogs_pkbuf_t *buf,
        ogs_nas_security_header_type_t security, uint32_t previous)
{
    mme_bearer_t *bearer;
    mme_sess_t *sess;
    struct sockaddr_in dst = {0};
    uint8_t gtpu[56] = {0x30, 0xff, 0, 48};
    uint32_t teid;
    int fd;
    ssize_t sent;

    if (!security.integrity_protected || security.new_security_context ||
        !SECURITY_CONTEXT_IS_VALID(ue) || !ue->selected_int_algorithm ||
        ue->ul_count.i32 <= previous || !mme_ue_is_nbiot(ue) ||
        !OGS_FSM_CHECK(&ue->sm, emm_state_registered))
        return false;

    bearer = mme_bearer_find_by_ue_ebi(ue, buf->data[0] >> 4);
    if (!bearer || !OGS_FSM_CHECK(&bearer->sm, esm_state_active) ||
        !bearer->sgw_s1u_teid || !bearer->sgw_s1u_ip.ipv4)
        return false;
    sess = mme_sess_find_by_id(bearer->sess_id);
    if (!sess || sess->paa.session_type != OGS_PDU_SESSION_TYPE_IPV4 ||
        !nb_probe_valid(buf->data, buf->len, sess->paa.addr))
        return false;

    teid = htobe32(bearer->sgw_s1u_teid);
    memcpy(gtpu+4, &teid, 4);
    memcpy(gtpu+8, buf->data+5, 48);
    dst.sin_family = AF_INET;
    dst.sin_port = htons(2152);
    dst.sin_addr.s_addr = bearer->sgw_s1u_ip.addr;
    fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    sent = sendto(fd, gtpu, sizeof(gtpu), MSG_DONTWAIT,
                  (struct sockaddr *)&dst, sizeof(dst));
    close(fd);
    return sent == sizeof(gtpu);
}
#endif
