; File: ./src/boot/bios/stage2_x86_64.asm
; ==============================================================================
; jOS Stage 2 Bootloader (x86_64)
; Target:      x86 BIOS (16-bit Real Mode to 64-bit Long Mode)
; Description: Gathers system metadata, configures VBE, constructs 64-bit page
;              tables, transitions to Long Mode, parses ELF64 kernel, and jumps.
; ==============================================================================

[org 0x7E00]                     ; Set assembly origin to 0x7E00 (where Stage 1 loaded Stage 2)
BITS 16                          ; Instruct NASM to generate 16-bit real mode instructions

; BootInfo Address 
BOOTINFO_ADDR       equ 0x5000   ; BootInfo Structure Location
MEMORY_MAP_ADDR     equ 0x5100   ; MemoryDescriptor Array
VBE_MODE_INFO_ADDR  equ 0x5200   ; Temporary buffer for VESA Mode Info Block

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
    mov di, BOOTINFO_ADDR        ; Set EDI destination pointer to BootInfo memory block at 0x5000
    mov cx, 50                   ; Load loop counter with 50 words (100 bytes to clear)
    xor ax, ax                   ; Zero out AX register (fill pattern)
    rep stosw                    ; Fill 100 bytes of BootInfo memory space with zeros

    mov dword [BOOTINFO_ADDR], 1 ; Set BootInfo.Version = 1

    ; ==========================================================================
    ; 1.2 GATHER MEMORY MAP (BIOS INT 15h, EAX=0xE820)
    ; ==========================================================================
    mov di, MEMORY_MAP_ADDR      ; Point DI to memory descriptor array buffer at 0x5100
    xor ebx, ebx                 ; Clear EBX to request the first memory region from BIOS
    mov edx, 0x534D4150          ; Load 'SMAP' magic signature into EDX required by BIOS
    mov dword [BOOTINFO_ADDR + 48], 0 ; Initialize BootInfo.MemoryMapEntries counter to 0

.e820_loop:
    mov eax, 0xE820              ; Reload BIOS function code 0xE820 before each call
    mov ecx, 24                  ; Request maximum descriptor entry size of 24 bytes
    int 0x15                     ; Call BIOS interrupt 15h to query system memory map entry
    jc .e820_done                ; If Carry Flag is set, end of list or error occurred
    test ebx, ebx                ; Test continuation register EBX for 0
    jz .e820_done                ; If EBX is 0, BIOS indicates no further entries remain

    mov eax, dword [di + 16]     ; Read region type from entry offset 16 into EAX
    dec eax                      ; Convert 1-based region type to 0-based index format
    mov dword [di + 16], eax     ; Store updated region type back to descriptor entry

    mov eax, dword [di + 8]      ; Read lower 32 bits of region byte length into EAX
    mov edx, dword [di + 12]     ; Read upper 32 bits of region byte length into EDX
    shrd eax, edx, 12            ; Shift 64-bit value right by 12 bits (converts bytes to 4KB page count)
    shr edx, 12                  ; Shift upper 32 bits right by 12 bits to finish 64-bit conversion
    mov dword [di + 8], eax      ; Save lower 32 bits of converted page length back to descriptor
    mov dword [di + 12], edx     ; Save upper 32 bits of converted page length back to descriptor

    inc dword [BOOTINFO_ADDR + 48] ; Increment enumerated memory region count in BootInfo
    add di, 24                   ; Advance destination pointer to next 24-byte descriptor slot
    jmp .e820_loop               ; Loop to request next memory map region entry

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
    in al, 0x92                  ; Read current control byte from system port 0x92 into AL
    or al, 2                     ; Set bit 1 (A20 gate enable bit) while preserving other bits
    out 0x92, al                 ; Write updated control byte back to port 0x92 to unlock RAM above 1MB              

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
%define BPB_SECTORS_PER_FAT_32  0x7C24 ; Memory address containing FAT size in sectors (4 bytes)
%define BPB_ROOT_CLUSTER        0x7C2C ; Memory address containing root directory start cluster (4 bytes)

