; File: ./src/boot/bios/stage2.asm
; ==============================================================================
; jOS Stage 2 Bootloader (x86_64)
; Target:      x86 BIOS (16-bit Real Mode to 64-bit Long Mode)
; Description: Gathers system metadata, configures VBE, follows FAT32 cluster
;              chains to load ELF64 kernel, constructs Identity + HHDM +
;              Higher-Half page tables, transitions to Long Mode, and jumps.
; ==============================================================================

section .entry progbits alloc exec nowrite align=16
global stage2_start, bios_read
extern bios_load
BITS 16                          ; Instruct NASM to generate 16-bit real mode instructions

; Boot Protocol Identifiers (must match src/include/bootinfo.h)
BOOT_VERSION        equ 1          ; JOS_BOOT_VERSION
BOOT_MAGIC          equ 0x424F4F50 ; JOS_BOOT_MAGIC ('BOOP')
BOOTINFO_SIZE_WORDS equ 64         ; sizeof(BootInfo) = 128 bytes (64 words)

; Low-Memory Buffer Layout (non-overlapping, safely below real-mode stack at 0x7C00)
BOOTINFO_ADDR       equ 0x5000     ; BootInfo structure (0x5000 - 0x507F, 128 bytes)
VBE_MODE_INFO_ADDR  equ 0x5200     ; VESA Mode Info Block (0x5200 - 0x52FF, 256 bytes)
MEMORY_MAP_ADDR     equ 0x5400     ; MemoryDescriptor array (0x5400 - 0x6BFF, max 256 entries)
MAX_E820_ENTRIES    equ 256        ; Maximum MemoryDescriptor slots (256 * 24 = 6144 bytes)

stage2_start:
    cli                          ; Disable hardware interrupts during critical system setup
    cld                          ; Clear direction flag to ensure string instructions increment pointers

    xor ax, ax                   ; Zero out AX register using fast bitwise XOR
    mov ds, ax                   ; Set Data Segment (DS) register to base address 0x0000
    mov es, ax                   ; Set Extra Segment (ES) register to base address 0x0000
    mov fs, ax                   ; Set FS segment register to base address 0x0000
    mov gs, ax                   ; Set GS segment register to base address 0x0000
    mov ss, ax                   ; Set Stack Segment (SS) register to base address 0x0000
    mov sp, 0x7C00               ; Set Stack Pointer (SP) at 0x7C00 (grows downward safely below bootloader)
    sti                          ; Re-enable hardware interrupts after segment initialization

    mov [drive_number], dl       ; Save physical boot drive index passed by BIOS/Stage 1 in DL register

    ; ==========================================================================
    ; 1.1 INITIALIZE BOOTINFO STRUCTURE
    ; ==========================================================================
    mov di, BOOTINFO_ADDR                ; Set DI destination pointer to BootInfo at 0x5000
    mov cx, BOOTINFO_SIZE_WORDS          ; Load loop counter with 64 words (128 bytes to clear)
    xor ax, ax                           ; Zero out AX register (fill pattern)
    rep stosw                            ; Fill all 128 bytes of BootInfo memory space with zeros

    mov dword [BOOTINFO_ADDR + 0], BOOT_VERSION ; Set BootInfo.Version = 1
    mov dword [BOOTINFO_ADDR + 4], BOOT_MAGIC   ; Set BootInfo.Magic = 0x424F4F50 ('BOOP')

    ; ==========================================================================
    ; 1.2 GATHER MEMORY MAP (BIOS INT 15h, EAX=0xE820)
    ; ==========================================================================
    mov di, MEMORY_MAP_ADDR              ; Point DI to memory descriptor array buffer at 0x5400
    xor ebx, ebx                         ; Clear EBX to request the first memory region from BIOS
    mov dword [BOOTINFO_ADDR + 56], 0    ; Initialize BootInfo.MemoryMap.DescriptorCount (offset 56) to 0

