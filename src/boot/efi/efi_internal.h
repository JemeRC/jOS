// File: ./src/boot/efi/efi_internal.h
// ==============================================================================
// Complete UEFI Internal Header
// Target:      64-bit UEFI Environment (x86_64 / ARM64)
// Description: Contains bare-metal UEFI structure definitions, GUIDs, and
//              protocols required to interact with system firmware.
// ==============================================================================

#ifndef EFI_INTERNAL_H
#define EFI_INTERNAL_H

// ==============================================================================
// 1. BASIC UEFI TYPES AND ABI CONVENTIONS
// ==============================================================================

#if defined(__x86_64__) || defined(_M_X64)
    // Instructs the compiler to utilize the Microsoft x64 calling convention.
    // This is strictly required by the UEFI specification for interoperability, 
    // regardless of whether you are compiling on Linux or Windows.
    #define EFIAPI __attribute__((ms_abi))

#elif defined(__aarch64__) || defined(_M_ARM64)
    // Instructs the compiler to utilize the standard C calling convention (AAPCS).
    // The UEFI specification for the ARM64 architecture relies on the default 
    // compiler ABI; therefore, no specific function attribute is necessary.
    #define EFIAPI 
#else
    #error "Unknown Architecture."
#endif

// Standard success code returned by EFI operations.
#define EFI_SUCCESS 0

// Macro to quickly evaluate if an EFI_STATUS represents an error condition.
#define EFI_ERROR(status) (((INTN)(status)) < 0)

// Fixed-width integer types required to perfectly match UEFI ABI sizes.
typedef unsigned long long  UINTN;
typedef unsigned long long  UINT64;
typedef unsigned int        UINT32;
typedef unsigned short      UINT16;
typedef unsigned char       UINT8;
typedef unsigned short      CHAR16;
typedef signed short        INT16;
typedef long long           INTN;

// Core EFI handler and addressing types.
typedef UINTN               EFI_STATUS;
typedef void*               EFI_HANDLE;
typedef void*               EFI_EVENT;
typedef UINT64              EFI_PHYSICAL_ADDRESS;
typedef UINT64              EFI_VIRTUAL_ADDRESS;

// A 128-bit Globally Unique Identifier. Firmware uses these instead of names 
// to uniquely identify protocols, features, and tables.
typedef struct {
    UINT32  Data1;
    UINT16  Data2;
    UINT16  Data3;
    UINT8   Data4[8];
} EFI_GUID;


// ==============================================================================
// 2. PHYSICAL MEMORY MAP STRUCTURES
// ==============================================================================

// Enumerates all the different classifications of memory regions as dictated 
// by the UEFI firmware.
typedef enum {
    EfiReservedMemoryType,
    EfiLoaderCode,
    EfiLoaderData,
    EfiBootServicesCode,
    EfiBootServicesData,
    EfiRuntimeServicesCode,
    EfiRuntimeServicesData,
    EfiConventionalMemory,      // Represents free, usable physical system memory.
    EfiUnusableMemory,
    EfiACPIReclaimMemory,
    EfiACPIMemoryNVS,
    EfiMemoryMappedIO,
    EfiMemoryMappedIOPortSpace,
    EfiPalCode,
    EfiPersistentMemory,
    EfiMaxMemoryType
} EFI_MEMORY_TYPE;

// Describes a single contiguous region of physical memory provided by the firmware.
typedef struct {
    UINT32                  Type;               // Classification of the region (EFI_MEMORY_TYPE).
    UINT32                  Padding;            // Reserved padding to ensure 64-bit alignment.
    EFI_PHYSICAL_ADDRESS    PhysicalStart;      // Starting physical address of the region.
    EFI_VIRTUAL_ADDRESS     VirtualStart;       // Starting virtual address (if mapped).
    UINT64                  NumberOfPages;      // Total size defined in 4KB pages.
    UINT64                  Attribute;          // Hardware caching and protection attributes.
} EFI_MEMORY_DESCRIPTOR;


