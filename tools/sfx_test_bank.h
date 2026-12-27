/* Synthetic fixture helper; no game data. */
static void dir(const char *p) { assert(MKDIR(p) == 0 || errno == EEXIST); }
static void le32(unsigned char *p, unsigned v) {
    for (int i = 0; i < 4; i++) p[i] = (unsigned char)(v >> (8*i));
}
static void fixture_bank(const char *root, char *path, size_t cap,
                         const char *folder, const char *name) {
    unsigned char data[16384] = {0};
    const unsigned bank = 64, stream = 1024, count = 18, bytes = 610;
    unsigned size = stream + count * bytes;
    dir(root);
    snprintf(path, cap, "%s/SOUND", root); dir(path);
    snprintf(path, cap, "%s/SOUND/%s", root, folder); dir(path);
    snprintf(path, cap, "%s/SOUND/%s/%s", root, folder, name);
    memcpy(data, "ABKC", 4); le32(data+0x18, bank); le32(data+0x24, size);
    unsigned char *b = data + bank;
    memcpy(b, "BNKl", 4); b[6] = count+1; le32(b+8, size);
    for (unsigned i = 0; i < count; i++) {
        unsigned off = 128 + i * 40, pos = stream + i * bytes;
        le32(b+24+4*i, off-(24+4*i));
        unsigned char *p = b+off;
        memcpy(p, "PT\0\0", 4); p += 4;
        *p++=0x84; *p++=2; *p++=0x1f; *p++=0x40; /* 8000 Hz */
        *p++=0x85; *p++=2; *p++=1; *p++=24; /* 280 frames */
        *p++=0x88; *p++=4;
        for (int k=3; k>=0; k--) *p++=(unsigned char)(pos>>(8*k));
        *p++=0xff;
        for (unsigned f=0; f<10; f++) {
            p=b+pos+61*f; *p=0xee;
            for (int n=0; n<28; n++) { p[5+2*n]=0x20; p[6+2*n]=(unsigned char)i; }
        }
    }
    FILE *f=fopen(path,"wb"); assert(f);
    assert(fwrite(data,1,bank+size,f)==bank+size); assert(fclose(f)==0);
}

static void fixture(const char *root, char *path, size_t cap) {
    fixture_bank(root, path, cap, "GLOBAL", "FE_COMMON_MB.abk");
}
static void collision_fixture(const char *root, char *path, size_t cap) {
    fixture_bank(root, path, cap, "IG_GLOBAL", "MB_Stich_Collision.abk");
}