.e820_loop:
    cmp dword [BOOTINFO_ADDR + 56], MAX_E820_ENTRIES ; Guard against overflowing 256-entry buffer
    jae .e820_done                       ; Stop enumerating if buffer capacity is reached

    mov dword [di + 20], 1               ; Pre-set ACPI 3.0 extended attribute bit 0 (valid entry)
    mov eax, 0xE820                      ; Reload BIOS function code 0xE820 before each call
    mov ecx, 24                          ; Request maximum descriptor entry size of 24 bytes
    mov edx, 0x534D4150                  ; Reload 'SMAP' magic signature (BIOS may clobber EDX)
    int 0x15                             ; Call BIOS interrupt 15h to query system memory map entry
    jc .e820_done                        ; If Carry Flag is set, end of list or error occurred
    cmp eax, 0x534D4150                  ; Verify BIOS returned 'SMAP' magic signature in EAX
    jne .e820_done                       ; Abort enumeration if signature verification fails

    ; Skip entries marked "ignore" in ACPI 3.0 extended attributes (when returned)
    cmp cl, 20                           ; Check if BIOS returned more than 20 bytes
    jbe .e820_check_len                  ; If <= 20 bytes, skip extended attribute check
    test byte [di + 20], 1               ; Test ACPI 3.0 bit 0 (0 = ignore entry)
    jz .e820_next                        ; Skip ignored entry and continue to next

.e820_check_len:
    mov eax, dword [di + 8]              ; Load lower 32 bits of region byte length
    or eax, dword [di + 12]              ; Combine with upper 32 bits to test for zero length
    jz .e820_next                        ; Skip empty 0-byte regions

    ; Map 1-based E820 region type to MemoryType (unknown types fall back to MEM_RESERVED = 1)
    mov eax, dword [di + 16]             ; Read raw E820 region type from entry offset 16
    cmp eax, 1                           ; Check lower bound (1 = Usable RAM)
    jb .e820_force_reserved              ; Treat type 0 as MEM_RESERVED
    cmp eax, 5                           ; Check upper bound (5 = Bad Memory)
    ja .e820_force_reserved              ; Treat unknown types (> 5) as MEM_RESERVED
    dec eax                              ; Convert valid E820 types (1..5) to MemoryType (0..4)
    jmp .e820_store_type                 ; Jump to store translated type

.e820_force_reserved:
    mov eax, 1                           ; Set unknown region type to MEM_RESERVED (1)

.e820_store_type:
    mov dword [di + 16], eax             ; Store updated MemoryType back to descriptor entry
    mov dword [di + 20], 0               ; Zero out MemoryDescriptor.Reserved field (offset 20)

    mov eax, dword [di + 8]              ; Read lower 32 bits of region byte length into EAX
    mov edx, dword [di + 12]             ; Read upper 32 bits of region byte length into EDX
    shrd eax, edx, 12                    ; Shift 64-bit value right by 12 bits (converts bytes to 4KB page count)
    shr edx, 12                          ; Shift upper 32 bits right by 12 bits to finish 64-bit conversion
    mov dword [di + 8], eax              ; Save lower 32 bits of converted page length back to descriptor
    mov dword [di + 12], edx             ; Save upper 32 bits of converted page length back to descriptor

    inc dword [BOOTINFO_ADDR + 56]       ; Increment BootInfo.MemoryMap.DescriptorCount (offset 56)
    add di, 24                           ; Advance destination pointer to next 24-byte descriptor slot

.e820_next:
    test ebx, ebx                        ; Test continuation register EBX AFTER processing current entry
    jz .e820_done                        ; If EBX is 0, current entry was valid and is the final entry
    jmp .e820_loop                       ; Loop to request next memory map region entry

