// File: ./src/boot/efi/efi_internal.h
// ==============================================================================
// jOS UEFI Structures
// Target:  64-bit UEFI Environment
// Description: Bare-metal UEFI structure definitions.
// ==============================================================================

#ifndef EFI_INTERNAL_H
#define EFI_INTERNAL_H

#include <bootinfo.h>

// ==============================================================================
// 1. BASIC UEFI TYPES AND MACROS
// ==============================================================================

// Macro to evaluate if an EFI_STATUS represents an error condition.
#define EFI_ERROR(status) (((INTN)(status)) < 0)

// Signed integer type of the same width as a memory address.
typedef long long   INTN;

// Generic pointer to an event object.
typedef void*       EFI_EVENT;

// 128-bit Globally Unique Identifier used to uniquely identify protocols.
typedef struct {
    UINT32  Data1;      // First 32 bits of the GUID.
    UINT16  Data2;      // Next 16 bits of the GUID.
    UINT16  Data3;      // Next 16 bits of the GUID.
    UINT8   Data4[8];   // Final 64 bits of the GUID.
} EFI_GUID;


// ==============================================================================
// 2. GRAPHICS OUTPUT PROTOCOL (GOP)
// ==============================================================================

#define EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID \
    {0x9042a9de, 0x23dc, 0x4a38, {0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a}}

typedef struct {
    UINT32      Version;                // Revision of the structure.
    UINT32      HorizontalResolution;   // Screen width in pixels.
    UINT32      VerticalResolution;     // Screen height in pixels.
    UINT32      PixelFormat;            // Memory layout of a single pixel.
    UINT32      PixelInformation[4];    // Bitmask for RGB channels.
    UINT32      PixelsPerScanLine;      // Memory alignment offset per row of pixels.
} EFI_GRAPHICS_OUTPUT_MODE_INFORMATION;

typedef struct {
    UINT32                                  MaxMode;          // Total number of supported display modes.
    UINT32                                  Mode;             // Index of the currently active display mode.
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION*   Info;             // Pointer to detailed information about the current mode.
    UINTN                                   SizeOfInfo;       // Size of the Info structure in bytes.
    EFI_PHYSICAL_ADDRESS                    FrameBufferBase;  // Physical memory address where the VRAM begins.
    UINTN                                   FrameBufferSize;  // Total size of the allocated VRAM in bytes.
} EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE;

typedef struct {
    void*                                   QueryMode;
    void*                                   SetMode;
    void*                                   Blt;
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE*      Mode;
} EFI_GRAPHICS_OUTPUT_PROTOCOL;


// ==============================================================================
// 3. BOOT SERVICES TABLE
// ==============================================================================

// Standard header present at the top of all major EFI tables.
typedef struct {
    UINT64 Signature;       // 64-bit signature identifying the table.
    UINT32 Revision;        // Revision of the table specification.
    UINT32 HeaderSize;      // Total size of the table header.
    UINT32 CRC32;           // 32-bit CRC checksum for table integrity.
    UINT32 Reserved;        // Reserved padding.
} EFI_TABLE_HEADER;

// Table containing function pointers to services available before OS handoff.
typedef struct {    
    
    // Standard table header.
    EFI_TABLE_HEADER Hdr;

    // Task Priority Services (Unused functions must remain as void* padding to preserve offsets)
    void* RaiseTPL;
    void* RestoreTPL;

    // Memory Services
    EFI_STATUS (EFIAPI *AllocatePages)(UINT32 Type, UINT32 MemoryType, UINTN Pages, EFI_PHYSICAL_ADDRESS *Memory);
    EFI_STATUS (EFIAPI *FreePages)(EFI_PHYSICAL_ADDRESS Memory, UINTN Pages);
    EFI_STATUS (EFIAPI *GetMemoryMap)(UINTN *MemoryMapSize, EFI_MEMORY_DESCRIPTOR *MemoryMap, UINTN *MapKey, UINTN *DescriptorSize, UINT32 *DescriptorVersion);
    EFI_STATUS (EFIAPI *AllocatePool)(UINT32 PoolType, UINTN Size, void **Buffer);
    EFI_STATUS (EFIAPI *FreePool)(void *Buffer);

    // Event & Timer Services
    void* CreateEvent;
    void* SetTimer;
    void* WaitForEvent;
    void* SignalEvent;
    void* CloseEvent;
    void* CheckEvent;

    // Protocol Handler Services
    void* InstallProtocolInterface;
    void* ReinstallProtocolInterface;
    void* UninstallProtocolInterface;
    EFI_STATUS (EFIAPI *HandleProtocol)(EFI_HANDLE Handle, EFI_GUID *Protocol, void **Interface);
    
    void* Reserved;
    void* RegisterProtocolNotify;
    void* LocateHandle;
    void* LocateDevicePath;
    void* InstallConfigurationTable;

    // Image Services
    void* LoadImage;
    void* StartImage;
    void* Exit;
    void* UnloadImage;
    EFI_STATUS (EFIAPI *ExitBootServices)(EFI_HANDLE ImageHandle, UINTN MapKey);

} EFI_BOOT_SERVICES;


