/* Datos por el plano de control en NB-IoT: ver cp-ciot.h y NBIOT.md */

#include <netinet/ip.h>
#include <netinet/ip6.h>

#include "ogs-gtp.h"

#include "cp-ciot.h"
#include "mme-sm.h"
#include "mme-path.h"
#include "mme-gtp-path.h"
#include "s1ap-path.h"
#include "nas-path.h"
#include "emm-build.h"
#include "esm-build.h"
#include "emm-handler.h"

bool mme_cp_enabled(enb_ue_t *enb_ue)
{
    return ogs_list_first(&ogs_gtp_self()->gtpu_list) &&
            mme_enb_ue_is_nbiot(enb_ue);
}

/******************************************************************************
 * Del SGW al UE
 ******************************************************************************/

/* Tras un reinicio del MME el SGW puede seguir usando un TEID que ahora es de
 * otro UE: solo se entrega lo que va a la direccion de esta sesion */
static bool destination_is_ue(mme_sess_t *sess, ogs_pkbuf_t *pkbuf)
{
    struct ip *ip_h = (struct ip *)pkbuf->data;
    struct ip6_hdr *ip6_h = (struct ip6_hdr *)pkbuf->data;
    ogs_paa_t *paa = &sess->paa;
    bool dual = paa->session_type == OGS_PDU_SESSION_TYPE_IPV4V6;

    if (pkbuf->len >= sizeof(*ip_h) && ip_h->ip_v == 4)
        return (dual || paa->session_type == OGS_PDU_SESSION_TYPE_IPV4) &&
                ip_h->ip_dst.s_addr == (dual ? paa->both.addr : paa->addr);

    if (pkbuf->len >= sizeof(*ip6_h) && ip_h->ip_v == 6)
        return (dual || paa->session_type == OGS_PDU_SESSION_TYPE_IPV6) &&
                (IN6_IS_ADDR_LINKLOCAL(&ip6_h->ip6_dst) ||
                 IN6_IS_ADDR_MULTICAST(&ip6_h->ip6_dst) ||
                 memcmp(&ip6_h->ip6_dst, dual ? paa->both.addr6 : paa->addr6,
                    OGS_IPV6_DEFAULT_PREFIX_LEN >> 3) == 0);

    return false;
}

/* TS 24.301 5.3.1.2.2: el UE ha dicho que no espera nada mas */
static void release_connection(enb_ue_t *enb_ue)
{
    if (enb_ue->relcause.group) /* ya se esta soltando */
        return;
    enb_ue->relcause.group = S1AP_Cause_PR_nas;
    enb_ue->relcause.cause = S1AP_CauseNas_normal_release;
    mme_send_release_access_bearer_or_ue_context_release(enb_ue);
}

/* Devuelve false si no hay UE conectado al otro lado del tunel */
static bool send_to_ue(uint32_t teid, ogs_pkbuf_t *pkbuf)
{
    mme_bearer_t *bearer = NULL;
    mme_sess_t *sess = NULL;
    mme_ue_t *mme_ue = NULL;
    enb_ue_t *enb_ue = NULL;
    ogs_pkbuf_t *esmbuf = NULL;

    if (teid >= OGS_MIN_POOL_ID && teid <= OGS_MAX_POOL_ID)
        bearer = mme_bearer_find_by_id(teid);
    if (bearer) {
        sess = mme_sess_find_by_id(bearer->sess_id);
        mme_ue = mme_ue_find_by_id(bearer->mme_ue_id);
    }
    if (sess && mme_ue)
        enb_ue = enb_ue_find_by_id(mme_ue->enb_ue_id);
    if (!enb_ue)
        return false;

    if (!mme_cp_enabled(enb_ue) ||
        !OGS_FSM_CHECK(&mme_ue->sm, emm_state_registered) ||
        !destination_is_ue(sess, pkbuf)) {
        ogs_warn("[%s] Downlink data dropped: EBI[%d] %d bytes",
                mme_ue->imsi_bcd, bearer->ebi, pkbuf->len);
        return true;
    }

    ogs_debug("[%s] Downlink data: EBI[%d] %d bytes",
            mme_ue->imsi_bcd, bearer->ebi, pkbuf->len);
    esmbuf = esm_build_data_transport(bearer, pkbuf);
    if (esmbuf)
        ogs_expect(OGS_OK ==
                nas_eps_send_to_downlink_nas_transport(enb_ue, esmbuf));

    enb_ue->cp_downlink_pending = false;
    if (enb_ue->cp_release_after_downlink)
        release_connection(enb_ue);

    return true;
}

