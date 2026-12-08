// OPUA VI HLE: nothing to register.
//
// UC2 replaced VIGetScanMode (uc2:80292984, reads VI register 0xCC00206C) with a native that answered VI_INTERLACE.
// OPUA's RVL SDK VI build (Nov 30 2006, vault entities/main-dol-layout) has no VIGetScanMode: the only code that reads
// 0xCC00206C is VIInit 80197B24 (80197CE0; __VIInit 80197914 writes it at 80197AEC / 80197B08), OSFatal's
// ConfigureVideo 80187D3C (80187D9C) and SISetSamplingRate 801BCF3C (801BCFD0), all inline register reads inside
// bigger functions, and none of them is a scan-mode query. VIGetDTVStatus 8019937C reads 0xCC00206E instead.
// So the registration is dropped, not ported. If a scan-mode question shows up later, handle it in the VI HLE of
// runtime/src/hle/vi/.
