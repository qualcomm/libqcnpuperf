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

#include "qcom_dsp.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ncurses.h>

static int list_domains(void)
{
	struct qcom_dsp_domain *domains;
	int n, i;

	if (qcom_dsp_get_domains(NULL, 0, &n) != 0)
		goto err;

	domains = calloc(n > 0 ? (size_t)n : 1, sizeof(*domains));
	if (!domains)
		goto err;

	if (qcom_dsp_get_domains(domains, n, &n) != 0) {
		free(domains);
		goto err;
	}

	for (i = 0; i < n; i++)
		printf("%s\t%s\n", domains[i].name, domains[i].status ? "up" : "down");

	free(domains);
	return EXIT_SUCCESS;

err:
	fprintf(stderr, "qcnpuperf_cli: failed to list domains: %s\n",
		strerror(errno));
	return EXIT_FAILURE;
}

int main(int argc, char *argv[])
{
	struct sysmon_query_prof_data *data;
	struct qcom_dsp_ctx *ctx;
	const char *domain = "cdsp";
	int no_metrics = 0;
	int err;

	if (argc == 2 && !strcmp(argv[1], "-l"))
		return list_domains();
	if (argc == 2 && argv[1][0] != '-') {
		domain = argv[1];
	} else if (argc != 1) {
		fprintf(stderr, "usage: qcnpuperf_cli [domain]\n"
			"       qcnpuperf_cli -l\n\n"
			"Show the load of a DSP domain (default: cdsp), or list the\n"
			"available domains with -l.\n");
		return EXIT_FAILURE;
	}

	/*
	 * Open the DSP before initializing curses so that errors are printed
	 * to the regular screen rather than to the curses screen, which goes
	 * away on endwin().
	 */
	ctx = qcom_dsp_open_by_name(domain);
	if (!ctx) {
		err = errno;
		fprintf(stderr, "qcnpuperf_cli: failed to open %s: %s\n",
			domain, strerror(err));
		if (err == ENODEV)
			fprintf(stderr, "qcnpuperf_cli: run 'qcnpuperf_cli -l' to "
				"list the available domains\n");
		if (err == ECONNREFUSED)
			fprintf(stderr, "qcnpuperf_cli: the DSP refused the session; "
				"this usually means the process isn't privileged "
				"enough to use it (e.g. not running as root)\n");
		return EXIT_FAILURE;
	}

	initscr();
	noecho();
	curs_set(FALSE);

	while (true) {
		data = qcom_dsp_get_prof_data(ctx, &no_metrics);
		if (!data || no_metrics <= 0) {
			err = errno;
			qcom_dsp_close(ctx);
			endwin();
			if (data)
				fprintf(stderr, "qcnpuperf_cli: no profiling data returned\n");
			else
				fprintf(stderr, "qcnpuperf_cli: failed to get profiling data: %s\n",
					strerror(err));
			return EXIT_FAILURE;
		}

		mvprintw(0, 0, "----------------- %s Stats ---------------------\n", domain);
		mvprintw(1, 0, "Q6 Utilization        : %.2f %%\n", qcom_dsp_prof_get_q6_utilization(data));
		mvprintw(2, 0, "Q6 Clock              : %u kHz\n",  qcom_dsp_prof_get_q6_clock(data));
		mvprintw(3, 0, "HVX Utilization       : %.2f %%\n", qcom_dsp_prof_get_hvx_utilization(data));
		mvprintw(4, 0, "HMX Utilization       : %.2f %%\n", qcom_dsp_prof_get_hmx_utilization(data));
		mvprintw(6, 0, "-------------------------------------------------\n");
		refresh();
		sleep(1);
	}

	qcom_dsp_close(ctx);
	endwin();
	return EXIT_SUCCESS;
}
