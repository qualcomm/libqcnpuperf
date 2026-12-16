# libqcnpuperf

libqcnpuperf is a lightweight libary providing apis to collect NPU Metrics.
This library can be easily integrated into a simple console application or a profiling tools like NvTop or generate metrics for perfetto or integrate into CI loops or any other applications.
The API is context based, see [inc/qcom_dsp.h](inc/qcom_dsp.h):

- `qcom_dsp_open()` / `qcom_dsp_close()`: open and release a DSP session
- `qcom_dsp_get_prof_data()`: fetch a fresh profiling snapshot
- `qcom_dsp_prof_get_*()`: read Q6 utilization and clock, HVX and HMX
  utilization from a snapshot, and the Hexagon architecture version

## Branches

**main**: Primary development branch. Contributors should develop submissions based on this branch, and submit pull requests to this branch.

## Requirements

 ### System Requirements
- Linux (Debian/Ubuntu)
- Qualcomm platform with DSP/NPU support
### Dependencies
This project depends on FastRPC for CPU ↔ DSP communication.

Install required package:

```bash
sudo apt update
sudo apt install libfastrpc-dev
```

## Installation Instructions

```bash
git clone https://github.com/qualcomm/libqcnpuperf.git
cd libqcnpuperf
```

## Build Instructions
This project uses CMake.
### 1. Create a build directory
```bash
mkdir -p build
cd build
```
### 2. Configure
```bash
cmake ..
```
### 3. Build
```bash
make -j$(nproc)
```
### 4. (Optional) Install
```bash
sudo make install
```
### Building without the ncurses sample
If you don't want the sample binary:
```bash
cmake -DQCNPU_PERF_BUILD_CLI=OFF ..
```

## Runtime Notes
Ensure FastRPC is available:
```bash
ls /dev/fastrpc*
```

## Usage

```c
#include <qcom_dsp.h>

struct qcom_dsp_ctx *ctx = qcom_dsp_open(DSP_NPU0);
if (!ctx) {
    /* errno is set, e.g. ECONNREFUSED when not privileged */
}

int n;
struct sysmon_query_prof_data *data = qcom_dsp_get_prof_data(ctx, &n);
if (data && n > 0) {
    float util = qcom_dsp_prof_get_q6_utilization(data);
    unsigned int clk_khz = qcom_dsp_prof_get_q6_clock(data);
}

qcom_dsp_close(ctx);
```

Build against the installed library with pkg-config:

```bash
cc app.c $(pkg-config --cflags --libs qcnpuperf)
```

See [examples/qcnpuperf_cli.c](examples/qcnpuperf_cli.c) for a complete
example.

## Development

How to develop new features/fixes for the software. Maybe different than "usage". Also provide details on how to contribute via a [CONTRIBUTING.md file](CONTRIBUTING.md).

## License

libqcnpuperf is licensed under the [BSD-3-clause License](https://spdx.org/licenses/BSD-3-Clause.html). See [LICENSE.txt](LICENSE.txt) for the full license text.
