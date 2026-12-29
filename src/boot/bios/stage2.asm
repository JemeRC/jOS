; File: ./src/boot/bios/stage2.asm
; ==============================================================================
; jOS Stage 2 Bootloader (x86_64)
; Target:      x86 BIOS (16-bit Real Mode to 64-bit Long Mode)
; Description: Gathers system metadata, configures VBE, follows FAT32 cluster
;              chains to load ELF64 kernel, constructs Identity + HHDM +
;              Higher-Half page tables, transitions to Long Mode, and jumps.
; ==============================================================================

[org 0x7E00]                     ; Set assembly origin to 0x7E00 (where Stage 1 loaded Stage 2)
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
%define BPB_HIDDEN_SECTORS      0x7C1C ; Memory address containing hidden sectors count (4 bytes)
%define BPB_SECTORS_PER_FAT_32  0x7C24 ; Memory address containing FAT size in sectors (4 bytes)
%define BPB_ROOT_CLUSTER        0x7C2C ; Memory address containing root directory start cluster (4 bytes)

; 32-bit Buffer Addresses (clear of page tables 0x10000-0x17FFF and stack at 0x90000)
%define FAT_SECTOR_BUF          0x18000  ; 512-byte FAT32 sector cache (0x18000 - 0x181FF)
%define ROOT_DIR_BUF            0x20000  ; Root directory cluster buffer (up to 64 KB)
%define STAGING_LOAD_ADDR       0x800000 ; Physical RAM staging buffer (8 MB, clear of 2 MB kernel)
%define MAX_KERNEL_FILE_SIZE    0x400000 ; Maximum raw ELF64 file size (4 MB)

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

    ; 1. Validate BPB Geometry & Calculate FAT32 FAT / Data Region Start LBAs
    movzx eax, byte [BPB_SECTORS_PER_CLUSTER] ; Load sectors per cluster
    test eax, eax                             ; Must be non-zero
    jz .fs_error
    cmp eax, 128                              ; Cap cluster size at 64 KB (fits inside ROOT_DIR_BUF)
    ja .fs_error

    movzx ebx, byte [BPB_FAT_COUNT]           ; Load total number of FAT tables
    test ebx, ebx                             ; Must be non-zero
    jz .fs_error

    mov eax, dword [BPB_SECTORS_PER_FAT_32]   ; Load single FAT size in sectors
    test eax, eax                             ; Must be non-zero
    jz .fs_error

    movzx ecx, word [BPB_RESERVED_SECTORS]    ; Load reserved sectors count
    add ecx, dword [BPB_HIDDEN_SECTORS]       ; Add partition hidden sectors offset
    mov [fat_start_lba_32], ecx               ; Save starting LBA of primary FAT table

    mul ebx                                   ; Multiply FAT size by FAT count (result in EDX:EAX)
    add eax, [fat_start_lba_32]               ; Add FAT start LBA (Hidden + Reserved)
    mov [data_start_lba_32], eax              ; Save calculated Data Region start LBA

    ; 2. Traverse Root Directory Cluster Chain to Locate KRNL64.ELF
    mov eax, dword [BPB_ROOT_CLUSTER]         ; Load starting cluster of root directory
    and eax, 0x0FFFFFFF                       ; Mask upper 4 reserved bits per FAT32 spec
    cmp eax, 2                                ; Data clusters start at index 2
    jb .fs_error

    mov dword [root_budget], 1024
.root_cluster_loop:
    dec dword [root_budget]
    js .fs_error
    mov [current_cluster_32], eax             ; Save active root directory cluster index

    ; Convert cluster number to physical LBA
    sub eax, 2                                ; Subtract cluster 0 and 1 offset
    movzx ebx, byte [BPB_SECTORS_PER_CLUSTER] ; Load sectors per cluster
    mul ebx                                   ; Multiply cluster offset by sectors per cluster
    add eax, [data_start_lba_32]              ; Add Data Region base LBA

    ; Read active root directory cluster into ROOT_DIR_BUF
    movzx ecx, byte [BPB_SECTORS_PER_CLUSTER] ; Sector count = one full cluster
    mov edi, ROOT_DIR_BUF                     ; Destination buffer address
    call ata_lba_read                         ; Read directory cluster from disk
    jc .fs_error

    ; Scan all 32-byte directory entries in this cluster
    cld                                       ; Ensure forward string comparison direction
    mov edi, ROOT_DIR_BUF                     ; Point EDI to first entry in buffer
    mov esi, kernel_filename                  ; Point ESI to target 8.3 filename string
    movzx ecx, byte [BPB_SECTORS_PER_CLUSTER] ; Load sectors per cluster
    shl ecx, 4                                ; Multiply by 16 entries per 512-byte sector

