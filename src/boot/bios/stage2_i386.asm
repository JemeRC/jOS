; File: ./src/boot/bios/stage2_xi386.asm
; ==============================================================================
; jOS Stage 2 Bootloader (i386)
; Target:      x86 BIOS (16-bit Real Mode to 32-bit Protected Mode)
; Description: Gathers system metadata, sets up VBE display mode, switches CPU
;              to Protected Mode, loads 32-bit ELF kernel, and transfers control.
; ==============================================================================

[org 0x7E00]                        ; Set origin address to 0x7E00 where Stage 1 loaded this binary
BITS 16                             ; Start execution in 16-bit Real Mode

; BootInfo Address 
BOOTINFO_ADDR       equ 0x5000      ; BootInfo Structure Location
MEMORY_MAP_ADDR     equ 0x5100      ; MemoryDescriptor Array
VBE_MODE_INFO_ADDR  equ 0x5200      ; Temporary buffer for VESA Mode Info Block

stage2_start:
    cli                             ; Disable interrupts during segment setup
    cld                             ; Clear direction flag to ensure string instructions increment pointers
    
    xor ax, ax                      ; Clear AX register to zero
    mov es, ax                      ; Initialize Extra Segment (ES) register to 0x0000
    mov fs, ax                      ; 
    mov gs, ax                      ; 
    mov ss, ax                      ; Initialize Stack Segment (SS) register to 0x0000
    mov sp, 0x7C00                  ; Set Stack Pointer (SP) at 0x7C00 (grows downward safely below bootloader)
    sti                             ; Re-enable interrupts

    mov [drive_number], dl          ; Save physical drive number passed from Stage 1 in DL


    ; ==========================================================================
    ; 1.1 INITIALIZE BOOTINFO STRUCTURE
    ; ==========================================================================
    mov di, BOOTINFO_ADDR           ; Set EDI destination pointer to BootInfo memory block at 0x5000
    mov cx, 50                      ; Load loop counter with 50 words (100 bytes to clear)
    xor ax, ax                      ; Zero out AX register (fill pattern)
    rep stosw                       ; Fill 100 bytes of BootInfo memory space with zeros

    mov dword [BOOTINFO_ADDR], 1    ; Set BootInfo.Version = 1

    ; ==========================================================================
    ; 1.2 GATHER MEMORY MAP (BIOS INT 15h, EAX=0xE820)
    ; ==========================================================================
    mov di, MEMORY_MAP_ADDR             ; Point DI to memory descriptor array buffer at 0x5100
    xor ebx, ebx                        ; Clear EBX to request the first memory region from BIOS
    mov edx, 0x534D4150                 ; Load 'SMAP' magic signature into EDX required by BIOS
    mov dword [BOOTINFO_ADDR + 48], 0   ; Initialize BootInfo.MemoryMapEntries counter to 0

.e820_loop:
    mov eax, 0xE820                 ; Reload BIOS function code 0xE820 before each call
    mov ecx, 24                     ; Request maximum descriptor entry size of 24 bytes
    mov edx, 0x534D4150             ; Load 'SMAP' signature
    int 0x15                        ; Call BIOS interrupt 15h to query system memory map entry
    jc .e820_done                   ; If Carry Flag is set, end of list or error occurred

    mov eax, dword [di + 16]        ; Read region type from entry offset 16 into EAX
    dec eax                         ; Convert 1-based region type to 0-based index format
    mov dword [di + 16], eax        ; Store updated region type back to descriptor entry

    mov eax, dword [di + 8]         ; Read lower 32 bits of region byte length into EAX
    mov edx, dword [di + 12]        ; Read upper 32 bits of region byte length into EDX
    shrd eax, edx, 12               ; Shift 64-bit value right by 12 bits (converts bytes to 4KB page count)
    shr edx, 12                     ; Shift upper 32 bits right by 12 bits to finish 64-bit conversion
    mov dword [di + 8], eax         ; Save lower 32 bits of converted page length back to descriptor
    mov dword [di + 12], edx        ; Save upper 32 bits of converted page length back to descriptor

    inc dword [BOOTINFO_ADDR + 48]  ; Increment enumerated memory region count in BootInfo
    add di, 24                      ; Advance destination pointer to next 24-byte descriptor slot

    test ebx, ebx                   ; Test continuation register EBX for 0
    jz .e820_done                   ; If EBX is 0, BIOS indicates no further entries remain
    jmp .e820_loop                  ; Loop to request next memory map region entry