%define STAGING_LOAD_ADDR       0x100000 ; Physical RAM address to load 64-bit Kernel (1MB boundary)

init_pm32:
    mov ax, DATA_SEG_32          ; Load 32-bit data segment selector offset (0x10) into AX
    mov ds, ax                   ; Update Data Segment (DS) register with 32-bit data selector
    mov es, ax                   ; Update Extra Segment (ES) register with 32-bit data selector
    mov fs, ax                   ; Update FS segment register with 32-bit data selector
    mov gs, ax                   ; Update GS segment register with 32-bit data selector
    mov ss, ax                   ; Update Stack Segment (SS) register with 32-bit data selector
    mov esp, 0x90000             ; Set 32-bit Stack Pointer (ESP) safely at 576KB memory mark           

    ; 1. Calculate FAT32 Data Region Start LBA
    mov eax, dword [BPB_SECTORS_PER_FAT_32] ; Load size of single FAT table in sectors into EAX
    movzx ebx, byte [BPB_FAT_COUNT]         ; Load total number of FAT tables with zero extension into EBX
    mul ebx                                 ; Multiply FAT size by FAT count (Result stored in EDX:EAX)
    movzx ebx, word [BPB_RESERVED_SECTORS] ; Load reserved sector count with zero extension into EBX
    add eax, ebx                            ; Add reserved sectors to total FAT sectors
    mov [data_start_lba_32], eax            ; Save calculated Data Region start LBA to variable       

    ; 2. Calculate Root Directory LBA Address
    mov eax, dword [BPB_ROOT_CLUSTER]       ; Load starting cluster number of root directory into EAX
    sub eax, 2                              ; Subtract cluster 0 and 1 offset (FAT clusters start at 2)
    movzx ebx, byte [BPB_SECTORS_PER_CLUSTER] ; Load sectors per cluster count into EBX
    mul ebx                                 ; Multiply cluster index by sectors per cluster
    add eax, [data_start_lba_32]            ; Add Data Region base LBA to get Root Directory LBA         

    ; 3. Load Root Directory into temporary memory buffer (0x80000)
    movzx ecx, byte [BPB_SECTORS_PER_CLUSTER] ; Set sector count to read one full cluster
    mov edi, 0x80000                        ; Set EDI destination address buffer to 0x80000 (512KB mark)
    call ata_lba_read                       ; Invoke 32-bit ATA PIO driver to read root directory sectors
                  

    ; 4. Search for KRNL64 file entry in loaded Root Directory
    mov edi, 0x80000                        ; Point EDI to start of loaded root directory buffer
    mov esi, kernel_filename                ; Point ESI to target filename string constant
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
    ; 5. Extract starting cluster number for KRNL64 from FAT entry
    movzx eax, word [edi + 0x14]            ; Read high 16 bits of cluster index from directory entry offset 0x14
    shl eax, 16                             ; Shift high 16 bits into upper word position of EAX
    mov ax, word [edi + 0x1A]               ; Read low 16 bits of cluster index from directory entry offset 0x1A

    ; 6. Convert file starting cluster number to physical LBA sector address
    sub eax, 2                              ; Subtract 2-cluster offset for FAT cluster index alignment
    movzx ebx, byte [BPB_SECTORS_PER_CLUSTER] ; Load sectors per cluster into EBX
    mul ebx                                 ; Multiply cluster offset by sectors per cluster
    add eax, [data_start_lba_32]            ; Add base Data Region LBA address          

    ; 7. Read raw ELF64 file into staging memory buffer (0x100000)
    mov ecx, 2048                           ; Set sector read count to load kernel image file
    mov edi, STAGING_LOAD_ADDR              ; Point destination address to 1MB staging RAM buffer
    call ata_lba_read                       ; Invoke disk driver to stream kernel sectors into RAM

    ; 8. Verify CPU hardware capability for 64-bit Long Mode support
    call check_cpu_support                  ; Execute CPUID validation subroutines

    ; 9. Construct 64-bit Page Tables (Identity Mapping 4GB + Higher Half 1GB)
    ; Allocate page tables at 0x10000 to avoid overwriting BootInfo at 0x5000
    mov edi, 0x10000                        ; Set destination address for Page Map Level 4 (PML4) at 0x10000
    mov cr3, edi                            ; Write PML4 physical base address into Control Register 3 (CR3)
    xor eax, eax                            ; Clear EAX to 0 for memory clearing loop             
    mov ecx, 6144                           ; Clear 6144 dwords (clears 24KB space: 0x10000-0x15FFF)
    rep stosd                               ; Zero out memory allocated for page tables

    ; Configure PML4 entries for Identity (Lower) and Higher-Half mapping
    mov dword [0x10000], 0x11003            ; Map PML4[0] to Page Directory Pointer Table at 0x11003 (Present+Writable)
    mov dword [0x10000 + 511 * 8], 0x11003  ; Map PML4[511] (Higher-Half) to PDPT at 0x11003

    ; Configure PDPT entries to identity map the full 4GB physical memory space
    mov dword [0x11000 + 0 * 8], 0x12003    ; PDPT[0] points to Page Directory 0 at 0x12000 (0GB - 1GB range)
    mov dword [0x11000 + 1 * 8], 0x13003    ; PDPT[1] points to Page Directory 1 at 0x13000 (1GB - 2GB range)
    mov dword [0x11000 + 2 * 8], 0x14003    ; PDPT[2] points to Page Directory 2 at 0x14000 (2GB - 3GB range)
    mov dword [0x11000 + 3 * 8], 0x15003    ; PDPT[3] points to Page Directory 3 at 0x15000 (3GB - 4GB, includes VBE VRAM)

    mov dword [0x11000 + 510 * 8], 0x12003  ; Map Higher Half PDPT[510] (0xFFFFFFFF80000000) to PD0 at 0x12000

    ; Populate 4 Page Directory tables with 2MB huge page entries
    mov edi, 0x12000                        ; Point EDI to first Page Directory table base at 0x12000
    mov eax, 0x00000083                     ; Entry template: Base physical address 0x0, Present(1) + Write(2) + HugePage(0x80)
    mov ecx, 2048                           ; Loop count: 2048 entries * 2MB = 4GB total memory mapped