.search_kernel:
    mov al, byte [edi]                        ; Inspect first byte of directory entry
    test al, al                               ; 0x00 marks end of directory entries
    jz .fs_error
    cmp al, 0xE5                              ; 0xE5 marks a deleted entry
    je .search_next
    mov al, byte [edi + 11]                   ; Read FAT32 attribute byte
    cmp al, 0x0F                              ; 0x0F marks a Long File Name (LFN) entry
    je .search_next
    test al, 0x18                             ; Skip volume labels (0x08) and subdirectories (0x10)
    jnz .search_next

    push ecx                                  ; Preserve entry loop counter
    push edi                                  ; Preserve current directory entry pointer
    push esi                                  ; Preserve target filename pointer

    mov ecx, 11                               ; Compare 11 bytes (8.3 filename format)
    repe cmpsb                                ; Compare [ESI] and [EDI]

    pop esi                                   ; Restore target filename pointer
    pop edi                                   ; Restore current directory entry pointer
    pop ecx                                   ; Restore entry loop counter
    je .kernel_found                          ; Exact filename match found

.search_next:
    add edi, 32                               ; Advance to next 32-byte FAT directory entry
    loop .search_kernel                       ; Repeat for remaining entries in current cluster

    ; Advance to next cluster in root directory FAT32 chain
    mov eax, [current_cluster_32]             ; Reload active directory cluster
    call fat32_next_cluster                   ; Look up next cluster in FAT (CF=1 on EOC)
    jc .fs_error                              ; Reached end of root directory without finding kernel
    jmp .root_cluster_loop                    ; Scan next root directory cluster

.kernel_found:
    ; 3. Extract Starting Cluster & File Size of KRNL64.ELF
    movzx eax, word [edi + 0x14]              ; Read high 16 bits of starting cluster
    shl eax, 16                               ; Shift into upper word of EAX
    mov ax, word [edi + 0x1A]                 ; Read low 16 bits of starting cluster
    and eax, 0x0FFFFFFF                       ; Mask reserved upper 4 bits
    cmp eax, 2                                ; Validate starting cluster >= 2
    jb .fs_error

    mov edx, dword [edi + 0x1C]               ; Read exact file size in bytes (offset 0x1C)
    test edx, edx                             ; Reject empty kernel file
    jz .fs_error
    cmp edx, MAX_KERNEL_FILE_SIZE             ; Guard staging buffer against overflow (4 MB max)
    ja .fs_error
    mov [kernel_file_size_32], edx            ; Save total file size for ELF64 validation
    mov [kernel_remaining_32], edx            ; Initialize remaining byte counter

    ; 4. Follow FAT32 Cluster Chain to Load Entire ELF64 File into STAGING_LOAD_ADDR
    mov [current_cluster_32], eax             ; Save first file cluster
    mov edi, STAGING_LOAD_ADDR                ; Point destination to 8 MB staging buffer
    movzx esi, byte [BPB_SECTORS_PER_CLUSTER] ; Load sectors per cluster
    shl esi, 9                                ; Convert to bytes per cluster (sectors * 512)

