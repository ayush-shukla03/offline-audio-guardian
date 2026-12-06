// only here because uvision's linker line always has --entry Reset_Handler --first __Vectors.
// touching the blob also stops the linker throwing it away. never runs.
extern const unsigned char __Vectors[];

void Reset_Handler(void)
{
    volatile unsigned char keep = __Vectors[0];
    (void)keep;
    for (;;) {}
}