static void gtpu_recv_cb(short when, ogs_socket_t fd, void *data)
{
    int len;
    ssize_t size;
    char buf[OGS_ADDRSTRLEN];
    ogs_sock_t *sock = data;
    ogs_sockaddr_t from;
    ogs_pkbuf_t *pkbuf = NULL, *echo_rsp = NULL;
    ogs_gtp2_header_desc_t header;

    ogs_assert(fd != INVALID_SOCKET);
    ogs_assert(sock);

    pkbuf = ogs_pkbuf_alloc(NULL, OGS_MAX_PKT_LEN);
    ogs_assert(pkbuf);
    ogs_pkbuf_put(pkbuf, OGS_MAX_PKT_LEN);

    size = ogs_recvfrom(fd, pkbuf->data, pkbuf->len, 0, &from);
    if (size <= 0) {
        ogs_log_message(OGS_LOG_ERROR, ogs_socket_errno,
                "ogs_recvfrom() failed");
        goto cleanup;
    }
    ogs_pkbuf_trim(pkbuf, size);

    len = ogs_gtpu_parse_header(&header, pkbuf);
    if (len < 0 || (header.flags >> 5) != 1) {
        ogs_error("[DROP] Invalid GTP-U packet from [%s]",
                OGS_ADDR(&from, buf));
        goto cleanup;
    }

    switch (header.type) {
    case OGS_GTPU_MSGTYPE_ECHO_REQ:
        echo_rsp = ogs_gtp2_handle_echo_req(pkbuf);
        if (echo_rsp) {
            size = ogs_sendto(fd, echo_rsp->data, echo_rsp->len, 0, &from);
            ogs_expect(size == echo_rsp->len);
            ogs_pkbuf_free(echo_rsp);
        }
        break;
    case OGS_GTPU_MSGTYPE_GPDU:
        ogs_assert(ogs_pkbuf_pull(pkbuf, len));
        /* TS 23.007 22: con el Error Indication el SGW deja de mandar, guarda
         * lo que llegue y pide que se avise al UE */
        if (!send_to_ue(header.teid, pkbuf)) {
            ogs_warn("[%s] Error Indication: TEID[0x%x]",
                    OGS_ADDR(&from, buf), header.teid);
            ogs_gtp1_send_error_indication(sock, header.teid, 0, &from);
        }
        break;
    case OGS_GTPU_MSGTYPE_END_MARKER:
        break;
    default:
        ogs_warn("GTP-U Type[%d] from [%s] ignored",
                header.type, OGS_ADDR(&from, buf));
    }

cleanup:
    ogs_pkbuf_free(pkbuf);
}

int mme_cp_open(void)
{
    ogs_socknode_t *node = NULL;
    ogs_sock_t *sock = NULL;

    if (!ogs_list_first(&ogs_gtp_self()->gtpu_list))
        return OGS_OK;

    ogs_list_for_each(&ogs_gtp_self()->gtpu_list, node) {
        sock = ogs_gtp_server(node);
        if (!sock) return OGS_ERROR;

        if (sock->family == AF_INET)
            ogs_gtp_self()->gtpu_sock = sock;
        else if (sock->family == AF_INET6)
            ogs_gtp_self()->gtpu_sock6 = sock;

        node->poll = ogs_pollset_add(ogs_app()->pollset,
                OGS_POLLIN, sock->fd, gtpu_recv_cb, sock);
        ogs_assert(node->poll);
    }

    OGS_SETUP_GTPU_SERVER;

    return OGS_OK;
}

void mme_cp_close(void)
{
    ogs_socknode_remove_all(&ogs_gtp_self()->gtpu_list);
}