.e820_done:
    mov dword [BOOTINFO_ADDR + 48], MEMORY_MAP_ADDR ; Store low 32 bits of DescriptorsAddress (offset 48)
    mov dword [BOOTINFO_ADDR + 52], 0               ; Zero out high 32 bits of DescriptorsAddress

    ; ==========================================================================
    ; 1.3 VESA VBE VIDEO SETUP (FRAMEBUFFER)
    ; ==========================================================================
    mov ax, 0x4F01                       ; Set VBE Function 01h (Get VBE Mode Information)
    mov cx, 0x0118                       ; Query mode 0x0118 (1024x768, 24-bit/32-bit color)
    mov di, VBE_MODE_INFO_ADDR           ; Point DI to temporary VBE Mode Info block buffer
    int 0x10                             ; Call BIOS Video Services interrupt

    cmp ax, 0x004F                       ; Verify if VBE function call returned success status (0x004F)
    jne .vbe_skip                        ; If VBE mode query fails, bypass video configuration

    test word [VBE_MODE_INFO_ADDR], 0x0080 ; Check ModeAttributes bit 7 (Linear Framebuffer supported)
    jz .vbe_skip                         ; Skip mode if linear framebuffer is unavailable

    cmp dword [VBE_MODE_INFO_ADDR + 40], 0 ; Verify PhysBasePtr (offset 40 / 0x28) is non-zero
    je .vbe_skip                         ; Skip mode if no physical framebuffer address is exposed

    movzx edx, byte [VBE_MODE_INFO_ADDR + 25] ; Read BitsPerPixel from mode info (offset 25 / 0x19)
    cmp edx, 24                          ; Check for 24-bit color depth
    je .vbe_fmt_bgr24                    ; Select FB_FORMAT_BGR24 (3)
    cmp edx, 32                          ; Check for 32-bit color depth
    je .vbe_fmt_bgrx32                   ; Select FB_FORMAT_BGRX32 (2)
    jmp .vbe_skip                        ; Unsupported color depth; leave Framebuffer zeroed

.vbe_fmt_bgr24:
    mov ebx, 3                           ; FB_FORMAT_BGR24 = 3 (matches bootinfo.h)
    jmp .vbe_set_mode                    ; Proceed to switch video mode

.vbe_fmt_bgrx32:
    mov ebx, 2                           ; FB_FORMAT_BGRX32 = 2 (matches bootinfo.h)

.vbe_set_mode:
    push ebx                             ; Preserve PixelFormat across BIOS video interrupt
    push edx                             ; Preserve Bpp across BIOS video interrupt
    mov ax, 0x4F02                       ; Set VBE Function 02h (Set VBE Video Mode)
    mov bx, 0x4118                       ; Mode 0x0118 + Bit 14 set (0x4000 = Enable Linear Framebuffer)
    int 0x10                             ; Execute BIOS interrupt to switch display hardware into graphics mode
    pop edx                              ; Restore Bpp value
    pop ebx                              ; Restore PixelFormat value

    cmp ax, 0x004F                       ; Verify mode switch succeeded before updating BootInfo
    jne .vbe_skip                        ; Leave Framebuffer zeroed if switch failed (VGA fallback)

    mov eax, dword [VBE_MODE_INFO_ADDR + 40]  ; Extract 32-bit PhysBasePtr (offset 40 / 0x28)
    mov dword [BOOTINFO_ADDR + 8], eax        ; Store low 32 bits of Framebuffer.BaseAddress
    mov dword [BOOTINFO_ADDR + 12], 0         ; Clear upper 32 bits of Framebuffer.BaseAddress

    movzx eax, word [VBE_MODE_INFO_ADDR + 18] ; Load XResolution (offset 18 / 0x12)
    mov dword [BOOTINFO_ADDR + 24], eax       ; Store Framebuffer.Width

    movzx ecx, word [VBE_MODE_INFO_ADDR + 20] ; Load YResolution (offset 20 / 0x14)
    mov dword [BOOTINFO_ADDR + 28], ecx       ; Store Framebuffer.Height

    movzx eax, word [VBE_MODE_INFO_ADDR + 16] ; Load BytesPerScanLine (pitch, offset 16 / 0x10)
    mov dword [BOOTINFO_ADDR + 32], eax       ; Store Framebuffer.Pitch (in bytes)
    mov dword [BOOTINFO_ADDR + 36], edx       ; Store Framebuffer.Bpp (24 or 32)
    mov dword [BOOTINFO_ADDR + 40], ebx       ; Store Framebuffer.Format (PixelFormat enum)
    mov dword [BOOTINFO_ADDR + 44], 0         ; Clear Framebuffer.Reserved padding field

    imul eax, ecx                             ; Compute BufferSize = Pitch * Height (bytes)
    mov dword [BOOTINFO_ADDR + 16], eax       ; Store low 32 bits of Framebuffer.BufferSize
    mov dword [BOOTINFO_ADDR + 20], 0         ; Clear upper 32 bits of Framebuffer.BufferSize