// ==============================================================================
// 3. GRAPHICS OUTPUT PROTOCOL (GOP)
// ==============================================================================

// GUID required to request control over the screen rendering buffer.
#define EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID \
    {0x9042a9de, 0x23dc, 0x4a38, {0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a}}

// Holds details about the current screen resolution and pixel layout.
typedef struct {
    UINT32      Version;
    UINT32      HorizontalResolution;   // Screen width in pixels.
    UINT32      VerticalResolution;     // Screen height in pixels.
    UINT32      PixelFormat;            
    UINT32      PixelInformation[4];    
    UINT32      PixelsPerScanLine;      // Memory alignment offset per row of pixels.
} EFI_GRAPHICS_OUTPUT_MODE_INFORMATION;

// Holds the physical address of the VRAM where pixels are drawn.
typedef struct {
    UINT32                                  MaxMode;          
    UINT32                                  Mode;             
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION*   Info;             
    UINTN                                   SizeOfInfo;       
    EFI_PHYSICAL_ADDRESS                    FrameBufferBase;  // Physical memory address of the VRAM.
    UINTN                                   FrameBufferSize;  // Total size of the VRAM in bytes.
} EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE;

// The main interface to manipulate the display.
typedef struct {
    void*                                   QueryMode;
    void*                                   SetMode;
    void*                                   Blt;
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE*      Mode;
} EFI_GRAPHICS_OUTPUT_PROTOCOL;


// ==============================================================================
// 4. BOOT SERVICES TABLE
// ==============================================================================

// Standard header present at the top of all major EFI tables.
typedef struct {
    UINT64 Signature;       
    UINT32 Revision;        
    UINT32 HeaderSize;      
    UINT32 CRC32;           
    UINT32 Reserved;        
} EFI_TABLE_HEADER;

// Contains function pointers to core firmware services (memory allocation, events).
// These functions are ONLY available before handing off control to the kernel.
typedef struct {    
    
    EFI_TABLE_HEADER Header;

    // Task Priority Services
    // (Unused functions remain as void* padding to preserve offsets)
    void* RaiseTPL;
    void* RestoreTPL;

    // Memory Services - Crucial for allocating space for the kernel and reading the RAM map.
    EFI_STATUS (EFIAPI *AllocatePages)(UINT32 Type, UINT32 MemoryType, UINTN Pages, EFI_PHYSICAL_ADDRESS *Memory);
    EFI_STATUS (EFIAPI *FreePages)(EFI_PHYSICAL_ADDRESS Memory, UINTN Pages);
    EFI_STATUS (EFIAPI *GetMemoryMap)(UINTN *MemoryMapSize, EFI_MEMORY_DESCRIPTOR *MemoryMap, UINTN *MapKey, UINTN *DescriptorSize, UINT32 *DescriptorVersion);
    EFI_STATUS (EFIAPI *AllocatePool)(UINT32 PoolType, UINTN Size, void **Buffer);
    EFI_STATUS (EFIAPI *FreePool)(void *Buffer);

    // Event & Timer Services
    // (Unused functions remain as void* padding to preserve offsets)
    void* CreateEvent;
    void* SetTimer;
    void* WaitForEvent;
    void* SignalEvent;
    void* CloseEvent;
    void* CheckEvent;

    // Protocol Handler Services - Used to request drivers
    // (Unused functions remain as void* padding to preserve offsets)
    void* InstallProtocolInterface;
    void* ReinstallProtocolInterface;
    void* UninstallProtocolInterface;
    EFI_STATUS (EFIAPI *HandleProtocol)(EFI_HANDLE Handle, EFI_GUID *Protocol, void **Interface);
    
    void* Reserved;
    void* RegisterProtocolNotify;
    void* LocateHandle;
    void* LocateDevicePath;
    void* InstallConfigurationTable;

    // Image Services - Used to execute or terminate EFI applications.
    // (Unused functions remain as void* padding to preserve offsets)
    void* LoadImage;
    void* StartImage;
    void* Exit;
    void* UnloadImage;
    
    // The point of no return. Shuts down firmware services before kernel execution.
    EFI_STATUS (EFIAPI *ExitBootServices)(EFI_HANDLE ImageHandle, UINTN MapKey);

    // --- UEFI 1.1+ Extensions Padding ---
    void* GetNextMonotonicCount;
    void* Stall;
    void* SetWatchdogTimer;
    void* ConnectController;
    void* DisconnectController;
    void* OpenProtocol;
    void* CloseProtocol;
    void* OpenProtocolInformation;
    void* ProtocolsPerHandle;
    void* LocateHandleBuffer;

    EFI_STATUS (EFIAPI *LocateProtocol)(EFI_GUID *Protocol, void *Registration, void **Interface);

} EFI_BOOT_SERVICES;