.e820_done:
    mov dword [BOOTINFO_ADDR + 40], MEMORY_MAP_ADDR ; Store physical pointer to memory map array
    mov dword [BOOTINFO_ADDR + 44], 0               ; Zero out high 32 bits of memory map physical pointer

    ; ==========================================================================
    ; 1.3 VESA VBE VIDEO SETUP (FRAMEBUFFER)
    ; ==========================================================================
    mov ax, 0x4F01                  ; Set VBE Function 01h (Get VBE Mode Information)
    mov cx, 0x0118                  ; Query mode 0x0118 (1024x768, 24-bit color depth)
    mov di, VBE_MODE_INFO_ADDR      ; Point DI to temporary VBE Mode Info block buffer
    int 0x10                        ; Call BIOS Video Services interrupt

    cmp ax, 0x004F                  ; Verify if VBE function call returned success status (0x004F)
    jne .vbe_skip                   ; If VBE mode query fails, bypass video configuration

    mov eax, dword [VBE_MODE_INFO_ADDR + 40] ; Extract 32-bit Framebuffer Physical Address from mode info (Offset 40 / 0x28)
    mov dword [BOOTINFO_ADDR + 8], eax       ; Store lower 32 bits of Framebuffer address in BootInfo
    mov dword [BOOTINFO_ADDR + 12], 0        ; Clear upper 32 bits of Framebuffer physical address

    mov dword [BOOTINFO_ADDR + 16], 1024 * 768 * 3 ; Store total Framebuffer memory size in bytes (24-bit = 3 bytes/pixel)
    mov dword [BOOTINFO_ADDR + 20], 0              ; Clear upper 32 bits of Framebuffer byte size

    mov dword [BOOTINFO_ADDR + 24], 1024     ; Set BootInfo horizontal screen resolution (1024 pixels)
    mov dword [BOOTINFO_ADDR + 28], 768      ; Set BootInfo vertical screen resolution (768 pixels)

    movzx eax, word [VBE_MODE_INFO_ADDR + 16] ; Load Bytes Per Scanline (pitch) cu zero extension (Offset 16 / 0x10)
    mov dword [BOOTINFO_ADDR + 32], eax      ; Store calculated horizontal byte pitch in BootInfo
    mov dword [BOOTINFO_ADDR + 36], 24       ; Set Bpp to 24

    mov ax, 0x4F02               ; Set VBE Function 02h (Set VBE Video Mode)
    mov bx, 0x4118               ; Mode 0x0118 + Bit 14 set (0x4000 = Enable Linear Framebuffer)
    int 0x10                     ; Execute BIOS interrupt to switch display hardware into graphics mode
.vbe_skip:
    ; ==========================================================================
    ; 1.4 ACPI RSDP SEARCH
    ; ==========================================================================
    mov eax, 0x20525450          ; Load signature string "PTR " (0x20525450) into EAX
    mov ebx, 0x20445352          ; Load signature string "RSD " (0x20445352) into EBX
    mov esi, 0xE0000             ; Start scanning BIOS Extended System Configuration Data (0xE0000)

.rsdp_loop:
    cmp dword [esi], ebx         ; Compare first 4 bytes of current memory location with "RSD "
    jne .rsdp_next               ; If mismatch, jump to next boundary step
    cmp dword [esi + 4], eax     ; Compare next 4 bytes with "PTR "
    je .rsdp_found               ; If full "RSD PTR " match is found, jump to save pointer

.rsdp_next:
    add esi, 16                  ; Advance ESI search pointer by 16 bytes (RSDP is 16-byte aligned)
    cmp esi, 0x100000            ; Check if search reached upper bound of BIOS ROM (1MB mark)
    jb .rsdp_loop                ; Continue scanning if still within 0xE0000-0xFFFFF range
    jmp .rsdp_skip               ; RSDP not found; skip storing pointer

.rsdp_found:
    mov dword [BOOTINFO_ADDR + 56], esi ; Store ACPI RSDP physical base address into BootInfo
    mov dword [BOOTINFO_ADDR + 60], 0   ; Clear upper 32 bits of RSDP physical base address