.load_kernel_loop:
    mov eax, [current_cluster_32]             ; Load active file cluster
    sub eax, 2                                ; Subtract cluster 0 and 1 offset
    movzx ebx, byte [BPB_SECTORS_PER_CLUSTER] ; Load sectors per cluster
    mul ebx                                   ; Compute cluster sector offset (clobbers EDX:EAX)
    add eax, [data_start_lba_32]              ; Add Data Region base LBA

    ; Calculate sectors to read from this cluster: min(ceil(remaining / 512), sectors_per_cluster)
    mov ecx, [kernel_remaining_32]            ; Load remaining unread bytes
    add ecx, 511                              ; Round up to whole 512-byte sectors
    shr ecx, 9                                ; Divide by 512
    movzx ebx, byte [BPB_SECTORS_PER_CLUSTER] ; Load cluster size in sectors
    cmp ecx, ebx                              ; Clamp sector count to one cluster
    jbe .read_kernel_chunk
    mov ecx, ebx

.read_kernel_chunk:
    call ata_lba_read                         ; Stream ECX sectors from LBA EAX into [EDI]
    jc .fs_error

    add edi, esi                              ; Advance destination pointer by bytes per cluster
    mov edx, [kernel_remaining_32]            ; Reload remaining bytes
    cmp edx, esi                              ; Check if final cluster has been read
    jbe .kernel_loaded                        ; Entire kernel file loaded into staging buffer
    sub edx, esi                              ; Subtract full cluster size from remaining bytes
    mov [kernel_remaining_32], edx            ; Save updated remaining byte count

    mov eax, [current_cluster_32]             ; Reload active file cluster
    call fat32_next_cluster                   ; Follow FAT32 chain to next cluster
    jc .fs_error                              ; Unexpected EOC before reaching file_size bytes
    mov [current_cluster_32], eax             ; Save next cluster index
    jmp .load_kernel_loop                     ; Continue loading next cluster

.kernel_loaded:
    ; 5. Verify CPU Hardware Capability for 64-bit Long Mode Support
    call check_cpu_support                    ; Execute CPUID validation subroutines

    ; 6. Construct 64-bit Page Tables (Identity 4GB + HHDM 4GB + Higher-Half Kernel)
    ; Allocated at 0x10000-0x17FFF (32 KB = 8192 dwords), clear of BootInfo at 0x5000
    mov edi, 0x10000                          ; Set destination address for PML4 at 0x10000
    mov cr3, edi                              ; Write PML4 physical base address into Control Register 3 (CR3)
    xor eax, eax                              ; Clear EAX to 0 for memory clearing loop
    mov ecx, 8192                             ; Clear 8192 dwords (32 KB: 0x10000-0x17FFF)
    rep stosd                                 ; Zero out memory allocated for all page table levels

    ; Configure PML4 entries:
    ;   PML4[0]   -> PDPT_LOW  (0x11000): Identity map 0x0000000000000000 + 0..4GB
    ;   PML4[256] -> PDPT_HHDM (0x17000): Direct map   0xFFFF800000000000 + 0..4GB
    ;   PML4[511] -> PDPT_HH   (0x16000): Kernel map   0xFFFFFFFF80000000 + 0..1GB
    mov dword [0x10000 + 0 * 8],   0x11003    ; Present + Writable
    mov dword [0x10000 + 256 * 8], 0x17003    ; Present + Writable (HHDM base)
    mov dword [0x10000 + 511 * 8], 0x16003    ; Present + Writable (Kernel higher-half)

    ; Configure lower PDPT entries to identity map the full 4GB physical memory space
    mov dword [0x11000 + 0 * 8], 0x12003      ; PDPT_LOW[0] -> PD0 at 0x12000 (0GB - 1GB)
    mov dword [0x11000 + 1 * 8], 0x13003      ; PDPT_LOW[1] -> PD1 at 0x13000 (1GB - 2GB)
    mov dword [0x11000 + 2 * 8], 0x14003      ; PDPT_LOW[2] -> PD2 at 0x14000 (2GB - 3GB)
    mov dword [0x11000 + 3 * 8], 0x15003      ; PDPT_LOW[3] -> PD3 at 0x15000 (3GB - 4GB, includes VBE VRAM)

    ; Configure HHDM PDPT entries sharing the same 4GB Page Directories (PD0-PD3)
    mov dword [0x17000 + 0 * 8], 0x12003      ; PDPT_HHDM[0] -> PD0 (HHDM + 0GB - 1GB)
    mov dword [0x17000 + 1 * 8], 0x13003      ; PDPT_HHDM[1] -> PD1 (HHDM + 1GB - 2GB)
    mov dword [0x17000 + 2 * 8], 0x14003      ; PDPT_HHDM[2] -> PD2 (HHDM + 2GB - 3GB)
    mov dword [0x17000 + 3 * 8], 0x15003      ; PDPT_HHDM[3] -> PD3 (HHDM + 3GB - 4GB)

    ; Configure higher-half kernel PDPT without creating alias entries
    mov dword [0x16000 + 510 * 8], 0x12003    ; PDPT_HH[510] (0xFFFFFFFF80000000) -> PD0 (0 - 1GB)

    ; Populate 4 Page Directory tables with 2MB huge page entries
    mov edi, 0x12000                          ; Point EDI to first Page Directory table base at 0x12000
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
; Hardware Capability Checks, RSDP Checksum, FAT32 Chain & ATA Driver (32-bit)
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