// ==============================================================================
// 5. CONFIGURATION TABLE
// ==============================================================================

// GUID for identifying the ACPI 2.0 system description table.
#define ACPI_20_TABLE_GUID \
    {0x8868e871, 0xe4f1, 0x11d3, {0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81}}

// Maps a GUID to a specific hardware configuration table (like ACPI or SMBIOS).
typedef struct {
    EFI_GUID VendorGuid;  
    void*    VendorTable; // Physical memory address of the requested table.
} EFI_CONFIGURATION_TABLE;


// ==============================================================================
// 6. SIMPLE TEXT OUTPUT PROTOCOL
// ==============================================================================

// Forward declaration required for self-referential function pointers.
struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL; 

typedef EFI_STATUS (EFIAPI *EFI_TEXT_RESET)(struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, UINT8 ExtendedVerification);
typedef EFI_STATUS (EFIAPI *EFI_TEXT_CLEAR_SCREEN)(struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This);
typedef EFI_STATUS (EFIAPI *EFI_TEXT_STRING)(struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, CHAR16 *String);

// Protocol interface providing basic text rendering via firmware.
typedef struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
    EFI_TEXT_RESET         Reset;
    EFI_TEXT_STRING        OutputString;    // Function to print UTF-16 strings to the console.
    void*                  TestString;
    void*                  QueryMode;
    void*                  SetMode;
    void*                  SetAttribute;
    EFI_TEXT_CLEAR_SCREEN  ClearScreen;     // Function to wipe the display clean.
} EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;


// ==============================================================================
// 7. SYSTEM TABLE
// ==============================================================================

// The master structure passed into the entry point of every UEFI application.
typedef struct {
    EFI_TABLE_HEADER                 Header;                    
    CHAR16*                          FirmwareVendor;            
    UINT32                           FirmwareRevision;          
    EFI_HANDLE                       ConsoleInHandle;           
    void*                            ConsoleIn;                 
    EFI_HANDLE                       ConsoleOutHandle;          
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* ConsoleOut;                // Provides text output functionality.
    EFI_HANDLE                       StandardErrorHandle;       
    void*                            StdErr;                    
    void*                            RuntimeServices;           // Pointer to services available AFTER OS boot.
    EFI_BOOT_SERVICES*               BootServices;              // Pointer to services available ONLY during boot.
    UINTN                            NumberOfTableEntries;      // Count of configuration tables.
    EFI_CONFIGURATION_TABLE*         ConfigurationTable;        // Array of hardware tables.
} EFI_SYSTEM_TABLE;


// ==============================================================================
// 8. LOADED IMAGE PROTOCOL
// ==============================================================================

// GUID used to retrieve information about the currently running EFI executable.
#define EFI_LOADED_IMAGE_PROTOCOL_GUID \
    {0x5B1B31A1, 0x9562, 0x11D2, {0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}}

// Defines metadata about the executing bootloader, including the disk it booted from.
typedef struct {
    UINT32              Revision;           
    EFI_HANDLE          ParentHandle;       
    EFI_SYSTEM_TABLE*   SystemTable;        
    EFI_HANDLE          DeviceHandle;       // Crucial for identifying the boot drive to load the kernel.
    void*               FilePath;           
    void*               Reserved;           
    UINT32              LoadOptionsSize;    
    void*               LoadOptions;        
    void*               ImageBase;          
    UINT64              ImageSize;          
    EFI_MEMORY_TYPE     ImageCodeType;      
    EFI_MEMORY_TYPE     ImageDataType;      
    void*               Unload;             
} EFI_LOADED_IMAGE_PROTOCOL;


