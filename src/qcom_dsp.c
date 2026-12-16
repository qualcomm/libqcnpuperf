/*
    Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
    Redistribution and use in source and binary forms, with or without
    modification, are permitted (subject to the limitations in the
    disclaimer below) provided that the following conditions are met:
        * Redistributions of source code must retain the above copyright
          notice, this list of conditions and the following disclaimer.
        * Redistributions in binary form must reproduce the above
          copyright notice, this list of conditions and the following
          disclaimer in the documentation and/or other materials provided
          with the distribution.
        * Neither the name of Qualcomm Technologies, Inc. nor the names of its
          contributors may be used to endorse or promote products derived
          from this software without specific prior written permission.
    NO EXPRESS OR IMPLIED LICENSES TO ANY PARTY'S PATENT RIGHTS ARE
    GRANTED BY THIS LICENSE. THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT
    HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED
    WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
    MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
    IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
    ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
    DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
    GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
    INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
    IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
    OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
    IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

/**
 * @file dsp_lib.c
 * @brief DSP library implementation
 * @author Himanshu Keshri (hkeshri@qti.qualcomm.com)
 */

#include "qcom_dsp.h"
#include "qcom_dsp_priv.h"
#include "dspquery_stub.h"
#include "remote.h"
#include "rpcmem.h"
#include "AEEStdErr.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Map a FastRPC/AEE error code to the closest errno value.  Errors reported
 * by the DSP itself are offset by DSP_AEE_EOFFSET.
 */
static int aee_to_errno(int err)
{
    if (err > (int)DSP_AEE_EOFFSET && err <= (int)DSP_AEE_EOFFSET + 1024)
        err -= (int)DSP_AEE_EOFFSET;

    switch (err) {
    case AEE_ENOMEMORY:
        return ENOMEM;
    case AEE_EBADPARM:
    case AEE_EINVARGS:
        return EINVAL;
    case AEE_ECONNREFUSED:
        return ECONNREFUSED;
    case AEE_ENOTALLOWED:
        return EPERM;
    case AEE_EUNSUPPORTED:
    case AEE_EUNSUPPORTEDAPI:
        return ENOTSUP;
    case AEE_ENOSUCHDEVICE:
        return ENODEV;
    case AEE_ENOSUCH:
    case AEE_ENOSUCHFILE:
    case AEE_ENOSUCHMOD:
    case AEE_EUNABLETOLOAD:
        return ENOENT;
    case AEE_EINTERRUPTED:
        return EINTR;
    default:
        return EIO;
    }
}

/*
 * Domains that every libcdsprpc accepts by name.  Reported as the domain
 * list when FastRPC can't enumerate domains itself.  Their status isn't
 * known, so they're reported as up.
 */
static const struct qcom_dsp_domain legacy_domains[] = {
    { .name = "adsp", .type = DSP_TYPE_LPASS, .status = 1 },
    { .name = "cdsp", .type = DSP_TYPE_NSP,   .status = 1 },
};

#define NUM_LEGACY_DOMAINS (int)(sizeof(legacy_domains) / sizeof(legacy_domains[0]))

/*
 * remote_system_request() and its FASTRPC_GET_DOMAINS request first shipped
 * in FastRPC 1.0.10, along with DOMAINS_LIST_FLAGS_TYPE_POS, which is what
 * tells the headers apart.  The reference is weak so that the library still
 * loads against an older libcdsprpc; it's NULL there.
 */
#ifdef DOMAINS_LIST_FLAGS_TYPE_POS
#define HAVE_REMOTE_SYSTEM_REQUEST 1
#pragma weak remote_system_request
#endif

struct domain_entry {
    struct qcom_dsp_domain info;
    int fastrpc_id; /* logical domain id from FastRPC, -1 if not listed by it */
};

/*
 * Ask FastRPC for its domain list.  Returns 0 with a heap array in
 * @p out (NULL when empty), 1 when FastRPC can't enumerate domains, or -1
 * with errno set.
 */