; Looks up the next cluster in the FAT32 allocation table using a 1-sector cache.
; Input:  EAX = current cluster index (2..0x0FFFFFF6)
; Output: EAX = next cluster index (masked to 28 bits), CF=0 if valid, CF=1 on EOC/invalid
fat32_next_cluster:
    push ebx                                  ; Preserve EBX
    push ecx                                  ; Preserve ECX
    push edx                                  ; Preserve EDX
    push edi                                  ; Preserve EDI

    shl eax, 2                                ; Byte offset inside FAT table (cluster * 4)
    mov edx, eax                              ; Copy offset to EDX
    and edx, 0x1FF                            ; Byte offset inside 512-byte FAT sector (0..508)
    shr eax, 9                                ; Sector offset inside FAT table (offset / 512)
    add eax, [fat_start_lba_32]               ; Compute absolute LBA of FAT sector

    cmp eax, [cached_fat_lba_32]              ; Check if target FAT sector is already cached
    je .fat_cache_hit                         ; Skip disk read if cache matches

    mov ecx, 1                                ; Read exactly 1 sector (512 bytes)
    mov edi, FAT_SECTOR_BUF                   ; Destination cache buffer address
    call ata_lba_read                         ; Load FAT sector from disk (preserves EAX)
    jc .fat_done
    mov [cached_fat_lba_32], eax              ; Update cached FAT sector LBA

.fat_cache_hit:
    mov eax, dword [FAT_SECTOR_BUF + edx]     ; Read 32-bit FAT32 entry
    and eax, 0x0FFFFFFF                       ; Mask reserved upper 4 bits

    cmp eax, 2                                ; Cluster indices 0 and 1 are invalid in a chain
    jb .fat_eoc                               ; Stop traversal
    cmp eax, 0x0FFFFFF7                       ; 0x0FFFFFF7 = bad cluster, >= 0x0FFFFFF8 = EOC
    jae .fat_eoc                              ; Signal end-of-chain / stop

    clc                                       ; Valid next cluster in EAX (CF = 0)
    jmp .fat_done

.fat_eoc:
    stc                                       ; Signal end-of-chain / invalid link (CF = 1)

.fat_done:
    pop edi                                   ; Restore EDI (preserves CF)
    pop edx                                   ; Restore EDX (preserves CF)
    pop ecx                                   ; Restore ECX (preserves CF)
    pop ebx                                   ; Restore EBX (preserves CF)
    ret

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

ata_lba_read:
    pushad                                    ; Save all 32-bit general-purpose registers
    cld                                       ; Clear direction flag for string operations