.rsdp_skip:

    ; ==========================================================================
    ; 1.5 ENABLE A20 & TRANSITION TO PROTECTED MODE
    ; ==========================================================================
    in al, 0x92                 ; Read System Control Port A (0x92)
    or al, 2                    ; Set bit 1 to enable the A20 gate
    out 0x92, al                ; Write updated value back to port 0x92

    cli                         ; Disable interrupts prior to Protected Mode transition
    lgdt [gdt32_descriptor]     ; Load GDTR register with pointer to GDT structure

    mov eax, cr0                ; Read Control Register 0 (CR0)
    or eax, 0x1                 ; Set PE bit (Bit 0) to enable Protected Mode
    mov cr0, eax                ; Write updated CR0 back to CPU

    jmp CODE_SEG_32:init_pm32   ; Jump to 32-bit code label using GDT Code Segment selector

drive_number db 0               ; Reserve 1 byte to store the BIOS boot drive index


; ==============================================================================
; Global Descriptor Table (GDT32)
; ==============================================================================
align 8
gdt32_start:
    dq 0x0                                  ; Mandatory null descriptor entry (8 zero bytes)
gdt32_code:
    dq 0x00CF9A000000FFFF                   ; 32-bit Code Segment Descriptor (Base 0, Limit 4GB, Ring 0)
gdt32_data:
    dq 0x00CF92000000FFFF                   ; 32-bit Data Segment Descriptor (Base 0, Limit 4GB, Ring 0)
gdt32_end:

gdt32_descriptor:
    dw gdt32_end - gdt32_start - 1          ; Size limit of 32-bit GDT minus 1 byte
    dd gdt32_start                          ; Linear base physical address of 32-bit GDT

CODE_SEG_32 equ gdt32_code - gdt32_start    ; Offset selector for 32-bit Code segment (0x08)
DATA_SEG_32 equ gdt32_data - gdt32_start    ; Offset selector for 32-bit Data segment (0x10)


; ==============================================================================
; 32-bit Protected Mode Execution
; ==============================================================================

BITS 32                                 ; Specify 32-bit instruction encoding

; Memory-mapped BIOS Parameter Block (BPB) field offsets located at 0x7C00
%define BPB_SECTORS_PER_CLUSTER 0x7C0D  ; Sector count per cluster (1 byte)
%define BPB_RESERVED_SECTORS    0x7C0E  ; Reserved sector count (2 bytes)
%define BPB_HIDDEN_SECTORS      0x7C1C  ; Hidden sector count (4 bytes)
%define BPB_FAT_COUNT           0x7C10  ; FAT count (1 byte)
%define BPB_SECTORS_PER_FAT_32  0x7C24  ; FAT size in sectors (4 bytes)
%define BPB_ROOT_CLUSTER        0x7C2C  ; Root directory start cluster (4 bytes)

%define STAGING_LOAD_ADDR       0x100000 ; Physical RAM address to load 32-bit Kernel (1MB boundary)