// ==============================================================================
// 9. FILE SYSTEM PROTOCOLS
// ==============================================================================

// GUID used to request access to the FAT file system on the boot device.
#define EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID \
    {0x964E5B22, 0x6459, 0x11D2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}}

// GUID used to extract metadata (like exact size) of a specific file.
#define EFI_FILE_INFO_ID \
    {0x09576e92, 0x6d3f, 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}}

// Standard flag indicating a file should be opened in Read-Only mode.
#define EFI_FILE_MODE_READ 0x0000000000000001

struct EFI_FILE_PROTOCOL;

// UEFI structure representing timestamp configurations for files.
typedef struct {
    UINT16  Year;                   
    UINT8   Month;                  
    UINT8   Day;                    
    UINT8   Hour;                   
    UINT8   Minute;                 
    UINT8   Second;                 
    UINT8   Pad1;                   
    UINT32  Nanosecond;             
    INT16   TimeZone;               
    UINT8   Daylight;               
    UINT8   Pad2;                   
} EFI_TIME;

// Structure containing file or directory metadata retrieved from the storage medium.
typedef struct {
    UINT64      Size;               
    UINT64      FileSize;           // Actual size of the file data in bytes, needed to allocate memory.
    UINT64      PhysicalSize;       
    EFI_TIME    CreateTime;         
    EFI_TIME    LastAccessTime;     
    EFI_TIME    ModificationTime;   
    UINT64      Attribute;          
    CHAR16      FileName[];         
} EFI_FILE_INFO;

// Function pointers for basic disk I/O operations.
typedef EFI_STATUS (EFIAPI *EFI_FILE_OPEN)(struct EFI_FILE_PROTOCOL *This, struct EFI_FILE_PROTOCOL **NewHandle, CHAR16 *FileName, UINT64 OpenMode, UINT64 Attributes);
typedef EFI_STATUS (EFIAPI *EFI_FILE_CLOSE)(struct EFI_FILE_PROTOCOL *This);
typedef EFI_STATUS (EFIAPI *EFI_FILE_READ)(struct EFI_FILE_PROTOCOL *This, UINTN *BufferSize, void *Buffer);
typedef EFI_STATUS (EFIAPI *EFI_FILE_SET_POSITION)(struct EFI_FILE_PROTOCOL *This, UINT64 Position);
typedef EFI_STATUS (EFIAPI *EFI_FILE_GET_INFO)(struct EFI_FILE_PROTOCOL *This, EFI_GUID *InformationType, UINTN *BufferSize, void *Buffer);

// Protocol interface representing an open file or directory on the disk.
typedef struct EFI_FILE_PROTOCOL {
    UINT64                  Revision;
    EFI_FILE_OPEN           Open;
    EFI_FILE_CLOSE          Close;
    void*                   Delete;
    EFI_FILE_READ           Read;
    void*                   Write;
    void*                   GetPosition;
    EFI_FILE_SET_POSITION   SetPosition;
    EFI_FILE_GET_INFO       GetInfo;
    void*                   SetInfo;
    void*                   Flush;
} EFI_FILE_PROTOCOL;

struct EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;

typedef EFI_STATUS (EFIAPI *EFI_SIMPLE_FILE_SYSTEM_OPEN_VOLUME)(struct EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *This, EFI_FILE_PROTOCOL **Root);

// Protocol interface utilized to mount and open the root directory of a disk partition.
typedef struct EFI_SIMPLE_FILE_SYSTEM_PROTOCOL {
    UINT64                                  Revision;
    EFI_SIMPLE_FILE_SYSTEM_OPEN_VOLUME      OpenVolume;
} EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;

#endif
