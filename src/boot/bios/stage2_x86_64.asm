; File: ./src/boot/bios/stage2_x86_64.asm
; ==============================================================================
; jOS Stage 2 Bootloader (x86_64)
; Target: x86 BIOS (Transition from 16-bit Real Mode to 64-bit Long Mode)
; Location: 0x7E00
; ==============================================================================

[org 0x7E00]                     ; Set assembly origin to 0x7E00 (where Stage 1 loaded Stage 2)
BITS 16                          ; Instruct NASM to generate 16-bit real mode instructions

stage2_start:
    cli                          ; Disable hardware interrupts during critical system setup
    cld
    
    xor ax, ax                   ; Zero out AX register using fast bitwise XOR
    mov ds, ax                   ; Set Data Segment (DS) register to base address 0x0000
    mov es, ax                   ; Set Extra Segment (ES) register to base address 0x0000
    mov fs, ax
    mov gs, ax
    mov ss, ax                   ; Set Stack Segment (SS) register to base address 0x0000
    mov sp, 0x7C00               ; Set Stack Pointer (SP) at 0x7C00 (grows downward safely below bootloader)
    sti                          ; Re-enable hardware interrupts after segment initialization

    mov [drive_number], dl       ; Save physical boot drive index passed by BIOS/Stage 1 in DL register

    ; 1. Enable A20 Line via System Control Port A (Fast A20 method)
    in al, 0x92                  ; Read current control byte from system port 0x92 into AL
    or al, 2                     ; Set bit 1 (A20 gate enable bit) while preserving other bits
    out 0x92, al                 ; Write updated control byte back to port 0x92 to unlock RAM above 1MB

    ; 2. Load 32-bit Global Descriptor Table (GDT)
    cli                          ; Disable interrupts prior to execution mode change
    lgdt [gdt32_descriptor]      ; Load GDTR register with address and limit of 32-bit GDT

    ; 3. Transition processor to 32-bit Protected Mode
    mov eax, cr0                 ; Read Control Register 0 (CR0) into 32-bit register EAX
    or eax, 0x1                  ; Set bit 0 (PE - Protection Enable flag) to enable Protected Mode
    mov cr0, eax                 ; Write updated CR0 back to CPU to activate 32-bit architecture

    ; 4. Perform Far Jump to clear 16-bit instruction prefetch pipeline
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

; Memory-mapped BIOS Parameter Block (BPB) field offsets located at 0x7C00
%define BPB_SECTORS_PER_CLUSTER 0x7C0D ; Memory address containing sectors per cluster (1 byte)
%define BPB_RESERVED_SECTORS    0x7C0E ; Memory address containing reserved sector count (2 bytes)
%define BPB_FAT_COUNT           0x7C10 ; Memory address containing FAT table count (1 byte)
%define BPB_SECTORS_PER_FAT_32  0x7C24 ; Memory address containing FAT size in sectors (4 bytes)
%define BPB_ROOT_CLUSTER        0x7C2C ; Memory address containing root directory start cluster (4 bytes)

%define KERNEL_LOAD_ADDR        0x100000 ; Physical RAM address to load 64-bit Kernel (1MB boundary)