// ==============================================================================
// 4. CONFIGURATION TABLE
// ==============================================================================

// GUID for identifying the ACPI 2.0 system description table pointer.
#define ACPI_20_TABLE_GUID \
    {0x8868e871, 0xe4f1, 0x11d3, {0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81}}

// Maps a GUID to a specific hardware configuration table in memory.
typedef struct {
    EFI_GUID VendorGuid;  // Unique identifier for the table type.
    void*    VendorTable; // Memory address of the table (e.g., RSDP address).
} EFI_CONFIGURATION_TABLE;


// ==============================================================================
// 5. SIMPLE TEXT OUTPUT PROTOCOL
// ==============================================================================

// Forward declaration required for self-referential function pointers.
struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL; 

// Function pointer types for clearing the screen and printing strings.
typedef EFI_STATUS (EFIAPI *EFI_TEXT_RESET)(struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, UINT8 ExtendedVerification);
typedef EFI_STATUS (EFIAPI *EFI_TEXT_CLEAR_SCREEN)(struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This);
typedef EFI_STATUS (EFIAPI *EFI_TEXT_STRING)(struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, CHAR16 *String);

// Protocol interface for basic text rendering via firmware.
typedef struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
    EFI_TEXT_RESET         Reset;
    EFI_TEXT_STRING        OutputString;
    void*                  TestString;
    void*                  QueryMode;
    void*                  SetMode;
    void*                  SetAttribute;
    EFI_TEXT_CLEAR_SCREEN  ClearScreen;
} EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;


// ==============================================================================
// 6. SYSTEM TABLE
// ==============================================================================

// The primary structure passed to the UEFI entry point.
typedef struct {
    EFI_TABLE_HEADER                 Header;                    // Standard table header.
    CHAR16*                          FirmwareVendor;            // Null-terminated string identifying the vendor.
    UINT32                           FirmwareRevision;          // Firmware revision number.
    EFI_HANDLE                       ConsoleInHandle;           // Handle for the active input console.
    void*                            ConsoleIn;                 // Pointer to the text input protocol.
    EFI_HANDLE                       ConsoleOutHandle;          // Handle for the active output console.
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* ConsoleOut;                // Pointer to the text output protocol.
    EFI_HANDLE                       StandardErrorHandle;       // Handle for the active error console.
    void*                            StdErr;                    // Pointer to the standard error output protocol.
    void*                            RuntimeServices;           // Pointer to services available after OS boot.
    EFI_BOOT_SERVICES*               BootServices;              // Pointer to services available only during boot.
    UINTN                            NumberOfTableEntries;      // Number of configuration tables present.
    EFI_CONFIGURATION_TABLE*         ConfigurationTable;        // Array of configuration tables (e.g., ACPI).
} EFI_SYSTEM_TABLE;


// ==============================================================================
// 7. LOADED IMAGE PROTOCOL
// ==============================================================================

// Defines information about the currently executing EFI image.
typedef struct {
    UINT32              Revision;           // Revision of the structure.
    EFI_HANDLE          ParentHandle;       // Handle of the image that loaded this image.
    EFI_SYSTEM_TABLE*   SystemTable;        // Pointer to the main EFI System Table.
    EFI_HANDLE          DeviceHandle;       // Handle of the disk device we booted from.
    void*               FilePath;           // Path of the executable file on the disk.
    void*               Reserved;           // Reserved padding.
    UINT32              LoadOptionsSize;    // Size of additional load options.
    void*               LoadOptions;        // Pointer to load options data.
    void*               ImageBase;          // Address where this image is loaded in memory.
    UINT64              ImageSize;          // Size of the loaded image in bytes.
    EFI_MEMORY_TYPE     ImageCodeType;      // Memory type assigned to the code segment.
    EFI_MEMORY_TYPE     ImageDataType;      // Memory type assigned to the data segment.
    void*               Unload;             // Function pointer to unload the image.
} EFI_LOADED_IMAGE_PROTOCOL;


