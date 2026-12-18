# RunQueue64 0.1.0

This release targets a single x86-64 CPU in QEMU with legacy BIOS or OVMF.
The ISO contains the kernel, Limine bootloader and both user programs.
The isolation exercise requires NX. The matching kernel ELF
contains debug information for resolving addresses from a fault report.

After extracting the archive, open its directory in Linux or WSL and run

```sh
sha256sum --check SHA256SUMS
qemu-system-x86_64 -m 128M -cdrom runqueue64.iso -serial stdio -monitor none -no-reboot -device isa-debug-exit,iobase=0xf4,iosize=1
```

Use F1 for the timer capture, F2 for policy comparison and F3 for the shell.
Type `isolate` to exercise two user programs, then `halt` to exit. QEMU
returns status 33 after the guest requests shutdown.

The checksum detects damaged files. Distribution authenticity requires a
trusted source for the archive. The supported workload consists of the
built-in experiments and two user binaries loaded from the ISO. The separate
debug ELF requires the matching boot configuration and modules to run IPC.
Persistent storage, multicore operation and arbitrary third-party
applications are outside this release.