.vbe_skip:

    ; ==========================================================================
    ; 1.4 ENABLE A20 & TRANSITION TO PROTECTED MODE
    ; (ACPI RSDP scan is deferred to 32-bit flat mode for safe addressing > 64 KB)
    ; ==========================================================================
    in al, 0x92                  ; Read current control byte from system port 0x92 into AL
    test al, 2                   ; Check if bit 1 (A20 gate) is already enabled
    jnz .a20_done                ; Skip write if A20 is already active
    or al, 2                     ; Set bit 1 (A20 gate enable bit)
    and al, 0xFE                 ; Clear bit 0 to prevent triggering an accidental fast CPU reset
    out 0x92, al                 ; Write updated control byte back to port 0x92 to unlock RAM above 1MB
.a20_done:

    cli                          ; Disable interrupts prior to execution mode change
    lgdt [gdt32_descriptor]      ; Load GDTR register with address and limit of 32-bit GDT

    mov eax, cr0                 ; Read Control Register 0 (CR0) into 32-bit register EAX
    or eax, 0x1                  ; Set bit 0 (PE - Protection Enable flag) to enable Protected Mode
    mov cr0, eax                 ; Write updated CR0 back to CPU to activate 32-bit architecture

    jmp CODE_SEG_32:init_pm32    ; Reload CS register with 32-bit code selector and jump to 32-bit code

drive_number db 0                ; Reserve 1 byte to store the BIOS boot drive index


; ==============================================================================
; Global Descriptor Tables (GDT)
; ==============================================================================
align 8
gdt32_start:
    dq 0x0                                  ; Mandatory null descriptor entry (8 zero bytes)
gdt32_code:
    dq 0x00CF9A000000FFFF                   ; 32-bit Code Segment Descriptor (Base 0, Limit 4GB, Exec/Read)
gdt32_data:
    dq 0x00CF92000000FFFF                   ; 32-bit Data Segment Descriptor (Base 0, Limit 4GB, Read/Write)
gdt16_code:
    dq 0x00009A000000FFFF
gdt16_data:
    dq 0x000092000000FFFF
CODE_SEG_16 equ gdt16_code - gdt32_start
DATA_SEG_16 equ gdt16_data - gdt32_start
gdt32_end:

gdt32_descriptor:
    dw gdt32_end - gdt32_start - 1          ; Size limit of 32-bit GDT minus 1 byte
    dd gdt32_start                          ; Linear base physical address of 32-bit GDT

CODE_SEG_32 equ gdt32_code - gdt32_start    ; Offset selector for 32-bit Code segment (0x08)
DATA_SEG_32 equ gdt32_data - gdt32_start    ; Offset selector for 32-bit Data segment (0x10)

gdt64_start:
    dq 0x0                                  ; Mandatory null descriptor entry (8 zero bytes)
gdt64_code:
    dq 0x00209A0000000000                   ; 64-bit Code Segment Descriptor (Long Mode L bit set, Ring 0)
gdt64_data:
    dq 0x0000920000000000                   ; 64-bit Data Segment Descriptor (Read/Write, Ring 0)
gdt64_end:

