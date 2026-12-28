; File: ./src/boot/bios/stage1.asm
; ==============================================================================
; jOS Stage 1 Bootloader (FAT32 VBR)
; Target:      x86 BIOS (16-bit Real Mode)
; Description: Volume Boot Record code; parses FAT32 root directory to locate,
;              load, and jump to Stage 2 binary.
; ==============================================================================

[org 0x7C00]                  ; Set origin address to 0x7C00 (standard BIOS boot location)
BITS 16                       ; Specify 16-bit real mode instruction encoding

jmp short start_code          ; Jump past BPB header to executable code
nop                           ; Padding byte to complete 3-byte jump instruction

; -- FAT32 BPB Header (90 fixed bytes) --
oem_name            db 'jOS Boot'    ; OEM identifier string (8 bytes)
bytes_per_sector    dw 512           ; Sector size in bytes
sectors_per_cluster db 8             ; Sectors per allocation unit (cluster)
reserved_sectors    dw 32            ; Reserved sectors count before first FAT
fat_count           db 2             ; Number of File Allocation Tables (FATs)
dir_entries         dw 0             ; Root directory entries count (0 for FAT32)
total_sectors_16    dw 0             ; Legacy total sectors count (0 for FAT32)
media_descriptor    db 0xF8          ; Media descriptor byte (0xF8 = fixed hard disk)
sectors_per_fat_16  dw 0             ; Legacy FAT size in sectors (0 for FAT32)
sectors_per_track   dw 63            ; Number of sectors per track for CHS
heads               dw 255           ; Number of heads for CHS
hidden_sectors      dd 0             ; Number of hidden sectors preceding partition
total_sectors_32    dd 0             ; Total sectors in volume (updated by mkfs)

; FAT32 Extended Header
sectors_per_fat_32  dd 0             ; FAT size in sectors (updated by mkfs)
flags               dw 0             ; Drive flags and active FAT indicator
fat_version         dw 0             ; FAT32 version number (0:0)
root_cluster        dd 2             ; Starting cluster of the root directory
fs_info_sector      dw 1             ; Sector number of FSInfo structure
backup_boot_sector  dw 6             ; Sector number of backup boot record
reserved            times 12 db 0    ; Reserved bytes for future expansion
drive_number        db 0x80          ; Physical drive number (0x80 = hard disk)
reserved_nt         db 0             ; Reserved byte used by Windows NT
signature           db 0x29          ; Extended boot signature
volume_id           dd 0x12345678    ; Volume serial number
volume_label        db 'JOS SYSTEM ' ; Volume label string (11 bytes)
system_id           db 'FAT32   '    ; File system type string (8 bytes)


; ==============================================================================
; Variables & Constants
; ==============================================================================

data_start_lba  dd 0                    ; Storage for calculated Data Region start LBA
stage2_filename db STAGE2_FILE_MACRO    ; Filename injected via Makefile

start_code:
    cli                                 ; Clear interrupt flag to disable external interrupts
    xor ax, ax                          ; Clear AX register to zero
    mov ds, ax                          ; Initialize Data Segment (DS) register to 0x0000
    mov es, ax                          ; Initialize Extra Segment (ES) register to 0x0000
    mov fs, ax                          ; Initialize FS segment register to 0x0000
    mov gs, ax                          ; Initialize GS segment register to 0x0000
    mov ss, ax                          ; Initialize Stack Segment (SS) register to 0x0000
    mov sp, 0x7C00                      ; Set Stack Pointer (SP) to grow downwards below 0x7C00
    sti                                 ; Re-enable interrupts

    mov [drive_number], dl              ; Store physical drive number supplied by BIOS in DL

    ; 1. Calculate Data Region Start LBA
    ; Formula: HiddenSectors + ReservedSectors + (FATCount * SectorsPerFAT32)
    mov eax, [sectors_per_fat_32]       ; Load 32-bit FAT size into EAX
    movzx ebx, byte [fat_count]         ; Load FAT count into EBX with zero-extension
    mul ebx                             ; Multiply FAT size by FAT count (result in EAX)
    movzx ebx, word [reserved_sectors]  ; Load reserved sectors count into EBX
    add eax, ebx                        ; Add reserved sectors count
    add eax, [hidden_sectors]           ; Add hidden sectors (0 on superfloppy, partition offset otherwise)
    mov [data_start_lba], eax           ; Save calculated Data Region start LBA

    ; 2. Calculate Root Directory LBA
    ; Formula: DataStartLBA + ((RootCluster - 2) * SectorsPerCluster)
    mov eax, [root_cluster]             ; Load root directory cluster index into EAX
    and eax, 0x0FFFFFFF                 ; Mask upper 4 reserved bits per FAT32 specification
    sub eax, 2                          ; Subtract 2 (first cluster in FAT data area is cluster 2)
    movzx ebx, byte [sectors_per_cluster] ; Load sectors per cluster into EBX
    mul ebx                             ; Multiply cluster offset by sectors per cluster
    add eax, [data_start_lba]           ; Add Data Region start LBA to get Root Dir LBA

    ; 3. Load Root Directory to RAM address 0x8000
    movzx cx, byte [sectors_per_cluster] ; Load cluster size as sector count to read
    mov bx, 0x8000                      ; Set destination buffer offset address to 0x8000
    mov dx, 0x0000                      ; Set destination buffer segment address to 0x0000
    mov es, dx                          ; Store segment address in ES register
    call lba_read                       ; Read root directory sectors into RAM

    ; 4. Search for STAGE2.BIN in Root Directory entries (bounded to one cluster)
    cld                                 ; Clear direction flag for string operations (forward)
    mov bx, 0x8000                      ; Set BX pointer to start of loaded root directory buffer
    movzx dx, byte [sectors_per_cluster] ; Load sectors per cluster into DX
    shl dx, 4                           ; Multiply by 16 (512 / 32 = 16 directory entries per sector)

