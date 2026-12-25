/*
 * Datos por el plano de control en NB-IoT (Control plane CIoT EPS optimization:
 * TS 23.401 5.3.4B, TS 24.301 5.6.1 y 6.6.4). Fork NB-IoT, ver NBIOT.md.
 *
 * Los datos del UE viajan dentro de la senalizacion NAS, en ESM DATA TRANSPORT,
 * sin portadores de radio: el extremo GTP-U frente al SGW es el propio MME.
 *
 * Se activa poniendo mme.gtpu.server, y solo vale para los UE que entran por un
 * eNB marcado en mme.nbiot.enb_id. Sin esa clave el MME se comporta como antes.
 *
 * La norma usa S11-U, que tiene su propio tipo de F-TEID. Aqui la direccion del
 * MME ocupa el lugar de la del eNB en S1-U y asi vale un SGW sin modificar.
 */

#ifndef MME_CP_CIOT_H
#define MME_CP_CIOT_H

#include "mme-context.h"

#ifdef __cplusplus
extern "C" {
#endif

int mme_cp_open(void);
void mme_cp_close(void);

/* Los datos de este UE van por NAS */
bool mme_cp_enabled(enb_ue_t *enb_ue);

/* La bajada del portador, al MME. Lo sabe el SGW con el siguiente Modify Bearer
 * Request */
void mme_cp_set_path(mme_bearer_t *bearer);

/* El UE esta conectado: la bajada de todos sus portadores, al MME. El SGW manda
 * lo que le tuviera guardado, y se contesta al aviso que hubiera en curso */
void mme_cp_open_path(enb_ue_t *enb_ue, mme_ue_t *mme_ue);

/* CONTROL PLANE SERVICE REQUEST de un UE cuyos datos van por NAS */
bool mme_cp_is_service_request(
        enb_ue_t *enb_ue, ogs_nas_eps_message_t *message);

/* El mensaje es de los que atiende este archivo: exige integridad (TS 24.301
 * 4.4.4.3) y, si no la supera, la cuenta de subida queda como estaba */
bool mme_cp_needs_integrity(enb_ue_t *enb_ue, ogs_pkbuf_t *nasbuf);

/* El UE vuelve de reposo. Devuelve OGS_NAS_EMM_CAUSE_REQUEST_ACCEPTED o, si se
 * rechaza, la causa; en ese caso no ha cambiado nada del contexto */
ogs_nas_emm_cause_t mme_cp_handle_service_request(
        enb_ue_t *enb_ue, mme_ue_t *mme_ue, bool registered,
        ogs_nas_security_header_type_t h, ogs_nas_eps_message_t *message);

/* ESM DATA TRANSPORT del UE, hacia el SGW */
void mme_cp_handle_data(mme_ue_t *mme_ue,
        ogs_nas_security_header_type_t h, ogs_nas_eps_message_t *message);

#ifdef __cplusplus
}
#endif

#endif /* MME_CP_CIOT_H */