gdt64_descriptor:
    dw gdt64_end - gdt64_start - 1          ; Size limit of 64-bit GDT minus 1 byte
    dd gdt64_start                          ; Linear base physical address of 64-bit GDT

CODE_SEG_64 equ gdt64_code - gdt64_start    ; Offset selector for 64-bit Code segment (0x08)
DATA_SEG_64 equ gdt64_data - gdt64_start    ; Offset selector for 64-bit Data segment (0x10)


; ==============================================================================
; 32-bit Protected Mode Execution
; ==============================================================================
BITS 32                          ; Instruct NASM to generate 32-bit x86 instructions

init_pm32:
    mov ax, DATA_SEG_32          ; Load 32-bit data segment selector offset (0x10) into AX
    mov ds, ax                   ; Update Data Segment (DS) register with 32-bit data selector
    mov es, ax                   ; Update Extra Segment (ES) register with 32-bit data selector
    mov fs, ax                   ; Update FS segment register with 32-bit data selector
    mov gs, ax                   ; Update GS segment register with 32-bit data selector
    mov ss, ax                   ; Update Stack Segment (SS) register with 32-bit data selector
    mov esp, 0x90000             ; Set 32-bit Stack Pointer (ESP) safely at 576KB memory mark

    ; 0. Search for ACPI RSDP in flat 32-bit mode (EBDA first 1 KB, then BIOS ROM 0xE0000-0xFFFFF)
    mov eax, 0x20525450                 ; Load signature string "PTR " (0x20525450) into EAX
    mov ebx, 0x20445352                 ; Load signature string "RSD " (0x20445352) into EBX

    movzx esi, word [0x040E]            ; Read 16-bit EBDA real-mode segment from BDA (0x040E)
    shl esi, 4                          ; Convert segment to physical base address (segment * 16)
    test esi, esi                       ; Check if EBDA base pointer is non-zero
    jz .rsdp_scan_bios                  ; Skip EBDA scan if pointer is absent
    cmp esi, 0x9FC00                    ; Sanity-check EBDA stays below upper conventional RAM boundary
    ja .rsdp_scan_bios                  ; Skip EBDA scan if pointer is out of range
    lea edi, [esi + 0x400]              ; Compute upper scan boundary (EBDA base + 1 KB)

.rsdp_ebda_loop:
    cmp dword [esi], ebx                ; Compare first 4 bytes at [ESI] with "RSD "
    jne .rsdp_ebda_next                 ; If mismatch, advance to next 16-byte boundary
    cmp dword [esi + 4], eax            ; Compare next 4 bytes at [ESI + 4] with "PTR "
    jne .rsdp_ebda_next                 ; If mismatch, advance to next 16-byte boundary
    call verify_rsdp_checksum           ; Verify ACPI 1.0 20-byte checksum (sets ZF=1 if valid)
    jz .rsdp_found                      ; Valid RSDP located in EBDA; save address

.rsdp_ebda_next:
    add esi, 16                         ; Advance ESI search pointer by 16 bytes (RSDP is 16-byte aligned)
    cmp esi, edi                        ; Check if search reached end of first 1 KB of EBDA
    jb .rsdp_ebda_loop                  ; Continue scanning EBDA if still in range

.rsdp_scan_bios:
    mov esi, 0xE0000                    ; Start scanning BIOS ROM area at 0xE0000 (safe in 32-bit flat mode)

.rsdp_bios_loop:
    cmp dword [esi], ebx                ; Compare first 4 bytes at [ESI] with "RSD "
    jne .rsdp_bios_next                 ; If mismatch, jump to next boundary step
    cmp dword [esi + 4], eax            ; Compare next 4 bytes at [ESI + 4] with "PTR "
    jne .rsdp_bios_next                 ; If mismatch, jump to next boundary step
    call verify_rsdp_checksum           ; Verify ACPI 1.0 20-byte checksum (sets ZF=1 if valid)
    jz .rsdp_found                      ; Valid RSDP located in BIOS ROM; save address

