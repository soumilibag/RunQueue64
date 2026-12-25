.DEFAULT_GOAL := all
.DELETE_ON_ERROR:
rev := aad3edd370955449717a334f0289dee10e2c5f01
sha := 9c23ca261778cbe015041c02220ce26f45e05f38fe3e0c9913be71961f9023e5
flags := -Ikernel -fno-omit-frame-pointer -fno-optimize-sibling-calls -std=c++20 -Wall -Wextra -Werror -O2 -g -ffreestanding -fno-exceptions \
         -fno-rtti -fno-stack-protector -fno-pie -mno-red-zone -mcmodel=kernel \
         -mgeneral-regs-only -Wframe-larger-than=1024 -Ibuild/limine
ram ?= 128M
qemu = qemu-system-x86_64 -m $(ram) -display none -serial stdio -monitor none -no-reboot -device isa-debug-exit,iobase=0xf4,iosize=1 -cdrom build/runqueue64.iso

.PHONY: all run test
all: build/runqueue64.iso

build/limine/ready: Makefile
	mkdir -p build/limine
	echo "$(sha)  build/boot.tar.gz" | sha256sum --status -c - 2>/dev/null || curl -fLsS --retry 2 https://codeload.github.com/limine-bootloader/limine/tar.gz/$(rev) -o build/boot.tar.gz
	echo "$(sha)  build/boot.tar.gz" | sha256sum -c -
	tar -xzf build/boot.tar.gz --strip-components=1 -C build/limine
	touch $@

sources := $(wildcard kernel/*.cpp kernel/*/*.cpp kernel/*/*.S)
objects := $(patsubst %.cpp,build/%.o,$(patsubst %.S,build/%.o,$(sources)))
-include $(objects:.o=.d)

build/%.o: %.cpp Makefile build/limine/ready
	mkdir -p $(@D)
	$(CXX) $(flags) -MMD -MP -c $< -o $@

build/%.o: %.S Makefile
	mkdir -p $(@D)
	$(CC) -c $< -o $@

build/kernel.elf: $(objects) kernel.ld tools/symbols.py
	ld -nostdlib -T kernel.ld $(objects) -o build/layout.elf
	nm -n -C build/layout.elf | python3 tools/symbols.py > build/symbols.S
	$(CC) -c build/symbols.S -o build/symbols.o
	ld -nostdlib -T kernel.ld $(objects) build/symbols.o -o $@

build/%.bin: apps/%.S tools/module.py
	mkdir -p build
	$(CC) -c $< -o build/$*.app.o
	ld -nostdlib -Ttext=0x400000 --oformat=binary build/$*.app.o -o build/$*.flat
	python3 tools/module.py build/$*.flat $@

build/runqueue64.iso: build/kernel.elf limine.conf build/client.bin build/server.bin
	mkdir -p build/iso
	cp build/limine/limine-uefi-cd.bin $^ build/limine/limine-bios-cd.bin build/limine/limine-bios.sys build/limine/LICENSE build/iso/
	xorriso -as mkisofs -quiet -b limine-bios-cd.bin -no-emul-boot -boot-load-size 4 -boot-info-table -eltorito-alt-boot -e limine-uefi-cd.bin -no-emul-boot -o $@ build/iso

run: all
	$(qemu) || test $$? -eq 33

.PHONY: gui test-display test-fault
gui: all
	$(subst -display none,-display gtk,$(qemu)) || test $$? -eq 33

test-display: all
	timeout 75 python3 tests/display.py

probes := probe-fault-test probe-stack-test
.PHONY: $(probes)
test-fault: $(probes)
$(probes): probe-%: all
	mkdir -p build/$@
	cp build/iso/* build/$@/
	echo "    cmdline: $*" >> build/$@/limine.conf
	xorriso -as mkisofs -quiet -b limine-bios-cd.bin -no-emul-boot -boot-load-size 4 -boot-info-table -o build/$@.iso build/$@
	python3 tests/fault.py $* $(subst runqueue64.iso,$@.iso,$(qemu))

.PHONY: test-policy
test-policy: all
	$(CXX) -std=c++20 -Wall -Wextra -Werror tests/policy.cpp -o build/test-policy
	./build/test-policy
	$(CXX) -std=c++20 -Wall -Wextra -Werror tests/heap.cpp -o build/test-heap
	./build/test-heap
	$(CXX) -std=c++20 -Ibuild/limine -Wall -Wextra -Werror tests/pages.cpp -o build/test-pages
	./build/test-pages

test: test-policy
	python3 tests/boot.py $(qemu)


ovmf := $(firstword $(wildcard build/firmware/usr/share/OVMF/OVMF_CODE_4M.fd /usr/share/OVMF/OVMF_CODE_4M.fd))
.PHONY: test-uefi
test-uefi: all
	test -n "$(ovmf)"
	python3 tests/boot.py $(qemu) -drive if=pflash,format=raw,readonly=on,file=$(ovmf) -drive if=pflash,format=raw,snapshot=on,file=$(subst CODE,VARS,$(ovmf))

.PHONY: stress sanitize
sanflags := -std=c++20 -Wall -Wextra -Werror -g -O2 -fsanitize=address,undefined -fno-sanitize-recover=all
sanitize: build/limine/ready
	mkdir -p build
	$(CXX) $(sanflags) tests/heap.cpp -o build/heap-sanitized
	./build/heap-sanitized
	$(CXX) $(sanflags) tests/policy.cpp -o build/policy-sanitized
	./build/policy-sanitized
	$(CXX) $(sanflags) -Ibuild/limine tests/pages.cpp -o build/pages-sanitized
	./build/pages-sanitized

stress: all
	RQ_STRESS=16 $(MAKE) test ram=64M
	RQ_STRESS=16 $(MAKE) test ram=256M
	RQ_STRESS=16 $(MAKE) test-uefi ram=128M
	RQ_STRESS=16 $(MAKE) test-uefi ram=512M

version := $(strip $(file <VERSION))
bundle := build/release/runqueue64-$(version)
.PHONY: package
package: all VERSION
	mkdir -p $(bundle)
	python3 tests/modules.py --verify build/runqueue64.iso
	cp build/runqueue64.iso $(bundle)/runqueue64.iso
	cp build/kernel.elf $(bundle)/kernel.elf
	cp build/limine/LICENSE $(bundle)/LIMINE-LICENSE
	cp docs/release.md $(bundle)/README.md
	cp VERSION $(bundle)/
	cd $(bundle) && sha256sum runqueue64.iso kernel.elf VERSION README.md LIMINE-LICENSE > SHA256SUMS
	cd $(bundle) && sha256sum --check SHA256SUMS
	cd build/release && tar -czf runqueue64-$(version).tar.gz runqueue64-$(version)

.PHONY: test-modules
test-modules: all
	python3 tests/modules.py
