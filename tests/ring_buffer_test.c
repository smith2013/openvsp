#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../driver/openvsp_ring.c"

int main(void) {
    UCHAR storage[8] = {0};
    UCHAR out[8] = {0};
    OPENVSP_RING ring;
    const UCHAR first[] = { 'A','B','C','D','E','F' };
    const UCHAR second[] = { 'G','H','I','J','K','L' };
    OpenVspRingInitialize(&ring, storage, sizeof(storage));
    assert(OpenVspRingWrite(&ring, first, sizeof(first)) == 6);
    assert(OpenVspRingCount(&ring) == 6);
    assert(OpenVspRingRead(&ring, out, 4) == 4);
    assert(memcmp(out, "ABCD", 4) == 0);
    assert(OpenVspRingWrite(&ring, second, sizeof(second)) == 6); /* wraps */
    assert(OpenVspRingCount(&ring) == 8);
    memset(out, 0, sizeof(out));
    assert(OpenVspRingRead(&ring, out, 8) == 8);
    assert(memcmp(out, "EFGHIJKL", 8) == 0);
    assert(OpenVspRingCount(&ring) == 0);
    assert(OpenVspRingWrite(&ring, second, sizeof(second)) == 6);
    assert(OpenVspRingWrite(&ring, first, sizeof(first)) == 2); /* bounded partial write */
    assert(OpenVspRingCount(&ring) == 8);
    puts("ring_buffer_test: PASS");
    return 0;
}