.rsdp_bios_next:
    add esi, 16                         ; Advance ESI search pointer by 16 bytes (RSDP is 16-byte aligned)
    cmp esi, 0x100000                   ; Check if search reached upper bound of BIOS ROM (1MB mark)
    jb .rsdp_bios_loop                  ; Continue scanning if still within 0xE0000-0xFFFFF range
    jmp .rsdp_skip                      ; RSDP not found; leave BootInfo.RsdpAddress as 0

.rsdp_found:
    mov dword [BOOTINFO_ADDR + 64], esi ; Store low 32 bits of BootInfo.RsdpAddress (offset 64)
    mov dword [BOOTINFO_ADDR + 68], 0   ; Clear upper 32 bits of BootInfo.RsdpAddress
.rsdp_skip:
    call check_cpu_support
    cld
    call bios_load
    test eax, eax
    jz .fs_error

    ; 6. Construct 64-bit Page Tables (Identity 4GB + HHDM 4GB + Higher-Half Kernel)
    ; Allocated at 0x70000-0x77FFF (32 KB = 8192 dwords), clear of BootInfo at 0x5000
    mov edi, 0x70000                          ; Set destination address for PML4 at 0x70000
    mov cr3, edi                              ; Write PML4 physical base address into Control Register 3 (CR3)
    xor eax, eax                              ; Clear EAX to 0 for memory clearing loop
    mov ecx, 8192                             ; Clear 8192 dwords (32 KB: 0x70000-0x77FFF)
    rep stosd                                 ; Zero out memory allocated for all page table levels

    ; Configure PML4 entries:
    ;   PML4[0]   -> PDPT_LOW  (0x71000): Identity map 0x0000000000000000 + 0..4GB
    ;   PML4[256] -> PDPT_HHDM (0x77000): Direct map   0xFFFF800000000000 + 0..4GB
    ;   PML4[511] -> PDPT_HH   (0x76000): Kernel map   0xFFFFFFFF80000000 + 0..1GB
    mov dword [0x70000 + 0 * 8],   0x71003    ; Present + Writable
    mov dword [0x70000 + 256 * 8], 0x77003    ; Present + Writable (HHDM base)
    mov dword [0x70000 + 511 * 8], 0x76003    ; Present + Writable (Kernel higher-half)

    ; Configure lower PDPT entries to identity map the full 4GB physical memory space
    mov dword [0x71000 + 0 * 8], 0x72003      ; PDPT_LOW[0] -> PD0 at 0x72000 (0GB - 1GB)
    mov dword [0x71000 + 1 * 8], 0x73003      ; PDPT_LOW[1] -> PD1 at 0x73000 (1GB - 2GB)
    mov dword [0x71000 + 2 * 8], 0x74003      ; PDPT_LOW[2] -> PD2 at 0x74000 (2GB - 3GB)
    mov dword [0x71000 + 3 * 8], 0x75003      ; PDPT_LOW[3] -> PD3 at 0x75000 (3GB - 4GB, includes VBE VRAM)

    ; Configure HHDM PDPT entries sharing the same 4GB Page Directories (PD0-PD3)
    mov dword [0x77000 + 0 * 8], 0x72003      ; PDPT_HHDM[0] -> PD0 (HHDM + 0GB - 1GB)
    mov dword [0x77000 + 1 * 8], 0x73003      ; PDPT_HHDM[1] -> PD1 (HHDM + 1GB - 2GB)
    mov dword [0x77000 + 2 * 8], 0x74003      ; PDPT_HHDM[2] -> PD2 (HHDM + 2GB - 3GB)
    mov dword [0x77000 + 3 * 8], 0x75003      ; PDPT_HHDM[3] -> PD3 (HHDM + 3GB - 4GB)

    ; Configure higher-half kernel PDPT without creating alias entries
    mov dword [0x76000 + 510 * 8], 0x72003    ; PDPT_HH[510] (0xFFFFFFFF80000000) -> PD0 (0 - 1GB)

    ; Populate 4 Page Directory tables with 2MB huge page entries
    mov edi, 0x72000                          ; Point EDI to first Page Directory table base at 0x72000
    mov eax, 0x00000083                       ; Entry template: Base 0x0, Present(1) + Write(2) + HugePage(0x80)
    mov ecx, 2048                             ; Loop count: 2048 entries * 2MB = 4GB total memory mapped