.read_loop:
    push ecx                                  ; Save remaining sector count
    push eax                                  ; Save current LBA address
    push edi                                  ; Save destination memory address

    mov ebx, eax                              ; Copy LBA address to EBX
    cmp eax, 0x0FFFFFFF                       ; ATA LBA28
    ja .read_error
    shr eax, 24                               ; Extract top 4 bits of LBA (bits 24-27)
    or al, 0xE0                               ; Set LBA mode bit and master drive flag
    mov dx, 0x1F6                             ; Port 0x1F6: Drive / Head Register
    out dx, al                                ; Send drive selection and top LBA bits

    mov al, 1                                 ; Set read count to 1 sector per loop iteration
    mov dx, 0x1F2                             ; Port 0x1F2: Sector Count Register
    out dx, al                                ; Send sector count to port

    mov eax, ebx                              ; Restore original LBA address from EBX
    mov dx, 0x1F3                             ; Port 0x1F3: LBA Low Register (bits 0-7)
    out dx, al                                ; Send low byte of LBA

    shr eax, 8                                ; Shift LBA right by 8 bits
    mov dx, 0x1F4                             ; Port 0x1F4: LBA Mid Register (bits 8-15)
    out dx, al                                ; Send middle byte of LBA

    shr eax, 8                                ; Shift LBA right by 8 bits
    mov dx, 0x1F5                             ; Port 0x1F5: LBA High Register (bits 16-23)
    out dx, al                                ; Send high byte of LBA

    mov dx, 0x1F7                             ; Port 0x1F7: Command Register
    mov al, 0x20                              ; Command 0x20: Read Sectors with retry
    out dx, al                                ; Issue read command to disk controller

    in al, dx                                 ; Wait for controller state stabilization
    in al, dx
    in al, dx
    in al, dx

    mov ebp, 1000000
.wait_ready:
    in al, dx
    test al, 0x80                             ; Ignore other bits while BSY
    jnz .retry
    test al, 0x21                             ; ERR or device fault
    jnz .read_error
    test al, 0x08                             ; DRQ
    jnz .transfer
.retry:
    dec ebp
    jnz .wait_ready
    jmp .read_error

.transfer:
    mov ecx, 256                              ; Set count to 256 words (512 bytes per sector)
    mov dx, 0x1F0                             ; Port 0x1F0: Data Register
    rep insw                                  ; Read words from port DX into [EDI] buffer

    pop edi                                   ; Restore destination memory address
    pop eax                                   ; Restore current LBA address
    pop ecx                                   ; Restore remaining sector count

    add edi, 512                              ; Increment destination pointer by 512 bytes
    inc eax                                   ; Increment LBA address to next sector
    dec ecx                                   ; Decrement remaining sector count
    jnz .read_loop                            ; Continue loop if sectors remain to be read

    popad
    clc
    ret

.read_error:
    ; Report the failed sector via COM1 even after VBE graphics mode starts.
    mov esi, ata_message
.message:
    lodsb
    test al, al
    jz .sector
    call .putc
    jmp .message
.sector:
    mov ecx, 8
.digit:
    rol ebx, 4
    mov eax, ebx
    and eax, 15
    mov al, [hex_digits + eax]
    call .putc
    loop .digit
    mov al, 13
    call .putc
    mov al, 10
    call .putc
    pop edi
    pop eax
    pop ecx
    popad
    stc
    ret

.putc:
    mov ah, al
    mov dx, 0x3FD
    mov ebp, 10000
.tx_wait:
    in al, dx
    test al, 0x20
    jnz .send
    dec ebp
    jnz .tx_wait
    ret
.send:
    mov dx, 0x3F8
    mov al, ah
    out dx, al
    ret