init_pm32:
    mov ax, DATA_SEG_32          ; Load 32-bit data segment selector offset (0x10) into AX
    mov ds, ax                   ; Update Data Segment (DS) register with 32-bit data selector
    mov es, ax                   ; Update Extra Segment (ES) register with 32-bit data selector
    mov fs, ax                   ; Update FS segment register with 32-bit data selector
    mov gs, ax                   ; Update GS segment register with 32-bit data selector
    mov ss, ax                   ; Update Stack Segment (SS) register with 32-bit data selector
    mov esp, 0x90000             ; Set 32-bit Stack Pointer (ESP) safely at 576KB memory mark

    ; 5. Calculate FAT32 Data Region Start LBA
    mov eax, dword [BPB_SECTORS_PER_FAT_32] ; Load size of single FAT table in sectors into EAX
    movzx ebx, byte [BPB_FAT_COUNT]         ; Load total number of FAT tables with zero extension into EBX
    mul ebx                                 ; Multiply FAT size by FAT count (Result stored in EDX:EAX)
    movzx ebx, word [BPB_RESERVED_SECTORS] ; Load reserved sector count with zero extension into EBX
    add eax, ebx                            ; Add reserved sectors to total FAT sectors
    mov [data_start_lba_32], eax            ; Save calculated Data Region start LBA to variable

    ; 6. Calculate Root Directory LBA Address
    mov eax, dword [BPB_ROOT_CLUSTER]       ; Load starting cluster number of root directory into EAX
    sub eax, 2                              ; Subtract cluster 0 and 1 offset (FAT clusters start at 2)
    movzx ebx, byte [BPB_SECTORS_PER_CLUSTER] ; Load sectors per cluster count into EBX
    mul ebx                                 ; Multiply cluster index by sectors per cluster
    add eax, [data_start_lba_32]            ; Add Data Region base LBA to get Root Directory LBA

    ; 7. Load Root Directory into temporary memory buffer (0x80000)
    movzx ecx, byte [BPB_SECTORS_PER_CLUSTER] ; Set sector count to read one full cluster
    mov edi, 0x80000                        ; Set EDI destination address buffer to 0x80000 (512KB mark)
    call ata_lba_read                       ; Invoke 32-bit ATA PIO driver to read root directory sectors

    ; 8. Search for KRNL64.BIN entry in loaded Root Directory
    mov edi, 0x80000                        ; Point EDI to start of loaded root directory buffer
    mov esi, kernel_filename                ; Point ESI to expected filename string 'KRNL64  BIN'
    mov ecx, 128                            ; Limit search iteration count to 128 directory entries

.search_kernel:
    push ecx                                ; Preserve main search loop counter on stack
    push edi                                ; Preserve current directory entry memory pointer
    push esi                                ; Preserve target filename string pointer

    mov ecx, 11                             ; Set comparison length to 11 bytes (8.3 FAT filename format)
    repe cmpsb                              ; Compare string bytes at [ESI] and [EDI] until mismatch/end

    pop esi                                 ; Restore target filename string pointer
    pop edi                                 ; Restore current directory entry memory pointer
    pop ecx                                 ; Restore main search loop counter
    je .kernel_found                        ; Jump to success label if file name matches completely

    add edi, 32                             ; Advance EDI pointer to next 32-byte FAT directory entry
    loop .search_kernel                     ; Decrement ECX and repeat search loop if entries remain

    cli                                     ; Disable interrupts if kernel file is not found
    hlt                                     ; Halt processor execution
    jmp $                                   ; Trap CPU in infinite execution loop