.map_pd_loop:
    mov dword [edi], eax                      ; Write lower 32-bit page descriptor entry
    mov dword [edi + 4], 0                    ; Write upper 32-bit page descriptor entry
    add eax, 0x200000                         ; Advance physical memory base address target by 2MB
    add edi, 8                                ; Move destination pointer to next page entry slot
    loop .map_pd_loop                         ; Repeat until entire 4GB space is mapped into 2MB huge pages

    ; 7. Enable Physical Address Extension (PAE)
    mov eax, cr4                              ; Read Control Register 4 (CR4) into EAX
    or eax, 1 << 5                            ; Set bit 5 (PAE flag) to enable physical address extension
    mov cr4, eax                              ; Write updated CR4 back to CPU

    ; 8. Enable Long Mode in EFER MSR
    mov ecx, 0xC0000080                       ; Load EFER Model Specific Register (MSR) address into ECX
    rdmsr                                     ; Read EFER MSR content into EDX:EAX
    or eax, 1 << 8                            ; Set bit 8 (LME - Long Mode Enable flag)
    wrmsr                                     ; Write updated EFER MSR value back to CPU hardware

    ; 9. Enable Paging
    mov eax, cr0                              ; Read Control Register 0 (CR0) into EAX
    or eax, 1 << 31                           ; Set bit 31 (PG - Paging enable flag)
    mov cr0, eax                              ; Write updated CR0 back. CPU activates internal paging mechanism

    ; 10. Load 64-bit GDT
    lgdt [gdt64_descriptor]                   ; Load GDTR register with pointer to 64-bit GDT descriptor

    ; 11. Jump into 64-bit Long Mode
    jmp CODE_SEG_64:init_lm64                 ; Reload CS register with 64-bit code selector (0x08)

.fs_error:
    cli                                       ; Disable interrupts on FAT32/load error
    hlt                                       ; Halt processor execution
    jmp $                                     ; Infinite trap loop


; ==============================================================================
; Hardware Capability Checks, RSDP Checksum and BIOS EDD Reads (32-bit)
; ==============================================================================
verify_rsdp_checksum:
    push ecx                                  ; Preserve ECX register on stack
    push edx                                  ; Preserve EDX register on stack
    xor edx, edx                              ; Clear 8-bit checksum accumulator (DL)
    mov ecx, 20                               ; ACPI 1.0 RSDP checksum covers the first 20 bytes
.sum_loop:
    add dl, byte [esi + ecx - 1]              ; Accumulate byte into 8-bit running sum
    loop .sum_loop                            ; Decrement ECX and repeat for all 20 bytes
    test dl, dl                               ; Set ZF=1 if sum modulo 256 equals 0
    pop edx                                   ; Restore EDX without modifying EFLAGS
    pop ecx                                   ; Restore ECX without modifying EFLAGS
    ret                                       ; Return with checksum validity in ZF

