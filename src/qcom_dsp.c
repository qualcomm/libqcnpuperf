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
 * Open a session on the domain called @p name, as accepted by FastRPC's
 * "&_dom=" URI parameter.  The caller has validated @p name.
 */
static struct qcom_dsp_ctx *dsp_open(const char *name)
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

    qcom_dsp_set_arch_version(ctx);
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
        return dsp_open("adsp");
    case DSP_NPU0:
        return dsp_open("cdsp");
    default:
        errno = EINVAL;
        return NULL;
    }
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