init_pm32:
    mov ax, DATA_SEG_32          ; Load 32-bit data segment selector offset (0x10) into AX
    mov ds, ax                   ; Update Data Segment (DS) register with 32-bit data selector
    mov es, ax                   ; Update Extra Segment (ES) register with 32-bit data selector
    mov fs, ax                   ; Update FS segment register with 32-bit data selector
    mov gs, ax                   ; Update GS segment register with 32-bit data selector
    mov ss, ax                   ; Update Stack Segment (SS) register with 32-bit data selector
    mov esp, 0x90000             ; Set 32-bit Stack Pointer (ESP) safely at 576KB memory mark           

    ; 1. Calculate FAT32 Data Region Start LBA
    ; Formula: ReservedSectors + (FATCount * SectorsPerFAT32)
    mov eax, dword [BPB_SECTORS_PER_FAT_32] ; Load size of single FAT table in sectors into EAX
    movzx ebx, byte [BPB_FAT_COUNT]         ; Load total number of FAT tables with zero extension into EBX
    mul ebx                                 ; Multiply FAT size by FAT count
    movzx ebx, word [BPB_RESERVED_SECTORS]  ; Load reserved sector count with zero extension into EBX
    add eax, ebx                            ; Add reserved sectors to total FAT sectors
    add eax, dword [BPB_HIDDEN_SECTORS]     ; Add hidden sectors to account for partition offset
    mov [data_start_lba_32], eax            ; Save calculated Data Region start LBA to variable       

    ; 2. Calculate Root Directory LBA Address
    ; Formula: DataStartLBA + ((RootCluster - 2) * SectorsPerCluster)
    mov eax, dword [BPB_ROOT_CLUSTER]           ; Load starting cluster number of root directory into EAX
    sub eax, 2                                  ; Subtract cluster 0 and 1 offset (FAT clusters start at 2)
    movzx ebx, byte [BPB_SECTORS_PER_CLUSTER]   ; Load sectors per cluster count into EBX
    mul ebx                                     ; Multiply cluster index by sectors per cluster
    add eax, [data_start_lba_32]                ; Add Data Region base LBA to get Root Directory LBA         

    ; 3. Load Root Directory into temporary memory buffer (0x80000)
    movzx ecx, byte [BPB_SECTORS_PER_CLUSTER]   ; Set sector count to read one full cluster
    mov edi, 0x80000                            ; Set EDI destination address buffer to 0x80000 (512KB mark)
    call ata_lba_read                           ; Invoke 32-bit ATA PIO driver to read root directory sectors

    ; 4. Search for KRNL32 file entry in loaded Root Directory
    mov edi, 0x80000                        ; Point EDI to start of loaded root directory buffer
    mov esi, kernel_filename                ; Point ESI to target filename string constant
    mov ecx, 128                            ; Limit search iteration count to 128 directory entries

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
    ; 5. Extract starting cluster number for KRNL32 from FAT entry
    movzx eax, word [edi + 0x14]            ; Read high 16 bits of cluster index from directory entry offset 0x14
    shl eax, 16                             ; Shift high 16 bits into upper word position of EAX
    mov ax, word [edi + 0x1A]               ; Read low 16 bits of cluster index from directory entry offset 0x1A

    ; 6. Convert file starting cluster number to physical LBA sector address
    sub eax, 2                              ; Subtract 2-cluster offset for FAT cluster index alignment
    movzx ebx, byte [BPB_SECTORS_PER_CLUSTER] ; Load sectors per cluster into EBX
    mul ebx                                 ; Multiply cluster offset by sectors per cluster
    add eax, [data_start_lba_32]            ; Add base Data Region LBA address          

    ; 7. Read raw ELF32 file into staging memory buffer (0x100000)
    mov ecx, 2048                           ; Set sector read count to load kernel image file
    mov edi, STAGING_LOAD_ADDR              ; Point destination address to 1MB staging RAM buffer
    call ata_lba_read                       ; Invoke disk driver to stream kernel sectors into RAM

    ; 8. Verify ELF Magic (\x7F 'E' 'L' 'F')
    mov ebx, STAGING_LOAD_ADDR              ; Load address where raw ELF32 kernel was buffered into EBX
    cmp dword [ebx], 0x464C457F             ; Check for 4-byte ELF magic identifier (0x7F 'E' 'L' 'F')
    jne .elf_error                          ; Halt execution if staging buffer does not contain valid ELF

    ; 9. Extract Entry Point Address (e_entry at offset 0x18)
    mov eax, dword [ebx + 0x18]             ; Extract execution entry point address
    mov [kernel_entry], eax                 ; Save kernel entry point address

    ; 10. Parse ELF32 Program Headers
    mov esi, dword [ebx + 0x1C]             ; Read Program Header Table offset (e_phoff at offset 0x1C)
    add esi, ebx                            ; Add staging base address to calculate physical memory pointer
    movzx ecx, word [ebx + 0x2C]            ; Load total number of Program Headers (e_phnum at offset 0x2C) into ECX
    movzx edx, word [ebx + 0x2A]            ; Load size of each Program Header entry (e_phentsize at 0x2A) into EDX

.parse_ph_loop:
    push ecx                                ; Preserve outer Program Header loop counter
    push esi                                ; Preserve current Program Header memory pointer

    cmp dword [esi], 1                      ; Check if program header type is PT_LOAD (Type 1)
    jne .next_ph                            ; Skip current segment if not a loadable memory segment

    ; Determine target physical loading address (p_paddr vs p_vaddr)
    mov edi, dword [esi + 0x0C]             ; Read physical target load address (p_paddr at offset 0x0C)
    test edi, edi                           ; Verify if physical target load address is explicitly provided
    jnz .has_paddr                          ; Jump if physical load address is non-zero
    mov edi, dword [esi + 0x08]             ; Fallback to virtual load address (p_vaddr at offset 0x08)
