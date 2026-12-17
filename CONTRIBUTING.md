# Development

Use a Linux x86-64 environment with the packages listed in the [build guide](README.md).
Keep generated objects, firmware and machine-specific logs in `build/`.
The kernel is freestanding C++20. Global objects must be statically initialized.
The linker rejects C++ startup routines. Preserve frame pointers and compile
kernel code without the red zone or SIMD instructions.

## Checking a change

1. Run `make test` for the host checks and the BIOS shell session.
2. Run `make sanitize` when touching allocation or scheduling code. This
   instruments the host executables only.
3. Run `make stress` for repeated jobs, IPC and synchronization under BIOS
   and UEFI. Run `make test-display test-fault` for keyboard, framebuffer
   and exception handling.
4. Include the scenario that triggered a bug and a regression test. For a
   scheduling change, state the arrival sequence, sample count and time unit.
5. Run `git diff --check` before committing.

## Troubleshooting

The first build fetches Limine from GitHub and checks the archive digest.
If the checksum fails, inspect the upstream revision before changing the pin.
For UEFI, pass `make test-uefi ovmf=/path/to/OVMF_CODE_4M.fd`. The matching
`OVMF_VARS_4M.fd` must be in the same directory. The test uses a temporary
snapshot of its contents.

Use `addr2line -f -C -e build/kernel.elf ADDRESS` with an instruction address
from the matching kernel. The panic probe uses a separate ISO. Its expected
outcome is an invalid-opcode report followed by a halted CPU.