static int fastrpc_list_domains(struct domain_entry **out, int *num)
{
#ifdef HAVE_REMOTE_SYSTEM_REQUEST
    fastrpc_domain *d = NULL;
    system_req_payload req;
    int n = 0, i, tries;

    if (!remote_system_request)
        return 1;

    /* The list can grow between the two calls; retry a few times. */
    for (tries = 0; tries < 3; tries++) {
        memset(&req, 0, sizeof(req));
        req.id = FASTRPC_GET_DOMAINS;
        req.sys.flags = DOMAINS_LIST_FLAGS_SET_TYPE(0, FASTRPC_ALL_DOMAINS);
        if (remote_system_request(&req) != 0)
            return 1;

        n = req.sys.num_domains;
        if (n <= 0) {
            *out = NULL;
            *num = 0;
            return 0;
        }

        d = calloc((size_t)n, sizeof(*d));
        if (!d)
            return -1;

        req.sys.domains = d;
        req.sys.max_domains = n;
        if (remote_system_request(&req) == 0)
            break;

        free(d);
        d = NULL;
        if (req.sys.num_domains <= n)
            return 1;
    }
    if (!d)
        return 1;

    n = req.sys.num_domains;
    *out = calloc((size_t)n, sizeof(**out));
    if (!*out) {
        free(d);
        return -1;
    }

    for (i = 0; i < n; i++) {
        strlcpy((*out)[i].info.name, d[i].name, sizeof((*out)[i].info.name));
        (*out)[i].info.type = (enum DspDomainType)d[i].type;
        (*out)[i].info.status = d[i].status;
        (*out)[i].fastrpc_id = d[i].id;
    }
    *num = n;
    free(d);
    return 0;
#else
    (void)out;
    (void)num;
    return 1;
#endif
}

/*
 * List the available domains, falling back to the legacy ones when FastRPC
 * can't enumerate them.  Returns 0 with a heap array in @p out that the
 * caller frees, or -1 with errno set.
 */
static int list_domains(struct domain_entry **out, int *num)
{
    int i, ret = fastrpc_list_domains(out, num);

    if (ret <= 0)
        return ret;

    *out = calloc(NUM_LEGACY_DOMAINS, sizeof(**out));
    if (!*out)
        return -1;

    for (i = 0; i < NUM_LEGACY_DOMAINS; i++) {
        (*out)[i].info = legacy_domains[i];
        (*out)[i].fastrpc_id = -1;
    }
    *num = NUM_LEGACY_DOMAINS;
    return 0;
}

int qcom_dsp_get_domains(struct qcom_dsp_domain *domains, int max_domains,
                         int *num_domains)
{
    struct domain_entry *list;
    int n, i;

    if (!num_domains || max_domains < 0 || (!domains && max_domains)) {
        errno = EINVAL;
        return -1;
    }

    if (list_domains(&list, &n))
        return -1;

    for (i = 0; i < n && i < max_domains; i++)
        domains[i] = list[i].info;
    *num_domains = n;

    free(list);
    return 0;
}

/*
 * Open the attachuserpd handle for @p ctx->domain.  Failure isn't fatal:
 * sysmonquery_open() reports whether the domain is actually reachable.
 */
static void open_attach_handle(struct qcom_dsp_ctx *ctx)
{
    char uri[64];
    remote_handle64 fd;

    snprintf(uri, sizeof(uri), ITRANSPORT_PREFIX "attachuserpd&_dom=%s",
             ctx->domain);
    if (remote_handle64_open(uri, &fd) == 0) {
        ctx->attach_h = fd;
        ctx->attach_h_valid = 1;
    }
}

static void close_attach_handle(struct qcom_dsp_ctx *ctx)
{
    if (ctx->attach_h_valid) {
        remote_handle64_close((remote_handle64)ctx->attach_h);
        ctx->attach_h_valid = 0;
    }
}

/*
 * Read the arch version of a domain FastRPC listed, by its logical id.
 * Its name doesn't match a /dev/fastrpc-* node, so the ioctl used for the
 * legacy domains can't be used.
 */
static void set_arch_version_by_id(struct qcom_dsp_ctx *ctx, int fastrpc_id)
{
    struct remote_dsp_capability cap = {
        .domain = (uint32_t)fastrpc_id,
        .attribute_ID = ARCH_VER,
    };

    if (remote_handle_control(DSPRPC_GET_DSP_INFO, &cap, sizeof(cap)) == 0)
        ctx->arch_ver = qcom_dsp_decode_arch_version(cap.capability);
}

/*
 * Open a session on the domain called @p name, as accepted by FastRPC's
 * "&_dom=" URI parameter.  @p fastrpc_id is the domain's logical id if
 * FastRPC listed it, else -1.  The caller has validated @p name.
 */
static struct qcom_dsp_ctx *dsp_open(const char *name, int fastrpc_id)
{
    char full_uri[256];
    remote_handle64 h;
    int ret, err;

    struct qcom_dsp_ctx *ctx = calloc(1, sizeof(*ctx));
    if (!ctx)
        return NULL;