check_cpu_support:
    pushfd                                    ; Push 32-bit EFLAGS register onto stack
    pop eax                                   ; Pop EFLAGS content into EAX
    mov ecx, eax                              ; Store original EFLAGS in ECX for comparison
    xor eax, 1 << 21                          ; Toggle bit 21 (ID flag)
    push eax                                  ; Push modified value onto stack
    popfd                                     ; Store modified value into EFLAGS register
    pushfd                                    ; Read back EFLAGS register
    pop eax                                   ; Pop back into EAX
    push ecx                                  ; Push original EFLAGS value
    popfd                                     ; Restore original EFLAGS register state
    cmp eax, ecx                              ; Compare original and modified EFLAGS values
    je .no_cpuid                              ; If bit 21 could not be toggled, CPUID instruction is unsupported

    mov eax, 0x80000000                       ; Load function number for highest extended CPUID function
    cpuid                                     ; Query CPU capabilities
    cmp eax, 0x80000001                       ; Verify if extended function 0x80000001 is supported
    jb .no_long_mode                          ; If lower, 64-bit extended feature queries are unavailable

    mov eax, 0x80000001                       ; Request extended processor feature flags
    cpuid                                     ; Query CPU extended features
    test edx, 1 << 29                         ; Test bit 29 of EDX register (LM - Long Mode flag)
    jz .no_long_mode                          ; If bit 29 is zero, processor lacks 64-bit hardware support
    ret                                       ; Return from function if processor capabilities pass check

.no_cpuid:
.no_long_mode:
    cli                                       ; Disable hardware interrupts
    hlt                                       ; Halt processor execution
    jmp $                                     ; Infinite loop trap

; cdecl bios_read(UINT64 lba, UINT32 count). All real-mode code and
; state stay below 64 KiB. Return to the caller's flat stack after INT 13h.
bios_read:
    pushad
    mov [saved_esp], esp
    mov eax, [esp + 36]
    mov [packet_lba], eax
    mov eax, [esp + 40]
    mov [packet_lba + 4], eax
    mov ax, [esp + 44]
    mov [packet_count], ax
    jmp CODE_SEG_16:leave_pm

BITS 16
leave_pm:
    mov ax, DATA_SEG_16
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov eax, cr0
    and eax, ~1
    mov cr0, eax
    jmp 0:real_read
real_read:
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    mov dl, [drive_number]
    mov si, packet
    mov ah, 0x42
    sti
    int 0x13
    cli
    setnc byte [cs:read_ok]
    xor ax, ax
    mov ds, ax
    lgdt [gdt32_descriptor]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp dword CODE_SEG_32:resume_pm

BITS 32
resume_pm:
    mov ax, DATA_SEG_32
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, [saved_esp]
    popad
    cld
    movzx eax, word [packet_count]
    cmp eax, [esp + 12]
    sete al
    and al, [read_ok]
    movzx eax, al
    ret

align 4
saved_esp dd 0
packet:
    db 0x10, 0
packet_count dw 0
    dw 0, 0x6000
packet_lba dq 0
read_ok db 0

; ==============================================================================
; 64-bit Long Mode Execution
; ==============================================================================
BITS 64                                       ; Instruct NASM to generate 64-bit x86_64 instructions
DEFAULT ABS

%define HHDM_OFFSET 0xFFFF800000000000        ; Higher-Half Direct Map virtual base offset

init_lm64:
    cli                                       ; Ensure interrupts remain disabled
    mov ax, DATA_SEG_64                       ; Load 64-bit data segment selector (0x10) into AX
    mov ds, ax                                ; Update Data Segment (DS) register
    mov es, ax                                ; Update Extra Segment (ES) register
    mov fs, ax                                ; Update FS segment register
    mov gs, ax                                ; Update GS segment register
    mov ss, ax                                ; Update Stack Segment (SS) register
    mov r12, [0x5100]                         ; Validated ELF entry saved by bios_load

    ; 16. Switch Stack & BootInfo Pointer to HHDM and Call Kernel (RSP % 16 == 8 on entry)
    mov rsp, HHDM_OFFSET + 0x90000            ; Move 16-byte aligned stack into HHDM
    mov rdi, HHDM_OFFSET + BOOTINFO_ADDR      ; Pass HHDM virtual BootInfo pointer as 1st argument in RDI
    call r12                                  ; Push 8-byte return address and enter higher-half kernel

.kernel_returned:
    cli                                       ; Disable interrupts if kernel unexpectedly returns
    hlt                                       ; Halt processor execution
    jmp .kernel_returned                      ; Infinite fallback trap loop
