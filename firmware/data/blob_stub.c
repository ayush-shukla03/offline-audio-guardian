/* blob_stub.c - linked into each Data* target next to its blobN_*.c.
 * uVision's linker line always has "--entry Reset_Handler --first __Vectors",
 * so a data-only image needs both symbols.  The reference below also stops the
 * linker from discarding the blob as unused.  This code never runs: the CPU
 * boots from 0x08000000 (the App target, "Target 1").                        */
extern const unsigned char __Vectors[];

void Reset_Handler(void)
{
    volatile unsigned char keep = __Vectors[0];
    (void)keep;
    for (;;) {}
}