.has_paddr:

    ; Convert Higher Half virtual address (0xC0000000) to real physical RAM address
    mov eax, 0xC0000000                     ; Load Higher Half kernel base address offset mask into EAX
    cmp edi, eax                            ; Check if target destination lies in Higher Half address space
    jb .is_phys                             ; If address is below mask, it is already a low physical address
    sub edi, eax                            ; Subtract offset to convert virtual address to physical RAM address
.is_phys:

    mov eax, dword [esi + 0x04]             ; Load segment file offset (p_offset at offset 0x04) into EAX
    add eax, ebx                            ; Add staging base address to get source memory address

    push edi                                ; Preserve target physical load address
    mov ecx, dword [esi + 0x10]             ; Load segment file byte count (p_filesz at offset 0x10) into ECX
    mov esi, eax                            ; Set ESI source pointer to segment data in staging buffer
    cld                                     ; Ensure forward copying direction
    rep movsb                               ; Copy segment raw bytes from staging buffer to physical destination RAM

    pop edi                                 ; Restore target physical load address
    pop esi                                 ; Restore current Program Header memory pointer
    push esi                                ; Preserve Program Header pointer for BSS phase

    ; Zero-out uninitialized segment data (BSS section)
    mov ecx, dword [esi + 0x14]             ; Load segment memory size (p_memsz at offset 0x14) into ECX
    sub ecx, dword [esi + 0x10]             ; Compute BSS byte size (p_memsz minus p_filesz)
    jbe .next_ph                            ; If memory size <= file size, no BSS clearing is required

    add edi, dword [esi + 0x10]             ; Advance destination pointer past loaded file bytes
    xor al, al                              ; Clear AL to 0 (fill value)
    rep stosb                               ; Fill remaining BSS memory section with zero bytes

.next_ph:
    pop esi                                 ; Restore current Program Header memory pointer
    pop ecx                                 ; Restore outer Program Header loop counter
    add esi, edx                            ; Advance ESI pointer to next Program Header descriptor
    dec ecx                                 ; Decrement remaining Program Header count
    jnz .parse_ph_loop                      ; Repeat for remaining Program Headers

    ; 11. Pass BootInfo pointer & Transfer Control to Kernel
    push dword BOOTINFO_ADDR                ; Pass BootInfo physical address on stack (cdecl ABI)
    call dword [kernel_entry]               ; Transfer execution control to 32-bit Kernel entry point

.elf_error:
    cli                                     ; Disable interrupts on failure
    hlt                                     ; Halt processor execution
    jmp $                                   ; Infinite trap loop


; ==============================================================================
; ATA PIO Disk Driver (32-bit Mode)
; ==============================================================================
ata_lba_read:
    pushad                                  ; Save all 32-bit general-purpose registers
    cld                                     ; Clear direction flag for string operations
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

    in al, dx                               ; Wait for controller state stabilization
    in al, dx
    in al, dx
    in al, dx

.wait_ready:
    in al, dx                               ; Read status byte from port 0x1F7
    test al, 0x80                           ; Check status bit 7 (BSY - Busy)
    jnz .wait_ready                         ; Loop while controller is busy
    test al, 0x21                           ; Check status bit 0 (ERR) or bit 5 (DF)
    jnz .read_done                          ; Skip reading on hardware fault
    test al, 0x08                           ; Check status bit 3 (DRQ - Data Request Ready)
    jz .wait_ready                          ; Loop while data is not ready
.read_done:

    mov ecx, 256                            ; Set count to 256 words (512 bytes per sector)
    mov dx, 0x1F0                           ; Port 0x1F0: Data Register
    rep insw                                ; Read words from port DX into [EDI] buffer

    pop edi                                 ; Restore destination memory address
    pop eax                                 ; Restore current LBA address
    pop ecx                                 ; Restore remaining sector count

    add edi, 512                            ; Increment destination pointer by 512 bytes
    inc eax                                 ; Increment LBA address to next sector
    dec ecx                                 ; Decrement remaining sector count
    jnz .read_loop                          ; Continue loop if sectors remain to be read

    popad                                   ; Restore all 32-bit general-purpose registers
    ret                                     ; Return from function

data_start_lba_32 dd 0                      ; Reserved 4-byte storage for Data Region base LBA sector
kernel_filename db KRNL32_FILE_MACRO        ; Target kernel filename injected via Makefile
kernel_entry    dd 0                        ; Reserved 4-byte storage for kernel entry point address