ata_message         db 'jOS stage 2: ATA read failed at LBA 0x', 0
hex_digits          db '0123456789ABCDEF'
root_budget         dd 0
fat_start_lba_32    dd 0                      ; Primary FAT starting LBA (Hidden + Reserved)
data_start_lba_32   dd 0                      ; Data Region starting LBA
cached_fat_lba_32   dd 0xFFFFFFFF             ; Currently cached FAT sector LBA (invalid sentinel)
current_cluster_32  dd 0                      ; Active cluster index during FAT32 chain traversal
kernel_file_size_32 dd 0                      ; Exact KRNL64.ELF size in bytes from directory entry
kernel_remaining_32 dd 0                      ; Remaining bytes to load from kernel cluster chain
kernel_filename     db KRNL64_FILE_MACRO      ; Target kernel filename injected via Makefile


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
    mov rsp, 0x90000                          ; Initialize temporary 16-byte aligned stack at 576KB mark

    ; 12. Validate ELF64 Header (matches src/include/elf.h constants)
    mov rbx, STAGING_LOAD_ADDR                ; Load staging buffer base address into RBX
    mov r15d, dword [rel kernel_file_size_32] ; Zero-extend loaded file size into 64-bit R15
    cmp r15, 64                               ; Ensure buffer covers sizeof(Elf64_Ehdr) (64 bytes)
    jb .elf_error
    cmp dword [rbx], 0x464C457F               ; Check 4-byte ELF magic identifier (\x7F 'E' 'L' 'F')
    jne .elf_error                            ; Halt if staging buffer does not contain an ELF binary
    cmp byte [rbx + 4], 2                     ; Check e_ident[EI_CLASS] == ELFCLASS64 (2)
    jne .elf_error                            ; Halt if binary is not 64-bit
    cmp byte [rbx + 5], 1                     ; Check e_ident[EI_DATA] == ELFDATA2LSB (1)
    jne .elf_error                            ; Halt if binary is not little-endian
    cmp byte [rbx + 6], 1                     ; Check e_ident[EI_VERSION] == EV_CURRENT (1)
    jne .elf_error                            ; Halt if ELF header version is unexpected
    cmp word [rbx + 0x10], 2                  ; Check e_type == ET_EXEC (2)
    jne .elf_error                            ; Halt if binary is not an executable ELF
    cmp word [rbx + 0x12], 62                 ; Check e_machine == EM_X86_64 (62)
    jne .elf_error                            ; Halt if binary targets a different CPU architecture

    ; 13. Extract Entry Point Address & Validate Program Header Table Metadata
    mov r12, qword [rbx + 0x18]               ; Save kernel execution entry point (e_entry) into R12
    mov r13, qword [rbx + 0x20]               ; Read Program Header Table file offset (e_phoff)
    cmp r13, r15                              ; Ensure e_phoff lies inside loaded file
    ja .elf_error
    movzx rcx, word [rbx + 0x38]              ; Load total number of Program Headers (e_phnum) into RCX
    test rcx, rcx                             ; Verify at least one Program Header is present
    jz .elf_error
    movzx r10, word [rbx + 0x36]              ; Load Program Header entry size (e_phentsize) into R10
    cmp r10, 56                               ; Verify entry size >= sizeof(Elf64_Phdr) (56 bytes)
    jb .elf_error
    mov rax, rcx                              ; Compute e_phnum * e_phentsize with overflow check
    mul r10
    test rdx, rdx                             ; Reject 64-bit overflow
    jnz .elf_error
    mov rdx, r15                              ; Compute remaining bytes after e_phoff
    sub rdx, r13
    cmp rax, rdx                              ; Ensure Program Header Table fits inside file buffer
    ja .elf_error

    lea rsi, [rbx + r13]                      ; Point RSI to first Program Header entry
    mov r14, -1                               ; Track lowest page-aligned physical PT_LOAD base in R14

    ; 14. Parse ELF64 Program Headers and Relocate PT_LOAD Segments
.parse_ph_loop:
    cmp dword [rsi], 1                        ; Check if program header type is PT_LOAD (1)
    jne .next_ph                              ; Skip non-loadable segments

    cmp qword [rsi + 0x28], 0                 ; Check if p_memsz (offset 0x28) is zero
    je .next_ph                               ; Skip empty loadable segments

    mov rax, qword [rsi + 0x20]               ; Load p_filesz (offset 0x20) into RAX
    cmp rax, qword [rsi + 0x28]               ; Verify p_filesz <= p_memsz
    ja .elf_error                             ; Halt on corrupted segment dimensions

    mov rdx, qword [rsi + 0x08]               ; Load p_offset (offset 0x08) into RDX
    cmp rdx, r15                              ; Verify p_offset <= file_size
    ja .elf_error
    mov r8, r15                               ; Compute file_size - p_offset
    sub r8, rdx
    cmp rax, r8                               ; Verify p_filesz <= file_size - p_offset
    ja .elf_error

    ; Determine target physical loading address (p_paddr with fallback to p_vaddr)
    mov rdi, qword [rsi + 0x18]               ; Read physical target load address (p_paddr at offset 0x18)
    test rdi, rdi                             ; Check if explicit physical address was provided
    jnz .has_paddr                            ; Jump if p_paddr is non-zero
    mov rdi, qword [rsi + 0x10]               ; Fallback to virtual load address (p_vaddr at offset 0x10)