void mme_cp_set_path(mme_bearer_t *bearer)
{
    bearer->enb_s1u_teid = bearer->id;
    bearer->enb_s1u_ip = ogs_gtp_self()->gtpu_ip;
}

static bool modify_bearer_ongoing(mme_ue_t *mme_ue)
{
    sgw_ue_t *sgw_ue = sgw_ue_find_by_id(mme_ue->sgw_ue_id);
    ogs_gtp_xact_t *xact = NULL;

    ogs_assert(sgw_ue);
    ogs_list_for_each(&sgw_ue->gnode->local_list, xact)
        if (xact->seq[0].type == OGS_GTP2_MODIFY_BEARER_REQUEST_TYPE &&
            OGS_POINTER_TO_UINT(xact->data) == mme_ue->id)
            return true;

    return false;
}

void mme_cp_open_path(enb_ue_t *enb_ue, mme_ue_t *mme_ue)
{
    mme_sess_t *sess = NULL;
    mme_bearer_t *bearer = NULL;

    ogs_list_init(&mme_ue->bearer_to_modify_list);
    ogs_list_for_each(&mme_ue->sess_list, sess) {
        ogs_list_for_each(&sess->bearer_list, bearer) {
            if (!OGS_FSM_CHECK(&bearer->sm, esm_state_active))
                continue;
            mme_cp_set_path(bearer);
            ogs_list_add(&mme_ue->bearer_to_modify_list,
                    &bearer->to_modify_node);
            /* Lo que el SGW le guardo mientras no se le podia avisar, o hasta
             * que ha contestado al aviso */
            if (bearer->cp_downlink_waiting)
                enb_ue->cp_downlink_pending = true;
            bearer->cp_downlink_waiting = false;
        }
    }
    /* Si ya hay una en camino lleva a este mismo MME. El SGW no contesta a dos
     * solapadas, y sin respuesta se acaba borrando la sesion */
    if (ogs_list_first(&mme_ue->bearer_to_modify_list) &&
        !modify_bearer_ongoing(mme_ue))
        ogs_expect(OGS_OK ==
                mme_gtp_send_modify_bearer_request(enb_ue, mme_ue, 1, 0));

    if (MME_PAGING_ONGOING(mme_ue))
        mme_send_after_paging(mme_ue, false);
}

/******************************************************************************
 * Del UE al SGW
 ******************************************************************************/

static void send_to_sgw(mme_bearer_t *bearer, void *data, int len)
{
    ogs_gtp_node_t *gnode = NULL;
    ogs_gtp2_header_desc_t header;
    ogs_pkbuf_t *pkbuf = NULL;

    gnode = ogs_gtp_node_find_by_ip(
            &ogs_gtp_self()->gtpu_peer_list, &bearer->sgw_s1u_ip);
    if (!gnode) {
        gnode = ogs_gtp_node_add_by_ip(&ogs_gtp_self()->gtpu_peer_list,
                &bearer->sgw_s1u_ip, ogs_gtp_self()->gtpu_port);
        if (!gnode)
            return;
    }
    if (!gnode->sock && ogs_gtp_connect(ogs_gtp_self()->gtpu_sock,
                ogs_gtp_self()->gtpu_sock6, gnode) != OGS_OK)
        return;

    pkbuf = ogs_pkbuf_alloc(NULL, OGS_GTPV1U_5GC_HEADER_LEN + len);
    ogs_assert(pkbuf);
    ogs_pkbuf_reserve(pkbuf, OGS_GTPV1U_5GC_HEADER_LEN);
    ogs_pkbuf_put_data(pkbuf, data, len);

    memset(&header, 0, sizeof(header));
    header.type = OGS_GTPU_MSGTYPE_GPDU;
    header.teid = bearer->sgw_s1u_teid;
    ogs_gtp2_send_user_plane(gnode, &header, pkbuf);
}

