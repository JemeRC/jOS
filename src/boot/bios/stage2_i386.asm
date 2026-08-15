; File: ./src/boot/bios/stage2_i386.asm
; ==============================================================================
; jOS Stage 2 Bootloader (xi386)
; Target: x86 BIOS (Transition from 16-bit Real Mode to 32-bit Protected Mode)
; Location: 0x7E00
; ==============================================================================

[org 0x7E00]                  ; Set origin address to 0x7E00 where Stage 1 loaded this binary
BITS 16                       ; Start execution in 16-bit Real Mode

stage2_start:
    cli                       ; Disable interrupts during segment setup
    xor ax, ax                ; Clear AX register to zero
    mov ds, ax                ; Initialize Data Segment (DS) register to 0x0000
    mov es, ax                ; Initialize Extra Segment (ES) register to 0x0000
    mov ss, ax                ; Initialize Stack Segment (SS) register to 0x0000
    mov sp, 0x7C00            ; Set Stack Pointer (SP) below 0x7C00
    sti                       ; Re-enable interrupts

    mov [drive_number], dl    ; Save physical drive number passed from Stage 1 in DL

    mov si, msg_stage2        ; Load address of status message string into SI
    call print_string_16      ; Print status message using 16-bit BIOS teletype

    ; 1. Enable A20 Line (Fast A20 method)
    in al, 0x92               ; Read System Control Port A (0x92)
    or al, 2                  ; Set bit 1 to enable the A20 gate
    out 0x92, al              ; Write updated value back to port 0x92

    ; 2. Load Global Descriptor Table (GDT)
    cli                       ; Disable interrupts prior to Protected Mode transition
    lgdt [gdt_descriptor]     ; Load GDTR register with pointer to GDT structure

    ; 3. Transition to 32-bit Protected Mode
    mov eax, cr0              ; Read Control Register 0 (CR0)
    or eax, 0x1               ; Set PE bit (Bit 0) to enable Protected Mode
    mov cr0, eax              ; Write updated CR0 back to CPU

    ; 4. Perform Far Jump to clear 16-bit pipeline and set Code Segment register
    jmp CODE_SEG:init_pm      ; Jump to 32-bit code label using GDT Code Segment selector


; ==============================================================================
; 16-bit Real Mode Utility Functions
; ==============================================================================

print_string_16:
    pusha                     ; Save all 16-bit general-purpose registers
    mov ah, 0x0E              ; Select BIOS teletype output function
.loop:
    lodsb                     ; Load byte from [DS:SI] into AL and increment SI
    test al, al               ; Check for null terminator (0x00)
    jz .done                  ; Jump to completion if end of string is reached
    int 0x10                  ; Trigger BIOS video service interrupt to print character
    jmp .loop                 ; Continue loop for next character
.done:
    popa                      ; Restore general-purpose registers
    ret                       ; Return to caller

drive_number db 0             ; Variable storing drive index passed from BIOS
msg_stage2   db 'Stage 2 loaded! Switching to 32-bit...', 0x0D, 0x0A, 0 ; Message string


; ==============================================================================
; Global Descriptor Table (GDT)
; ==============================================================================

gdt_start:
    dq 0x0                    ; Null Descriptor (mandatory 8 zero bytes)

gdt_code:                     ; Code Segment Descriptor (Base=0x0, Limit=4GB, 32-bit Executable)
    dw 0xFFFF                 ; Limit bits 0-15
    dw 0x0000                 ; Base bits 0-15
    db 0x00                   ; Base bits 16-23
    db 10011010b              ; Access Byte: Present, Ring 0, Executable, Readable
    db 11001111b              ; Flags (Granularity 4KB, 32-bit) + Limit bits 16-19
    db 0x00                   ; Base bits 24-31

gdt_data:                     ; Data Segment Descriptor (Base=0x0, Limit=4GB, 32-bit Read/Write)
    dw 0xFFFF                 ; Limit bits 0-15
    dw 0x0000                 ; Base bits 0-15
    db 0x00                   ; Base bits 16-23
    db 10010010b              ; Access Byte: Present, Ring 0, Data, Writable
    db 11001111b              ; Flags (Granularity 4KB, 32-bit) + Limit bits 16-19
    db 0x00                   ; Base bits 24-31
gdt_end:

gdt_descriptor:
    dw gdt_end - gdt_start - 1 ; Size of GDT structure minus 1
    dd gdt_start              ; Linear base address of GDT in physical memory

CODE_SEG equ gdt_code - gdt_start ; Code segment selector offset (0x08)
DATA_SEG equ gdt_data - gdt_start ; Data segment selector offset (0x10)


; ==============================================================================
; 32-bit Protected Mode
; ==============================================================================

BITS 32                       ; Specify 32-bit instruction encoding

