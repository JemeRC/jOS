#ifndef JOS_FAT32_NAMES_H
#define JOS_FAT32_NAMES_H

// VFAT name records are stored in reverse groups of 13 UTF-16 code units.
// The jOS VFS currently exposes printable ASCII only on this filesystem.
#define LFN_SLOTS ((VFS_NAME_MAX + 12U) / 13U)
static const UINT8 lfn_offset[13] = {1,3,5,7,9,14,16,18,20,22,24,28,30};

static inline UINT8 upper(UINT8 c) {
    return c >= 'a' && c <= 'z' ? (UINT8)(c-'a'+'A') : c;
}

static int name_equal(const char* a, const char* b) {
    while (*a && upper(*a) == upper(*b)) { ++a; ++b; }
    return *a == *b;
}

static int valid_name(const char* name) {
    unsigned n = 0;
    for (; name[n]; ++n) {
        UINT8 c = name[n];
        if (n >= VFS_NAME_MAX || c < 32 || c >= 127) return 0;
        for (const char* bad = "\"*/:<>?\\|"; *bad; ++bad)
            if (c == (UINT8)*bad) return 0;
    }
    return n && name[n-1] != '.' && name[n-1] != ' ';
}

static UINT8 lfn_checksum(const UINT8* alias) {
    UINT8 sum = 0;
    for (unsigned i = 0; i < 11; ++i)
        sum = (UINT8)(((sum >> 1) | (sum << 7)) + alias[i]);
    return sum;
}

// Keep offsets in disk order, even when a name crosses fragmented clusters.
// A negative count protects unsupported or malformed sets against deletion.
typedef struct {
    int count;
    unsigned next;
    UINT8 checksum;
    UINT64 slot[LFN_SLOTS];
    char text[13 * LFN_SLOTS + 1];
} LongName;

static void lfn_read(LongName* l, const UINT8* e, UINT64 slot) {
    unsigned seq = e[0] & 0x3f;
    if (!l->count) {
        l->next = seq;
        l->checksum = e[13];
        l->text[sizeof(l->text)-1] = 0;
    }
    if (l->count < 0 || !seq || seq > LFN_SLOTS || seq != l->next ||
        e[0] != (seq | (l->count ? 0U : 0x40U)) ||
        e[12] || e[13] != l->checksum || get16(e+26)) {
        l->count = -1;
        return;
    }
    int terminated = 0;
    for (unsigned i = 0; i < 13; ++i) {
        UINT16 ch = get16(e+lfn_offset[i]);
        if (terminated) {
            if (ch != 0xffff) { l->count = -1; return; }
            continue;
        }
        if (!ch && !l->count && i) terminated = 1;
        else if (ch < 32 || ch >= 127) { l->count = -1; return; }
        l->text[(seq-1)*13+i] = (char)ch;
    }
    if (!l->count) l->text[seq*13] = 0;
    l->slot[l->count++] = slot;
    --l->next;
}

static void lfn_build(UINT8* e, const LongName* l, int index, UINT8 checksum) {
    unsigned seq = (unsigned)(l->count-index);
    e[0] = seq | (index ? 0 : 0x40);
    e[11] = 0x0f;
    e[12] = 0;
    e[13] = checksum;
    put16(e+26,0);
    unsigned n = (unsigned)strlen(l->text);
    for (unsigned i = 0; i < 13; ++i) {
        unsigned at = (seq-1)*13+i;
        put16(e+lfn_offset[i],at < n ? (UINT8)l->text[at] : at == n ? 0 : 0xffff);
    }
}

// Use a conservative alphanumeric alias plus a decimal collision suffix.
static void short_alias(const char* name, unsigned number, UINT8* e) {
    const char* dot = 0;
    for (const char* p = name; *p; ++p)
        if (*p == '.') dot = p;
    memset(e,' ',11);
    e[12] = 0;
    char digits[6];
    unsigned n = 0, pos = 0;
    do {
        digits[n++] = (char)('0'+number%10);
        number /= 10;
    } while (number);
    for (const char* p = name; *p && p != dot && pos < 7-n; ++p) {
        UINT8 c = upper(*p);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) e[pos++] = c;
    }
    if (!pos) e[pos++] = '_';
    e[pos++] = '~';
    while (n) e[pos++] = digits[--n];
    pos = 8;
    if (dot) {
        for (++dot; *dot && pos < 11; ++dot) {
            UINT8 c = upper(*dot);
            if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) e[pos++] = c;
        }
    }
}

#endif