// ==============================================================================
// 8. FILE SYSTEM PROTOCOLS & GUIDS
// ==============================================================================

// GUID used to retrieve the Loaded Image Protocol
#define EFI_LOADED_IMAGE_PROTOCOL_GUID \
    {0x5B1B31A1, 0x9562, 0x11D2, {0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}}

// GUID used to access the File System on the boot device
#define EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID \
    {0x964E5B22, 0x6459, 0x11D2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}}

// GUID used to access the File Information
#define EFI_FILE_INFO_ID \
    {0x09576e92, 0x6d3f, 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}}

// Standard flag to open a file in Read-Only mode
#define EFI_FILE_MODE_READ 0x0000000000000001

struct EFI_FILE_PROTOCOL;

// Standard UEFI structure representing date and time configurations.
typedef struct {
    UINT16  Year;                   // Four-digit year (e.g., 2026).
    UINT8   Month;                  // Month of the year (1 - 12).
    UINT8   Day;                    // Day of the month (1 - 31).
    UINT8   Hour;                   // Hour of the day in 24-hour format (0 - 23).
    UINT8   Minute;                 // Minute of the hour (0 - 59).
    UINT8   Second;                 // Second of the minute (0 - 59).
    UINT8   Pad1;                   // Reserved padding for structure alignment.
    UINT32  Nanosecond;             // Nanoseconds (0 - 999,999,999).
    INT16   TimeZone;               // Local timezone offset in minutes, or -2047 if unspecified.
    UINT8   Daylight;               // Bitmask to indicate daylight savings time status.
    UINT8   Pad2;                   // Reserved padding for structure alignment.
} EFI_TIME;

// Structure containing file or directory metadata retrieved from the firmware.
typedef struct {
    UINT64      Size;               // Total size of this EFI_FILE_INFO structure, including the FileName string.
    UINT64      FileSize;           // Actual size of the file data in bytes.
    UINT64      PhysicalSize;       // Storage space consumed by the file on the physical volume.
    EFI_TIME    CreateTime;         // Timestamp indicating when the file was created.
    EFI_TIME    LastAccessTime;     // Timestamp indicating when the file was last accessed.
    EFI_TIME    ModificationTime;   // Timestamp indicating when the file was last modified.
    UINT64      Attribute;          // Hardware/system file attributes (e.g., read-only, hidden, directory).
    CHAR16      FileName[];         // Null-terminated UTF-16 string containing the file's name.
} EFI_FILE_INFO;

// Function pointers for file operations
typedef EFI_STATUS (EFIAPI *EFI_FILE_OPEN)(struct EFI_FILE_PROTOCOL *This, struct EFI_FILE_PROTOCOL **NewHandle, CHAR16 *FileName, UINT64 OpenMode, UINT64 Attributes);
typedef EFI_STATUS (EFIAPI *EFI_FILE_CLOSE)(struct EFI_FILE_PROTOCOL *This);
typedef EFI_STATUS (EFIAPI *EFI_FILE_READ)(struct EFI_FILE_PROTOCOL *This, UINTN *BufferSize, void *Buffer);
typedef EFI_STATUS (EFIAPI *EFI_FILE_GET_INFO)(struct EFI_FILE_PROTOCOL *This, EFI_GUID *InformationType, UINTN *BufferSize, void *Buffer);

// Protocol interface for manipulating an open file or directory
typedef struct EFI_FILE_PROTOCOL {
    UINT64                  Revision;
    EFI_FILE_OPEN           Open;
    EFI_FILE_CLOSE          Close;
    void*                   Delete;
    EFI_FILE_READ           Read;
    void*                   Write;
    void*                   GetPosition;
    void*                   SetPosition;
    EFI_FILE_GET_INFO       GetInfo;
    void*                   SetInfo;
    void*                   Flush;
} EFI_FILE_PROTOCOL;

struct EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;

typedef EFI_STATUS (EFIAPI *EFI_SIMPLE_FILE_SYSTEM_OPEN_VOLUME)(struct EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *This, EFI_FILE_PROTOCOL **Root);

// Protocol interface to open the root directory of a volume
typedef struct EFI_SIMPLE_FILE_SYSTEM_PROTOCOL {
    UINT64                                  Revision;
    EFI_SIMPLE_FILE_SYSTEM_OPEN_VOLUME      OpenVolume;
} EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;

#endif