void mme_cp_handle_data(mme_ue_t *mme_ue,
        ogs_nas_security_header_type_t h, ogs_nas_eps_message_t *message)
{
    ogs_nas_user_data_container_t *user_data =
        &message->esm.esm_data_transport.user_data_container;
    enb_ue_t *enb_ue = enb_ue_find_by_id(mme_ue->enb_ue_id);
    mme_bearer_t *bearer = NULL;
    ogs_pkbuf_t *esmbuf = NULL;

    ogs_assert(enb_ue);

    if (!h.integrity_protected ||
        !OGS_FSM_CHECK(&mme_ue->sm, emm_state_registered)) {
        ogs_warn("[%s] Uplink data dropped: integrity[%d]",
                mme_ue->imsi_bcd, h.integrity_protected);
        return;
    }

    /* El portador puede no constar aun como activo: su aceptacion, que venia en
     * el Attach Complete, puede estar todavia en la cola */
    bearer = mme_bearer_find_by_ue_ebi(
            mme_ue, message->esm.h.eps_bearer_identity);
    if (!bearer || !bearer->sgw_s1u_teid) {
        /* TS 24.301 7.3.2 f */
        ogs_warn("[%s] Uplink data: no EPS bearer [%d]",
                mme_ue->imsi_bcd, message->esm.h.eps_bearer_identity);
        esmbuf = esm_build_status(mme_ue, message->esm.h.eps_bearer_identity,
                message->esm.h.procedure_transaction_identity,
                OGS_NAS_ESM_CAUSE_INVALID_EPS_BEARER_IDENTITY);
        if (esmbuf)
            ogs_expect(OGS_OK ==
                    nas_eps_send_to_downlink_nas_transport(enb_ue, esmbuf));
        return;
    }

    ogs_debug("[%s] Uplink data: EBI[%d] %d bytes",
            mme_ue->imsi_bcd, bearer->ebi, user_data->length);
    if (user_data->length)
        send_to_sgw(bearer, user_data->buffer, user_data->length);

    /* R13, TS 24.301 6.6.4.2: el UE avisa de que ha terminado */
    if (message->esm.esm_data_transport.presencemask &
        OGS_NAS_EPS_ESM_DATA_TRANSPORT_RELEASE_ASSISTANCE_INDICATION_PRESENT) {
        int ddx = message->esm.esm_data_transport.
            release_assistance_indication.ddx;

        if (ddx == OGS_NAS_DDX_NO_FURTHER_DATA && !enb_ue->cp_downlink_pending)
            release_connection(enb_ue);
        else if (ddx == OGS_NAS_DDX_NO_FURTHER_DATA ||
                ddx == OGS_NAS_DDX_SINGLE_DOWNLINK_DATA)
            enb_ue->cp_release_after_downlink = true;
    }
}

/******************************************************************************
 * El UE vuelve de reposo: CONTROL PLANE SERVICE REQUEST
 ******************************************************************************/

bool mme_cp_is_service_request(enb_ue_t *enb_ue, ogs_nas_eps_message_t *message)
{
    return message->emm.h.security_header_type ==
                OGS_NAS_SECURITY_HEADER_PLAIN_NAS_MESSAGE &&
            message->emm.h.message_type ==
                OGS_NAS_EPS_CONTROL_PLANE_SERVICE_REQUEST &&
            mme_cp_enabled(enb_ue);
}

static bool is_data_transport(const uint8_t *p, int len)
{
    return len >= 3 && (p[0] & 0xf) == OGS_NAS_PROTOCOL_DISCRIMINATOR_ESM &&
            p[2] == OGS_NAS_EPS_ESM_DATA_TRANSPORT;
}

bool mme_cp_needs_integrity(enb_ue_t *enb_ue, ogs_pkbuf_t *nasbuf)
{
    const uint8_t *p = nasbuf->data;

    if (!mme_cp_enabled(enb_ue))
        return false;

    return (nasbuf->len >= 2 && p[0] == OGS_NAS_PROTOCOL_DISCRIMINATOR_EMM &&
                p[1] == OGS_NAS_EPS_CONTROL_PLANE_SERVICE_REQUEST) ||
           is_data_transport(p, nasbuf->len);
}

