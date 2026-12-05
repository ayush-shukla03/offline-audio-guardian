/* blobs.h - check that the Data* flash images are present and current */
#ifndef BLOBS_H
#define BLOBS_H

/* returns 1 if blob i (1..3) has the right magic, length and CRC32 */
int blob_ok(int i);

#endif
