# libqcnpuperf

libqcnpuperf is a lightweight libary providing apis to collect NPU Metrics.
This library can be easily integrated into a simple console application or a profiling tools like NvTop or generate metrics for perfetto or integrate into CI loops or any other applications.
This library provides 3 simple apis.
qcom_dsp_init()
qcom_dsp_get_prof_data()
qcom_dsp_deinit()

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

The library can then be used through pkg-config (`qcnpuperf`) or from
CMake:
```cmake
find_package(qcnpuperf 1.0 REQUIRED)
target_link_libraries(app PRIVATE qcnpuperf::qcnpuperf)
```

### Building without the ncurses sample
If you don't want the sample binary:
```bash
cmake -DQCNPU_PERF_BUILD_TUI=OFF ..
```

### Strict build
To build with `-Wall -Wextra` and treat warnings as errors, e.g. before
submitting a change:
```bash
cmake -DQCNPU_PERF_STRICT=ON ..
```

## Runtime Notes
Ensure FastRPC is available:
```bash
ls /dev/fastrpc*
```

## Usage

```c
qcom_dsp_init();
qcom_dsp_get_prof_data(...);
qcom_dsp_deinit();
```

## Development

How to develop new features/fixes for the software. Maybe different than "usage". Also provide details on how to contribute via a [CONTRIBUTING.md file](CONTRIBUTING.md).

## License

libqcnpuperf is licensed under the [BSD-3-clause License](https://spdx.org/licenses/BSD-3-Clause.html). See [LICENSE.txt](LICENSE.txt) for the full license text.