ogs_nas_emm_cause_t mme_cp_handle_service_request(
        enb_ue_t *enb_ue, mme_ue_t *mme_ue, bool registered,
        ogs_nas_security_header_type_t h, ogs_nas_eps_message_t *message)
{
    ogs_nas_eps_control_plane_service_request_t *request =
        &message->emm.control_plane_service_request;
    ogs_nas_esm_message_container_t *container =
        &request->esm_message_container;
    uint8_t ksi = request->control_plane_service_type.nas_key_set_identifier;
    ogs_nas_eps_service_request_t service_request;
    ogs_pkbuf_t *nasbuf = NULL;

    /* Hasta aqui abajo no se toca nada: un mensaje que se rechaza deja como
     * estaba el contexto del UE, y tambien el aviso que tenga en curso */
    if (!registered || !h.integrity_protected || !MME_UE_HAVE_IMSI(mme_ue) ||
        ksi == OGS_NAS_KSI_NO_KEY_IS_AVAILABLE ||
        !SESSION_CONTEXT_IS_AVAILABLE(mme_ue))
        return OGS_NAS_EMM_CAUSE_UE_IDENTITY_CANNOT_BE_DERIVED_BY_THE_NETWORK;

    if (!ACTIVE_EPS_BEARERS_IS_AVAIABLE(mme_ue))
        return OGS_NAS_EMM_CAUSE_NO_EPS_BEARER_CONTEXT_ACTIVATED;

    if (mme_find_served_tai(&enb_ue->saved.tai) < 0)
        return OGS_NAS_EMM_CAUSE_TRACKING_AREA_NOT_ALLOWED;

    /* TS 24.301 4.4.5: con contenedor el mensaje tiene que venir cifrado en
     * parte. Con EEA0 basta con que lo diga la cabecera */
    if (container->length && !h.partially_ciphered)
        return OGS_NAS_EMM_CAUSE_PROTOCOL_ERROR_UNSPECIFIED;

    memset(&service_request, 0, sizeof(service_request));
    service_request.ksi_and_sequence_number.ksi = ksi;
    ogs_assert(OGS_OK ==
            emm_handle_service_request(enb_ue, mme_ue, &service_request));

    mme_ue->enb_ostream_id = enb_ue->enb_ostream_id;
    memcpy(&mme_ue->tai, &enb_ue->saved.tai, sizeof(ogs_eps_tai_t));
    memcpy(&mme_ue->e_cgi, &enb_ue->saved.e_cgi, sizeof(ogs_e_cgi_t));
    mme_ue->ue_location_timestamp = ogs_time_now();

    CLEAR_S1_CONTEXT(mme_ue);

    /* TS 24.301 5.6.1.4.2: el SERVICE ACCEPT va delante de cualquier dato. Se
     * manda siempre, tambien si el UE pide portadores de radio ("active flag"):
     * en este MME sus datos solo van por NAS */
    nasbuf = emm_build_service_accept(mme_ue, request->presencemask &
        OGS_NAS_EPS_CONTROL_PLANE_SERVICE_REQUEST_EPS_BEARER_CONTEXT_STATUS_PRESENT);
    if (nasbuf)
        ogs_expect(OGS_OK ==
                nas_eps_send_to_downlink_nas_transport(enb_ue, nasbuf));

    mme_cp_open_path(enb_ue, mme_ue);

    /* TS 24.301 5.6.1.2.2: el contenedor solo puede traer datos. Siguen el
     * camino de los demas */
    if (container->length &&
        !is_data_transport(container->buffer, container->length)) {
        ogs_warn("[%s] Not an ESM DATA TRANSPORT: ignored", mme_ue->imsi_bcd);
    } else if (container->length) {
        nasbuf = ogs_pkbuf_alloc(NULL, OGS_NAS_HEADROOM + container->length);
        ogs_assert(nasbuf);
        ogs_pkbuf_reserve(nasbuf, OGS_NAS_HEADROOM);
        ogs_pkbuf_put_data(nasbuf, container->buffer, container->length);
        ogs_expect(OGS_OK == s1ap_send_to_esm(mme_ue, nasbuf, h.type,
                    OGS_GTP_CREATE_IN_UPLINK_NAS_TRANSPORT));
    }

    return OGS_NAS_EMM_CAUSE_REQUEST_ACCEPTED;
}