.has_paddr:

    ; Translate higher-half virtual addresses to physical RAM addresses
    mov rax, 0xFFFFFFFF80000000               ; Load kernel-text higher-half base offset (-2 GB)
    cmp rdi, rax                              ; Check if address is >= 0xFFFFFFFF80000000
    jae .sub_hh_offset                        ; Subtract -2 GB higher-half offset if matched
    mov rax, HHDM_OFFSET                      ; Load direct-map higher-half base offset
    cmp rdi, rax                              ; Check if address is >= 0xFFFF800000000000
    jb .is_phys                               ; Already a low physical address; skip translation
.sub_hh_offset:
    sub rdi, rax                              ; Translate virtual address to physical RAM address
.is_phys:

    ; Track lowest page-aligned physical base for BootInfo.KernelPhysicalBase
    mov rax, rdi                              ; Copy destination physical address
    and rax, -4096                            ; Align down to 4 KB page boundary
    cmp rax, r14                              ; Unsigned compare against current minimum
    jae .not_lowest_seg
    mov r14, rax                              ; Record new lowest physical kernel address
.not_lowest_seg:

    add rdx, rbx                              ; Compute source pointer inside staging buffer

    push rcx                                  ; Preserve outer Program Header loop counter
    push rsi                                  ; Preserve current Program Header pointer

    mov rcx, qword [rsi + 0x20]               ; Load segment file byte count (p_filesz at offset 0x20)
    mov rsi, rdx                              ; Set RSI source pointer to segment data in staging buffer
    cld                                       ; Ensure forward copying direction
    rep movsb                                 ; Copy segment bytes from staging buffer to destination RAM

    ; Zero-out uninitialized segment data (BSS section)
    pop rsi                                   ; Restore current Program Header pointer
    mov rcx, qword [rsi + 0x28]               ; Load segment memory size (p_memsz at offset 0x28)
    sub rcx, qword [rsi + 0x20]               ; Compute BSS byte size (p_memsz - p_filesz)
    jbe .no_bss                               ; Skip zeroing if p_memsz <= p_filesz

    xor al, al                                ; Clear AL to 0 (fill byte)
    rep stosb                                 ; Zero-fill remaining BSS space right after copied data

.no_bss:
    pop rcx                                   ; Restore outer Program Header loop counter

.next_ph:
    add rsi, r10                              ; Advance RSI pointer by e_phentsize bytes
    dec rcx                                   ; Decrement remaining Program Header counter
    jnz .parse_ph_loop                        ; Repeat for remaining Program Headers

    cmp r14, -1                               ; Ensure at least one PT_LOAD segment was loaded
    je .elf_error

    ; 15. Populate Higher-Half BootInfo Fields
    mov rax, HHDM_OFFSET                      ; Higher-Half Direct Map offset (0xFFFF800000000000)
    mov qword [BOOTINFO_ADDR + 112], rax      ; Set BootInfo.HhdmOffset (offset 112)
    mov qword [BOOTINFO_ADDR + 120], r14      ; Set BootInfo.KernelPhysicalBase (offset 120)

    ; 16. Switch Stack & BootInfo Pointer to HHDM and Call Kernel (RSP % 16 == 8 on entry)
    mov rsp, HHDM_OFFSET + 0x90000            ; Move 16-byte aligned stack into HHDM
    mov rdi, HHDM_OFFSET + BOOTINFO_ADDR      ; Pass HHDM virtual BootInfo pointer as 1st argument in RDI
    call r12                                  ; Push 8-byte return address and enter higher-half kernel

.kernel_returned:
    cli                                       ; Disable interrupts if kernel unexpectedly returns
    hlt                                       ; Halt processor execution
    jmp .kernel_returned                      ; Infinite fallback trap loop

.elf_error:
    cli                                       ; Disable interrupts on ELF validation failure
    hlt                                       ; Halt processor execution
    jmp $                                     ; Infinite trap loop