.kernel_found:
    ; 9. Extract starting cluster number for KRNL64.BIN from FAT entry
    movzx eax, word [edi + 0x14]            ; Read high 16 bits of cluster index from directory entry offset 0x14
    shl eax, 16                             ; Shift high 16 bits into upper word position of EAX
    mov ax, word [edi + 0x1A]               ; Read low 16 bits of cluster index from directory entry offset 0x1A

    ; 10. Convert file starting cluster number to physical LBA sector address
    sub eax, 2                              ; Subtract 2-cluster offset for FAT cluster index alignment
    movzx ebx, byte [BPB_SECTORS_PER_CLUSTER] ; Load sectors per cluster into EBX
    mul ebx                                 ; Multiply cluster offset by sectors per cluster
    add eax, [data_start_lba_32]            ; Add base Data Region LBA address

    ; 11. Read KRNL64.BIN sectors directly to 1MB memory mark (0x100000)
    mov cl, 64                              ; Set sector count to read (64 sectors = 32KB binary size)
    mov edi, KERNEL_LOAD_ADDR               ; Set destination RAM address directly to 0x100000
    call ata_lba_read                       ; Execute disk read driver to transfer kernel binary to RAM

    ; 12. Verify CPU hardware capability for 64-bit Long Mode support
    call check_cpu_support                  ; Execute CPUID validation subroutines

    ; 13. Construct 64-bit Page Tables (Identity mapping first 4MB using 2MB Huge Pages)
    mov edi, 0x1000                         ; Set destination address for Page Map Level 4 (PML4) at 0x1000
    mov cr3, edi                            ; Write PML4 physical base address into Control Register 3 (CR3)
    xor eax, eax                            ; Clear EAX to 0 for memory clearing loop
    mov ecx, 4096                           ; Set counter to 4096 double-words (clears 16KB space: 0x1000-0x4FFF)
    rep stosd                               ; Zero out memory range reserved for paging structures
    mov edi, cr3                            ; Reset EDI pointer back to base address of PML4 (0x1000)

    mov dword [edi], 0x2003                 ; Write PML4 Entry 0 -> Points to PDP table at 0x2000 + Present(1) + Writable(2)
    add edi, 0x1000                         ; Advance EDI pointer to Page Directory Pointer (PDP) table at 0x2000
    mov dword [edi], 0x3003                 ; Write PDP Entry 0 -> Points to PD table at 0x3000 + Present(1) + Writable(2)
    add edi, 0x1000                         ; Advance EDI pointer to Page Directory (PD) table at 0x3000
    mov dword [edi], 0x00000083             ; PD Entry 0 -> Identity maps 0MB-2MB (Present + Writable + HugePage Bit 7)
    mov dword [edi + 8], 0x00200083        ; PD Entry 1 -> Identity maps 2MB-4MB (Present + Writable + HugePage Bit 7)

    ; 14. Enable Physical Address Extension (PAE) in CPU
    mov eax, cr4                            ; Read Control Register 4 (CR4) into EAX
    or eax, 1 << 5                          ; Set bit 5 (PAE flag) to enable physical address extension
    mov cr4, eax                            ; Write updated CR4 back to CPU

    ; 15. Enable Long Mode inside Extended Feature Enable Register (EFER MSR)
    mov ecx, 0xC0000080                     ; Load EFER Model Specific Register (MSR) address into ECX
    rdmsr                                   ; Read EFER MSR content into EDX:EAX
    or eax, 1 << 8                          ; Set bit 8 (LME - Long Mode Enable flag)
    wrmsr                                   ; Write updated EFER MSR value back to CPU hardware

    ; 16. Enable Paging (CPU transitions into IA-32e Long Mode Compatibility Mode)
    mov eax, cr0                            ; Read Control Register 0 (CR0) into EAX
    or eax, 1 << 31                         ; Set bit 31 (PG - Paging enable flag)
    mov cr0, eax                            ; Write updated CR0 back. CPU activates internal paging mechanism

    ; 17. Load 64-bit Global Descriptor Table (GDT)
    lgdt [gdt64_descriptor]                 ; Load GDTR register with pointer to 64-bit GDT descriptor

    ; 18. Perform Far Jump into 64-bit Code Segment to activate true 64-bit Long Mode
    jmp CODE_SEG_64:init_lm64               ; Reload CS register with 64-bit code selector (0x08)

; ==============================================================================
; Hardware Capability Checks & ATA Disk Driver (32-bit Mode)
; ==============================================================================
check_cpu_support:
    pushfd                                  ; Push 32-bit EFLAGS register onto stack
    pop eax                                 ; Pop EFLAGS content into EAX
    mov ecx, eax                            ; Store original EFLAGS in ECX for comparison
    xor eax, 1 << 21                        ; Toggle bit 21 (ID flag)
    push eax                                ; Push modified value onto stack
    popfd                                   ; Store modified value into EFLAGS register
    pushfd                                  ; Read back EFLAGS register
    pop eax                                 ; Pop back into EAX
    push ecx                                ; Push original EFLAGS value
    popfd                                   ; Restore original EFLAGS register state
    cmp eax, ecx                            ; Compare original and modified EFLAGS values
    je .no_cpuid                            ; If bit 21 could not be toggled, CPUID instruction is unsupported

    mov eax, 0x80000000                     ; Load function number for highest extended CPUID function
    cpuid                                   ; Query CPU capabilities
    cmp eax, 0x80000001                     ; Verify if extended function 0x80000001 is supported
    jb .no_long_mode                        ; If lower, 64-bit extended feature queries are unavailable

    mov eax, 0x80000001                     ; Request extended processor feature flags
    cpuid                                   ; Query CPU extended features
    test edx, 1 << 29                       ; Test bit 29 of EDX register (LM - Long Mode flag)
    jz .no_long_mode                        ; If bit 29 is zero, processor lacks 64-bit hardware support
    ret                                     ; Return from function if processor capabilities pass check

