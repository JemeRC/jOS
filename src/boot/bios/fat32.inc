; FAT32 kernel loader for the i386 and x86-64 BIOS paths.
; Called from protected mode with a flat data segment and a valid stack.
load_kernel:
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

    ; 2. Traverse Root Directory Cluster Chain to Locate the kernel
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
    ; 3. Extract Starting Cluster & File Size of the kernel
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
    mov [kernel_file_size_32], edx            ; Save total file size for ELF validation
    mov [kernel_remaining_32], edx            ; Initialize remaining byte counter

    ; 4. Follow FAT32 Cluster Chain to Load Entire ELF File into STAGING_LOAD_ADDR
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
    ret

.fs_error:
    cli
    hlt
    jmp .fs_error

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
kernel_file_size_32 dd 0                      ; Exact the kernel size in bytes from directory entry
kernel_remaining_32 dd 0                      ; Remaining bytes to load from kernel cluster chain