    strlcpy(ctx->domain, name, sizeof(ctx->domain));

    open_attach_handle(ctx);
    snprintf(full_uri, sizeof(full_uri), "%s&_dom=%s", sysmonquery_URI, name);
    ret = sysmonquery_open(full_uri, &h);
    if (ret != 0) {
        err = aee_to_errno(ret);
        goto err_free;
    }
    ctx->h = h;

    ret = sysmonquery_init(h, 0);
    if (ret != 0) {
        err = aee_to_errno(ret);
        goto err_close;
    }

    ctx->prof_data = rpcmem_alloc(RPCMEM_DEFAULT_HEAP,
                                  RPCMEM_DEFAULT_FLAGS | RPCMEM_HEAP_NONCOHERENT,
                                  sizeof(struct sysmon_query_prof_data));
    if (!ctx->prof_data) {
        err = ENOMEM;
        goto err_deinit;
    }

    if (fastrpc_id < 0)
        qcom_dsp_set_arch_version(ctx);
    else
        set_arch_version_by_id(ctx, fastrpc_id);
    memset(ctx->prof_data, 0, sizeof(struct sysmon_query_prof_data));
    return ctx;

err_deinit:
    sysmonquery_deinit(h, 0);
err_close:
    sysmonquery_close(h);
err_free:
    close_attach_handle(ctx);
    free(ctx);
    errno = err;
    return NULL;
}

struct qcom_dsp_ctx *qcom_dsp_open(enum DspDomainId domain_id)
{
    switch (domain_id) {
    case DSP_ADSP:
        return dsp_open("adsp", -1);
    case DSP_NPU0:
        return dsp_open("cdsp", -1);
    default:
        errno = EINVAL;
        return NULL;
    }
}

struct qcom_dsp_ctx *qcom_dsp_open_by_name(const char *name)
{
    struct domain_entry *list;
    int n, i, id = -2;

    if (!name || !*name || strlen(name) >= QCOM_DSP_DOMAIN_NAMELEN) {
        errno = EINVAL;
        return NULL;
    }

    /* Every libcdsprpc accepts the legacy names, listed or not. */
    for (i = 0; i < NUM_LEGACY_DOMAINS; i++)
        if (!strcmp(name, legacy_domains[i].name))
            return dsp_open(name, -1);

    if (list_domains(&list, &n))
        return NULL;
    for (i = 0; i < n; i++) {
        if (!strcmp(name, list[i].info.name)) {
            id = list[i].fastrpc_id;
            break;
        }
    }
    free(list);

    if (id == -2) {
        errno = ENODEV;
        return NULL;
    }
    return dsp_open(name, id);
}

struct sysmon_query_prof_data *qcom_dsp_get_prof_data(struct qcom_dsp_ctx *ctx,
                                                      int *no_metrics)
{
    if (!ctx || !no_metrics) {
        errno = EINVAL;
        return NULL;
    }

    int ret = sysmonquery_get_profdata((remote_handle64)ctx->h,
                                       (unsigned char *)ctx->prof_data,
                                       sizeof(struct sysmon_query_prof_data),
                                       no_metrics, 0);
    if (ret != 0) {
        errno = aee_to_errno(ret);
        return NULL;
    }
    return ctx->prof_data;
}

unsigned int qcom_dsp_prof_get_q6_arch_version(struct qcom_dsp_ctx *ctx)
{
	return ctx ? ctx->arch_ver : 0;
}

float qcom_dsp_prof_get_q6_utilization(const struct sysmon_query_prof_data *data)
{
    return data ? data->q6_utilization : 0.0f;
}

unsigned int qcom_dsp_prof_get_q6_clock(const struct sysmon_query_prof_data *data)
{
    return data ? data->q6_clock : 0;
}

float qcom_dsp_prof_get_hvx_utilization(const struct sysmon_query_prof_data *data)
{
    return data ? data->hvx_utilization : 0.0f;
}

float qcom_dsp_prof_get_hmx_utilization(const struct sysmon_query_prof_data *data)
{
    return data ? data->hmx_utilization : 0.0f;
}

void qcom_dsp_close(struct qcom_dsp_ctx *ctx)
{
    if (!ctx)
        return;

    sysmonquery_deinit((remote_handle64)ctx->h, 0);

    if (ctx->prof_data)
        rpcmem_free(ctx->prof_data);

    if (ctx->h)
        sysmonquery_close((remote_handle64)ctx->h);

    close_attach_handle(ctx);
    free(ctx);
}