.no_cpuid:
.no_long_mode:
    cli                                     ; Disable hardware interrupts
    hlt                                     ; Halt processor execution
    jmp $                                   ; Infinite loop trap

ata_lba_read:
    pushad                                  ; Save all 32-bit general-purpose registers
.read_loop:
    push ecx                                ; Save remaining sector count
    push eax                                ; Save current LBA address
    push edi                                ; Save destination memory address

    mov ebx, eax                            ; Copy LBA address to EBX
    shr eax, 24                             ; Extract top 4 bits of LBA (bits 24-27)
    or al, 0xE0                             ; Set LBA mode bit and master drive flag
    mov dx, 0x1F6                           ; Port 0x1F6: Drive / Head Register
    out dx, al                              ; Send drive selection and top LBA bits

    mov al, 1                               ; Set read count to 1 sector per loop iteration
    mov dx, 0x1F2                           ; Port 0x1F2: Sector Count Register
    out dx, al                              ; Send sector count to port

    mov eax, ebx                            ; Restore original LBA address from EBX
    mov dx, 0x1F3                           ; Port 0x1F3: LBA Low Register (bits 0-7)
    out dx, al                              ; Send low byte of LBA

    shr eax, 8                              ; Shift LBA right by 8 bits
    mov dx, 0x1F4                           ; Port 0x1F4: LBA Mid Register (bits 8-15)
    out dx, al                              ; Send middle byte of LBA

    shr eax, 8                              ; Shift LBA right by 8 bits
    mov dx, 0x1F5                           ; Port 0x1F5: LBA High Register (bits 16-23)
    out dx, al                              ; Send high byte of LBA

    mov dx, 0x1F7                           ; Port 0x1F7: Command Register
    mov al, 0x20                            ; Command 0x20: Read Sectors with retry
    out dx, al                              ; Issue read command to disk controller

.wait_ready:
    in al, dx                               ; Read status byte from port 0x1F7
    test al, 0x80                           ; Check status bit 7 (BSY - Busy)
    jnz .wait_ready                         ; Loop while controller is busy
    test al, 0x08                           ; Check status bit 3 (DRQ - Data Request Ready)
    jz .wait_ready                          ; Loop while data is not ready

    mov ecx, 256                            ; Set count to 256 words (512 bytes per sector)
    mov dx, 0x1F0                           ; Port 0x1F0: Data Register
    rep insw                                ; Read words from port DX into [EDI] buffer

    pop edi                                 ; Restore destination memory address
    pop eax                                 ; Restore current LBA address
    pop ecx                                 ; Restore remaining sector count

    add edi, 512                            ; Increment destination pointer by 512 bytes
    inc eax                                 ; Increment LBA address to next sector
    dec cl                                  ; Decrement remaining sector count
    jnz .read_loop                          ; Continue loop if sectors remain to be read

    popad                                   ; Restore all 32-bit general-purpose registers
    ret                                     ; Return from function                                   ; Return from function

data_start_lba_32 dd 0                      ; Reserved 4-byte storage for Data Region base LBA sector
kernel_filename db KRNL64_FILE_MACRO        ; Target kernel filename injected via Makefile

; ==============================================================================
; 64-bit Long Mode Execution
; ==============================================================================
BITS 64                                     ; Instruct NASM to generate 64-bit x86_64 instructions

init_lm64:
    cli                                     ; Ensure interrupts remain disabled
    mov ax, DATA_SEG_64                     ; Load 64-bit data segment selector (0x10) into AX
    mov ds, ax                              ; Update Data Segment (DS) register
    mov es, ax                              ; Update Extra Segment (ES) register
    mov fs, ax                              ; Update FS segment register
    mov gs, ax                              ; Update GS segment register
    mov ss, ax                              ; Update Stack Segment (SS) register
    mov rsp, 0x90000                        ; Initialize 64-bit Stack Pointer (RSP) at 576KB memory mark

    ; 19. Execute 64-bit C Kernel loaded at 1MB physical address (0x100000)
    mov rax, KERNEL_LOAD_ADDR               ; Load kernel physical entry point address into RAX
    jmp rax                                 ; Perform unconditional jump to 64-bit Kernel entry point

    hlt                                     ; Halt processor execution if kernel returns
    jmp $                                   ; Infinite trap loop

