; File: ./src/boot/bios/stage1.asm
; ==============================================================================
; jOS Stage 1 Bootloader (FAT32 VBR)
; Target:      x86 BIOS (16-bit Real Mode)
; Description: Load stage 2 from the reserved FAT32 area starting at sector 8.
; ==============================================================================

[org 0x7C00]                  ; Set origin address to 0x7C00 (standard BIOS boot location)
BITS 16                       ; Specify 16-bit real mode instruction encoding

jmp short start_code          ; Jump past BPB header to executable code
nop                           ; Padding byte to complete 3-byte jump instruction

; -- FAT32 BPB Header (90 fixed bytes) --
oem_name            db 'jOS Boot'    ; OEM identifier string (8 bytes)
bytes_per_sector    dw 512           ; Sector size in bytes
sectors_per_cluster db 1             ; Sectors per allocation unit (cluster)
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

; The Makefile preserves the mkfs BPB at offsets 3..89 and the backup/FSInfo
; records in sectors 6 and 7. There is no dependency on FAT allocation order.
%if STAGE2_SECTORS < 1 || (0x7E00 + 512 * STAGE2_SECTORS) > 0x60000
    %error Stage 2 must fit below the BIOS transfer buffer
%endif

start_code:
    cli
    xor ax, ax
    mov ss, ax
    mov sp, 0x7C00
    mov ds, ax
    mov es, ax
    cld
    sti
    mov [drive_number], dl
    cmp word [bytes_per_sector], 512
    jne .error
    cmp word [reserved_sectors], 8 + STAGE2_SECTORS
    jb .error
    int 0x12                     ; Conventional memory must cover the PM stack
    cmp ax, 576
    jb .error
    mov dl, [drive_number]
    mov bx, 0x55AA
    mov ah, 0x41                 ; Check EDD packet reads on the actual boot drive
    int 0x13
    jc .error
    cmp bx, 0xAA55
    jne .error
    test cx, 1
    jz .error
    mov eax, [hidden_sectors]
    add eax, 8
    adc dword [packet_lba + 4], 0
    mov [packet_lba], eax

    ; First transfer ends at 0x10000. Subsequent 32 KiB transfers also
    ; respect BIOS implementations that cannot cross a 64 KiB boundary.
    mov ax, 65
.next:
    cmp ax, [remaining]
    jbe .read
    mov ax, [remaining]
.read:
    mov [packet_count], ax
    push ax
    mov dl, [drive_number]
    mov si, packet
    mov ah, 0x42
    int 0x13
    pop ax
    jc .error
    cmp ax, [packet_count]
    jne .error
    sub [remaining], ax
    jz .loaded
    movzx eax, ax
    add [packet_lba], eax
    adc dword [packet_lba + 4], 0
    shl ax, 5
    add [packet_seg], ax
    mov ax, 64
    jmp .next
.loaded:
    mov dl, [drive_number]
    jmp 0x0000:0x7E00
.error:
    mov si, message
    cld
.print:
    lodsb
    test al, al
    jz .halt
    mov ah, 0x0E
    mov bx, 7
    int 0x10
    jmp .print
.halt:
    cli
    hlt
    jmp .halt

remaining dw STAGE2_SECTORS
align 4, db 0
packet:
    db 0x10, 0
packet_count dw 0
    dw 0
packet_seg dw 0x07E0
packet_lba dq 0
message db 'jOS stage 1: check EDD, RAM and boot image', 0

times 510 - ($ - $$) db 0
dw 0xAA55