.search_loop:
    mov al, byte [bx]                   ; Read first byte of current directory entry
    test al, al                         ; Check if byte is zero
    jz file_not_found                   ; Jump to error handler if end of directory reached

    mov cx, 11                          ; Set string length to 11 bytes (8.3 filename)
    mov si, stage2_filename             ; Set SI to target filename string
    mov di, bx                          ; Set DI to current directory entry address
    repe cmpsb                          ; Compare string bytes while equal and CX > 0
    je stage2_found                     ; Jump if exact match found

    add bx, 32                          ; Advance BX pointer to next 32-byte directory entry
    dec dx                              ; Decrement remaining directory entry counter
    jnz .search_loop                    ; Continue searching if entries remain in cluster

file_not_found:
    cli                                 ; Disable interrupts before halting
    hlt                                 ; Halt CPU execution if file is missing
    jmp $                               ; Infinite jump loop

stage2_found:
    ; 5. Extract starting cluster number for Stage 2
    movzx eax, word [bx + 0x14]         ; Read high 16 bits of starting cluster into EAX
    shl eax, 16                         ; Shift high bits into upper word of EAX
    mov ax, word [bx + 0x1A]            ; Read low 16 bits of starting cluster into AX
    and eax, 0x0FFFFFFF                 ; Mask upper 4 reserved bits per FAT32 specification

    ; 6. Convert cluster number to LBA address
    sub eax, 2                          ; Subtract 2 to align with FAT data cluster indexing
    movzx ebx, byte [sectors_per_cluster] ; Load sectors per cluster into EBX
    mul ebx                             ; Multiply cluster offset by cluster size
    add eax, [data_start_lba]           ; Add Data Region start LBA to get file LBA

    ; 7. Load Stage 2 into RAM at physical address 0x0000:0x7E00
    ; 64 sectors = 32 KB maximum (occupies 0x7E00-0xFDFF, safely below 0x10000)
    mov cx, 64                          ; Load sectors count to read (max 32 KB)
    mov bx, 0x7E00                      ; Set destination offset to 0x7E00
    mov dx, 0x0000                      ; Set destination segment to 0x0000
    mov es, dx                          ; Store segment address in ES register
    call lba_read                       ; Read Stage 2 sectors from disk into RAM

    ; 8. Pass execution control to Stage 2
    mov dl, [drive_number]              ; Pass physical drive number to Stage 2 via DL register
    jmp 0x0000:0x7E00                   ; Perform far jump to Stage 2 entry point


; ==============================================================================
; LBA Read Routine using BIOS INT 13h Extensions (AH=42h)
; ==============================================================================

dap:
    db 0x10                             ; Packet size in bytes (16 bytes)
    db 0                                ; Reserved byte (must be 0)
.count:   dw 1                          ; Number of sectors to read
.offset:  dw 0x0000                     ; Destination memory offset address
.segment: dw 0x0000                     ; Destination memory segment address
.lba:     dq 0                          ; Starting 64-bit LBA sector index

lba_read:
    pusha                               ; Save all 16-bit general-purpose registers on stack
    mov dword [dap.lba], eax            ; Set lower 32 bits of LBA in packet structure
    mov dword [dap.lba + 4], 0          ; Explicitly clear upper 32 bits of LBA
    mov [dap.count], cx                 ; Set sector count in packet structure
    mov [dap.offset], bx                ; Set destination offset in packet structure
    mov ax, es                          ; Load ES segment value into AX
    mov [dap.segment], ax               ; Set destination segment in packet structure
    mov ah, 0x42                        ; Select BIOS Extended Read function
    mov dl, [drive_number]              ; Load physical drive number into DL
    mov si, dap                         ; Load SI register with offset address of DAP
    int 0x13                            ; Execute BIOS disk service interrupt
    jc disk_error                       ; Jump to error handler if Carry Flag is set (failure)
    popa                                ; Restore all general-purpose registers from stack
    ret                                 ; Return from function

disk_error:
    cli                                 ; Disable interrupts before halting
    hlt                                 ; Halt CPU execution on disk read failure
    jmp $                               ; Infinite jump loop

times 510-($-$$) db 0                   ; Pad remaining sector space with zeros up to byte 510
dw 0xAA55                               ; Write 2-byte BIOS boot signature (0x55, 0xAA)