.map_pd_loop:
    mov dword [edi], eax                    ; Write lower 32-bit page descriptor entry
    mov dword [edi + 4], 0                  ; Write upper 32-bit page descriptor entry
    add eax, 0x200000                       ; Advance physical memory base address target by 2MB
    add edi, 8                              ; Move destination pointer to next page entry slot
    loop .map_pd_loop                       ; Repeat until entire 4GB space is mapped into 2MB huge pages

    ; 10. Enable Physical Address Extension (PAE)
    mov eax, cr4                            ; Read Control Register 4 (CR4) into EAX
    or eax, 1 << 5                          ; Set bit 5 (PAE flag) to enable physical address extension
    mov cr4, eax                            ; Write updated CR4 back to CPU                         

    ; 11. Enable Long Mode in EFER MSR
    mov ecx, 0xC0000080                     ; Load EFER Model Specific Register (MSR) address into ECX
    rdmsr                                   ; Read EFER MSR content into EDX:EAX
    or eax, 1 << 8                          ; Set bit 8 (LME - Long Mode Enable flag)
    wrmsr                                   ; Write updated EFER MSR value back to CPU hardware                               

    ; 12. Enable Paging
    mov eax, cr0                            ; Read Control Register 0 (CR0) into EAX
    or eax, 1 << 31                         ; Set bit 31 (PG - Paging enable flag)
    mov cr0, eax                            ; Write updated CR0 back. CPU activates internal paging mechanism                         

    ; 13. Load 64-bit GDT
    lgdt [gdt64_descriptor]                 ; Load GDTR register with pointer to 64-bit GDT descriptor

    ; 14. Jump into 64-bit Long Mode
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
    dec ecx                                 ; Decrement remaining sector count
    jnz .read_loop                          ; Continue loop if sectors remain to be read                 

    popad                                   ; Restore all 32-bit general-purpose registers
    ret                                     ; Return from function                                 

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

    ; 15. Verify ELF Magic (\x7F 'E' 'L' 'F')
    mov rbx, STAGING_LOAD_ADDR              ; Load address where raw ELF64 kernel was buffered into RBX
    cmp dword [rbx], 0x464C457F             ; Check for 4-byte ELF magic identifier (0x7F 'E' 'L' 'F')
    jne .elf_error                          ; Halt execution if staging buffer does not contain valid ELF

    ; 16. Extract Entry Point Address (e_entry at offset 0x18)
    mov r12, qword [rbx + 0x18]             ; Save kernel execution entry point virtual address into R12

    ; 17. Parse ELF64 Program Headers
    mov rsi, qword [rbx + 0x20]             ; Read Program Header Table offset (e_phoff at offset 0x20)
    add rsi, rbx                            ; Add staging base address to calculate physical memory pointer
    movzx rcx, word [rbx + 0x38]            ; Load total number of Program Headers (e_phnum) into RCX
    movzx r13, word [rbx + 0x36]            ; Load size of each Program Header entry (e_phentsize) into R13

