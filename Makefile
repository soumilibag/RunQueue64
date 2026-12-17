.DELETE_ON_ERROR:
rev := aad3edd370955449717a334f0289dee10e2c5f01
sha := 9c23ca261778cbe015041c02220ce26f45e05f38fe3e0c9913be71961f9023e5
flags := -std=c++20 -Wall -Wextra -Werror -O2 -g -ffreestanding -fno-exceptions \
         -fno-rtti -fno-stack-protector -fno-pie -mno-red-zone -mcmodel=kernel \
         -mgeneral-regs-only -Ibuild/limine
ram ?= 128M
qemu = qemu-system-x86_64 -m $(ram) -display none -serial stdio -monitor none -no-reboot -device isa-debug-exit,iobase=0xf4,iosize=1 -cdrom build/runqueue64.iso

.PHONY: all run test
all: build/runqueue64.iso

build/limine/ready: Makefile
	mkdir -p build/limine
	curl -fLsS --retry 2 https://codeload.github.com/limine-bootloader/limine/tar.gz/$(rev) -o build/boot.tar.gz
	echo "$(sha)  build/boot.tar.gz" | sha256sum -c -
	tar -xzf build/boot.tar.gz --strip-components=1 -C build/limine
	touch $@

build/kernel.elf: kernel/main.cpp kernel/switch.S $(wildcard kernel/*.hpp) kernel.ld Makefile build/limine/ready
	$(CXX) $(flags) -c kernel/main.cpp -o build/main.o
	$(CC) -c kernel/switch.S -o build/switch.o
	ld -nostdlib -T kernel.ld build/main.o build/switch.o -o $@

build/runqueue64.iso: build/kernel.elf limine.conf
	mkdir -p build/iso
	cp build/limine/limine-uefi-cd.bin $^ build/limine/limine-bios-cd.bin build/limine/limine-bios.sys build/limine/LICENSE build/iso/
	xorriso -as mkisofs -quiet -b limine-bios-cd.bin -no-emul-boot -boot-load-size 4 -boot-info-table -eltorito-alt-boot -e limine-uefi-cd.bin -no-emul-boot -o $@ build/iso

run: all
	$(qemu) || test $$? -eq 33

.PHONY: test-policy
test-policy: all
	$(CXX) -std=c++20 -Wall -Wextra -Werror tests/policy.cpp -o build/test-policy
	./build/test-policy
	$(CXX) -std=c++20 -Wall -Wextra -Werror tests/heap.cpp -o build/test-heap
	./build/test-heap
	$(CXX) -std=c++20 -Ibuild/limine tests/pages.cpp -o build/test-pages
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
sanitize:
	mkdir -p build
	$(CXX) $(sanflags) tests/heap.cpp -o build/heap-sanitized
	./build/heap-sanitized
	$(CXX) $(sanflags) tests/policy.cpp -o build/policy-sanitized
	./build/policy-sanitized

stress: all
	RQ_STRESS=16 $(MAKE) test ram=64M
	RQ_STRESS=16 $(MAKE) test ram=256M
	RQ_STRESS=16 $(MAKE) test-uefi ram=128M
	RQ_STRESS=16 $(MAKE) test-uefi ram=512M