; Definitions pointing to FAT32 BPB parameters loaded at physical address 0x7C00
%define BPB_SECTORS_PER_CLUSTER 0x7C0D ; Sector count per cluster (1 byte)
%define BPB_RESERVED_SECTORS    0x7C0E ; Reserved sector count (2 bytes)
%define BPB_FAT_COUNT           0x7C10 ; FAT count (1 byte)
%define BPB_SECTORS_PER_FAT_32  0x7C24 ; FAT size in sectors (4 bytes)
%define BPB_ROOT_CLUSTER        0x7C2C ; Root directory start cluster (4 bytes)

%define KERNEL_LOAD_ADDR        0x100000 ; Target destination address for Kernel (1MB mark)

init_pm:
    mov ax, DATA_SEG          ; Load 32-bit Data Segment selector into AX
    mov ds, ax                ; Update Data Segment (DS) register
    mov ss, ax                ; Update Stack Segment (SS) register
    mov es, ax                ; Update Extra Segment (ES) register
    mov fs, ax                ; Update FS segment register
    mov gs, ax                ; Update GS segment register

    mov ebp, 0x90000          ; Set 32-bit base stack pointer below 1MB mark
    mov esp, ebp              ; Set 32-bit current stack pointer

    ; 1. Calculate Data Region Start LBA
    ; Formula: ReservedSectors + (FATCount * SectorsPerFAT32)
    mov eax, dword [BPB_SECTORS_PER_FAT_32] ; Load FAT size in sectors
    movzx ebx, byte [BPB_FAT_COUNT]         ; Load FAT count with zero extension
    mul ebx                                 ; Multiply size by count
    movzx ebx, word [BPB_RESERVED_SECTORS] ; Load reserved sectors count
    add eax, ebx                            ; Add reserved sectors to result
    mov [data_start_lba_32], eax            ; Save Data Region start LBA

    ; 2. Calculate Root Directory LBA
    ; Formula: DataStartLBA + ((RootCluster - 2) * SectorsPerCluster)
    mov eax, dword [BPB_ROOT_CLUSTER]       ; Load starting cluster of root directory
    sub eax, 2                              ; Subtract 2 cluster offset
    movzx ebx, byte [BPB_SECTORS_PER_CLUSTER] ; Load sectors per cluster
    mul ebx                                 ; Multiply cluster offset by cluster size
    add eax, [data_start_lba_32]            ; Add Data Region base LBA

    ; 3. Load Root Directory to RAM address 0x80000
    movzx ecx, byte [BPB_SECTORS_PER_CLUSTER] ; Set sector count to read
    mov edi, 0x80000                        ; Set buffer destination address
    call ata_lba_read                       ; Read sectors via ATA PIO driver

    ; 4. Search for KERNEL.BIN in loaded Root Directory
    mov edi, 0x80000                        ; Set pointer to loaded root directory buffer
    mov esi, kernel_filename                ; Set pointer to target filename string
    mov ecx, 128                            ; Limit search to first 128 directory entries

.search_kernel:
    push ecx                                ; Save main search loop counter
    push edi                                ; Save current directory entry pointer
    push esi                                ; Save target string pointer

    mov ecx, 11                             ; Set comparison length (8.3 filename format)
    repe cmpsb                              ; Compare string bytes at [ESI] and [EDI]

    pop esi                                 ; Restore target string pointer
    pop edi                                 ; Restore current directory entry pointer
    pop ecx                                 ; Restore main loop counter
    je .kernel_found                        ; Jump if file name matches

    add edi, 32                             ; Advance pointer to next 32-byte entry
    loop .search_kernel                     ; Decrement ECX and repeat loop if non-zero

    ; Halt execution if KERNEL.BIN is not found
    cli                                     ; Disable interrupts
    hlt                                     ; Halt CPU
    jmp $                                   ; Infinite loop

.kernel_found:
    ; 5. Extract starting cluster number for KERNEL.BIN
    movzx eax, word [edi + 0x14]            ; Read high 16 bits of cluster index
    shl eax, 16                             ; Shift high bits to upper word of EAX
    mov ax, word [edi + 0x1A]               ; Read low 16 bits of cluster index into AX

    ; 6. Convert cluster number to LBA address
    sub eax, 2                              ; Subtract 2 cluster offset
    movzx ebx, byte [BPB_SECTORS_PER_CLUSTER] ; Load sectors per cluster
    mul ebx                                 ; Multiply offset by cluster size
    add eax, [data_start_lba_32]            ; Add Data Region base LBA

    ; 7. Load KERNEL.BIN directly to 1MB memory mark (0x100000)
    mov cl, 64                              ; Set sector count to read (64 sectors = 32KB)
    mov edi, KERNEL_LOAD_ADDR               ; Set destination memory address to 0x100000
    call ata_lba_read                       ; Read kernel sectors from disk

    ; 8. Jump to Kernel entry point
    jmp CODE_SEG:KERNEL_LOAD_ADDR           ; Far jump to execution entry point of Kernel

data_start_lba_32 dd 0                      ; Variable storing Data Region start LBA
kernel_filename db KRNL32_FILE_MACRO        ; Target kernel filename injected via Makefile


; ==============================================================================
; 32-bit ATA PIO Disk Driver
; Reads sectors directly from primary IDE controller using I/O ports.
; ==============================================================================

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
    ret                                     ; Return from function