.parse_ph_loop:
    cmp dword [rsi], 1                      ; Check if program header type is PT_LOAD (Type 1)
    jne .next_ph                            ; Skip current segment if not a loadable memory segment

    ; Determine target physical loading address (p_paddr vs p_vaddr)
    mov rdi, qword [rsi + 0x18]             ; Read physical target load address (p_paddr at offset 0x18)
    test rdi, rdi                           ; Verify if physical target load address is explicitly provided
    jnz .has_paddr                          ; Jump if physical load address is non-zero
    mov rdi, qword [rsi + 0x10]             ; Fallback to virtual load address (p_vaddr at offset 0x10) if p_paddr is 0
.has_paddr:

    ; Convert Higher Half virtual address to real physical RAM address
    mov rax, 0xFFFFFFFF80000000             ; Load Higher Half kernel base address offset mask into RAX
    cmp rdi, rax                            ; Check if target destination lies in Higher Half address space
    jb .is_phys                             ; If address is below mask, it is already a low physical address
    sub rdi, rax                            ; Subtract offset (e.g., 0xFFFFFFFF80200000 -> 0x00200000 physical)
.is_phys:

    mov rdx, qword [rsi + 0x08]             ; Load segment file offset (p_offset at offset 0x08) into RDX
    add rdx, rbx                            ; Add staging base address to get source memory address

    push rcx                                ; Preserve outer Program Header loop counter
    push rsi                                ; Preserve current Program Header memory pointer

    mov rcx, qword [rsi + 0x20]             ; Load segment file byte count (p_filesz at offset 0x20) into RCX
    mov rsi, rdx                            ; Set RSI source pointer to segment data in staging buffer
    cld                                     ; Ensure forward copying direction
    rep movsb                               ; Copy segment raw bytes from staging buffer to physical destination RAM

    ; Zero-out uninitialized segment data (BSS section)
    pop rsi                                 ; Restore current Program Header memory pointer
    mov rcx, qword [rsi + 0x28]             ; Load segment memory size (p_memsz at offset 0x28) into RCX
    sub rcx, qword [rsi + 0x20]             ; Compute BSS byte size (p_memsz minus p_filesz)
    jbe .no_bss                             ; If memory size <= file size, no BSS clearing is required

    xor al, al                              ; Clear AL to 0 (fill value)
    rep stosb                               ; Fill remaining BSS memory section with zero bytes

.no_bss:
    pop rcx                                 ; Restore outer Program Header loop counter

.next_ph:
    add rsi, r13                            ; Advance RSI pointer to next Program Header descriptor
    loop .parse_ph_loop                     ; Decrement RCX and repeat for remaining Program Headers

    ; 18. Pass BootInfo pointer & Jump to Kernel Entry Point
    mov rdi, BOOTINFO_ADDR                  ; Pass BootInfo physical address as 1st argument (RDI per System V ABI)
    jmp r12                                 ; Transfer execution control to 64-bit Kernel entry point

.elf_error:
    cli                                     ; Disable interrupts on ELF validation failure
    hlt                                     ; Halt processor execution
    jmp $                                   ; Infinite trap loop