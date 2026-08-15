/* File: src/kernel/legacy/main.c */

__attribute__((section(".text.entry")))
void kernel_main() {

    volatile unsigned short* vga_buffer = (unsigned short*)0xB8000;
    
    const char* message = "Hello World!";

    for (int i = 0; i < 80 * 25; i++) {
        vga_buffer[i] = (unsigned short)(' ' | (0x0F << 8));
    }

    int index = 0;
    while (message[index] != '\0') {
        vga_buffer[index] = (unsigned short)(message[index] | (0x0F << 8));
        index++;
    }

    while (1) {
        __asm__ volatile ("cli; hlt");
    }
}